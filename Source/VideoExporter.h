#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LyricManager.h"
#include "CrtRenderer.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

class VideoExporter
{
public:
    struct ExportSettings
    {
        int width = 1920;
        int height = 1080;
        int fps = 30;
        int bitrate = 20000000;
        int renderThreads = 0; // 0 = use all available cores
        juce::String outputPath;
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
    };

    VideoExporter();
    ~VideoExporter();

    // Arms one export. The first offline process block supplied by the host
    // starts the video; the worker finishes it after the offline bounce ends.
    bool armExport(const ExportSettings& settings,
                   const LyricManager& lyricManager,
                   const CrtParams& initialParams,
                   double sampleRate);

    // Called by AudioProcessor::processBlock. During an offline bounce the
    // bounded queue deliberately applies back-pressure, allowing the DAW's
    // render to take as long as the video renderer needs without caching a
    // separate real-time playback first.
    void processAudioBlock(const juce::AudioBuffer<float>& buffer,
                           double timelineStartSeconds,
                           bool isOfflineRender,
                           float bass, float mid, float treble,
                           const CrtParams& params);

    void cancelExport();
    void requestCancel();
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
        CrtParams params;
    };

    static constexpr size_t maxQueuedChunks = 6;
    static constexpr int endOfBounceTimeoutMs = 1500;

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
    std::vector<LyricEvent> armedEvents;
    CrtParams armedInitialParams;
    double armedSampleRate = 44100.0;

    AVFormatContext* formatContext = nullptr;
    AVCodecContext* codecContext = nullptr;
    AVStream* videoStream = nullptr;
    SwsContext* swsContext = nullptr;
    AVFrame* frame = nullptr;
    AVPacket* packet = nullptr;
    int64_t encoderFrameCount = 0;
    bool headerWritten = false;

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
    bool writeHeader();
    bool encodeAndWriteFrame(const uint8_t* pixels, int width, int height);
    void closeEncoder();

    static void writeWavHeader(juce::OutputStream& out, int sampleRate,
                               int channels, int64_t sampleFrames);
    static bool writeAudioChunk(juce::OutputStream& out, const AudioChunk& chunk);
    bool bindAudioWithFfmpeg(const juce::String& videoPath,
                             const juce::String& wavPath,
                             const juce::String& outputPath,
                             double durationSeconds);

    void renderFrameToBuffer(uint8_t* buffer, int width, int height,
                             double timelineSeconds,
                             const std::vector<LyricEvent>& events,
                             const CrtParams& crtParams,
                             float bass, float mid, float treble,
                             int maxThreads);

    void setStatus(State newState, const juce::String& message);
    void fail(const juce::String& message);
    void clearQueue();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VideoExporter)
};
