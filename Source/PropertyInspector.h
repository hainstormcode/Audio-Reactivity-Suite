#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "CreativeEffects.h"

class NonScrollSlider : public juce::Slider
{
public:
    using juce::Slider::Slider;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
            viewport->mouseWheelMove(e.getEventRelativeTo(viewport), wheel);
    }
};

class PropertyInspector : public juce::Component, private juce::Timer
{
public:
    PropertyInspector();
    // Opens the page holding this control, scrolls it into view and outlines
    // it with a border that pulses and fades out over five seconds.
    void revealControl(const juce::String& paramId);
    void paintOverChildren(juce::Graphics& g) override;
    ~PropertyInspector() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void attachToParameters(juce::AudioProcessorValueTreeState& apvts);
    void detachFromParameters();
    // Shows values that changed without a host parameter change (the
    // processor's look layer after entering a snapshot). Nothing is sent.
    void showValues(const std::function<float(const juce::String&)>& valueFor);

    int getContentHeight() const;
    // Page IDs: main sections 1-11, Creative Effects hub 100, effects 4/7/9/11/12/13+.
    void showPage(int pageId);
    int getPageId() const { return (int)currentPage; }
    // Lights the hub's active-effect dots when values change (cheap; call often).
    void refreshCreativeList();

    std::function<void(const juce::File&)> onCustomFontSelected;
    std::function<void()> onLayoutChanged;

private:
    enum class Page
    {
        type = 1,
        react,
        motion,
        crt,
        scene,
        grade,
        prism,
        atmosphere,
        ink,
        palette,
        cutPaper,
        combine,
        repetition,
        melisma,
        beat,
        decode,
        ransom,
        living,
        audioViz,
        creativeHub = 100
    };

    // One row of the Creative Effects landing list.
    struct CreativeItem
    {
        Page page;
        const char* name;
        const char* blurb;
        std::vector<juce::String> activeIds; // Any above zero lights the dot.
        const char* bypassId;                 // The dot's bypass switch.
    };
    class CreativeRow;
    class BackButton;
    std::vector<CreativeItem> creativeItems;
    std::vector<std::unique_ptr<CreativeRow>> creativeRows;
    std::unique_ptr<BackButton> backButton;
    bool isCreativePage(Page page) const;
    const CreativeItem* creativeItemFor(Page page) const;
    float controlValue(const juce::String& paramId) const;
    bool isBypassed(const juce::String& bypassId) const;
    void toggleBypass(const juce::String& bypassId);
    juce::AudioProcessorValueTreeState* parameters = nullptr;
    // Audio response: the controls audio is moving right now.
    std::unique_ptr<class AudioRoutesList> audioRoutes;
    static constexpr int audioRoutesHeight = 168;
    int audioRoutesTop() const;
    juce::String highlightedControl;
    double highlightStart = 0.0;
    static constexpr double highlightSeconds = 5.0;
    juce::Rectangle<int> controlBounds(const juce::String& paramId) const;
    void timerCallback() override;
    static constexpr int backRowHeight = 34;
    static constexpr int creativeRowHeight = 56;

    struct SliderEntry
    {
        juce::String paramId;
        juce::String label;
        juce::String tooltip;
        juce::String sectionHeading;
        Page page = Page::type;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::Label> labelComponent;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    struct FontEntry
    {
        juce::String paramId;
        juce::String label;
        Page page = Page::type;
        std::unique_ptr<juce::ComboBox> combo;
        std::unique_ptr<juce::Label> labelComponent;
        // Raw 6 and legacy raw 7 both represent the Custom font item. The
        // separate Choose font file action is never published as a parameter.
        int rawValue = 0;
        std::unique_ptr<juce::ParameterAttachment> attachment;
    };

    // Menus and checkboxes for stepped creative controls (choice/toggle units).
    struct ChoiceEntry
    {
        juce::String paramId;
        juce::String sectionHeading;
        Page page = Page::type;
        bool isToggle = false;
        std::unique_ptr<juce::ComboBox> combo;
        std::unique_ptr<juce::ToggleButton> toggle;
        std::unique_ptr<juce::Label> labelComponent;
        // Menu item index == parameter value (ranges can exceed the item count).
        std::unique_ptr<juce::ParameterAttachment> comboAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> toggleAttachment;
        juce::Component& control() { return isToggle ? (juce::Component&)*toggle : (juce::Component&)*combo; }
    };
    std::vector<std::unique_ptr<ChoiceEntry>> choices;
    // Slider and choice rows in the order they were added (fonts come first).
    struct RowRef { bool isChoice; size_t index; };
    std::vector<RowRef> rowOrder;
    void addChoice(Page page, const CreativeEffectDefinition& effect);

    juce::ComboBox pageSelector;
    Page currentPage = Page::type;
    std::vector<std::unique_ptr<SliderEntry>> sliders;
    std::vector<std::unique_ptr<FontEntry>> fontEntries;

    void addSlider(Page page, const juce::String& paramId, const juce::String& label,
                   const juce::String& tooltip = {}, const juce::String& sectionHeading = {});
    void addFontSelector(Page page, const juce::String& paramId, const juce::String& label);
    void updatePageVisibility();
    void forEachVisibleControl(const std::function<void(juce::Label&, juce::Component&,
                                                       const juce::String&)>& visitor) const;
    juce::String getPageDescription() const;

    static constexpr int selectorHeight = 34;
    static constexpr int descriptionHeight = 44;
    static constexpr int sectionHeight = 24;
    static constexpr int rowHeight = 40;
    static constexpr int topPadding = 4;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PropertyInspector)
};
