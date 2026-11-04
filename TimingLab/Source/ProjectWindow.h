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
// - Masking: lifts a video clip's subject (a person, a thing) onto a subject
//   layer above its own, cut out along an outline drawn on the preview and
//   keyed through the clip (rotoscoping), with its feather, expand and
//   invert. The subject is a clip of its own: effects and transitions
//   (Cut paper and Watercolor suit it) go on it as on any clip.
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
    // Masking: lifts a video clip's subject (made the first time) and outlines it.
    void startMasking(const juce::String& clipId);
    // Outlining now (the editor lies over the preview).
    bool isMasking() const;
    // The layer the preview shows alone (Masking's "subject alone"), or empty.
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
    class DesignPage;
    class MaskingPage;
    TimingContext& context;
    TimingUI::TabStrip tabs { { "Project Design", "Masking" },
                              { "What the whole video shares: its frame, background, scene and movement",
                                "Cut a video clip's subject out onto a layer of its own (rotoscoping)" } };
    MaskEditor maskEditor;
    std::unique_ptr<DesignPage> design;
    std::unique_ptr<MaskingPage> masking;

    bool tabsShown = true;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ProjectWindow)
};
