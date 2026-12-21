#pragma once

#include "TimingWindow.h"
#include "DesignPanel.h"
#include "FrameFormats.h"
#include "MaskEditor.h"

// The Project window: two tabs.
// - Project Design: what the whole video shares, set once: the frame (its
//   shape and the safe-area guides), the background colour (or a
//   transparent background), Scene & frame (backdrop, camera, frame, grade
//   and LUT) and Movement (audio response, beat choreography, repetition).
// - Masking: cuts a video clip's subject (a person, a thing) out, as After
//   Effects' rotoscoping brush does: a copy of the clip on a video track above its
//   own, showing only the subject, painted roughly on the preview and
//   tracked through every frame (MaskEditor, SubjectTracker.h), with its
//   feather, expand and invert. The cut-out is a clip of its own: effects
//   and transitions (Cut paper and Watercolor suit it) go on it as on any clip.
class ProjectWindow final : public juce::Component, private juce::ChangeListener
{
public:
    explicit ProjectWindow(TimingContext& context);
    ~ProjectWindow() override;

    enum Tab { designTab = 0, maskingTab = 1 };
    void showTab(int tab);
    int getTab() const { return tabs.getCurrent(); }

    DesignPanel& getDesignPanel();
    MaskEditor& getMaskEditor() { return maskEditor; }
    // Masking: cuts a video clip's subject out (a cut-out made of it; a
    // cut-out itself: painted again) and paints it.
    void startMasking(const juce::String& clipId);
    // The Masking tab follows the selection: a cut-out selected (or a clip
    // with one cut out of it) is opened to paint, and the playhead goes into
    // it when it is elsewhere.
    // Masking follows the selection: a cut-out selected (or a clip with
    // one) opens. Only when another clip is selected, or `always` (the tab
    // opened): the same clip still selected after an edit (moved to another
    // track) leaves a cut-out closed with Done closed.
    void followSelection(bool always = false);
    // The cut-out being painted, shown whole (unless it is shown alone), or empty.
    juce::String getUnmaskedClip() const;
    // More frames were tracked.
    void trackingChanged();
    // Outlining now (the editor lies over the preview).
    bool isMasking() const;
    // The layer the preview shows alone (Masking's "cut-out alone"), or empty.
    juce::String getSoloLayer() const;
    void setPlayhead(double seconds);
    void focusSearch();

    std::function<void(const ColourSpec&)> onPickColour;
    std::function<void()> onChooseLut;

    // The window's own tabs (the main window can show them in a strip of its own instead).
    void setTabsShown(bool shown);

    void paint(juce::Graphics& g) override;
    void resized() override;

    static constexpr int headerHeight = 40;

private:
    juce::String followedClip; // The selection Masking last followed.

    class DesignPage;
    class KeySection;
    class MaskingPage;
    TimingContext& context;
    TimingUI::TabStrip tabs { { "Project Design", "Masking" },
                              { "What the whole video shares: its frame, background, scene and movement",
                                "Cut a video clip's subject out (the masking brush): paint it, and it is tracked through the clip; "
                                "or key a color out of it (a green screen)" } };
    MaskEditor maskEditor;
    std::unique_ptr<DesignPage> design;
    std::unique_ptr<MaskingPage> masking;

    bool tabsShown = true;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ProjectWindow)
};
