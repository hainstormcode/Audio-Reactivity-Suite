#include "VideoExporter.h"
#include "RenderKit.h"
#include "StagedFile.h"
#include <cmath>
#include <cstring>
#include <algorithm>
#include <future>
#include <optional>
#include <limits>
#include <set>

VideoExporter::VideoExporter() = default;

VideoExporter::~VideoExporter()
{
    cancelExport();
}

bool VideoExporter::armExport(const ExportSettings& settings,
                              std::unique_ptr<FrameSource> frameSource,
                              double sampleRate)
{
    if (active.load() || settings.outputPath.trim().isEmpty() || frameSource == nullptr)
        return false;

    if (exportThread.joinable())
        exportThread.join();

    armedSettings = settings;
    armedSettings.fps = exactRate(settings.fps); // (A rounded 29.97 is 30000 / 1001.)
    // A transparent background: the video keeps its alpha channel, so it is
    // a MOV whatever format was asked for.
    if (frameSource->transparent())
        requireAlpha(armedSettings);
    source = std::move(frameSource);
    endedEarly.store(false);
    armedSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;

    clearQueue();
    cancelRequested.store(false);
    inputEnded.store(false);
    progressValue.store(-1.0f);
    renderedSeconds.store(0.0);
    renderedFrameCount.store(0);

    {
        std::lock_guard<std::mutex> lock(statusMutex);
        errorMessage.clear();
        currentOutputPath = armedSettings.outputPath;
    }

    {
        std::lock_guard<std::mutex> lock(statusMutex);
        encoderInUse.clear();
    }
    active.store(true);
    setStatus(State::armed, settings.fromApp ? "Starting the render" : "Armed - start an offline export or bounce in your DAW");
    exportThread = std::thread([this] { exportThreadEntry(); });
    return true;
}

void VideoExporter::processAudioBlock(const juce::AudioBuffer<float>& buffer,
                                      double timelineStartSeconds,
                                      bool isOfflineRender,
                                      float bass, float mid, float treble,
                                      const LookParams& params,
                                      double ppqStart, double bpm, double sampleRate)
{
    if (!active.load())
        return;

    if (!isOfflineRender)
    {
        if (state.load() == State::capturing && !armedSettings.fromApp) finishInput();
        return;
    }

    auto currentState = state.load();
    if (currentState != State::armed && currentState != State::capturing)
    {
        // The bounce went on after the video was taken as ended (the host
        // sent nothing for seconds): this part is not in the video.
        if (currentState == State::finalizing && !armedSettings.fromApp) endedEarly.store(true);
        return;
    }

    AudioChunk chunk;
    {
        std::lock_guard<std::mutex> lock(queueMutex);
        if (!spareSampleBuffers.empty())
        {
            chunk.stereoSamples = std::move(spareSampleBuffers.back());
            spareSampleBuffers.pop_back();
        }
    }
    chunk.numSamples = buffer.getNumSamples();
    // The rate of this bounce: a DAW may render at another rate than the one
    // it played at when the export was armed.
    chunk.sampleRate = (int)std::lround(sampleRate > 0.0 ? sampleRate : armedSampleRate);
    chunk.timelineStart = timelineStartSeconds;
    chunk.bass = bass;
    chunk.mid = mid;
    chunk.treble = treble;
    chunk.params = params;
    chunk.hasBeat = std::isfinite(ppqStart) && bpm > 0.0;
    chunk.ppqStart = chunk.hasBeat ? ppqStart : 0.0;
    chunk.bpm = bpm;
    chunk.stereoSamples.resize((size_t)chunk.numSamples * 2);

    const int channels = buffer.getNumChannels();
    const float* leftChannel = channels > 0 ? buffer.getReadPointer(0) : nullptr;
    const float* rightChannel = channels > 1 ? buffer.getReadPointer(1) : leftChannel;
    auto* interleaved = chunk.stereoSamples.data();
    for (int i = 0; i < chunk.numSamples; ++i)
    {
        const float left = leftChannel != nullptr ? leftChannel[i] : 0.0f;
        interleaved[i * 2] = left;
        interleaved[i * 2 + 1] = rightChannel != nullptr ? rightChannel[i] : left;
    }

    // Only the first captured block changes the state and status text.
    auto expected = State::armed;
    if (currentState == State::armed && state.compare_exchange_strong(expected, State::capturing))
        setStatus(State::capturing, armedSettings.fromApp ? "Rendering video" : "DAW bounce detected - rendering video from live audio");

    std::unique_lock<std::mutex> lock(queueMutex);
    queueSpaceAvailable.wait(lock, [this]
    {
        return audioQueue.size() < maxQueuedChunks || !active.load() || cancelRequested.load();
    });

    if (!active.load() || cancelRequested.load())
        return;

    if (inputEnded.load())
    {
        if (!armedSettings.fromApp) endedEarly.store(true);
        return;
    }
    audioQueue.push_back(std::move(chunk));
    lock.unlock();
    queueReady.notify_one();
}

void VideoExporter::finishInput()
{
    {
        const std::lock_guard<std::mutex> lock(queueMutex);
        inputEnded.store(true);
    }
    queueReady.notify_all();
}

void VideoExporter::requestCancel()
{
    cancelRequested.store(true);
    finishInput();
    queueSpaceAvailable.notify_all();
}

void VideoExporter::cancelExport()
{
    requestCancel();
    if (exportThread.joinable())
        exportThread.join();
}

VideoExporter::ExportProgress VideoExporter::getProgress() const
{
    ExportProgress result;
    result.progress = progressValue.load();
    std::lock_guard<std::mutex> lock(statusMutex);
    result.state = state.load();
    result.isComplete = result.state == State::complete;
    result.hasError = result.state == State::error;
    result.renderedSeconds = renderedSeconds.load();
    result.renderedFrames = renderedFrameCount.load();

    result.statusText = statusMessage;
    result.hasWarning = statusWarning;
    result.errorText = errorMessage;
    result.outputPath = currentOutputPath;
    result.encoder = encoderInUse.isNotEmpty() ? describeEncoder(encoderInUse) : juce::String();
    return result;
}

void VideoExporter::exportThreadEntry()
{
    // However the export ends, the frame-sized layers the renderer kept for
    // the next frame (RenderKit::LayerMemory) are freed with it.
    struct Release
    {
        VideoExporter& owner;
        ~Release()
        {
            owner.source.reset(); // (With whatever it holds: a project's snapshot, open video files.)
            owner.frameImage = {};
            RenderKit::LayerMemory::release();
        }
    } release { *this };
    bool started = false;
    bool succeeded = true;
    int64_t capturedAudioFrames = 0;
    int captureSampleRate = (int)std::lround(armedSampleRate);
    double captureTimelineStart = 0.0;
    juce::File tempVideo;
    juce::File tempWav;
    std::unique_ptr<juce::FileOutputStream> wavStream;
    std::vector<uint8_t> frameBuffer;

    for (;;)
    {
        AudioChunk chunk;
        {
            std::unique_lock<std::mutex> lock(queueMutex);

            const auto ready = [this] { return !audioQueue.empty() || inputEnded.load() || cancelRequested.load(); };
            if (!started || armedSettings.fromApp)
                queueReady.wait(lock, ready);
            else if (!queueReady.wait_for(lock, std::chrono::milliseconds(endOfBounceTimeoutMs), ready))
            {
                endedEarly.store(true);
                inputEnded.store(true);
            }

            if (cancelRequested.load() || audioQueue.empty()) break;
            chunk = std::move(audioQueue.front());
            audioQueue.pop_front();
        }
        queueSpaceAvailable.notify_all();

        if (!started)
        {
            captureSampleRate = chunk.sampleRate > 0 ? chunk.sampleRate : captureSampleRate;
            captureTimelineStart = std::isfinite(chunk.timelineStart) ? chunk.timelineStart : 0.0;
            if (!beginLiveExport(chunk, tempVideo, tempWav, wavStream))
            {
                succeeded = false;
                break;
            }
            frameBuffer.resize((size_t)armedSettings.width * (size_t)armedSettings.height * 4);
            started = true;
        }

        if (!processChunk(chunk, *wavStream, capturedAudioFrames, captureSampleRate,
                          captureTimelineStart, frameBuffer))
        {
            succeeded = false;
            break;
        }
        {
            std::lock_guard<std::mutex> lock(queueMutex);
            if (spareSampleBuffers.size() < maxQueuedChunks + 2)
                spareSampleBuffers.push_back(std::move(chunk.stereoSamples));
        }
    }

    if (cancelRequested.load())
    {
        if (wavStream != nullptr)
            wavStream.reset();
        closeEncoder();
        tempVideo.deleteFile();
        tempWav.deleteFile();
        clearQueue();
        active.store(false);
        progressValue.store(0.0f);
        setStatus(State::idle, "Export disarmed");
        return;
    }

    // The standalone producer knows the expected length. Allow one sample
    // for rounding at the song cut, but never replace a good file with a
    // short render. Also handle finishInput before the very first block.
    if (succeeded && armedSettings.fromApp
        && (!started || (armedSettings.expectedSeconds > 0.0
                         && capturedAudioFrames + 1 < std::llround(armedSettings.expectedSeconds * captureSampleRate))))
    {
        fail("The render ended before the full timeline was received. The video was not saved.");
        succeeded = false;
    }

    if (started && succeeded)
    {
        setStatus(State::finalizing, armedSettings.fromApp ? "Finishing video and attaching the audio..."
                                                           : "Finishing video and attaching the bounced audio...");
        progressValue.store(0.92f);

        wavStream->flush();
        wavStream->setPosition(0);
        writeWavHeader(*wavStream, captureSampleRate, 2, capturedAudioFrames);
        wavStream->flush();
        wavStream.reset();

        succeeded = finishLiveExport(capturedAudioFrames, captureSampleRate, tempVideo, tempWav);
    }

    if (!started && succeeded)
        setStatus(State::idle, "Export disarmed");

    if (!succeeded)
    {
        wavStream.reset();
        closeEncoder();
    }

    tempVideo.deleteFile();
    tempWav.deleteFile();
    clearQueue();
    if (cancelRequested.load() && !succeeded)
    {
        // Cancelled while the video was being finished.
        progressValue.store(0.0f);
        setStatus(State::idle, "Export disarmed");
        active.store(false);
        return;
    }

    if (succeeded && started)
    {
        progressValue.store(1.0f);
        const auto problem = source != nullptr ? source->problem() : juce::String();
        juce::StringArray warnings;
        if (endedEarly.load()) warnings.add("Check the video length. The DAW stopped sending audio and the video may end early.");
        if (problem.isNotEmpty()) warnings.add(problem);
        setStatus(State::complete, warnings.isEmpty() ? juce::String("Video export complete") : warnings.joinIntoString(" "), !warnings.isEmpty());
    }
    active.store(false);
}

bool VideoExporter::beginLiveExport(const AudioChunk& firstChunk,
                                    juce::File& tempVideo,
                                    juce::File& tempWav,
                                    std::unique_ptr<juce::FileOutputStream>& wavStream)
{
    juce::File finalFile(armedSettings.outputPath);
    auto parent = finalFile.getParentDirectory();
    if (!parent.isDirectory() && !parent.createDirectory())
    {
        fail("Could not create the export folder: " + parent.getFullPathName());
        return false;
    }

    const auto stem = "export-" + juce::Uuid().toString();
    tempVideo = parent.getNonexistentChildFile(stem, armedSettings.alpha ? ".mov" : ".mp4", false);
    tempWav = parent.getNonexistentChildFile(stem, ".wav", false);

    ExportSettings encoderSettings = armedSettings;
    encoderSettings.outputPath = tempVideo.getFullPathName();
    if (!openEncoder(encoderSettings))
    {
        fail((armedSettings.alpha ? "Could not start the " + alphaFormatName() + " (alpha) video encoder"
                                  : juce::String("Could not start the H.264 video encoder")) + encoderComplaint());
        closeEncoder();
        return false;
    }

    wavStream = std::make_unique<juce::FileOutputStream>(tempWav);
    if (wavStream->failedToOpen())
    {
        fail("Could not create the temporary audio stream");
        wavStream.reset();
        closeEncoder();
        return false;
    }

    writeWavHeader(*wavStream, firstChunk.sampleRate, 2, 0);
    visualFeed.prepare((double)firstChunk.sampleRate);
    setStatus(State::capturing, armedSettings.fromApp ? "Rendering video" : "DAW bounce detected - rendering video from live audio");
    return true;
}

bool VideoExporter::processChunk(const AudioChunk& chunk,
                                 juce::FileOutputStream& wavStream,
                                 int64_t& capturedAudioFrames,
                                 int& captureSampleRate,
                                 double captureTimelineStart,
                                 std::vector<uint8_t>& frameBuffer)
{
    if (!writeAudioChunk(wavStream, chunk, pcmScratch))
    {
        fail("Could not write the bounced audio stream");
        return false;
    }

    capturedAudioFrames += chunk.numSamples;
    scratchLeft.resize((size_t)chunk.numSamples);
    scratchRight.resize((size_t)chunk.numSamples);
    for (int i = 0; i < chunk.numSamples; ++i)
    {
        scratchLeft[(size_t)i] = chunk.stereoSamples[(size_t)i * 2];
        scratchRight[(size_t)i] = chunk.stereoSamples[(size_t)i * 2 + 1];
    }
    // Audio analysis for visualizers only while one is shown (not bypassed).
    if (source != nullptr && source->showsVisualizers(chunk.params))
        visualFeed.process(scratchLeft.data(), scratchRight.data(), chunk.numSamples);
    const double capturedDuration = (double)capturedAudioFrames / (double)captureSampleRate;

    while (!cancelRequested.load()
           && (double)renderedFrameCount.load() / (double)armedSettings.fps < capturedDuration)
    {
        const int64_t frameIndex = renderedFrameCount.load();
        const double localTime = (double)frameIndex / (double)armedSettings.fps;
        const double timelineTime = captureTimelineStart + localTime;

        renderFrameToBuffer(frameBuffer.data(), armedSettings.width, armedSettings.height,
                            timelineTime, chunk.bass, chunk.mid, chunk.treble,
                            armedSettings.renderThreads, chunk);

        if (!writeFrame(frameBuffer.data(), armedSettings.width, armedSettings.height))
        {
            if (!cancelRequested.load()) // (A cancel also ends the write.)
                fail("The video encoder stopped while writing a frame" + encoderComplaint());
            return false;
        }

        renderedFrameCount.store(frameIndex + 1);
        renderedSeconds.store(localTime);
    }

    const auto clock = [](double seconds)
    {
        const int whole = (int)seconds;
        return juce::String(whole / 60) + ":" + juce::String(whole % 60).paddedLeft('0', 2);
    };
    if (armedSettings.fromApp && armedSettings.expectedSeconds > 0.0)
    {
        // The song's length is known: real progress up to the finishing stage.
        progressValue.store((float)juce::jlimit(0.0, 0.92, 0.92 * capturedDuration / armedSettings.expectedSeconds));
        setStatus(State::capturing, "Rendering " + clock(renderedSeconds.load()) + " of " + clock(armedSettings.expectedSeconds)
                                    + "  |  " + juce::String(renderedFrameCount.load()) + " frames");
    }
    else
        setStatus(State::capturing, "Rendering with DAW - " + clock(renderedSeconds.load()) + "  |  "
                                    + juce::String(renderedFrameCount.load()) + " frames");
    return !cancelRequested.load();
}

bool VideoExporter::finishLiveExport(int64_t capturedAudioFrames,
                                     int captureSampleRate,
                                     const juce::File& tempVideo,
                                     const juce::File& tempWav)
{
    if (!finishEncoder())
    {
        if (!cancelRequested.load()) // (A cancel also ends the wait.)
            fail("Could not flush the final video frames" + encoderComplaint());
        closeEncoder();
        return false;
    }
    closeEncoder();

    const double duration = captureSampleRate > 0
        ? (double)capturedAudioFrames / (double)captureSampleRate : 0.0;

    bool muxFailed = false;
    const auto result = SafeFiles::writeStaged(juce::File(armedSettings.outputPath), [&](const juce::File& stage)
    {
        if (cancelRequested.load()) return false;
        muxFailed = !bindAudioWithFfmpeg(tempVideo.getFullPathName(), tempWav.getFullPathName(),
                                       stage.getFullPathName(), duration, captureSampleRate);
        return !muxFailed && !cancelRequested.load();
    });
    if (result.failed() && !cancelRequested.load())
    {
        if (muxFailed)
            fail(armedSettings.fromApp ? "Video rendered, but FFmpeg could not attach the audio"
                                       : "Video rendered, but FFmpeg could not attach the bounced audio");
        else
            fail(result.getErrorMessage());
    }
    return result.wasOk();
}

namespace
{
std::mutex& hardwareCandidatesMutex()
{
    static std::mutex mutex;
    return mutex;
}

std::optional<juce::StringArray>& hardwareCandidatesOverride()
{
    static std::optional<juce::StringArray> names;
    return names;
}

// The encoders the ffmpeg program was built with (`ffmpeg -encoders`), asked
// once.
// (A run that found none, as when the system was still checking the program
// the first time it ran, is asked again the next time.)
std::set<juce::String> ffmpegEncoders()
{
    static std::mutex mutex;
    static std::set<juce::String> names;
    static double lastFailure = -1.0e9;
    const std::lock_guard<std::mutex> lock(mutex);
    if (!names.empty()) return names;
    // A run that found none is not repeated for a few seconds: the export
    // page asks on every tick, and ffmpeg was started each time it could not
    // be run (several times a tick, on the message thread).
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastFailure < 5000.0) return names;
    lastFailure = now;
    juce::TemporaryFile output(".txt");
    EncoderProcess process;
    const std::atomic<bool> cancel { false };
    if (process.start({ VideoExporter::ffmpegPath().toStdString(), "-hide_banner", "-encoders" },
                      output.getFile().getFullPathName().toStdString(), EncoderProcess::Capture::output)
        && process.finish(cancel) == 0 && output.getFile().getSize() <= 1024 * 1024)
    {
        // After a line of dashes: " V....D h264_videotoolbox    VideoToolbox H.264 Encoder".
        const auto listing = output.getFile().loadFileAsString().fromFirstOccurrenceOf("------", false, false);
        for (const auto& line : juce::StringArray::fromLines(listing))
        {
            juce::StringArray words;
            words.addTokens(line, " ", "");
            words.removeEmptyStrings();
            if (words.size() >= 2) names.insert(words[1]);
        }
    }
    if (!names.empty()) lastFailure = -1.0e9;
    return names;
}

// How ffmpeg names a colour space's matrix, primaries, transfer and range.
struct ColourNames { const char* matrix; const char* primaries; const char* transfer; const char* range; };
ColourNames colourNames(VideoExporter::ColourSpace space)
{
    switch (space)
    {
        case VideoExporter::ColourSpace::rec709Full: return { "bt709", "bt709", "bt709", "pc" };
        case VideoExporter::ColourSpace::sRGB: return { "bt709", "bt709", "iec61966-2-1", "tv" };
        case VideoExporter::ColourSpace::rec601: return { "smpte170m", "smpte170m", "smpte170m", "tv" };
        case VideoExporter::ColourSpace::rec709:
        default: return { "bt709", "bt709", "bt709", "tv" };
    }
}

// The ffmpeg command that encodes raw BGRA frames, read from its standard
// input, into `output`.
std::vector<std::string> encoderCommand(const juce::String& name, const VideoExporter::ExportSettings& settings,
                                        const juce::String& output)
{
    // The frames' colours, said to ffmpeg with the frames (primaries and
    // transfer said only with the encoder do not reach the file).
    const auto colour = colourNames(settings.colourSpace);
    juce::StringArray command { VideoExporter::ffmpegPath(), "-y", "-hide_banner", "-loglevel", "error", "-nostats", "-nostdin",
                                "-f", "rawvideo", "-pixel_format", "bgra",
                                "-color_primaries", colour.primaries, "-color_trc", colour.transfer,
                                "-video_size", juce::String(settings.width) + "x" + juce::String(settings.height),
                                "-framerate", VideoExporter::rateForFfmpeg(settings.fps), "-i", "pipe:0", "-an", "-c:v", name };
    if (settings.alpha)
    {
        // Full colour and straight alpha. ProRes 4444 is intra-only and sized
        // by its profile, not a bitrate; Animation is lossless. ProRes is
        // encoded by Apple's software encoder, never the Mac's ProRes engine:
        // the engine gives up ("Error encoding frame: -12912", VideoToolbox's
        // encoder malfunction) on frames full of fine detail in both colour
        // and alpha (CRT scanlines and noise over a transparent watercolor
        // look, whose nearly clear pixels keep their full colour), after
        // compressing the frames before them to several times ProRes 4444's
        // usual size. The software encoder keeps to that size, takes those
        // frames and encodes far faster than a frame is rendered.
        if (name == "prores_videotoolbox")
            command.addArray({ "-profile:v", "4444", "-require_sw", "1", "-pix_fmt", "bgra" });
        else
            command.addArray({ "-pix_fmt", "argb" });
    }
    else
    {
        // RGB to YCbCr with the colour space's own matrix and range, and the
        // file labelled with them: left to itself ffmpeg uses Rec. 601's
        // matrix and labels nothing, and players then show an HD video's
        // colours wrong (they take an unlabelled HD video for Rec. 709).
        command.addArray({ "-vf", juce::String("scale=out_color_matrix=") + colour.matrix + ":out_range=" + colour.range,
                           "-colorspace", colour.matrix, "-color_range", colour.range });
        command.addArray({ "-pix_fmt", "yuv420p", "-sws_flags", "bilinear", "-b:v", juce::String(settings.bitrate),
                           "-g", juce::String(juce::roundToInt(settings.fps)), "-bf", "0" });
        // VideoToolbox uses the Mac's hardware encoder, or its software one on
        // a Mac without; the GPU encoders use their balanced quality presets
        // at the chosen bitrate.
        if (name == "h264_videotoolbox")
            command.addArray({ "-allow_sw", "1" });
        else if (name == "h264_nvenc")
            command.addArray({ "-preset", "p4", "-tune", "hq", "-rc", "vbr" });
        else if (name == "h264_amf")
            command.addArray({ "-usage", "transcoding", "-quality", "balanced" });
    }
    command.add(output);

    std::vector<std::string> words;
    for (const auto& word : command)
        words.push_back(word.toStdString());
    return words;
}

// Whether this machine can encode with it at this size (a GPU encoder fails
// without its hardware or driver, or at a size it does not take): two blank
// frames into a scratch file. What ffmpeg reported is left in `log`.
bool encoderWorks(const juce::String& name, const VideoExporter::ExportSettings& settings, const juce::File& log,
                  const std::atomic<bool>& cancel)
{
    if (ffmpegEncoders().count(name) == 0) return false;
    const auto scratch = juce::File::createTempFile(settings.alpha ? ".mov" : ".mp4");
    EncoderProcess process;
    bool worked = process.start(encoderCommand(name, settings, scratch.getFullPathName()),
                                log.getFullPathName().toStdString());
    if (worked)
    {
        const std::vector<uint8_t> blank((size_t)settings.width * (size_t)settings.height * 4, 0);
        for (int frame = 0; frame < 2 && worked; ++frame)
            worked = process.write(blank.data(), blank.size(), cancel);
        const bool finished = process.finish(cancel) == 0;
        worked = worked && finished && scratch.getSize() > 0;
    }
    scratch.deleteFile();
    return worked;
}

std::shared_future<juce::String>& hardwareProbe()
{
    const auto start = []
    {
        return std::async(std::launch::async, []
        {
            VideoExporter::ExportSettings small;
            small.width = 640;
            small.height = 360;
            small.fps = 30.0;
            small.bitrate = 2000000;
            const auto log = juce::File::createTempFile(".log");
            const std::atomic<bool> never { false };
            juce::String found;
            for (const auto& name : VideoExporter::hardwareEncoderCandidates())
                if (encoderWorks(name, small, log, never)) { found = name; break; }
            log.deleteFile();
            return found;
        }).share();
    };
   #if JUCE_WINDOWS
    // Never destroyed: destroying it waits for the probe. When a host exits,
    // Windows has stopped every other thread, the probe's too, before a
    // plug-in's statics go: a probe still trying the GPU encoders (the first
    // seconds after the editor opened) would be waited for forever, and the
    // host would never exit. Unloading the plug-in meanwhile stays safe: the
    // C++ runtime keeps it loaded until the probe has returned.
    static auto& probe = *new std::shared_future<juce::String>(start());
   #else
    static std::shared_future<juce::String> probe = start();
   #endif
    return probe;
}
}

std::vector<std::string> VideoExporter::encoderArguments(const juce::String& encoder, const ExportSettings& settings,
                                                         const juce::String& output)
{
    return encoderCommand(encoder, settings, output);
}

juce::StringArray VideoExporter::hardwareEncoderCandidates()
{
    {
        const std::lock_guard<std::mutex> lock(hardwareCandidatesMutex());
        if (hardwareCandidatesOverride()) return *hardwareCandidatesOverride();
    }
   #if JUCE_WINDOWS
    return { "h264_nvenc", "h264_amf" };
   #else
    return {};
   #endif
}

void VideoExporter::setHardwareEncoderCandidatesForTesting(const juce::StringArray& names)
{
    const std::lock_guard<std::mutex> lock(hardwareCandidatesMutex());
    hardwareCandidatesOverride() = names;
}

juce::String VideoExporter::findHardwareEncoder()
{
    return hardwareProbe().get();
}

bool VideoExporter::hardwareProbeFinished()
{
    return hardwareProbe().wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

juce::String VideoExporter::systemEncoderName()
{
   #if JUCE_MAC
    return "h264_videotoolbox";
   #elif JUCE_WINDOWS
    return "h264_mf";
   #else
    return {};
   #endif
}

juce::String VideoExporter::describeEncoder(const juce::String& codecName)
{
    if (codecName == "h264_nvenc") return "NVIDIA NVENC (GPU)";
    if (codecName == "h264_amf") return "AMD AMF (GPU)";
    if (codecName == "h264_videotoolbox") return "Apple VideoToolbox";
    if (codecName == "h264_mf") return "Windows Media Foundation (CPU)";
    if (codecName == "prores_videotoolbox") return "ProRes 4444 with alpha";
    if (codecName == "qtrle") return "QuickTime Animation with alpha (CPU)";
    return codecName;
}

juce::StringArray VideoExporter::alphaEncoderCandidates()
{
   #if JUCE_MAC
    return { "prores_videotoolbox", "qtrle" };
   #else
    return { "qtrle" };
   #endif
}

juce::String VideoExporter::findAlphaEncoder()
{
    for (const auto& name : alphaEncoderCandidates())
        if (ffmpegEncoders().count(name) > 0) return name;
    return {};
}

juce::String VideoExporter::alphaFormatName()
{
    return findAlphaEncoder() == "prores_videotoolbox" ? "ProRes 4444" : "QuickTime Animation";
}

bool VideoExporter::alphaEncoderAvailable()
{
    return findAlphaEncoder().isNotEmpty();
}

void VideoExporter::requireAlpha(ExportSettings& settings)
{
    settings.alpha = true;
    settings.hardwareEncoding = false; // The GPU encoders are H.264 only.
    auto path = settings.outputPath.trim();
    const auto extension = juce::File(path).getFileExtension();
    if (extension.equalsIgnoreCase(".mov")) return;
    if (extension.equalsIgnoreCase(".mp4"))
        path = path.dropLastCharacters(extension.length());
    settings.outputPath = path + ".mov";
}

juce::String VideoExporter::ffmpegPath()
{
   #if JUCE_WINDOWS
    const juce::String executableName = "ffmpeg.exe";
   #else
    const juce::String executableName = "ffmpeg";
   #endif
    const auto pluginFolder = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
    // Beside the binary (Windows), or in the bundle's Contents/Helpers (Mac).
    const auto beside = pluginFolder.getChildFile(executableName);
    const auto inBundle = pluginFolder.getSiblingFile("Helpers").getChildFile(executableName);
    for (const auto& shipped : { beside, inBundle })
        if (shipped.existsAsFile())
            return shipped.getFullPathName();
   #if LYRICVST_SHIPS_FFMPEG
    // Never another program of that name: a bare "ffmpeg" would be looked for
    // on the PATH and, on Windows, in the current folder first, which is
    // wherever the last project or song was opened from.
    return beside.getFullPathName();
   #else
    // A development build without one: the ffmpeg installed on this machine.
    for (const auto* installed : { "/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg", "/usr/bin/ffmpeg" })
        if (juce::File(installed).existsAsFile())
            return installed;
    return executableName;
   #endif
}

bool VideoExporter::openEncoder(const ExportSettings& settings)
{
    // In order of preference: the first that works at this size encodes.
    juce::StringArray names;
    if (settings.alpha)
        names = alphaEncoderCandidates();
    else
    {
        // The GPU encoder when asked for and present; the system's encoder
        // when it is not, or when it fails to start (a busy GPU, an
        // unsupported size).
        if (settings.hardwareEncoding)
            names.add(findHardwareEncoder());
        names.add(systemEncoderName());
       #if JUCE_WINDOWS
        // A Windows without Media Foundation's encoder (the N editions): a
        // GPU encoder even when it was not asked for.
        names.addArray(hardwareEncoderCandidates());
       #endif
    }
    names.removeEmptyStrings();
    names.removeDuplicates(false);

    encoderLog = juce::File::createTempFile(".log");
    for (const auto& name : names)
    {
        if (!encoderWorks(name, settings, encoderLog, cancelRequested))
            continue;
        if (!encoder.start(encoderCommand(name, settings, settings.outputPath), encoderLog.getFullPathName().toStdString()))
            continue;
        const std::lock_guard<std::mutex> lock(statusMutex);
        encoderInUse = name;
        return true;
    }
    return false;
}

bool VideoExporter::writeFrame(const uint8_t* pixels, int width, int height)
{
    return encoder.write(pixels, (size_t)width * (size_t)height * 4, cancelRequested);
}

bool VideoExporter::finishEncoder()
{
    return encoder.finish(cancelRequested) == 0;
}

void VideoExporter::closeEncoder()
{
    encoder.kill();
    encoderLog.deleteFile();
    encoderLog = juce::File();
}

juce::String VideoExporter::encoderComplaint() const
{
    if (ffmpegEncoders().empty())
        return " (the ffmpeg program installed with it could not be run)";
    juce::StringArray lines;
    lines.addLines(encoderLog.loadFileAsString());
    lines.removeEmptyStrings();
    if (lines.isEmpty()) return {};
    // "[h264_nvenc @ 0x1234] Cannot load nvcuda.dll" without its source tag.
    auto line = lines[0].trim();
    if (line.startsWithChar('[') && line.contains("] "))
        line = line.fromFirstOccurrenceOf("] ", false, false);
    return " (" + line.substring(0, 160) + ")";
}

void VideoExporter::writeWavHeader(juce::OutputStream& out, int sampleRate,
                                   int channels, int64_t sampleFrames)
{
    const int bitsPerSample = 16;
    const int64_t dataSize64 = sampleFrames * channels * (bitsPerSample / 8);
    const uint32_t dataSize = (uint32_t)juce::jlimit<int64_t>(0, 0xffffffffLL, dataSize64);

    auto writeLE16 = [&out](uint16_t value)
    {
        out.writeByte((char)(value & 0xff));
        out.writeByte((char)((value >> 8) & 0xff));
    };
    auto writeLE32 = [&out](uint32_t value)
    {
        out.writeByte((char)(value & 0xff));
        out.writeByte((char)((value >> 8) & 0xff));
        out.writeByte((char)((value >> 16) & 0xff));
        out.writeByte((char)((value >> 24) & 0xff));
    };

    out.write("RIFF", 4);
    writeLE32(36u + dataSize);
    out.write("WAVE", 4);
    out.write("fmt ", 4);
    writeLE32(16);
    writeLE16(1);
    writeLE16((uint16_t)channels);
    writeLE32((uint32_t)sampleRate);
    writeLE32((uint32_t)(sampleRate * channels * bitsPerSample / 8));
    writeLE16((uint16_t)(channels * bitsPerSample / 8));
    writeLE16(bitsPerSample);
    out.write("data", 4);
    writeLE32(dataSize);
}

bool VideoExporter::writeAudioChunk(juce::OutputStream& out, const AudioChunk& chunk,
                                    std::vector<int16_t>& pcm)
{
    pcm.resize(chunk.stereoSamples.size());
    for (size_t i = 0; i < chunk.stereoSamples.size(); ++i)
    {
        // (NaN, which a faulty plug-in before this one can send, is silence.)
        const float sample = std::isfinite(chunk.stereoSamples[i]) ? juce::jlimit(-1.0f, 1.0f, chunk.stereoSamples[i]) : 0.0f;
        pcm[i] = (int16_t)std::lround(sample * 32767.0f);
    }
    return out.write(pcm.data(), pcm.size() * sizeof(int16_t));
}

bool VideoExporter::bindAudioWithFfmpeg(const juce::String& videoPath,
                                        const juce::String& wavPath,
                                        const juce::String& outputPath,
                                        double durationSeconds,
                                        int sampleRate)
{
    // AAC by the system's encoder (Apple AudioToolbox, Windows Media
    // Foundation); FFmpeg's own only in a development ffmpeg without them.
    juce::String audioEncoder = "aac";
    for (const auto* name : { "aac_at", "aac_mf" })
        if (ffmpegEncoders().count(name) > 0) { audioEncoder = name; break; }

    juce::StringArray args = {
        ffmpegPath(), "-y",
        "-i", videoPath,
        "-i", wavPath,
        "-map", "0:v:0",
        "-map", "1:a:0",
        "-c:v", "copy",
        "-c:a", audioEncoder,
        "-b:a", "192k"
    };
    // The system encoders take 44.1 and 48 kHz: a bounce at another rate is
    // resampled.
    if (sampleRate != 44100 && sampleRate != 48000)
        args.addArray({ "-ar", "48000" });
    // (The index at the front: the video starts playing before it has all arrived.)
    // ffmpeg reports its progress to a file: reading its output through a
    // pipe waited until ffmpeg had finished (JUCE's read blocks for a full
    // buffer), so the bar stood still and a cancel was not seen until then.
    const auto progressFile = juce::File::createTempFile(".progress");
    args.addArray({ "-shortest", "-movflags", "+faststart", "-progress", progressFile.getFullPathName(), "-nostats", outputPath });

    std::vector<std::string> arguments;
    for (const auto& arg : args) arguments.push_back(arg.toStdString());
    EncoderProcess process;
    if (!process.start(arguments, {}))
    {
        progressFile.deleteFile();
        return false;
    }

    const double totalUs = durationSeconds * 1000000.0;
    const auto readProgress = [&]
    {
        if (!(totalUs > 0.0)) return;
        const auto text = progressFile.loadFileAsString();
        const int at = text.lastIndexOf("out_time_us=");
        if (at < 0) return;
        const double fraction = text.substring(at + 12).getDoubleValue() / totalUs;
        progressValue.store((float)juce::jlimit(0.92, 0.99, 0.92 + fraction * 0.07));
    };
    const int exitCode = process.finish(cancelRequested, readProgress);
    progressFile.deleteFile();
    return exitCode == 0 && !cancelRequested.load() && juce::File(outputPath).existsAsFile();
}

void VideoExporter::renderFrameToBuffer(uint8_t* buffer, int width, int height,
                                        double timelineSeconds,
                                        float bass, float mid, float treble,
                                        int maxThreads, const AudioChunk& chunk)
{
    Frame frame;
    frame.width = width;
    frame.height = height;
    frame.time = timelineSeconds;
    frame.bass = bass;
    frame.mid = mid;
    frame.treble = treble;
    frame.threads = maxThreads;
    // Without an alpha channel the picture is on its background (a look made
    // transparent during the bounce, by automation, too).
    frame.opaque = !armedSettings.alpha;
    frame.frameRate = (double)armedSettings.fps;
    frame.look = &chunk.params;
    if (source != nullptr && source->showsVisualizers(chunk.params)) frame.audio = visualFeed.snapshot();
    if (chunk.hasBeat)
    {
        // The frame's beat, from the block that completes it.
        frame.beat = chunk.ppqStart + (timelineSeconds - chunk.timelineStart) * chunk.bpm / 60.0;
        frame.beatValid = true;
    }
    frameImage = source != nullptr ? source->render(frame) : juce::Image();
    const size_t rowBytes = (size_t)width * 4;
    if (!frameImage.isValid() || frameImage.getWidth() != width || frameImage.getHeight() != height
        || frameImage.getFormat() != juce::Image::ARGB)
    {
        std::memset(buffer, 0, rowBytes * (size_t)height);
        return;
    }

    juce::Image::BitmapData bitmap(frameImage, juce::Image::BitmapData::readOnly);
    const int threads = RenderKit::renderThreadCount(maxThreads);
    if (armedSettings.alpha)
    {
        // JUCE images are premultiplied; the video stores straight alpha.
        RenderKit::runRowsParallel([&](int y)
        {
            const auto* from = reinterpret_cast<const juce::PixelARGB*>(bitmap.getLinePointer(y));
            auto* target = reinterpret_cast<juce::PixelARGB*>(buffer + (size_t)y * rowBytes);
            for (int x = 0; x < width; ++x)
                target[x] = from[x].getUnpremultiplied();
        }, height, threads);
        return;
    }
    for (int y = 0; y < height; ++y)
        std::memcpy(buffer + (size_t)y * rowBytes, bitmap.getLinePointer(y), rowBytes);
}

void VideoExporter::setStatus(State newState, const juce::String& message, bool warning)
{
    std::lock_guard<std::mutex> lock(statusMutex);
    statusMessage = message;
    statusWarning = warning;
    state.store(newState);
}

void VideoExporter::fail(const juce::String& message)
{
    {
        std::lock_guard<std::mutex> lock(statusMutex);
        errorMessage = message;
        statusMessage = message;
    }
    state.store(State::error);
    progressValue.store(0.0f);
    active.store(false);
    queueReady.notify_all();
    queueSpaceAvailable.notify_all();
}

void VideoExporter::clearQueue()
{
    std::lock_guard<std::mutex> lock(queueMutex);
    audioQueue.clear();
    queueSpaceAvailable.notify_all();
}
