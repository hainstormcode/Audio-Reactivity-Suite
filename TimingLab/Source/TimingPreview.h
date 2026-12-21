#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "FrameFormats.h"
#include "TimingRender.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

struct AudioVisualFrame;

// The preview: the project at the playhead, as the export will have it,
// rendered on a thread of its own (the message thread only shows the last
// frame finished, so dragging a control never waits for a frame). Preview
// quality renders it smaller. While Masking paints a cut-out, its brush
// lies over the frame (setOverlay) and the clip shows whole under it, or
// the cut-out alone (its layer, without what is under it).
class TimingPreview final : public juce::Component, private juce::Timer, private juce::AsyncUpdater
{
public:
    TimingPreview();
    ~TimingPreview() override;

    // What a frame is drawn from.
    struct Inputs
    {
        std::shared_ptr<const TimingSnapshot> snapshot;
        double time = 0.0;
        float bass = 0.0f, mid = 0.0f, treble = 0.0f;
        std::shared_ptr<const AudioVisualFrame> audio;
        int visualsVersion = 0; // The visualizers' analysis of the timeline (worked out again: drawn again).
        double beat = 0.0;
        bool beatValid = false;
        double frameRate = 30.0; // The export's (Font spam shows its frames).
        juce::String soloLayer; // One layer alone (Masking), no Project Design.
        juce::String unmaskedClip; // A cut-out shown whole (Masking paints on it).
        int rotoVersion = 0;    // Cut-outs' tracking (more frames tracked: drawn again).
    };
    // A new frame is rendered when something it is drawn from changed (and
    // all the time while playing).
    void setInputs(const Inputs& inputs);
    void setPlaying(bool playing);
    void setQuality(float quality);
    float getQuality() const { return quality.load(); }
    void setFormat(FrameFormat format);
    FrameFormat getFormat() const { return format; }
    void setSafeAreas(bool shown);
    // Shown over an empty project.
    void setPlaceholder(const juce::String& text);

    // Where the frame is drawn, and a component laid over exactly it (or,
    // `wholePreview`, over all of the preview: one that draws past the frame's edges).
    // (Zoomed and moved by the view: see below.)
    juce::Rectangle<int> getFrameArea() const;
    void setOverlay(juce::Component* overlay, bool wholePreview = false);

    // --- The view: zoomed in (pinch, the scroll wheel, Command-scroll) and
    // moved around (two-finger scroll), the frame drawn larger; Recenter,
    // over the frame's top, puts it back. Nothing in the project changes.
    juce::Rectangle<int> getBaseFrameArea() const; // The frame fitted in the preview (no zoom).
    float getViewZoom() const { return viewZoom; }
    juce::Point<float> getViewPan() const { return viewPan; }
    bool isViewMoved() const { return viewZoom != 1.0f || viewPan != juce::Point<float>(); }
    void zoomView(float factor, juce::Point<float> around);
    void panView(juce::Point<float> by);
    void recenterView();
    juce::TextButton& getRecenterButton() { return recenterButton; }
    std::function<void()> onViewChanged;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify(const juce::MouseEvent& e, float scaleFactor) override;

    // The frame of its file a cut-out shows in the frame on show, when that
    // frame is of the timeline's moment `time` (Masking paints on it).
    bool shownFrameOf(const juce::String& clipId, double time, juce::int64& frame) const;

    // For the load meter: the render thread's busy time so far, and a frame's average.
    double getBusyMs() const { return busyMs.load(); }
    float getAverageRenderMs() const { return averageRenderMs.load(); }
    // How many frames it has drawn (the checks).
    int getFramesDrawn() const { return framesDrawn.load(); }
    double getShownTime() const { const std::lock_guard<std::mutex> lock(shownLock); return shownTime; }
    void visibilityChanged() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    Inputs inputs;               // Guarded by inputLock.
    std::mutex inputLock;
    std::atomic<bool> playing { false };
    std::atomic<float> quality { 0.5f };
    std::atomic<int> frameWidth { 0 }, frameHeight { 0 };
    FrameFormat format = FrameFormat::landscape;
    bool safeAreas = false;
    juce::String placeholder;
    juce::Component::SafePointer<juce::Component> overlay;
    bool overlayWhole = false;
    float viewZoom = 1.0f;
    juce::Point<float> viewPan; // The frame's centre from its fitted centre, in pixels.
    juce::TextButton recenterButton { "Recenter" };
    void viewChanged();

    // The render thread, and the frame it finished last.
    std::thread thread;
    std::condition_variable wake;
    bool wanted = false, quitting = false; // Guarded by inputLock.
    juce::Image shown;                     // Guarded by shownLock.
    std::map<juce::String, juce::int64> shownFrames; // Guarded by shownLock: the cut-outs' frames in it.
    double shownTime = -1.0;               // Guarded by shownLock: its moment.
    bool shownTransparent = false;
    mutable std::mutex shownLock;
    std::atomic<double> busyMs { 0.0 };
    std::atomic<float> averageRenderMs { 0.0f };
    // What the frame on show was drawn from, to tell when another is needed.
    struct Drawn
    {
        int version = -1, width = 0, height = 0;
        double time = -1.0;
        float quality = 0.0f;
        juce::String solo, unmasked;
        int rotoVersion = -1, visualsVersion = -1;
        const void* audio = nullptr;
        bool beatValid = false;
        double beat = 0.0, frameRate = 0.0;
        float bass = -1.0f, mid = -1.0f, treble = -1.0f;
        const void* snapshot = nullptr;
    } drawn;                               // Render thread only.
    std::atomic<int> framesDrawn { 0 };

    void requestFrame();
    void run();
    void timerCallback() override;
    void handleAsyncUpdate() override { repaint(); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimingPreview)
};
