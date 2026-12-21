#pragma once

#include "TimingWindow.h"
#include "TimingRender.h"
#include <array>
#include <map>

// The preview's move tool (the icon at the bottom left of the preview):
// click a clip or a cut-out's subject on the preview to select it, then drag
// it, as video editors' transform boxes work. A rectangle outlines the
// picture's bounds (a cut-out's: its subject's; a lyric's: its words'):
// drag inside it to move it, a corner to scale it (its shape kept; Shift:
// freely), a side to stretch it one way, the circle above it to turn it
// (Shift: in steps of 15 degrees). Alt (Option) scales from its centre, not
// its opposite corner or side. Moving, its centre snaps to the frame's
// middle (Alt: freely). Arrow keys nudge it a pixel (Shift: ten). Linked
// clips (a cut-out and the clip it came from) move together; Command held
// as the drag starts moves the one clicked alone. A locked track (its lock
// on the timeline) is passed over: clicks go through its clips to what is
// under them, and its clips never move with a linked one. Every edit is the
// clip's placement (the Position page's settings, keyframed there too).
namespace MoveTool
{
enum class Handle { none, body, left, right, top, bottom, topLeft, topRight, bottomLeft, bottomRight, rotate };

// The settings a drag changes.
struct Values
{
    float x = 0.0f, y = 0.0f, scale = 1.0f, stretchX = 1.0f, stretchY = 1.0f, angle = 0.0f;
    static Values of(const ClipView& clip);
    void applyTo(ClipView& clip) const;
};

// A clip as it shows in a frame of `width` x `height`: its picture is
// `sourceWidth` x `sourceHeight`, and `box` (in the picture's pixels) is what
// is outlined (all of it, its crop, its subject or its words).
struct Geometry
{
    ClipView clip;
    int sourceWidth = 1, sourceHeight = 1, width = 1, height = 1;
    juce::Rectangle<float> box;

    juce::AffineTransform toFrame() const;
    // A point of the box (u, v from 0 to 1 across and down it) in the frame.
    juce::Point<float> at(float u, float v) const;
    std::array<juce::Point<float>, 4> corners() const; // Top left, top right, bottom right, bottom left.
    bool contains(juce::Point<float> framePoint) const;
};

// Snapped while moving: to the frame's middle, across and down.
struct Snaps
{
    bool across = false, down = false;
};

// The values after dragging `handle` from `from` to `to` (points of the frame).
Values drag(const Geometry& start, Handle handle, juce::Point<float> from, juce::Point<float> to, const juce::ModifierKeys& mods,
            float snapDistance = 0.0f, Snaps* snaps = nullptr);
}

class TransformTool final : public juce::Component, private juce::ChangeListener
{
public:
    explicit TransformTool(TimingContext& context);
    ~TransformTool() override;

    // The playhead (the editor tells it as it draws the preview).
    void setTime(double seconds);
    // True while the arrow keys are someone else's (timing taps): no nudging then.
    std::function<bool()> keysTaken;

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void resized() override { geometryWanted = true; repaint(); }

    // Where the frame is in the tool (it covers all of the preview, so its
    // handles can reach past the frame's edges). Points below are the frame's.
    juce::Rectangle<int> frameArea() const;
    // The clip under a point of the frame (the topmost with a picture there), or empty.
    juce::String clipAt(juce::Point<float> point);
    // The selected clip's outline as it shows (none: not on show now).
    bool selectedGeometry(MoveTool::Geometry& out);

private:
    TimingContext& context;
    double time = 0.0;
    std::shared_ptr<const TimingSnapshot> snapshot;
    bool geometryWanted = true;
    // The selected clip's outline (worked out again when something changes).
    bool haveSelected = false;
    MoveTool::Geometry selected;
    juce::String hovered;
    MoveTool::Handle hoverHandle = MoveTool::Handle::none;

    // A drag under way.
    struct Target
    {
        juce::String id;
        MoveTool::Values start;
    };
    MoveTool::Handle dragging = MoveTool::Handle::none;
    MoveTool::Geometry dragStart;
    std::vector<Target> targets;
    juce::Point<float> dragFrom;
    MoveTool::Snaps snaps;
    juce::String readout;

    // Words' bounds, rendered small once per clip and moment.
    TimingRender::Renderer renderer;
    std::map<juce::String, juce::Rectangle<float>> wordsBounds;
    const void* wordsSnapshot = nullptr;
    double wordsTime = -1.0;

    bool geometryOf(const LayerView& layer, const ClipView& clip, MoveTool::Geometry& out, std::vector<juce::uint8>* matte = nullptr,
                    int* matteWidth = nullptr, int* matteHeight = nullptr);
    void refreshSnapshot();
    MoveTool::Handle handleAt(juce::Point<float> point) const;
    // The circle to turn the selected clip: above its top (below it, inside,
    // where there is no room above), and the way up from its top.
    juce::Point<float> knobPoint(juce::Point<float>* up = nullptr) const;
    juce::Point<float> inFrame(const juce::MouseEvent& e) const { return e.position - frameArea().getPosition().toFloat(); }
    void apply(const MoveTool::Values& values, const juce::String& step);
    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TransformTool)
};
