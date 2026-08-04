#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

class NonScrollSlider : public juce::Slider
{
public:
    using juce::Slider::Slider;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        ignoreUnused(e, wheel);
    }
};

class PropertyInspector : public juce::Component,
                          public juce::AudioProcessorValueTreeState::Listener
{
public:
    PropertyInspector();
    ~PropertyInspector() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void attachToParameters(juce::AudioProcessorValueTreeState& apvts);
    void detachFromParameters();

    void parameterChanged(const juce::String& parameterID, float newValue) override;

    int getContentHeight() const;

    std::function<void(const juce::File&)> onCustomFontSelected;

private:
    struct SliderEntry
    {
        juce::String paramId;
        juce::String label;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::Label> labelComponent;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    struct FontEntry
    {
        juce::String paramId;
        juce::String label;
        std::unique_ptr<juce::ComboBox> combo;
        std::unique_ptr<juce::Label> labelComponent;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
    };

    std::vector<std::unique_ptr<SliderEntry>> sliders;
    std::vector<std::unique_ptr<FontEntry>> fontEntries;

    void addSlider(const juce::String& paramId, const juce::String& label);
    void addFontSelector(const juce::String& paramId, const juce::String& label);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PropertyInspector)
};
