#pragma once

#include <cmath>

#include <juce_gui_basics/juce_gui_basics.h>
#include "LookParams.h"
#include "LyricRenderContext.h"
#include "RenderCost.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

struct AudioVisualFrame;

// Software-rendered preview. Frames are rendered on a worker thread and the
// message thread only presents the latest finished frame. A light look (or a
// low Preview quality) leaves the processor idle between frames: the preview
// then asks for frames more often, up to 60 a second, and shows each one the
// moment it is finished, so the picture follows the sound more closely.
class LyricPreview : public juce::Component,
                    private juce::Timer,
                    private juce::AsyncUpdater
{
public:
    LyricPreview();
    ~LyricPreview() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void timerCallback() override;

    void setLyricText(const juce::String& text);
    void setLyricFrame(const juce::String& text, const LyricRenderContext& context);
    void setParams(const LookParams& p);
    void setAudioData(float bass, float mid, float treble);
    // Host musical position (quarter notes) for beat-driven effects.
    void setBeat(double quarterNotes, bool valid) { beatPosition.store(quarterNotes); beatKnown.store(valid); }
    // Where the transport is (the host's or the app's song time). The look
    // animates on it while it is known, as the export does, so the preview
    // shows the frame the export will write (static, grain, shake, the
    // visualizers' shimmer); paused, the picture holds still. Unknown (a host
    // that gives no time), it animates on its own clock.
    void setTransportTime(double seconds, bool known)
    {
        transportSeconds.store(std::isfinite(seconds) ? seconds : 0.0);
        transportKnown.store(known && std::isfinite(seconds));
    }
    void setAnimationActive(bool active);
    // The export's frame rate: effects that change on every video frame (Font
    // spam) show the frames the export will have.
    void setVideoFrameRate(double fps) { videoFrameRate.store(fps); }
    void setRenderScale(float scale) { renderScale.store(scale); textureNeedsUpdate.store(true); }
    float getRenderScale() const { return renderScale.load(); }
    // Called on the message thread before each frame is asked for, at the
    // preview's own rate: the editor refreshes what a frame is drawn from
    // (levels, the cue's time, the look), so a faster preview shows new data.
    std::function<void()> onFrame;
    // Frames a second the preview asks for now: 15 for a heavy look, up to
    // 60 for a light one.
    int getFrameRate() const { return frameRate.load(); }
    // What the last rendered frame cost, by part of the look.
    // Total milliseconds the render thread has spent rendering (for the load
    // meter: busy time per second of real time).
    double getBusyMs() const { return busyMs.load(); }
    RenderCost getLastCost() const
    {
        const juce::ScopedLock lock(frameLock);
        return lastCost;
    }

    void setAudioVisual(std::shared_ptr<const AudioVisualFrame> frame)
    {
        const juce::ScopedLock lock(textLock);
        audioFrame = std::move(frame);
    }

private:
    // When this preview was made: its clock counts from there (a static, it
    // counted from the first preview the plug-in made, so in a DAW left open
    // for days the float clock stepped again however often it was reopened).
    const double clockStart = juce::Time::getMillisecondCounterHiRes();
    // Forces the next render even if text/params/size look unchanged
    // (new cue, size, font, animation stop).
    std::atomic<bool> textureNeedsUpdate{true};
    // Set by the worker when a new frame is ready to present.
    std::atomic<bool> frameReady{false};

    LookParams params;
    std::atomic<float> bassLevel{0.0f};
    std::atomic<float> midLevel{0.0f};
    std::atomic<float> trebleLevel{0.0f};
    std::atomic<double> beatPosition{0.0};
    std::atomic<double> transportSeconds{0.0};
    std::atomic<bool> transportKnown{false};
    std::shared_ptr<const AudioVisualFrame> audioFrame; // Guarded by textLock.
    std::atomic<bool> beatKnown{false};
    juce::String currentLyricText;
    LyricRenderContext lyricContext;
    std::atomic<bool> animationActive{false};
    std::atomic<double> videoFrameRate{30.0};

    // Cached last rendered preview frame: when idle (transport stopped and
    // nothing changed) the preview just redraws this instead of re-rendering.
    juce::Image cachedFrame;
    int cachedW = 0, cachedH = 0;
    juce::String cachedText;
    LookParams cachedParams;
    bool cachedFrameValid = false;
    bool cachedTransparent = false; // The cached frame's look has Transparent background.
    juce::int64 lastAnimRenderMs = 0;
    juce::CriticalSection textLock;
    std::atomic<float> renderScale{0.5f};

    // Preview frames are rendered on a dedicated thread so the UI thread is
    // never blocked by a full software render. The UI thread only blits the
    // latest cached frame, which keeps slider drags (e.g. hue) responsive
    // even while the transport is playing and the preview is animating.
    std::thread renderThread;
    std::mutex renderMutex;
    std::condition_variable renderCV;
    bool renderRequested = false;
    bool renderThreadShouldExit = false;
    mutable juce::CriticalSection frameLock;   // guards cachedFrame + cached* fields, lastCost
    RenderCost lastCost;
    std::atomic<double> busyMs { 0.0 };
    juce::CriticalSection paramLock;   // guards params
    std::atomic<int> previewSizeW{0};  // snapshotted on the message thread
    std::atomic<int> previewSizeH{0};
    // The frame rate follows the render time (see updateFrameRate).
    static constexpr int frameRates[] { 15, 20, 30, 45, 60 };
    std::atomic<int> frameRate { frameRates[0] };
    std::atomic<float> averageRenderMs { 0.0f };
    void updateFrameRate();
    void handleAsyncUpdate() override;

    void requestRender();
    void renderThreadEntry();
    void paintSoftware(juce::Graphics& g);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricPreview)
};
