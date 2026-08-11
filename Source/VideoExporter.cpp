#include "VideoExporter.h"
#include <thread>
#include <vector>
#include <cmath>

extern "C" {
#include <libavutil/opt.h>
}

VideoExporter::VideoExporter()
{
}

VideoExporter::~VideoExporter()
{
    cancelExport();
}

void VideoExporter::startExport(const ExportSettings& settings,
                                 const LyricManager& lyricManager,
                                 const CrtParams& crtParams,
                                 const std::vector<CachedAudioSample>& cachedAudioIn,
                                 const std::vector<float>& rawAudioIn,
                                 double cacheStartTimeIn,
                                 double cacheEndTimeIn,
                                 double sampleRate,
                                 std::function<void(float)> onProgress)
{
    if (exporting.load()) return;

    if (exportThread.joinable())
        exportThread.join();

    {
        std::lock_guard<std::mutex> lock(encoderMutex);
        formatContext = nullptr;
        codecContext = nullptr;
        videoStream = nullptr;
        swsContext = nullptr;
        frame = nullptr;
        packet = nullptr;
        frameCount = 0;
    }

    exporting.store(true);
    cancelRequested.store(false);
    progressValue.store(0.0f);

    std::vector<LyricEvent> eventsCopy = lyricManager.getEvents();
    cachedAudio = cachedAudioIn;
    rawAudioData = rawAudioIn;
    audioSampleRate = sampleRate;
    cachedStartTime = cacheStartTimeIn;
    cachedEndTime = cacheEndTimeIn;

    ExportSettings exportSettings = settings;

    exportThread = std::thread([this, exportSettings, eventsCopy = std::move(eventsCopy), crtParams, onProgress]() mutable
    {
        double totalDuration = 30.0;
        if (!eventsCopy.empty())
        {
            totalDuration = eventsCopy.back().startTime + eventsCopy.back().duration + 2.0;
        }

        juce::File finalFile(exportSettings.outputPath);
        juce::File tempVideo = finalFile.getSiblingFile("lyricvst_tmp_video.mp4");
        juce::File tempWav = finalFile.getSiblingFile("lyricvst_tmp_audio.wav");
        exportSettings.outputPath = tempVideo.getFullPathName();

        {
            std::lock_guard<std::mutex> lock(encoderMutex);
            if (!openEncoder(exportSettings))
            {
                closeEncoder();
                exporting.store(false);
                return;
            }

            if (!writeHeader())
            {
                closeEncoder();
                exporting.store(false);
                return;
            }
        }

        int totalFrames = (int)(totalDuration * exportSettings.fps);
        int stride = exportSettings.width * 4;
        int bufSize = stride * exportSettings.height;

        std::vector<uint8_t> bufA(bufSize);
        std::vector<uint8_t> bufB(bufSize);
        std::vector<uint8_t>* renderTarget = &bufA;
        std::thread encodeThread;

        for (int frameIdx = 0; frameIdx < totalFrames && !cancelRequested.load(); ++frameIdx)
        {
            double timeSeconds = (double)frameIdx / exportSettings.fps;

            int idx = -1;
            for (int i = 0; i < (int)eventsCopy.size(); ++i)
            {
                if (eventsCopy[i].startTime >= 0.0 && timeSeconds >= eventsCopy[i].startTime)
                    idx = i;
            }

            juce::String text;
            if (idx >= 0 && idx < (int)eventsCopy.size())
                text = eventsCopy[idx].text;

            renderFrameToBuffer(renderTarget->data(), exportSettings.width, exportSettings.height,
                                timeSeconds, eventsCopy, crtParams, exportSettings.renderThreads);

            if (encodeThread.joinable())
                encodeThread.join();

            std::vector<uint8_t>* encodeSource = renderTarget;
            renderTarget = (renderTarget == &bufA) ? &bufB : &bufA;

            int w = exportSettings.width;
            int h = exportSettings.height;
            encodeThread = std::thread([this, encodeSource, w, h]
            {
                std::lock_guard<std::mutex> lock(encoderMutex);
                encodeAndWriteFrame(encodeSource->data(), w, h);
            });

            float prog = 0.85f * (float)(frameIdx + 1) / (float)totalFrames;
            progressValue.store(prog);
            if (onProgress) onProgress(prog);
        }

        if (encodeThread.joinable())
            encodeThread.join();

        {
            std::lock_guard<std::mutex> lock(encoderMutex);
            encodeAndWriteFrame(nullptr, 0, 0);
            closeEncoder();
        }

        if (cancelRequested.load())
        {
            tempVideo.deleteFile();
            tempWav.deleteFile();
            exporting.store(false);
            return;
        }

        // Render cached audio to a WAV, then bind it into the video with ffmpeg.
        if (writeAudioWav(tempWav.getFullPathName(), totalDuration))
        {
            progressValue.store(0.88f);
            if (onProgress) onProgress(0.88f);

            bindAudioWithFfmpeg(tempVideo.getFullPathName(), tempWav.getFullPathName(),
                                finalFile.getFullPathName(), totalDuration, onProgress);
        }
        else
        {
            tempVideo.moveFileTo(finalFile);
        }

        tempWav.deleteFile();
        tempVideo.deleteFile();

        progressValue.store(1.0f);
        if (onProgress) onProgress(1.0f);
        exporting.store(false);
    });
}

void VideoExporter::cancelExport()
{
    cancelRequested.store(true);

    if (exportThread.joinable())
        exportThread.join();
}

VideoExporter::ExportProgress VideoExporter::getProgress() const
{
    ExportProgress p;
    p.progress = progressValue.load();
    p.isComplete = !exporting.load();
    return p;
}

bool VideoExporter::openEncoder(const ExportSettings& settings)
{
    frameCount = 0;
    const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_H264);
    if (!codec) return false;

    avformat_alloc_output_context2(&formatContext, nullptr, nullptr, settings.outputPath.toRawUTF8());
    if (!formatContext) return false;

    avformat_new_stream(formatContext, codec);
    if (!formatContext->streams[0]) return false;
    videoStream = formatContext->streams[0];

    codecContext = avcodec_alloc_context3(codec);
    if (!codecContext) return false;

    codecContext->codec_id = AV_CODEC_ID_H264;
    codecContext->codec_type = AVMEDIA_TYPE_VIDEO;
    codecContext->pix_fmt = AV_PIX_FMT_YUV420P;
    codecContext->width = settings.width;
    codecContext->height = settings.height;
    codecContext->bit_rate = settings.bitrate;
    codecContext->time_base = {1, settings.fps};
    codecContext->framerate = {settings.fps, 1};
    codecContext->gop_size = settings.fps;
    codecContext->max_b_frames = 0;

    av_opt_set(codecContext->priv_data, "preset", "fast", 0);
    av_opt_set(codecContext->priv_data, "tune", "zerolatency", 0);

    codecContext->thread_count = 0;
    codecContext->thread_type = FF_THREAD_SLICE;

    if (formatContext->oformat->flags & AVFMT_GLOBALHEADER)
        codecContext->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

    if (avcodec_open2(codecContext, codec, nullptr) < 0)
        return false;

    avcodec_parameters_from_context(videoStream->codecpar, codecContext);
    videoStream->time_base = codecContext->time_base;

    // Frames come from a JUCE Image::ARGB whose native byte order on
    // little-endian macOS is B,G,R,A - so it must be declared as BGRA, not
    // RGBA, or every export is rendered with red and blue swapped.
    swsContext = sws_getContext(
        settings.width, settings.height, AV_PIX_FMT_BGRA,
        settings.width, settings.height, AV_PIX_FMT_YUV420P,
        SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!swsContext) return false;

    frame = av_frame_alloc();
    frame->format = AV_PIX_FMT_YUV420P;
    frame->width = settings.width;
    frame->height = settings.height;
    av_frame_get_buffer(frame, 0);

    packet = av_packet_alloc();

    return true;
}

bool VideoExporter::writeHeader()
{
    if (!(formatContext->oformat->flags & AVFMT_NOFILE))
    {
        if (avio_open(&formatContext->pb, formatContext->url, AVIO_FLAG_WRITE) < 0)
            return false;
    }
    return avformat_write_header(formatContext, nullptr) >= 0;
}

bool VideoExporter::encodeAndWriteFrame(const uint8_t* pixels, int width, int height)
{
    if (!pixels)
    {
        avcodec_send_frame(codecContext, nullptr);
        while (avcodec_receive_packet(codecContext, packet) >= 0)
        {
            av_packet_rescale_ts(packet, codecContext->time_base, videoStream->time_base);
            packet->stream_index = videoStream->index;
            av_interleaved_write_frame(formatContext, packet);
            av_packet_unref(packet);
        }
        return true;
    }

    av_frame_make_writable(frame);

    const uint8_t* srcSlice[1] = { pixels };
    int srcStride[1] = { width * 4 };
    sws_scale(swsContext, srcSlice, srcStride, 0, height, frame->data, frame->linesize);

    frame->pts = frameCount++;

    if (avcodec_send_frame(codecContext, frame) < 0)
        return false;

    while (avcodec_receive_packet(codecContext, packet) >= 0)
    {
        av_packet_rescale_ts(packet, codecContext->time_base, videoStream->time_base);
        packet->stream_index = videoStream->index;
        if (av_interleaved_write_frame(formatContext, packet) < 0)
            return false;
        av_packet_unref(packet);
    }

    return true;
}

bool VideoExporter::writeAudioWav(const juce::String& path, double durationSeconds)
{
    juce::File outFile(path);
    outFile.deleteFile();
    juce::FileOutputStream out(outFile);
    if (out.failedToOpen()) return false;

    int sampleRate = (int)audioSampleRate;
    if (sampleRate <= 0) sampleRate = 44100;
    int targetSamples = (int)std::ceil(durationSeconds * sampleRate);
    if (targetSamples < 0) targetSamples = 0;
    int dataSize = targetSamples * 2;

    auto writeLE16 = [&out](int v)
    {
        out.writeByte((char)(v & 0xff));
        out.writeByte((char)((v >> 8) & 0xff));
    };
    auto writeLE32 = [&out](int v)
    {
        out.writeByte((char)(v & 0xff));
        out.writeByte((char)((v >> 8) & 0xff));
        out.writeByte((char)((v >> 16) & 0xff));
        out.writeByte((char)((v >> 24) & 0xff));
    };

    out.write("RIFF", 4);
    writeLE32(36 + dataSize);
    out.write("WAVE", 4);
    out.write("fmt ", 4);
    writeLE32(16);
    writeLE16(1);
    writeLE16(1);
    writeLE32(sampleRate);
    writeLE32(sampleRate * 2);
    writeLE16(2);
    writeLE16(16);
    out.write("data", 4);
    writeLE32(dataSize);

    int rawSamples = (int)rawAudioData.size();
    std::vector<int16_t> pcm(targetSamples);
    for (int i = 0; i < targetSamples; ++i)
    {
        float s = (i < rawSamples) ? rawAudioData[i] : 0.0f;
        if (s > 1.0f) s = 1.0f;
        else if (s < -1.0f) s = -1.0f;
        pcm[i] = (int16_t)(s * 32767.0f);
    }
    out.write(pcm.data(), (size_t)targetSamples * 2);

    return true;
}

void VideoExporter::bindAudioWithFfmpeg(const juce::String& videoPath, const juce::String& wavPath,
                                        const juce::String& outputPath, double durationSeconds,
                                        std::function<void(float)> onProgress)
{
    juce::String ffmpegPath = "ffmpeg";
    static const juce::StringArray candidates = { "/opt/homebrew/bin/ffmpeg",
                                                  "/usr/local/bin/ffmpeg",
                                                  "/usr/bin/ffmpeg" };
    for (auto& c : candidates)
        if (juce::File(c).existsAsFile())
        {
            ffmpegPath = c;
            break;
        }

    juce::StringArray args =
    {
        ffmpegPath,
        "-y",
        "-i", videoPath,
        "-i", wavPath,
        "-map", "0:v:0",
        "-map", "1:a:0",
        "-c:v", "copy",
        "-c:a", "aac",
        "-b:a", "192k",
        "-shortest",
        "-progress", "pipe:1",
        "-nostats",
        outputPath
    };

    juce::ChildProcess process;
    if (!process.start(args, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
        return;

    double totalUs = durationSeconds * 1000000.0;
    double startFrac = 0.88;
    double endFrac = 1.0;

    auto parseOutput = [&](juce::String& accumulated)
    {
        char buffer[2048];
        while (true)
        {
            int n = process.readProcessOutput(buffer, (int)sizeof(buffer) - 1);
            if (n <= 0) break;
            buffer[n] = 0;
            accumulated += juce::String(buffer);
        }
        while (true)
        {
            int newline = accumulated.indexOf("\n");
            if (newline < 0) break;
            juce::String line = accumulated.substring(0, newline);
            accumulated = accumulated.substring(newline + 1);
            if (line.startsWith("out_time_us="))
            {
                double us = line.substring(12).getDoubleValue();
                if (totalUs > 0.0)
                {
                    float frac = (float)(startFrac + (endFrac - startFrac) * (us / totalUs));
                    if (frac > (float)endFrac) frac = (float)endFrac;
                    progressValue.store(frac);
                    if (onProgress) onProgress(frac);
                }
            }
        }
    };

    juce::String accumulated;
    while (!process.waitForProcessToFinish(50))
        parseOutput(accumulated);
    parseOutput(accumulated);
}

void VideoExporter::closeEncoder()
{
    if (formatContext)
    {
        if (!(formatContext->oformat->flags & AVFMT_NOFILE))
            av_write_trailer(formatContext);

        if (!(formatContext->oformat->flags & AVFMT_NOFILE))
            avio_closep(&formatContext->pb);

        avformat_free_context(formatContext);
        formatContext = nullptr;
    }

    if (codecContext)
    {
        avcodec_free_context(&codecContext);
        codecContext = nullptr;
    }

    if (swsContext)
    {
        sws_freeContext(swsContext);
        swsContext = nullptr;
    }

    if (frame)
    {
        av_frame_free(&frame);
        frame = nullptr;
    }

    if (packet)
    {
        av_packet_free(&packet);
        packet = nullptr;
    }
}

void VideoExporter::renderFrameToBuffer(uint8_t* buffer, int width, int height,
                                         double timeSeconds,
                                         const std::vector<LyricEvent>& events,
                                         const CrtParams& crtParams,
                                         int maxThreads)
{
    juce::Image img(juce::Image::ARGB, width, height, true);
    {
        juce::Graphics g(img);

        int idx = -1;
        for (int i = 0; i < (int)events.size(); ++i)
        {
            if (events[i].startTime >= 0.0 && timeSeconds >= events[i].startTime)
                idx = i;
        }

        juce::String text;
        if (idx >= 0 && idx < (int)events.size())
            text = events[idx].text;

        float t = (float)timeSeconds;
        float bass = 0.5f, mid = 0.5f, treble = 0.5f;

        if (!cachedAudio.empty())
        {
            lookupCachedAudio(timeSeconds, bass, mid, treble);
        }
        else
        {
            float beat = std::abs(std::sin(t * 2.2f)) * std::abs(std::sin(t * 3.1f));
            float pulse1 = std::pow(std::max(0.0f, std::sin(t * 4.4f)), 3.0f);
            float pulse2 = std::pow(std::max(0.0f, std::sin(t * 6.7f + 0.5f)), 4.0f);
            bass = juce::jlimit(0.0f, 1.0f, 0.5f * beat + 0.4f * pulse1 + 0.1f);
            mid = juce::jlimit(0.0f, 1.0f, 0.4f * std::abs(std::sin(t * 3.3f + 1.0f)) + 0.3f * pulse2 + 0.1f);
            treble = juce::jlimit(0.0f, 1.0f, 0.5f * std::abs(std::sin(t * 5.5f + 2.0f)) + 0.3f * std::abs(std::cos(t * 8.1f)) + 0.1f);
        }

        CrtRenderer::renderSoftwareFrame(g, width, height, t, text, crtParams,
                                          bass, mid, treble, 1.0f, maxThreads, true);
    }

    juce::Image::BitmapData bitmap(img, juce::Image::BitmapData::readOnly);
    std::memcpy(buffer, bitmap.data, width * height * 4);
}

void VideoExporter::lookupCachedAudio(double time, float& bass, float& mid, float& treble) const
{
    if (cachedAudio.empty())
    {
        bass = mid = treble = 0.5f;
        return;
    }

    if (time <= cachedStartTime)
    {
        bass = cachedAudio.front().bass;
        mid = cachedAudio.front().mid;
        treble = cachedAudio.front().treble;
        return;
    }

    if (time >= cachedEndTime)
    {
        bass = cachedAudio.back().bass;
        mid = cachedAudio.back().mid;
        treble = cachedAudio.back().treble;
        return;
    }

    for (int i = 0; i < (int)cachedAudio.size() - 1; ++i)
    {
        if (time >= cachedAudio[i].time && time <= cachedAudio[i + 1].time)
        {
            double range = cachedAudio[i + 1].time - cachedAudio[i].time;
            if (range <= 0.0)
            {
                bass = cachedAudio[i].bass;
                mid = cachedAudio[i].mid;
                treble = cachedAudio[i].treble;
                return;
            }
            float frac = (float)((time - cachedAudio[i].time) / range);
            bass = cachedAudio[i].bass + frac * (cachedAudio[i + 1].bass - cachedAudio[i].bass);
            mid = cachedAudio[i].mid + frac * (cachedAudio[i + 1].mid - cachedAudio[i].mid);
            treble = cachedAudio[i].treble + frac * (cachedAudio[i + 1].treble - cachedAudio[i].treble);
            return;
        }
    }

    bass = cachedAudio.back().bass;
    mid = cachedAudio.back().mid;
    treble = cachedAudio.back().treble;
}
