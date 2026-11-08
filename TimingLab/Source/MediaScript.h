#pragma once

#include "TimingWindow.h"
#include "CutDetection.h"
#include <atomic>

// The media script: a video layer's clips in order, each in an order slot.
// The order is what the timing taps follow (Start timing, then Down Arrow
// at each moment the next clip should start), as the lyric script's lines
// are. Clips come into a slot from Finder or File Explorer (drop files onto a
// slot: they go in before it, or into the empty slot at the end), or click
// the empty slot to choose them; slots are dragged to reorder. Every
// import (the Import button, files dropped anywhere on the window) comes in
// here. Subdivide Clips cuts the clips into shorter ones:
// pieces of a set length, or Auto, at the video's hard cuts (frames much
// less alike than the shot's frames usually are: CutDetection).
class MediaScriptEditor final : public juce::Component,
                                private juce::ChangeListener,
                                private juce::Timer
{
public:
    explicit MediaScriptEditor(TimingContext& context);
    ~MediaScriptEditor() override;

    // The tool row: a component of the window's on its left (Start timing)
    // beside Subdivide Clips, and a hint line under them.
    void setToolRow(juce::Component* lead, juce::Component* hint);
    static constexpr int toolRowHeight = 36, hintHeight = 22;

    // The script's clips in order (its layer's), and the first not yet timed (-1: none).
    juce::StringArray getClips() const;
    int getFirstUntimed() const;
    // While timing, the slot to be timed next is marked, and the arrow keys
    // are the timing's (Up and Down do not move the selection).
    void setTimingArmed(bool armed);
    // Scrolls a clip's slot into view.
    void revealClip(const juce::String& clipId);

    // The Subdivide Clips call-out (the button; a slot's menu).
    void openSubdivide();
    bool isFindingCuts() const { return cutJob != nullptr; }
    // The clips Subdivide works on: exactly the selected video clips (none
    // selected: none). One undo takes back the whole subdivision.
    juce::StringArray subdivideTargets() const;
    // The clips on a clip's layer: "all of them", when one is selected and Subdivide asks.
    juce::StringArray layerClips(const juce::String& clipId) const;
    void subdivideByLength(double seconds);
    void cancelFindingCuts();

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class Slots;
    class SubdividePanel;
    struct CutJob;
    TimingContext& context;
    juce::Viewport viewport;
    std::unique_ptr<Slots> slots;
    juce::TextButton subdivideButton { "Subdivide clips" }, cancelCutsButton { "Cancel" };
    juce::Component::SafePointer<juce::Component> toolLead, toolHint;
    std::unique_ptr<CutJob> cutJob;
    float shownProgress = -1.0f;
    // Subdivide's last settings, offered again.
    bool lastAuto = false;
    double lastLength = 2.0;
    float lastSimilarity = 0.7f;
    bool scopeChosen = false; // Subdivide's question (SplitScope.h) answered.

    void findCuts(float similarity);
    void applyCuts();

    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MediaScriptEditor)
};
