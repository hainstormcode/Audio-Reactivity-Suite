#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LyricManager.h"
#include "CrtRenderer.h"
#include <functional>
#include <thread>
#include <mutex>
#include <condition_variable>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

struct CachedAudioSample
{
    double time = 0.0;
    float bass = 0.0f;
    float mid = 0.0f;
    float treble = 0.0f;
    float rms = 0.0f;
};

class VideoExporter
{
public:
    struct ExportSettings
    {
        int width = 1920;
        int height = 1080;
        int fps = 60;
        int bitrate = 20000000;
        int renderThreads = 0; // 0 = use all available cores
        juce::String outputPath;
    };

    struct ExportProgress
    {
        float progress = 0.0f;
        juce::String statusText;
        bool isComplete = false;
        bool hasError = false;
        juce::String errorText;
    };

    VideoExporter();
    ~VideoExporter();

    void startExport(const ExportSettings& settings,
                     const LyricManager& lyricManager,
                     const CrtParams& crtParams,
                     const std::vector<CachedAudioSample>& cachedAudio,
                     const std::vector<float>& rawAudioSamples,
                     double cacheStartTime,
                     double cacheEndTime,
                     double audioSampleRate,
                     std::function<void(float)> onProgress);

    void cancelExport();
    void requestCancel() { cancelRequested.store(true); }
    bool isExporting() const { return exporting.load(); }
    ExportProgress getProgress() const;

private:
    std::atomic<bool> exporting{false};
    std::atomic<bool> cancelRequested{false};
    std::atomic<float> progressValue{0.0f};
    juce::String statusMessage;
    std::thread exportThread;
    std::mutex encoderMutex;

    AVFormatContext* formatContext = nullptr;
    AVCodecContext* codecContext = nullptr;
    AVStream* videoStream = nullptr;
    SwsContext* swsContext = nullptr;
    AVFrame* frame = nullptr;
    AVPacket* packet = nullptr;
    int64_t frameCount = 0;

    // Audio data captured during caching, bound in after video export via ffmpeg
    std::vector<float> rawAudioData;
    double audioSampleRate = 44100.0;

    bool openEncoder(const ExportSettings& settings);
    bool writeHeader();
    bool encodeAndWriteFrame(const uint8_t* pixels, int width, int height);
    void closeEncoder();
    bool writeAudioWav(const juce::String& path, double durationSeconds);
    void bindAudioWithFfmpeg(const juce::String& videoPath, const juce::String& wavPath,
                             const juce::String& outputPath, double durationSeconds,
                             std::function<void(float)> onProgress);

    void renderFrameToBuffer(uint8_t* buffer, int width, int height,
                             double timeSeconds,
                             const std::vector<LyricEvent>& events,
                             const CrtParams& crtParams,
                             int maxThreads);

    void lookupCachedAudio(double time, float& bass, float& mid, float& treble) const;

    std::vector<CachedAudioSample> cachedAudio;
    double cachedStartTime = 0.0;
    double cachedEndTime = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VideoExporter)
};
