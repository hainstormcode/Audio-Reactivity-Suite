#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LookParams.h"
#include "AudioVisual.h"
#include "EncoderProcess.h"
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <limits>
#include <mutex>
#include <thread>

// Renders the video during an offline bounce. The frames are encoded by the
// `ffmpeg` program that ships beside the plug-in (EncoderProcess): nothing of
// FFmpeg is linked in, and every codec is the platform's own (Apple
// VideoToolbox / AudioToolbox, Windows Media Foundation, the GPU's encoder).
class VideoExporter
{
public:
    // How the video's colours are written and labelled. The frames are
    // rendered as a screen shows them (sRGB-like); the encoder turns them
    // into YCbCr with this matrix and range, and the file says so, so
    // players and upload sites show the preview's colours.
    enum class ColourSpace { rec709, rec709Full, sRGB, rec601 };
    static constexpr int numColourSpaces = 4;
    static const char* colourSpaceName(ColourSpace space)
    {
        switch (space)
        {
            case ColourSpace::rec709Full: return "Rec. 709, full range";
            case ColourSpace::sRGB: return "sRGB";
            case ColourSpace::rec601: return "Rec. 601 (SD)";
            case ColourSpace::rec709:
            default: return "Rec. 709 (standard)";
        }
    }

    struct ExportSettings
    {
        int width = 1920;
        int height = 1080;
        double fps = 30.0; // Frames a second: whole, or an NTSC rate (exactRate).
        int bitrate = 20000000;
        int renderThreads = 0; // 0 = use all available cores
        juce::String outputPath;
        // Encode on the GPU (NVIDIA NVENC, AMD AMF) when the machine has a
        // supported encoder; otherwise, or if it fails to start, the system's
        // H.264 encoder.
        bool hardwareEncoding = false;
        // Rendered by the Lyric Video Maker / Audio Playground app from its audio file instead
        // of a DAW bounce: the song's length is known, so progress is real.
        bool fromApp = false;
        double expectedSeconds = 0.0;
        // Transparent background: MOV with an alpha channel, as Apple ProRes
        // 4444 where the system encodes it (Mac), else QuickTime Animation
        // (MP4 / H.264 cannot carry one). armExport turns this on whenever
        // the look, or any of its snapshots, is transparent.
        bool alpha = false;
        ColourSpace colourSpace = ColourSpace::rec709;
    };

    // One frame asked of the product's renderer.
    struct Frame
    {
        int width = 0, height = 0;
        double time = 0.0;           // On the timeline, seconds.
        float bass = 0.0f, mid = 0.0f, treble = 0.0f;
        int threads = 0;
        bool opaque = true;          // No alpha channel in the video: drawn on its background.
        double frameRate = 30.0;
        std::shared_ptr<const AudioVisualFrame> audio; // For visualizers (null when none shows).
        double beat = 0.0;
        bool beatValid = false;
        const LookParams* look = nullptr; // The look when the frame's audio block was processed.
    };

    // What an export renders: each product's own (Lyric Video Maker and Audio
    // Playground: the script and the look, LyricFrameSource.h; Timing Lab: a
    // project's snapshot, TimelineFrameSource.h). Used on the export's thread
    // only, and destroyed when the export ends.
    struct FrameSource
    {
        virtual ~FrameSource() = default;
        // The video needs an alpha channel (a transparent background).
        virtual bool transparent() const = 0;
        // The audio is analysed for visualizers while this look shows one.
        virtual bool showsVisualizers(const LookParams& look) const = 0;
        virtual juce::Image render(const Frame& frame) = 0;
        // Something wrong with the finished video that the user should know
        // (said with "export complete"), or nothing.
        virtual juce::String problem() const { return {}; }
    };

    enum class State
    {
        idle,
        armed,
        capturing,
        finalizing,
        complete,
        error
    };

    struct ExportProgress
    {
        float progress = 0.0f; // negative means indeterminate
        juce::String statusText;
        State state = State::idle;
        bool isComplete = false;
        bool hasError = false;
        juce::String errorText;
        juce::String outputPath;
        double renderedSeconds = 0.0;
        int64_t renderedFrames = 0;
        juce::String encoder; // The encoder in use, e.g. "NVIDIA NVENC (GPU)".
    };

    VideoExporter();
    ~VideoExporter();

    // Arms one export. The first offline process block supplied by the host
    // starts the video; the worker finishes it after the offline bounce ends.
    bool armExport(const ExportSettings& settings,
                   std::unique_ptr<FrameSource> frameSource,
                   double sampleRate);

    // Called by AudioProcessor::processBlock. During an offline bounce the
    // bounded queue deliberately applies back-pressure, allowing the DAW's
    // render to take as long as the video renderer needs without caching a
    // separate real-time playback first.
    void processAudioBlock(const juce::AudioBuffer<float>& buffer,
                           double timelineStartSeconds,
                           bool isOfflineRender,
                           float bass, float mid, float treble,
                           const LookParams& params,
                           double ppqStart = std::numeric_limits<double>::quiet_NaN(),
                           double bpm = 0.0,
                           // The rate of these blocks (0: the rate the export was armed at).
                           double sampleRate = 0.0);

    // The app's render has sent its last block: finish now instead of
    // waiting to see whether a DAW bounce continues.
    void finishInput();
    void cancelExport();
    void requestCancel();

    // GPU H.264 encoders this build can try, in order of preference (NVIDIA
    // NVENC, then AMD AMF, on Windows; none elsewhere).
    static juce::StringArray hardwareEncoderCandidates();
    // The first candidate this machine can open ("" if none). The first call
    // starts a background probe; hardwareProbeFinished says when it is known.
    static juce::String findHardwareEncoder();
    static bool hardwareProbeFinished();
    static juce::String describeEncoder(const juce::String& codecName);
    // The system's own H.264 encoder: Apple VideoToolbox, Windows Media
    // Foundation ("" on other systems).
    static juce::String systemEncoderName();
    // The encoders for videos with an alpha channel (Transparent background),
    // in order of preference: Apple's ProRes 4444 (Mac), QuickTime Animation.
    static juce::StringArray alphaEncoderCandidates();
    // The first of them the bundled ffmpeg has ("" if none), and what to call
    // its format ("ProRes 4444", "QuickTime Animation").
    static juce::String findAlphaEncoder();
    static juce::String alphaFormatName();
    static bool alphaEncoderAvailable();
    // The ffmpeg program: the one shipped beside the plug-in or app, and no
    // other. A development build without one (no LYRICVST_FFMPEG_EXE) runs the
    // ffmpeg installed on the machine instead.
    static juce::String ffmpegPath();

    // The frame rates Export offers, the NTSC ones (23.976, 29.97, 59.94) as
    // their exact N x 1000 / 1001.
    static constexpr double frameRates[] { 24000.0 / 1001.0, 24.0, 25.0, 30000.0 / 1001.0, 30.0, 50.0, 60000.0 / 1001.0, 60.0 };
    static constexpr double defaultFrameRate = 30.0;
    // A rate as exactly as it is meant: whole, an NTSC rate (N x 1000 / 1001,
    // from a rounded 29.97 or a file's 29.97002), or else as it is.
    static double exactRate(double fps)
    {
        if (!(fps > 0.0)) return defaultFrameRate;
        if (std::abs(fps - std::round(fps)) < 0.002) return std::round(fps);
        const double ntsc = std::round(fps * 1.001);
        if (std::abs(fps - ntsc * 1000.0 / 1001.0) < 0.01) return ntsc * 1000.0 / 1001.0;
        return fps;
    }
    // As ffmpeg reads a rate: "30", "30000/1001".
    static juce::String rateForFfmpeg(double fps)
    {
        fps = exactRate(fps);
        if (fps == std::round(fps)) return juce::String((int)fps);
        const double ntsc = std::round(fps * 1.001);
        if (std::abs(fps - ntsc * 1000.0 / 1001.0) < 1.0e-9) return juce::String((int)ntsc * 1000) + "/1001";
        return juce::String(fps, 6);
    }
    // As the app shows a rate: "30", "29.97", "23.976".
    static juce::String rateName(double fps)
    {
        fps = exactRate(fps);
        if (fps == std::round(fps)) return juce::String((int)fps);
        auto text = juce::String(fps, 3);
        while (text.endsWithChar('0')) text = text.dropLastCharacters(1);
        return text;
    }
    // The ffmpeg program and arguments that encode raw BGRA frames, read from
    // its standard input, with this encoder into `output` (for EncoderProcess).
    static std::vector<std::string> encoderArguments(const juce::String& encoder, const ExportSettings& settings,
                                                     const juce::String& output);
    // The export must carry alpha: MOV, never MP4 (settings.alpha, and the
    // output path's extension, follow).
    static void requireAlpha(ExportSettings& settings);
    // Tests: probe these encoders instead (call before any probe).
    static void setHardwareEncoderCandidatesForTesting(const juce::StringArray& names);
    bool isActive() const { return active.load(); }
    bool isExporting() const { return active.load(); }
    ExportProgress getProgress() const;

private:
    struct AudioChunk
    {
        std::vector<float> stereoSamples;
        int numSamples = 0;
        int sampleRate = 44100;
        double timelineStart = 0.0;
        float bass = 0.0f;
        float mid = 0.0f;
        float treble = 0.0f;
        LookParams params;
        double ppqStart = 0.0, bpm = 0.0; // Musical time at timelineStart (if known).
        bool hasBeat = false;
    };

    static constexpr size_t maxQueuedChunks = 6;
    // A bounce with no block for this long has ended (a host stops calling
    // without saying so). Blocks that come after it are too late for the
    // video: the status says so (endedEarly) instead of calling it complete.
    static constexpr int endOfBounceTimeoutMs = 4000;
    std::atomic<bool> endedEarly { false };

    std::atomic<bool> active{false};
    std::atomic<bool> cancelRequested{false};
    std::atomic<bool> inputEnded{false};
    std::atomic<State> state{State::idle};
    std::atomic<float> progressValue{0.0f};
    std::atomic<double> renderedSeconds{0.0};
    std::atomic<int64_t> renderedFrameCount{0};

    mutable std::mutex statusMutex;
    juce::String statusMessage;
    juce::String errorMessage;
    juce::String currentOutputPath;

    std::thread exportThread;
    std::mutex queueMutex;
    std::condition_variable queueReady;
    std::condition_variable queueSpaceAvailable;
    std::deque<AudioChunk> audioQueue;

    ExportSettings armedSettings;
    std::unique_ptr<FrameSource> source;
    double armedSampleRate = 44100.0;

    // The ffmpeg program taking this export's frames, and what it reported.
    EncoderProcess encoder;
    juce::File encoderLog;
    // ffmpeg has started writing the finished video (export thread only).
    bool outputBegun = false;

    void exportThreadEntry();
    bool beginLiveExport(const AudioChunk& firstChunk,
                         juce::File& tempVideo,
                         juce::File& tempWav,
                         std::unique_ptr<juce::FileOutputStream>& wavStream);
    bool processChunk(const AudioChunk& chunk,
                      juce::FileOutputStream& wavStream,
                      int64_t& capturedAudioFrames,
                      int& captureSampleRate,
                      double captureTimelineStart,
                      std::vector<uint8_t>& frameBuffer);
    bool finishLiveExport(int64_t capturedAudioFrames,
                          int captureSampleRate,
                          const juce::File& tempVideo,
                          const juce::File& tempWav);

    bool openEncoder(const ExportSettings& settings);
    juce::String encoderInUse;
    bool writeFrame(const uint8_t* pixels, int width, int height);
    // Ends the frames: true when ffmpeg finished the video file.
    bool finishEncoder();
    void closeEncoder();
    // The last thing ffmpeg reported, for an error message.
    juce::String encoderComplaint() const;

    static void writeWavHeader(juce::OutputStream& out, int sampleRate,
                               int channels, int64_t sampleFrames);
    static bool writeAudioChunk(juce::OutputStream& out, const AudioChunk& chunk,
                                std::vector<int16_t>& pcm);
    bool bindAudioWithFfmpeg(const juce::String& videoPath,
                             const juce::String& wavPath,
                             const juce::String& outputPath,
                             double durationSeconds,
                             int sampleRate);

    void renderFrameToBuffer(uint8_t* buffer, int width, int height,
                             double timelineSeconds,
                             float bass, float mid, float treble,
                             int maxThreads, const AudioChunk& chunk);

    // Visualization audio, fed from the bounced blocks in order.
    AudioVisualFeed visualFeed;
    std::vector<float> scratchLeft, scratchRight;
    // Worker-thread scratch, reused for every chunk/frame of an export.
    std::vector<int16_t> pcmScratch;
    juce::Image frameImage;
    // Sample buffers handed back by the worker for the audio thread to reuse
    // (guarded by queueMutex), so offline blocks do not allocate.
    std::vector<std::vector<float>> spareSampleBuffers;

    void setStatus(State newState, const juce::String& message);
    void fail(const juce::String& message);
    void clearQueue();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VideoExporter)
};
