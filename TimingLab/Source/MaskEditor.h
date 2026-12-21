#pragma once

#include "TimingWindow.h"

// Masking's brush, laid over the preview's frame while a
// cut-out is painted: drag roughly inside the subject (Option, or Alt: over
// what is not it) and the selection grows as you drag (the frame cut again
// a few times a second, in the background), then it is tracked through the
// clip (SubjectTracker.h). The cut shows as the rest of
// the frame dimmed, its edge in magenta. Strokes on another frame correct
// the cut there and on from it. Command-drag sideways, or [ and ], sizes the
// brush.
class MaskEditor final : public juce::Component, public juce::SettableTooltipClient, private juce::ChangeListener
{
public:
    explicit MaskEditor(TimingContext& context);
    ~MaskEditor() override;

    // The cut-out being painted (empty: none).
    void edit(const juce::String& cutoutClipId);
    juce::String getSubject() const { return subject; }
    // The playhead (the frame painted follows it).
    void setPlayhead(double seconds);
    // More frames were tracked.
    void trackingChanged();

    // Where the painting is, for the Masking panel.
    struct State
    {
        bool editing = false;     // A cut-out is being painted (and it is on the timeline).
        bool onClip = false;      // The playhead is inside the clip.
        bool painted = false;     // It has strokes with the subject in them.
        bool keyHere = false;     // This frame has strokes.
        bool baseHere = false;    // ... and tracking starts from it.
        bool tracking = false;    // Tracking is running.
        bool oldOutline = false;  // An outline drawn point by point (before the masking brush) and no strokes.
        bool hidden = false;      // Its track is hidden: the brush shows nothing (the clip under it shows).
        bool smart = false;       // Cut by the model (SAM 2), not by colours and motion alone.
        juce::String modelProblem; // Not smart though the model is installed: why it cannot run.
        int keys = 0;
        float progress = 0.0f;    // How much of the clip is tracked.
        double sourceTime = 0.0;  // The playhead, in seconds into the clip's file.
        double clipStart = 0.0, clipEnd = 0.0;
    };
    State getState() const;
    std::function<void()> onStateChanged;

    // The brush's radius on screen (pixels).
    float getBrushSize() const { return brushSize; }
    void setBrushSize(float pixels);
    static constexpr float smallestBrush = 2.0f, largestBrush = 120.0f;

    // The panel's buttons.
    void clearKeyHere();
    void clearAll();
    void goToKey(int direction); // -1 previous, 1 next.
    void goToClip();

    // Whether a cut shows on the frame on show now, for the strokes as they
    // are (the checks: an undone stroke's cut goes).
    bool showsCutNow();

    // A stroke as the brush would paint it, from points on the overlay (the checks).
    void paintStroke(const std::vector<juce::Point<float>>& viewPoints, bool keep);

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void modifierKeysChanged(const juce::ModifierKeys& modifiers) override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    // How the cut-out lies in the frame now.
    struct Mapping
    {
        bool valid = false, onClip = false;
        bool shown = true;             // Its track is not hidden (hidden: nothing over the preview, to see what is under it).
        juce::AffineTransform toView; // From shares of the media's upright frame to this component.
        ClipView clip;
        double sourceTime = 0.0, fps = 30.0;
        juce::int64 frame = 0;
        double keyTime = 0.0;          // The frame's middle (where its strokes are kept).
        float frameHeight = 1.0f;      // The frame's height on screen.
    };

    TimingContext& context;
    juce::SharedResourcePointer<Roto::Tracker> tracker;
    juce::String subject;
    double playhead = 0.0;
    float brushSize = 14.0f;
    juce::Point<float> mouse;
    bool mouseInside = false;
    // A stroke being painted (shares of the frame), and a brush being sized.
    std::vector<juce::Point<float>> painting;
    bool paintingKeep = true, sizing = false;
    float sizingFrom = 0.0f;
    // The cut shown (rebuilt for another frame or plan).
    juce::Image dimmed;
    juce::Path edge;
    juce::uint64 shownPlan = 0;
    juce::int64 shownFrame = -1;
    bool shownCut = false;
    // The live cut while painting: worked out in the background from the
    // strokes so far, shown until tracking has the frame.
    class LiveCut;
    std::unique_ptr<LiveCut> live;
    std::shared_ptr<const Roto::Matte> liveMatte;
    juce::int64 liveFrame = -1;
    juce::uint64 livePlan = 0;   // The plan when it was asked for (tracking's own replaces it once it differs).
    int liveSerial = 0;
    Roto::Grid liveGrid;
    std::vector<Roto::Stroke> liveStrokes; // What it was cut from (this frame's strokes then, and the one painted).
    juce::uint64 askedPlan = 0;            // A cut asked for the strokes as they are (after an undo, say).
    juce::int64 askedFrame = -1;
    // The cut tracked to the frame shown, while it was not painted: once a
    // stroke there makes it a painted frame, tracking has no cut for it until
    // it gets there again, and a correction refines this (the frame's own,
    // not the frame before's, which the subject has moved from). `heldHash`:
    // what it was cut from (the stretch it was in), so it is used only while
    // nothing before it changed.
    std::shared_ptr<const Roto::Matte> heldMatte;
    juce::int64 heldFrame = -1;
    juce::uint64 heldHash = 0;

    Mapping mapping() const;
    juce::ValueTree subjectClip() const;
    void updateCut(const Mapping& map);
    void showMatte(const Roto::Matte& matte, const Roto::Grid& grid);
    void askLiveCut(const Mapping& map);
    // This frame's strokes cut again now (they changed, and tracking has not
    // reached it yet: an undo, a stroke on another frame).
    void askCutHere(const Mapping& map);
    // What a correction on this frame refines with the model: the cut tracked
    // to it (or held from before it was painted), or null.
    std::shared_ptr<const Roto::Matte> arrivedAt(const Mapping& map);
    // The strokes painted on the frame on show (by its number, not its time).
    static const Roto::Key* keyAt(const Roto::Brush& brush, const Mapping& map);
    void commitStroke(const Mapping& map, std::vector<juce::Point<float>> points, bool keep);
    void stateChanged();

    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MaskEditor)
};
