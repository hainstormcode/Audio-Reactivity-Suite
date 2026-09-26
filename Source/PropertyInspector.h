#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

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

class PropertyInspector : public juce::Component
{
public:
    PropertyInspector();
    ~PropertyInspector() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void attachToParameters(juce::AudioProcessorValueTreeState& apvts);
    void detachFromParameters();
    // Shows values that changed without a host parameter change (the
    // processor's look layer after entering a snapshot). Nothing is sent.
    void showValues(const std::function<float(const juce::String&)>& valueFor);

    int getContentHeight() const;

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
        combine
    };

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
