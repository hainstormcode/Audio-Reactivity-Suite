#pragma once

#include "TimingWindow.h"

// Masking's outline editor, laid over the preview's frame while a subject
// is being outlined: the subject's outline at the playhead, with its points
// as handles (rotoscoping). With no outline yet, each click adds a point and
// a click on the first point (or Return) closes it. After that, drag a point
// to move it, drag inside to move the whole outline, double-click an edge to
// add a point, Option-click (Alt-click) a point to remove it. An edit at a
// moment without a key makes a key there; between keys the outline moves
// point by point, so a moving subject is followed by keying it every so often.
class MaskEditor final : public juce::Component, public juce::SettableTooltipClient, private juce::ChangeListener
{
public:
    explicit MaskEditor(TimingContext& context);
    ~MaskEditor() override;

    // The subject clip being outlined (empty: none).
    void edit(const juce::String& subjectClipId);
    juce::String getSubject() const { return subject; }
    // The playhead (the outline shown follows it).
    void setPlayhead(double seconds);

    // Where the outlining is, for the Masking panel.
    struct State
    {
        bool editing = false;     // A subject is being outlined (and its clip is on the timeline).
        bool onClip = false;      // The playhead is inside the clip.
        bool hasOutline = false;  // It has an outline (a key with three points or more).
        bool drawing = false;     // A first outline is being drawn.
        bool keyHere = false;     // A key is at the playhead.
        int keys = 0;
        double sourceTime = 0.0;  // The playhead, in seconds into the clip's file.
        double clipStart = 0.0, clipEnd = 0.0;
    };
    State getState() const;
    std::function<void()> onStateChanged;

    // The panel's buttons.
    void addKeyHere();
    void deleteKeyHere();
    void goToKey(int direction); // -1 previous, 1 next.
    void clearOutline();
    void finishDrawing();
    void cancelDrawing();
    void goToClip();

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    // How the subject's clip lies in the frame now.
    struct Mapping
    {
        bool valid = false, onClip = false;
        juce::AffineTransform toView; // From shares of the media's upright frame to this component.
        ClipView clip;
        double sourceTime = 0.0, mediaDuration = 0.0;
    };

    TimingContext& context;
    juce::String subject;
    double playhead = 0.0;
    std::vector<juce::Point<float>> drawing; // A first outline, as shares of the frame, before it is closed.
    juce::Point<float> mouse;
    bool mouseInside = false;
    int hoverPoint = -1, dragPoint = -1;
    bool dragShape = false, gestureOpen = false;
    juce::Point<float> dragFrom;
    std::vector<juce::Point<float>> dragOriginal;

    Mapping mapping() const;
    ::Mask mask() const;
    juce::ValueTree subjectClip() const;
    std::vector<juce::Point<float>> outlineNow(const Mapping& map) const;
    juce::Point<float> toView(juce::Point<float> share, const Mapping& map) const;
    juce::Point<float> toShare(juce::Point<float> view, const Mapping& map) const;
    int pointAt(juce::Point<float> view, const std::vector<juce::Point<float>>& outline, const Mapping& map) const;
    void setOutline(std::vector<juce::Point<float>> points, const juce::String& step);
    void endGesture();
    void stateChanged();

    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MaskEditor)
};
