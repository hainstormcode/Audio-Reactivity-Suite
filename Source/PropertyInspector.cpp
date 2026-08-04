#include "PropertyInspector.h"

PropertyInspector::PropertyInspector()
{
    // Visual section
    addSlider("glow", "Glow");
    addSlider("bloom", "Bloom");
    addSlider("scanlines", "Scanlines");
    addSlider("warp", "CRT Warp");
    addSlider("noise", "Noise");
    addSlider("chromatic", "Chromatic");

    // Typography section
    addSlider("text_size", "Text Size");
    addSlider("text_brightness", "Brightness");
    addSlider("opacity", "Opacity");
    addSlider("text_hue", "Color Hue");
    addSlider("text_saturation", "Color Sat");
    addSlider("tracking", "Letter Spacing");
    addFontSelector("font_choice", "Font");

    // CRT Static section
    addSlider("crt_static", "CRT Static");
    addSlider("static_brightness", "Static Bright");

    // Movement section
    addSlider("shake", "Shake");
    addSlider("sensitivity", "Sensitivity");
    addSlider("camera_zoom", "Camera Zoom");
    addSlider("camera_rotation", "Camera Rot");

    // Audio Reactivity section
    addSlider("bass_sens", "Bass Sens");
    addSlider("mid_sens", "Mid Sens");
    addSlider("treble_sens", "Treble Sens");
    addSlider("spectrum_influence", "Spectrum Inf");

    // Background section
    addSlider("bg_brightness", "BG Bright");
    addSlider("bg_rotation", "BG Rotation");
    addSlider("bg_scale", "BG Scale");
    addSlider("bg_blur", "BG Blur");

    // Effects section
    addSlider("shadow_offset_x", "Shadow X");
    addSlider("shadow_offset_y", "Shadow Y");
    addSlider("shadow_blur", "Shadow Blur");
    addSlider("shadow_brightness", "Shadow Brt");
    addSlider("film_grain", "Film Grain");
    addSlider("light_leak", "Light Leak");
    addSlider("light_leak_hue", "Leak Hue");
    addSlider("line_spacing", "Line Spacing");
    addSlider("color_tint", "Color Tint");

    // Resonance section
    addSlider("resonance_amount", "Resonance");
    addSlider("resonance_node_size", "Node Size");
    addSlider("resonance_line_width", "Line Width");
    addSlider("resonance_spring", "Spring Stiff");
    addSlider("resonance_damping", "Damping");
}

PropertyInspector::~PropertyInspector()
{
    detachFromParameters();
}

void PropertyInspector::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff222222));

    auto bounds = getLocalBounds();
    int y = 5;

    const juce::String sections[] = { "Visual", "Typography", "CRT Static", "Movement", "Audio Reactivity", "Background", "Effects", "Resonance" };
    const int sliderStarts[] = { 0, 6, 12, 14, 18, 22, 26, 35 };
    const int sliderCounts[] = { 6, 6, 2, 4, 4, 4, 9, 5 };
    const int fontCounts[] = { 0, 1, 0, 0, 0, 0, 0, 0 };

    for (int s = 0; s < 8; ++s)
    {
        g.setColour(juce::Colour(0xff2a2a2a));
        g.fillRect(0, y, bounds.getWidth(), 16);

        g.setColour(juce::Colour(0xff00aaff));
        g.setFont(juce::FontOptions(11.0f));
        g.drawText(sections[s], 8, y, bounds.getWidth() - 16, 16,
                   juce::Justification::centredLeft, false);
        y += 18;

        for (int i = sliderStarts[s]; i < sliderStarts[s] + sliderCounts[s] && i < (int)sliders.size(); ++i)
            y += 42;

        for (int i = 0; i < fontCounts[s] && i < (int)fontEntries.size(); ++i)
            y += 42;
    }
}

int PropertyInspector::getContentHeight() const
{
    int y = 5;
    const int sliderStarts[] = { 0, 6, 12, 14, 18, 22, 26, 35 };
    const int sliderCounts[] = { 6, 6, 2, 4, 4, 4, 9, 5 };
    const int fontCounts[] = { 0, 1, 0, 0, 0, 0, 0, 0 };

    for (int s = 0; s < 8; ++s)
    {
        y += 18;
        for (int i = sliderStarts[s]; i < sliderStarts[s] + sliderCounts[s] && i < (int)sliders.size(); ++i)
            y += 42;
        for (int i = 0; i < fontCounts[s] && i < (int)fontEntries.size(); ++i)
            y += 42;
    }
    return y + 10;
}

void PropertyInspector::resized()
{
    auto bounds = getLocalBounds();
    int y = 5;

    const int sliderStarts[] = { 0, 6, 12, 14, 18, 22, 26, 35 };
    const int sliderCounts[] = { 6, 6, 2, 4, 4, 4, 9, 5 };
    const int fontCounts[] = { 0, 1, 0, 0, 0, 0, 0, 0 };

    for (int s = 0; s < 8; ++s)
    {
        y += 18;

        for (int i = sliderStarts[s]; i < sliderStarts[s] + sliderCounts[s] && i < (int)sliders.size(); ++i)
        {
            auto& entry = *sliders[i];
            entry.labelComponent->setBounds(4, y, 70, 16);
            entry.slider->setBounds(78, y, bounds.getWidth() - 86, 20);
            y += 42;
        }

        for (int i = 0; i < fontCounts[s] && i < (int)fontEntries.size(); ++i)
        {
            auto& entry = *fontEntries[i];
            entry.labelComponent->setBounds(4, y, 70, 16);
            entry.combo->setBounds(78, y, bounds.getWidth() - 86, 20);
            y += 42;
        }
    }
}

void PropertyInspector::addSlider(const juce::String& paramId, const juce::String& label)
{
    auto entry = std::make_unique<SliderEntry>();
    entry->paramId = paramId;
    entry->label = label;

    entry->labelComponent = std::make_unique<juce::Label>();
    entry->labelComponent->setText(label, juce::dontSendNotification);
    entry->labelComponent->setJustificationType(juce::Justification::centredRight);
    entry->labelComponent->setFont(juce::FontOptions(juce::Font::getDefaultSansSerifFontName(), 10.0f, juce::Font::plain));
    entry->labelComponent->setColour(juce::Label::textColourId, juce::Colour(0xffcccccc));

    entry->slider = std::make_unique<NonScrollSlider>();
    entry->slider->setSliderStyle(juce::Slider::LinearHorizontal);
    entry->slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 18);
    entry->slider->setColour(juce::Slider::trackColourId, juce::Colour(0xff4488cc));
    entry->slider->setColour(juce::Slider::thumbColourId, juce::Colour(0xffdddddd));
    entry->slider->setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xffcccccc));
    entry->slider->setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xff333333));

    addAndMakeVisible(entry->labelComponent.get());
    addAndMakeVisible(entry->slider.get());

    sliders.push_back(std::move(entry));
}

void PropertyInspector::addFontSelector(const juce::String& paramId, const juce::String& label)
{
    auto entry = std::make_unique<FontEntry>();
    entry->paramId = paramId;
    entry->label = label;

    entry->labelComponent = std::make_unique<juce::Label>();
    entry->labelComponent->setText(label, juce::dontSendNotification);
    entry->labelComponent->setJustificationType(juce::Justification::centredRight);
    entry->labelComponent->setFont(juce::FontOptions(juce::Font::getDefaultSansSerifFontName(), 10.0f, juce::Font::plain));
    entry->labelComponent->setColour(juce::Label::textColourId, juce::Colour(0xffcccccc));

    entry->combo = std::make_unique<juce::ComboBox>();
    entry->combo->addItem("Default Sans", 1);
    entry->combo->addItem("Courier", 2);
    entry->combo->addItem("Typewriter", 3);
    entry->combo->addItem("Monaco", 4);
    entry->combo->addItem("Impact", 5);
    entry->combo->addItem("Georgia", 6);
    entry->combo->addItem("Custom...", 7);
    entry->combo->setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff333333));
    entry->combo->setColour(juce::ComboBox::textColourId, juce::Colour(0xffcccccc));
    entry->combo->setColour(juce::ComboBox::arrowColourId, juce::Colour(0xffaaaaaa));

    entry->combo->onChange = [this, combo = entry->combo.get()]
    {
        if (combo->getSelectedId() == 7 && onCustomFontSelected)
        {
            auto chooser = std::make_shared<juce::FileChooser>("Select Font File",
                juce::File::getSpecialLocation(juce::File::userHomeDirectory),
                "*.ttf;*.otf");
            chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [chooser, this](const juce::FileChooser& fc)
                {
                    auto file = fc.getResult();
                    if (file.existsAsFile() && onCustomFontSelected)
                        onCustomFontSelected(file);
                });
        }
    };

    addAndMakeVisible(entry->labelComponent.get());
    addAndMakeVisible(entry->combo.get());

    fontEntries.push_back(std::move(entry));
}

void PropertyInspector::attachToParameters(juce::AudioProcessorValueTreeState& apvts)
{
    for (auto& entry : sliders)
    {
        entry->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            apvts, entry->paramId, *entry->slider);
    }
    for (auto& entry : fontEntries)
    {
        entry->attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
            apvts, entry->paramId, *entry->combo);
    }
}

void PropertyInspector::detachFromParameters()
{
    for (auto& entry : sliders)
    {
        entry->attachment.reset();
    }
    for (auto& entry : fontEntries)
    {
        entry->attachment.reset();
    }
}

void PropertyInspector::parameterChanged(const juce::String& parameterID, float newValue)
{
}
