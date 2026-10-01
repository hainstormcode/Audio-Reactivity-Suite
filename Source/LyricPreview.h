#pragma once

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
// message thread only presents the latest finished frame.
class LyricPreview : public juce::Component,
                    private juce::Timer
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
    void setAnimationActive(bool active);
    void setRenderScale(float scale) { renderScale.store(scale); textureNeedsUpdate.store(true); }
    float getRenderScale() const { return renderScale.load(); }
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
    std::shared_ptr<const AudioVisualFrame> audioFrame; // Guarded by textLock.
    std::atomic<bool> beatKnown{false};
    juce::String currentLyricText;
    LyricRenderContext lyricContext;
    std::atomic<bool> animationActive{false};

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
    static constexpr juce::int64 animationRenderIntervalMs = 66;

    void requestRender();
    void renderThreadEntry();
    void paintSoftware(juce::Graphics& g);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricPreview)
};
