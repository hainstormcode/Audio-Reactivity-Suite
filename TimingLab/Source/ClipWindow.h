#pragma once

#include "TimingWindow.h"
#include "DesignPanel.h"
#include "QuickMacros.h"

// The Clip window: three tabs.
// - Clip Effects: the selected clips' own look (a video clip's or a lyric
//   chunk's: Lyric Video Maker's Design, less what is the project's), with a
//   video clip's playback (speed, in and out, hold or loop at its end) above
//   it, and the Looks library for clips. Every edit goes to all the selected clips.
// - Position: where the selected clips' pictures sit (any picture, a lyric
//   chunk's too): fit, position, scale, width and height, rotation, opacity,
//   flips and crop, each keyframed. The preview's move tool edits the same.
// - Transitions: the transitions as tiles, dragged onto the timeline (onto
//   the cut between two clips that touch, or a clip's first or last moment).
//   With one selected, its settings instead; a back arrow shows the list,
//   where picking a tile changes it to that one and goes back to its settings.
class ClipWindow final : public juce::Component, private juce::ChangeListener
{
public:
    explicit ClipWindow(TimingContext& context);
    ~ClipWindow() override;

    enum Tab { effectsTab = 0, positionTab = 1, transitionsTab = 2 };
    static constexpr int tabCount = 3;
    void showTab(int tab);
    int getTab() const { return tabs.getCurrent(); }

    // The effects' controls (the window opens the colour picker, loads fonts).
    DesignPanel& getDesignPanel();
    std::function<void(const ColourSpec&)> onPickColour;
    // The Typeface row was clicked: open the font browser for this panel.
    std::function<void(DesignPanel&)> onBrowseFonts;
    // Font spam's "Fonts in the cycle" was clicked: the font browser, as its list.
    std::function<void(DesignPanel&)> onBrowseSpamFonts;
    // Typed control search (Command-F).
    void focusSearch();
    // The playhead moved: keyframed settings show their values there.
    void setPlayhead(double seconds);

    // The window's own tabs (the main window can show them in a strip of its own instead).
    void setTabsShown(bool shown);

    void paint(juce::Graphics& g) override;
    void resized() override;

    static constexpr int headerHeight = 40;

private:
    class ClipSettings;
    class KeySettings;
    class EffectsPage;
    class PositionPage;
    class TransitionTile;
    class TransitionsPage;
    TimingContext& context;
    TimingUI::TabStrip tabs { { "Clip Effects", "Position", "Transitions" },
                              { "The selected clips' own look: playback and effects (each clip has its own)",
                                "Where the selected clips sit: position, size, rotation, crop (or drag them on the preview)",
                                "Transitions between clips: drag one onto the timeline" } };
    std::unique_ptr<EffectsPage> effects;
    std::unique_ptr<PositionPage> position;
    std::unique_ptr<TransitionsPage> transitions;

    bool tabsShown = true;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClipWindow)
};
