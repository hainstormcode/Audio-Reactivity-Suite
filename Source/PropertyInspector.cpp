#include "PropertyInspector.h"
#include "LyricLookAndFeel.h"

PropertyInspector::PropertyInspector()
{
    addAndMakeVisible(pageSelector);
    pageSelector.addItem("Typography", (int)Page::type);
    pageSelector.addItem("Audio response", (int)Page::react);
    pageSelector.addItem("Motion", (int)Page::motion);
    pageSelector.addItem("CRT texture", (int)Page::crt);
    pageSelector.addItem("Scene & light", (int)Page::scene);
    pageSelector.setSelectedId((int)currentPage, juce::dontSendNotification);
    pageSelector.setColour(juce::ComboBox::backgroundColourId, LyricTheme::raised);
    pageSelector.setColour(juce::ComboBox::textColourId, LyricTheme::text);
    pageSelector.setColour(juce::ComboBox::arrowColourId, LyricTheme::accent);
    pageSelector.setColour(juce::ComboBox::outlineColourId, LyricTheme::border);
    pageSelector.setTooltip("Choose a focused group of design controls");
    pageSelector.onChange = [this]
    {
        currentPage = (Page)pageSelector.getSelectedId();
        updatePageVisibility();
        setSize(getWidth(), getContentHeight());
        if (onLayoutChanged)
            onLayoutChanged();
    };

    // Type
    addSlider(Page::type, "text_size", "Size", "Lyric type size");
    addSlider(Page::type, "text_brightness", "Brightness", "Brightness of the lyric text");
    addSlider(Page::type, "opacity", "Opacity", "Overall lyric opacity");
    addSlider(Page::type, "text_hue", "Hue", "Lyric colour hue");
    addSlider(Page::type, "text_saturation", "Saturation", "Lyric colour saturation");
    addSlider(Page::type, "tracking", "Tracking", "Space between letters");
    addSlider(Page::type, "line_spacing", "Line height", "Space between wrapped lyric lines");
    addFontSelector(Page::type, "font_choice", "Typeface");

    // Audio response
    addSlider(Page::react, "sensitivity", "Master", "Overall audio-reactive intensity");
    addSlider(Page::react, "bass_sens", "Bass", "Low-frequency response");
    addSlider(Page::react, "mid_sens", "Mids", "Mid-frequency response");
    addSlider(Page::react, "treble_sens", "Treble", "High-frequency response");
    addSlider(Page::react, "spectrum_influence", "Spectrum", "How strongly the spectrum shapes motion");
    addSlider(Page::react, "glow", "Glow", "Audio-reactive text glow");
    addSlider(Page::react, "bloom", "Bloom", "Highlight bloom around bright areas");

    // Motion
    addSlider(Page::motion, "shake", "Shake", "Audio-driven camera shake");
    addSlider(Page::motion, "camera_zoom", "Zoom", "Camera scale");
    addSlider(Page::motion, "camera_rotation", "Rotation", "Camera rotation");
    addSlider(Page::motion, "resonance_amount", "Resonance", "Animated resonance network amount");
    addSlider(Page::motion, "resonance_node_size", "Node size", "Resonance point size");
    addSlider(Page::motion, "resonance_line_width", "Line width", "Resonance connection width");
    addSlider(Page::motion, "resonance_spring", "Spring", "Resonance spring stiffness");
    addSlider(Page::motion, "resonance_damping", "Damping", "Resonance motion damping");

    // CRT texture
    addSlider(Page::crt, "scanlines", "Scanlines", "CRT scanline intensity");
    addSlider(Page::crt, "warp", "Curvature", "CRT screen curvature");
    addSlider(Page::crt, "noise", "Noise", "Fine analogue noise");
    addSlider(Page::crt, "chromatic", "Chromatic", "RGB channel separation");
    addSlider(Page::crt, "crt_static", "Static", "CRT static amount");
    addSlider(Page::crt, "static_brightness", "Static level", "Static brightness");
    addSlider(Page::crt, "film_grain", "Film grain", "Cinematic grain texture");

    // Scene and light
    addSlider(Page::scene, "bg_brightness", "Background", "Background brightness");
    addSlider(Page::scene, "bg_rotation", "BG rotation", "Background rotation");
    addSlider(Page::scene, "bg_scale", "BG scale", "Background scale");
    addSlider(Page::scene, "bg_blur", "BG blur", "Background blur");
    addSlider(Page::scene, "shadow_offset_x", "Shadow X", "Horizontal lyric shadow offset");
    addSlider(Page::scene, "shadow_offset_y", "Shadow Y", "Vertical lyric shadow offset");
    addSlider(Page::scene, "shadow_blur", "Shadow blur", "Lyric shadow softness");
    addSlider(Page::scene, "shadow_brightness", "Shadow level", "Lyric shadow brightness");
    addSlider(Page::scene, "light_leak", "Light leak", "Cinematic light-leak amount");
    addSlider(Page::scene, "light_leak_hue", "Leak hue", "Light-leak colour");
    addSlider(Page::scene, "color_tint", "Scene tint", "Overall scene colour tint");

    updatePageVisibility();
}

PropertyInspector::~PropertyInspector()
{
    detachFromParameters();
}

void PropertyInspector::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::panel);

    const int descriptionY = topPadding + selectorHeight + 7;
    g.setColour(LyricTheme::muted);
    g.setFont(juce::FontOptions(11.5f));
    g.drawFittedText(getPageDescription(), 9, descriptionY, getWidth() - 18,
                     descriptionHeight - 8, juce::Justification::topLeft, 2, 0.9f);

    int y = topPadding + selectorHeight + descriptionHeight;
    int visibleIndex = 0;
    for (const auto& entry : sliders)
    {
        if (entry->page != currentPage)
            continue;

        if ((visibleIndex & 1) != 0)
        {
            g.setColour(LyricTheme::raised.withAlpha(0.44f));
            g.fillRoundedRectangle(4.0f, (float)y + 2.0f,
                                   (float)getWidth() - 8.0f, (float)rowHeight - 4.0f, 5.0f);
        }
        y += rowHeight;
        ++visibleIndex;
    }

    for (const auto& entry : fontEntries)
    {
        if (entry->page != currentPage)
            continue;
        if ((visibleIndex & 1) != 0)
        {
            g.setColour(LyricTheme::raised.withAlpha(0.44f));
            g.fillRoundedRectangle(4.0f, (float)y + 2.0f,
                                   (float)getWidth() - 8.0f, (float)rowHeight - 4.0f, 5.0f);
        }
        y += rowHeight;
        ++visibleIndex;
    }
}

void PropertyInspector::resized()
{
    auto bounds = getLocalBounds();
    pageSelector.setBounds(8, topPadding, bounds.getWidth() - 16, selectorHeight);

    int y = topPadding + selectorHeight + descriptionHeight;
    const int labelWidth = juce::jlimit(84, 104, bounds.getWidth() / 3);
    auto placeControl = [&](juce::Label& label, juce::Component& control)
    {
        label.setBounds(9, y + 8, labelWidth, 27);
        control.setBounds(labelWidth + 14, y + 6,
                          juce::jmax(40, bounds.getWidth() - labelWidth - 23), 31);
        y += rowHeight;
    };

    for (auto& entry : sliders)
        if (entry->page == currentPage)
            placeControl(*entry->labelComponent, *entry->slider);

    for (auto& entry : fontEntries)
        if (entry->page == currentPage)
            placeControl(*entry->labelComponent, *entry->combo);
}

int PropertyInspector::getContentHeight() const
{
    return topPadding + selectorHeight + descriptionHeight
         + getVisibleControlCount() * rowHeight + 8;
}

void PropertyInspector::addSlider(Page page, const juce::String& paramId,
                                  const juce::String& label, const juce::String& tooltip)
{
    auto entry = std::make_unique<SliderEntry>();
    entry->page = page;
    entry->paramId = paramId;
    entry->label = label;
    entry->tooltip = tooltip;

    entry->labelComponent = std::make_unique<juce::Label>();
    entry->labelComponent->setText(label, juce::dontSendNotification);
    entry->labelComponent->setJustificationType(juce::Justification::centredLeft);
    entry->labelComponent->setFont(juce::FontOptions(11.5f));
    entry->labelComponent->setColour(juce::Label::textColourId, LyricTheme::muted);
    entry->labelComponent->setTooltip(tooltip);

    entry->slider = std::make_unique<NonScrollSlider>();
    entry->slider->setTitle(label);
    entry->slider->setDescription(tooltip);
    entry->slider->getProperties().set("hueTrack", paramId == "text_hue" || paramId == "light_leak_hue");
    entry->slider->setSliderStyle(juce::Slider::LinearHorizontal);
    entry->slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 49, 23);
    entry->slider->setColour(juce::Slider::trackColourId, LyricTheme::accent);
    entry->slider->setColour(juce::Slider::thumbColourId, LyricTheme::text);
    entry->slider->setColour(juce::Slider::textBoxTextColourId, LyricTheme::text);
    entry->slider->setColour(juce::Slider::textBoxBackgroundColourId, LyricTheme::raised);
    entry->slider->setColour(juce::Slider::textBoxOutlineColourId, LyricTheme::borderSoft);
    entry->slider->setTooltip(tooltip + " - Double-click to reset");

    addAndMakeVisible(entry->labelComponent.get());
    addAndMakeVisible(entry->slider.get());
    sliders.push_back(std::move(entry));
}

void PropertyInspector::addFontSelector(Page page, const juce::String& paramId,
                                        const juce::String& label)
{
    auto entry = std::make_unique<FontEntry>();
    entry->page = page;
    entry->paramId = paramId;
    entry->label = label;

    entry->labelComponent = std::make_unique<juce::Label>();
    entry->labelComponent->setText(label, juce::dontSendNotification);
    entry->labelComponent->setJustificationType(juce::Justification::centredLeft);
    entry->labelComponent->setFont(juce::FontOptions(11.5f));
    entry->labelComponent->setColour(juce::Label::textColourId, LyricTheme::muted);

    entry->combo = std::make_unique<juce::ComboBox>();
    entry->combo->addItem("Default Sans", 1);
    entry->combo->addItem("Courier", 2);
    entry->combo->addItem("Typewriter", 3);
    entry->combo->addItem("Monaco", 4);
    entry->combo->addItem("Impact", 5);
    entry->combo->addItem("Georgia", 6);
    entry->combo->addItem("Custom font", 7);
    entry->combo->addSeparator();
    entry->combo->addItem("Choose font file...", 8);
    entry->combo->setTitle("Lyric typeface");
    entry->combo->setTooltip("Choose a built-in typeface, or use Choose font file to load or replace a custom font.");
    entry->combo->setColour(juce::ComboBox::backgroundColourId, LyricTheme::raised);
    entry->combo->setColour(juce::ComboBox::textColourId, LyricTheme::text);
    entry->combo->setColour(juce::ComboBox::arrowColourId, LyricTheme::accent);
    entry->combo->setColour(juce::ComboBox::outlineColourId, LyricTheme::border);
    entry->combo->onChange = [this, fontEntry = entry.get()]
    {
        auto* combo = fontEntry->combo.get();
        const int selectedId = combo->getSelectedId();
        if (selectedId != 7 && selectedId != 8)
        {
            if (selectedId >= 1 && selectedId <= 6 && fontEntry->attachment != nullptr)
                fontEntry->attachment->setValueAsCompleteGesture((float)(selectedId - 1));
            return;
        }

        // The chooser is an action, not a font parameter value. Restoring the
        // current item immediately also makes the action repeatable for Custom.
        combo->setSelectedId(fontEntry->rawValue >= 6 ? 7 : fontEntry->rawValue + 1,
                             juce::dontSendNotification);

        if (!onCustomFontSelected || fontEntry->attachment == nullptr)
        {
            combo->setSelectedId(fontEntry->rawValue >= 6 ? 7 : fontEntry->rawValue + 1,
                                 juce::dontSendNotification);
            return;
        }

        // Do not publish a custom selection until the chooser succeeds. Cancelling
        // therefore leaves the exact previous raw value (including legacy 7) intact.
        auto chooser = std::make_shared<juce::FileChooser>(
            "Choose a font", juce::File::getSpecialLocation(juce::File::userHomeDirectory),
            "*.ttf;*.otf");
        juce::Component::SafePointer<PropertyInspector> safeThis(this);
        juce::Component::SafePointer<juce::ComboBox> safeCombo(combo);
        chooser->launchAsync(juce::FileBrowserComponent::openMode
                             | juce::FileBrowserComponent::canSelectFiles,
            [chooser, safeThis, safeCombo, fontEntry](const juce::FileChooser& fc)
            {
                const auto file = fc.getResult();
                if (safeThis == nullptr || safeCombo == nullptr)
                    return;

                if (file.existsAsFile() && safeThis->onCustomFontSelected
                    && fontEntry->attachment != nullptr)
                {
                    safeThis->onCustomFontSelected(file);
                    if (safeThis == nullptr || safeCombo == nullptr
                        || fontEntry->attachment == nullptr)
                        return;
                    const int customValue = fontEntry->rawValue >= 6 ? fontEntry->rawValue : 6;
                    fontEntry->attachment->setValueAsCompleteGesture((float)customValue);
                    safeCombo->setSelectedId(7, juce::dontSendNotification);
                }
                else
                {
                    safeCombo->setSelectedId(fontEntry->rawValue >= 6 ? 7 : fontEntry->rawValue + 1,
                                             juce::dontSendNotification);
                }
            });
    };

    addAndMakeVisible(entry->labelComponent.get());
    addAndMakeVisible(entry->combo.get());
    fontEntries.push_back(std::move(entry));
}

void PropertyInspector::attachToParameters(juce::AudioProcessorValueTreeState& apvts)
{
    for (auto& entry : sliders)
    {
        if (auto* parameter = apvts.getParameter(entry->paramId))
        {
            const auto defaultValue = parameter->convertFrom0to1(parameter->getDefaultValue());
            entry->slider->setDoubleClickReturnValue(true, defaultValue);
        }
        entry->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            apvts, entry->paramId, *entry->slider);
        const bool percentage = entry->slider->getMinimum() == 0.0 && entry->slider->getMaximum() == 1.0;
        const bool degrees = entry->paramId.contains("rotation") || entry->paramId.contains("hue");
        entry->slider->textFromValueFunction = [percentage, degrees](double value)
        {
            if (percentage) return juce::String(juce::roundToInt(value * 100.0)) + "%";
            if (degrees) return juce::String(juce::roundToInt(value)) + juce::String::charToString(0x00b0);
            if (std::abs(value) < 0.005) value = 0.0;
            return juce::String(value, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
        };
        entry->slider->valueFromTextFunction = [percentage](const juce::String& text)
        {
            return text.getDoubleValue() / (percentage ? 100.0 : 1.0);
        };
        entry->slider->updateText();
    }

    for (auto& entry : fontEntries)
    {
        entry->attachment.reset();
        if (auto* parameter = apvts.getParameter(entry->paramId))
        {
            entry->attachment = std::make_unique<juce::ParameterAttachment>(
                *parameter, [fontEntry = entry.get()](float value)
                {
                    fontEntry->rawValue = juce::jlimit(0, 7, juce::roundToInt(value));
                    // Parameter restores and host automation must never launch a chooser.
                    fontEntry->combo->setSelectedId(fontEntry->rawValue >= 6 ? 7
                                                                          : fontEntry->rawValue + 1,
                                                    juce::dontSendNotification);
                }, apvts.undoManager);
            entry->attachment->sendInitialUpdate();
        }
    }
}

void PropertyInspector::detachFromParameters()
{
    for (auto& entry : sliders)
        entry->attachment.reset();
    for (auto& entry : fontEntries)
        entry->attachment.reset();
}

void PropertyInspector::parameterChanged(const juce::String&, float)
{
}

void PropertyInspector::updatePageVisibility()
{
    for (auto& entry : sliders)
    {
        const bool visible = entry->page == currentPage;
        entry->labelComponent->setVisible(visible);
        entry->slider->setVisible(visible);
    }
    for (auto& entry : fontEntries)
    {
        const bool visible = entry->page == currentPage;
        entry->labelComponent->setVisible(visible);
        entry->combo->setVisible(visible);
    }
    resized();
    repaint();
}

int PropertyInspector::getVisibleControlCount() const
{
    int count = 0;
    for (const auto& entry : sliders)
        if (entry->page == currentPage)
            ++count;
    for (const auto& entry : fontEntries)
        if (entry->page == currentPage)
            ++count;
    return count;
}

juce::String PropertyInspector::getPageDescription() const
{
    switch (currentPage)
    {
        case Page::type:   return "Shape the lyric type, colour and spacing.";
        case Page::react:  return "Tune how the visual responds to each frequency band.";
        case Page::motion: return "Compose camera movement and resonance behavior.";
        case Page::crt:    return "Dial in analogue texture and screen character.";
        case Page::scene:  return "Balance the background, shadows, tint and light.";
    }
    return {};
}
