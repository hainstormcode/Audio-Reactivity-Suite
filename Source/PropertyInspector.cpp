#include "PropertyInspector.h"
#include "LyricLookAndFeel.h"
#include "CreativeEffects.h"
#include "MaterialPalette.h"
#include "LookModifiers.h"
#include "AudioRoutes.h"

// A Creative Effects list row: status dot, name, one-line description, chevron.
// The dot on a Creative Effects row: lit when the effect is on, hollow when
// it is bypassed. Hover highlights it; a click toggles the bypass without
// changing any of the effect's settings.
class BypassDot final : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<bool()> isActive, isBypassed;
    std::function<void()> onToggle;
    juce::String effectName;

    BypassDot()
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setTitle("Bypass");
    }

    void paint(juce::Graphics& g) override
    {
        const bool bypassed = isBypassed && isBypassed();
        const bool active = isActive && isActive();
        const auto centre = getLocalBounds().toFloat().getCentre();
        if (isMouseOver(true))
        {
            g.setColour(LyricTheme::accent.withAlpha(isMouseButtonDown() ? 0.4f : 0.22f));
            g.fillEllipse(juce::Rectangle<float>(18.0f, 18.0f).withCentre(centre));
        }
        const auto dot = juce::Rectangle<float>(8.0f, 8.0f).withCentre(centre);
        if (bypassed)
        {
            g.setColour(active ? LyricTheme::accent.withAlpha(0.8f) : LyricTheme::muted);
            g.drawEllipse(dot.reduced(0.5f), 1.4f);
        }
        else
        {
            g.setColour(active ? LyricTheme::accent : LyricTheme::border);
            g.fillEllipse(dot);
        }
    }

    juce::String getTooltip() override
    {
        return (isBypassed && isBypassed() ? "Bypassed. Click to turn " : "Click to bypass ")
             + effectName + (isBypassed && isBypassed() ? " back on." : " (its settings stay as they are).");
    }

    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void mouseDown(const juce::MouseEvent&) override { repaint(); }
    void mouseUp(const juce::MouseEvent& e) override
    {
        repaint();
        if (getLocalBounds().contains(e.getPosition()) && onToggle) onToggle();
    }
};

class PropertyInspector::CreativeRow final : public juce::Button
{
public:
    CreativeRow(const CreativeItem& source, std::function<bool()> activeState, std::function<bool()> bypassState,
                std::function<void()> toggleBypass)
        : juce::Button(source.name), item(source), isActive(std::move(activeState)), isBypassed(std::move(bypassState))
    {
        setTitle(juce::String("Creative effect: ") + source.name);
        setTooltip(juce::String(source.name) + ": " + source.blurb + ". Click to edit.");
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        dot.isActive = isActive;
        dot.isBypassed = isBypassed;
        dot.effectName = source.name;
        dot.onToggle = [this, toggle = std::move(toggleBypass)] { toggle(); refresh(); };
        addAndMakeVisible(dot);
    }

    bool refresh()
    {
        const int now = (isActive() ? 1 : 0) + (isBypassed() ? 2 : 0);
        if (now == state) return false;
        state = now;
        repaint();
        dot.repaint();
        return true;
    }

    void resized() override
    {
        // Centred on the dot column the row paints around (see paintButton).
        dot.setBounds(juce::Rectangle<int>(24, 24).withCentre({ 16, getHeight() / 2 }));
    }

    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(1.0f, 3.0f);
        g.setColour((over ? LyricTheme::elevated : LyricTheme::raised).darker(down ? 0.1f : 0.0f));
        g.fillRoundedRectangle(bounds, 7.0f);
        g.setColour(over ? LyricTheme::accent.withAlpha(0.55f) : LyricTheme::borderSoft);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 7.0f, 1.0f);
        auto content = bounds.reduced(10.0f, 6.0f);
        content.removeFromLeft(10.0f); // The bypass dot (a child) sits here.
        content.removeFromLeft(8.0f);
        const auto chevronArea = content.removeFromRight(14.0f);
        juce::Path chevron;
        const auto c = chevronArea.getCentre();
        chevron.startNewSubPath(c.x - 2.5f, c.y - 5.0f);
        chevron.lineTo(c.x + 2.5f, c.y);
        chevron.lineTo(c.x - 2.5f, c.y + 5.0f);
        g.setColour(over ? LyricTheme::text : LyricTheme::muted);
        g.strokePath(chevron, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const bool bypassed = isBypassed();
        g.setColour(bypassed ? LyricTheme::muted : LyricTheme::text);
        g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
        g.drawText(item.name + juce::String(bypassed ? "  (bypassed)" : ""),
                   content.removeFromTop(content.getHeight() * 0.5f), juce::Justification::bottomLeft, true);
        g.setColour(LyricTheme::muted);
        g.setFont(juce::FontOptions(10.5f));
        g.drawText(item.blurb, content, juce::Justification::topLeft, true);
    }

private:
    const CreativeItem& item;
    std::function<bool()> isActive, isBypassed;
    BypassDot dot;
    int state = -1;
};

// "< Creative Effects" link shown above an effect's controls.
class PropertyInspector::BackButton final : public juce::Button
{
public:
    BackButton() : juce::Button("Back to Creative Effects")
    {
        setTitle("Back to Creative Effects");
        setTooltip("Back to the list of Creative Effects");
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    juce::String pageName;

    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(0.0f, 3.0f);
        if (over || down)
        {
            g.setColour(LyricTheme::elevated.withAlpha(down ? 1.0f : 0.7f));
            g.fillRoundedRectangle(bounds, 6.0f);
        }
        auto content = bounds.reduced(8.0f, 0.0f);
        const auto arrowArea = content.removeFromLeft(12.0f);
        const auto c = arrowArea.getCentre();
        juce::Path arrow;
        arrow.startNewSubPath(c.x + 2.5f, c.y - 5.0f);
        arrow.lineTo(c.x - 2.5f, c.y);
        arrow.lineTo(c.x + 2.5f, c.y + 5.0f);
        g.setColour(over ? LyricTheme::text : LyricTheme::accent);
        g.strokePath(arrow, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        content.removeFromLeft(4.0f);
        g.setFont(juce::FontOptions(11.5f));
        const juce::String link = "Creative Effects";
        const float linkWidth = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), link) + 4.0f;
        g.drawText(link, content.removeFromLeft(linkWidth), juce::Justification::centredLeft, false);
        g.setColour(LyricTheme::subtle);
        g.drawText("/", content.removeFromLeft(12.0f), juce::Justification::centred, false);
        g.setColour(LyricTheme::text);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(pageName, content, juce::Justification::centredLeft, true);
    }
};

PropertyInspector::PropertyInspector()
{
    addAndMakeVisible(pageSelector);
    pageSelector.addItem("Typography", (int)Page::type);
    pageSelector.addItem("Audio response", (int)Page::react);
    pageSelector.addItem("Motion", (int)Page::motion);
    pageSelector.addItem("Scene & light", (int)Page::scene);
    pageSelector.addItem("Background / Foreground", (int)Page::palette);
    pageSelector.addItem("Colour grade", (int)Page::grade);
    pageSelector.addItem("Atmosphere", (int)Page::atmosphere);
    pageSelector.addSeparator();
    pageSelector.addItem("Creative Effects", (int)Page::creativeHub);
    pageSelector.setSelectedId((int)currentPage, juce::dontSendNotification);

    // The Creative Effects landing list. Each effect keeps its own page; the
    // list shows which ones are active in the current look.
    creativeItems = {
        { Page::crt, "CRT texture", "Scanlines, curvature, noise and static", { "scanlines", "warp", "noise", "crt_static", "chromatic" }, "byp_crt" },
        { Page::ink, "Watercolor", "Wet paint that soaks into paper", { "ink_amount" }, "byp_ink" },
        { Page::cutPaper, "Cut-Paper Stage", "Posed paper cutouts with stop-motion", { "cut_amount" }, "byp_cut" },
        { Page::prism, "Prism & echo", "Colour split and offset echoes", { "prism_amount", "echo_amount" }, "byp_prism" },
        { Page::repetition, "Repetition", "Repeated lines evolve each time they return", { "rep_amount" }, "byp_rep" },
        { Page::melisma, "Melisma", "Held notes stretch the sung word", { "mel_amount" }, "byp_mel" },
        { Page::beat, "Beat choreography", "Pulse any control on the song's beat", { "beat1_target", "beat2_target", "beat3_target", "beat4_target" }, "byp_beat" },
        { Page::decode, "Decode", "Letters resolve like a split-flap or a terminal", { "dec_amount" }, "byp_dec" },
        { Page::ransom, "Ransom & Chaos", "Letters break out into cutout collage type", { "ran_chaos" }, "byp_ran" },
        { Page::living, "Living Letters", "Tendrils grow from the letters as they hold", { "liv_amount" }, "byp_liv" },
        { Page::audioViz, "Audio visualization", "Oscilloscope, colour-coded waveform and loudness art", { "sc_amount", "wf_amount", "lu_amount" }, "byp_viz" },
    };
    for (const auto& item : creativeItems)
    {
        auto row = std::make_unique<CreativeRow>(item, [this, ids = item.activeIds]
        {
            for (const auto& id : ids)
                if (std::abs(controlValue(id)) > 0.005f) return true;
            return false;
        },
        [this, id = juce::String(item.bypassId)] { return isBypassed(id); },
        [this, id = juce::String(item.bypassId)] { toggleBypass(id); });
        row->onClick = [this, page = item.page] { showPage((int)page); };
        addChildComponent(row.get());
        creativeRows.push_back(std::move(row));
    }
    backButton = std::make_unique<BackButton>();
    backButton->onClick = [this] { showPage((int)Page::creativeHub); };
    addChildComponent(backButton.get());
    pageSelector.setColour(juce::ComboBox::backgroundColourId, LyricTheme::raised);
    pageSelector.setColour(juce::ComboBox::textColourId, LyricTheme::text);
    pageSelector.setColour(juce::ComboBox::arrowColourId, LyricTheme::accent);
    pageSelector.setColour(juce::ComboBox::outlineColourId, LyricTheme::border);
    pageSelector.setTitle("Design section");
    pageSelector.setTooltip("Choose which part of the look to edit. All sections affect the same preview.");
    pageSelector.onChange = [this]
    {
        if (const int id = pageSelector.getSelectedId(); id != 0)
            showPage(id);
    };

    // Type
    addSlider(Page::type, "text_size", "Size", "Lyric type size, scaled to the output frame", "TYPE & SPACING");
    addSlider(Page::type, "tracking", "Letter width", "Expand or condense the lyric letterforms");
    addSlider(Page::type, "line_spacing", "Line height", "Wrapped-line spacing as a multiple of the type size");
    addSlider(Page::type, "text_brightness", "Brightness", "Brightness of the lyric text; 100% is the reference level", "COLOUR");
    addSlider(Page::type, "opacity", "Opacity", "Overall lyric opacity");
    addSlider(Page::type, "glow", "Glow", "Audio-reactive text glow; values above 100% intensify the effect", "LIGHT");
    addSlider(Page::type, "bloom", "Bloom", "Highlight bloom around bright areas");
    addFontSelector(Page::type, "font_choice", "Typeface");

    // Audio response
    addSlider(Page::react, "sensitivity", "Intensity", "Overall audio response; 1x is normal sensitivity", "RESPONSE");
    addSlider(Page::react, "bass_sens", "Bass", "Low-frequency response; 1x is normal sensitivity");
    addSlider(Page::react, "mid_sens", "Mids", "Mid-frequency response; 1x is normal sensitivity");
    addSlider(Page::react, "treble_sens", "Treble", "High-frequency response; 1x is normal sensitivity");
    audioRoutes = std::make_unique<AudioRoutesList>([this]
    {
        return activeAudioRoutes([this](const char* id)
        {
            const auto* value = parameters != nullptr ? parameters->getRawParameterValue(id) : nullptr;
            return value != nullptr ? value->load() : 0.0f;
        });
    });
    audioRoutes->onReveal = [this](const juce::String& id) { revealControl(id); };
    addChildComponent(*audioRoutes);

    // Motion
    addSlider(Page::motion, "shake", "Shake", "Bass-driven camera movement. Adjust its response in Audio response.", "CAMERA");
    addSlider(Page::motion, "camera_zoom", "Zoom", "Camera magnification; 1x shows the original framing");
    addSlider(Page::motion, "camera_rotation", "Rotation", "Rotate the camera; 0 degrees is level");

    // CRT texture
    addSlider(Page::crt, "scanlines", "Scanlines", "CRT scanline intensity", "SCREEN");
    addSlider(Page::crt, "warp", "Curvature", "CRT screen curvature");
    addSlider(Page::crt, "chromatic", "RGB split", "Separate the red, green and blue channels at edges");
    addSlider(Page::crt, "noise", "Noise", "Fine analogue noise", "TEXTURE");
    addSlider(Page::crt, "crt_static", "Static", "CRT static amount");
    addSlider(Page::crt, "static_brightness", "Static level", "Static brightness");
    addSlider(Page::crt, "film_grain", "Film grain", "Cinematic grain texture");

    // Scene and light
    addSlider(Page::scene, "bg_rotation", "Rotation", "Rotates the backdrop (lyric shadow and light leak) around the frame centre", "BACKGROUND");
    addSlider(Page::scene, "bg_scale", "Scale", "Magnifies the backdrop (lyric shadow and light leak); 1x is the original scale");
    addSlider(Page::scene, "bg_blur", "Blur", "Softens the backdrop: blurs the lyric shadow and spreads the light leak");
    addSlider(Page::scene, "shadow_offset_x", "Horizontal", "Horizontal lyric shadow offset in output pixels", "SHADOW");
    addSlider(Page::scene, "shadow_offset_y", "Vertical", "Vertical lyric shadow offset in output pixels");
    addSlider(Page::scene, "shadow_blur", "Softness", "Lyric shadow softness");
    addSlider(Page::scene, "shadow_brightness", "Brightness", "Lyric shadow brightness");
    addSlider(Page::scene, "light_leak", "Light leak", "Cinematic light-leak amount", "LIGHT & TINT");
    addSlider(Page::scene, "light_leak_hue", "Leak hue", "Light-leak colour");
    addSlider(Page::scene, "color_tint", "Scene tint", "Overall scene colour tint");

    addSlider(Page::palette, "text_hue", "Hue", "Foreground hue, shared by every material. Raise Saturation to see colour.", "FOREGROUND");
    addSlider(Page::palette, "text_saturation", "Saturation", "Foreground colour intensity. Zero gives black, grey or white, depending on Value.");

    for (const auto& effect : creativeEffectDefinitions)
    {
        const auto page = effect.page == CreativeEffectPage::grade ? Page::grade
                        : effect.page == CreativeEffectPage::prism ? Page::prism
                        : effect.page == CreativeEffectPage::ink ? Page::ink
                        : effect.page == CreativeEffectPage::palette ? Page::palette
                        : effect.page == CreativeEffectPage::cutPaper ? Page::cutPaper
                        : effect.page == CreativeEffectPage::combine ? Page::combine
                        : effect.page == CreativeEffectPage::repetition ? Page::repetition
                        : effect.page == CreativeEffectPage::melisma ? Page::melisma
                        : effect.page == CreativeEffectPage::beat ? Page::beat
                        : effect.page == CreativeEffectPage::decode ? Page::decode
                        : effect.page == CreativeEffectPage::ransom ? Page::ransom
                        : effect.page == CreativeEffectPage::living ? Page::living
                        : effect.page == CreativeEffectPage::audioViz ? Page::audioViz
                        : effect.page == CreativeEffectPage::typography ? Page::type : Page::atmosphere;
        // Retired controls are hidden; bypass switches live on the list's dots.
        if (LookModifiers::retired(effect.id) || juce::String(effect.id).startsWith("byp_")) continue;
        if (effect.unit == CreativeEffectUnit::choice || effect.unit == CreativeEffectUnit::toggle)
            addChoice(page, effect);
        else
            addSlider(page, effect.id, effect.name, effect.tooltip, effect.section);
    }

    updatePageVisibility();
}

PropertyInspector::~PropertyInspector()
{
    detachFromParameters();
}

void PropertyInspector::paint(juce::Graphics& g)
{
    g.fillAll(LyricTheme::panel);

    const int backHeight = isCreativePage(currentPage) ? backRowHeight : 0;
    const int descriptionY = topPadding + selectorHeight + backHeight + 7;
    g.setColour(LyricTheme::muted);
    g.setFont(juce::FontOptions(11.5f));
    g.drawFittedText(getPageDescription(), 9, descriptionY, getWidth() - 18,
                     descriptionHeight - 8, juce::Justification::topLeft, 2, 0.9f);

    int y = topPadding + selectorHeight + backHeight + descriptionHeight;
    const auto paletteValue = [this](const char* id)
    {
        for (const auto& entry : sliders)
            if (entry->paramId == id) return (float)entry->slider->getValue();
        return 0.0f;
    };
    forEachVisibleControl([&](juce::Label&, juce::Component&, const juce::String& section)
    {
        if (section.isNotEmpty())
        {
            g.setColour(LyricTheme::borderSoft);
            g.drawHorizontalLine(y + 1, 9.0f, (float)getWidth() - 9.0f);
            g.setColour(LyricTheme::subtle);
            g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.drawText(section, 9, y + 5, getWidth() - 18, sectionHeight - 6,
                       juce::Justification::centredLeft);
            if (currentPage == Page::palette)
            {
                const bool background = section == "BACKGROUND";
                const auto colour = juce::Colour::fromHSV(
                    paletteValue(background ? "background_hue" : "text_hue") / 360.0f,
                    paletteValue(background ? "background_saturation" : "text_saturation"),
                    paletteValue(background ? "background_value" : "foreground_value"), 1.0f);
                const juce::Rectangle<float> swatch((float)getWidth() - 100.0f, (float)y + 7, 20, 11);
                g.setColour(colour); g.fillRoundedRectangle(swatch, 2.0f);
                g.setColour(LyricTheme::border); g.drawRoundedRectangle(swatch, 2.0f, 1.0f);
                g.setColour(LyricTheme::muted);
                g.drawText("#" + colour.toDisplayString(false), getWidth() - 74, y + 4, 66, 17,
                           juce::Justification::centredRight);
            }
            y += sectionHeight;
        }
        y += rowHeight;
    });
    if (currentPage == Page::react)
    {
        g.setColour(LyricTheme::borderSoft);
        g.drawHorizontalLine(y + 1, 9.0f, (float)getWidth() - 9.0f);
        g.setColour(LyricTheme::subtle);
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText("MOVED BY AUDIO (CLICK TO FIND)", 9, y + 5, getWidth() - 18, sectionHeight - 6,
                   juce::Justification::centredLeft);
    }
}

juce::Rectangle<int> PropertyInspector::controlBounds(const juce::String& paramId) const
{
    for (const auto& entry : sliders)
        if (entry->paramId == paramId && entry->slider->isVisible())
            return entry->labelComponent->getBounds().getUnion(entry->slider->getBounds());
    for (const auto& entry : choices)
        if (entry->paramId == paramId && entry->control().isVisible())
            return entry->labelComponent->getBounds().getUnion(entry->control().getBounds());
    return {};
}

void PropertyInspector::revealControl(const juce::String& paramId)
{
    auto page = Page::type;
    bool found = false;
    for (const auto& entry : sliders)
        if (!found && entry->paramId == paramId) { page = entry->page; found = true; }
    for (const auto& entry : choices)
        if (!found && entry->paramId == paramId) { page = entry->page; found = true; }
    if (!found) return;
    showPage((int)page);
    highlightedControl = paramId;
    highlightStart = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    startTimerHz(30);
    // Bring the control into view inside the Design panel's scroller.
    const auto bounds = controlBounds(paramId);
    if (auto* viewport = findParentComponentOfClass<juce::Viewport>(); viewport != nullptr && !bounds.isEmpty())
        viewport->setViewPosition(0, juce::jmax(0, bounds.getCentreY() - viewport->getViewHeight() / 2));
    repaint();
}

void PropertyInspector::timerCallback()
{
    const double age = juce::Time::getMillisecondCounterHiRes() / 1000.0 - highlightStart;
    if (highlightedControl.isEmpty() || age > highlightSeconds)
    {
        highlightedControl.clear();
        stopTimer();
    }
    repaint();
}

void PropertyInspector::paintOverChildren(juce::Graphics& g)
{
    if (highlightedControl.isEmpty()) return;
    const auto bounds = controlBounds(highlightedControl);
    if (bounds.isEmpty()) return;
    // Three quick pulses that fade out over the five seconds.
    const float age = (float)(juce::Time::getMillisecondCounterHiRes() / 1000.0 - highlightStart);
    const float fade = juce::jlimit(0.0f, 1.0f, 1.0f - age / (float)highlightSeconds);
    const float pulse = 0.55f + 0.45f * std::cos(age * juce::MathConstants<float>::twoPi / 1.4f);
    const float alpha = fade * fade * pulse;
    const auto box = bounds.toFloat().expanded(4.0f, 3.0f);
    g.setColour(LyricTheme::accent.withAlpha(alpha * 0.18f));
    g.fillRoundedRectangle(box, 6.0f);
    g.setColour(LyricTheme::accent.withAlpha(alpha));
    g.drawRoundedRectangle(box, 6.0f, 2.0f);
}

int PropertyInspector::audioRoutesTop() const
{
    int y = topPadding + selectorHeight + descriptionHeight;
    forEachVisibleControl([&](juce::Label&, juce::Component&, const juce::String& section)
    {
        y += rowHeight + (section.isNotEmpty() ? sectionHeight : 0);
    });
    return y + sectionHeight;
}

void PropertyInspector::resized()
{
    auto bounds = getLocalBounds();
    pageSelector.setBounds(8, topPadding, bounds.getWidth() - 16, selectorHeight);
    const bool inEffect = isCreativePage(currentPage);
    const int backHeight = inEffect ? backRowHeight : 0;
    if (inEffect)
        backButton->setBounds(4, topPadding + selectorHeight + 4, bounds.getWidth() - 8, backRowHeight - 4);

    int y = topPadding + selectorHeight + backHeight + descriptionHeight;
    if (currentPage == Page::creativeHub)
        for (auto& row : creativeRows)
        {
            row->setBounds(8, y, bounds.getWidth() - 16, creativeRowHeight);
            y += creativeRowHeight;
        }
    const int labelWidth = juce::jlimit(80, 96, bounds.getWidth() / 3);
    forEachVisibleControl([&](juce::Label& label, juce::Component& control, const juce::String& section)
    {
        if (section.isNotEmpty())
            y += sectionHeight;
        label.setBounds(9, y + 6, labelWidth, 27);
        control.setBounds(labelWidth + 14, y + 5,
                          juce::jmax(40, bounds.getWidth() - labelWidth - 23), 30);
        y += rowHeight;
    });
    if (audioRoutes != nullptr)
        audioRoutes->setBounds(8, audioRoutesTop(), bounds.getWidth() - 16, audioRoutesHeight);
}

int PropertyInspector::getContentHeight() const
{
    int height = topPadding + selectorHeight + descriptionHeight + 8
               + (isCreativePage(currentPage) ? backRowHeight : 0)
               + (currentPage == Page::creativeHub ? creativeRowHeight * (int)creativeRows.size() : 0);
    forEachVisibleControl([&](juce::Label&, juce::Component&, const juce::String& section)
    {
        height += rowHeight + (section.isNotEmpty() ? sectionHeight : 0);
    });
    if (currentPage == Page::react)
        height += sectionHeight + audioRoutesHeight + 8;
    return height;
}

void PropertyInspector::addSlider(Page page, const juce::String& paramId,
                                  const juce::String& label, const juce::String& tooltip,
                                  const juce::String& sectionHeading)
{
    auto entry = std::make_unique<SliderEntry>();
    entry->page = page;
    entry->paramId = paramId;
    entry->label = label;
    entry->tooltip = tooltip;
    entry->sectionHeading = sectionHeading;

    entry->labelComponent = std::make_unique<juce::Label>();
    entry->labelComponent->setText(label, juce::dontSendNotification);
    entry->labelComponent->setJustificationType(juce::Justification::centredLeft);
    entry->labelComponent->setFont(juce::FontOptions(11.5f));
    entry->labelComponent->setColour(juce::Label::textColourId, LyricTheme::text.withAlpha(0.82f));
    entry->labelComponent->setTooltip(tooltip);

    entry->slider = std::make_unique<NonScrollSlider>();
    entry->slider->setTitle(label);
    entry->slider->setDescription(tooltip);
    entry->slider->getProperties().set("hueTrack", paramId == "text_hue" || paramId == "light_leak_hue"
                                                  || paramId == "gradient_hue"
                                                  || paramId == "ink_hue" || paramId == "ink_accent_hue"
                                                  || paramId == "background_hue");
    entry->slider->setSliderStyle(juce::Slider::LinearHorizontal);
    entry->slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 57, 23);
    entry->slider->setColour(juce::Slider::trackColourId, LyricTheme::accent);
    entry->slider->setColour(juce::Slider::thumbColourId, LyricTheme::text);
    entry->slider->setColour(juce::Slider::textBoxTextColourId, LyricTheme::text);
    entry->slider->setColour(juce::Slider::textBoxBackgroundColourId, LyricTheme::raised);
    entry->slider->setColour(juce::Slider::textBoxOutlineColourId, LyricTheme::borderSoft);
    entry->slider->setTooltip(tooltip);
    if (page == Page::palette)
        entry->slider->onValueChange = [this] { repaint(); };

    addAndMakeVisible(entry->labelComponent.get());
    addAndMakeVisible(entry->slider.get());
    rowOrder.push_back({ false, sliders.size() });
    sliders.push_back(std::move(entry));
}

void PropertyInspector::addChoice(Page page, const CreativeEffectDefinition& effect)
{
    auto entry = std::make_unique<ChoiceEntry>();
    entry->page = page;
    entry->paramId = effect.id;
    entry->sectionHeading = effect.section;
    entry->isToggle = effect.unit == CreativeEffectUnit::toggle;
    entry->labelComponent = std::make_unique<juce::Label>();
    entry->labelComponent->setText(effect.name, juce::dontSendNotification);
    entry->labelComponent->setJustificationType(juce::Justification::centredLeft);
    entry->labelComponent->setFont(juce::FontOptions(11.5f));
    entry->labelComponent->setColour(juce::Label::textColourId, LyricTheme::text.withAlpha(0.82f));
    entry->labelComponent->setTooltip(effect.tooltip);
    if (entry->isToggle)
    {
        entry->toggle = std::make_unique<juce::ToggleButton>(effect.name);
        entry->toggle->setTitle(effect.name);
        entry->toggle->setButtonText("On");
        entry->toggle->setTooltip(effect.tooltip);
        entry->toggle->setColour(juce::ToggleButton::textColourId, LyricTheme::muted);
        entry->toggle->setColour(juce::ToggleButton::tickColourId, LyricTheme::accent);
        entry->toggle->setColour(juce::ToggleButton::tickDisabledColourId, LyricTheme::subtle);
    }
    else
    {
        entry->combo = std::make_unique<juce::ComboBox>();
        entry->combo->setTitle(effect.name);
        entry->combo->setTooltip(effect.tooltip);
        juce::StringArray labels;
        if (juce::String(effect.choices) == "@targets")
            // Retired targets keep their index (saved projects store it) but
            // are no longer offered.
            for (const auto& target : LookModifiers::targets())
                labels.add(LookModifiers::retired(target.id) ? juce::String() : target.name);
        else
            labels.addTokens(effect.choices != nullptr ? effect.choices : "", "|", "");
        for (int i = 0; i < labels.size(); ++i)
            if (labels[i].isNotEmpty() || i == 0)
                entry->combo->addItem(labels[i], i + 1);
        entry->combo->setColour(juce::ComboBox::backgroundColourId, LyricTheme::raised);
        entry->combo->setColour(juce::ComboBox::textColourId, LyricTheme::text);
        entry->combo->setColour(juce::ComboBox::arrowColourId, LyricTheme::accent);
        entry->combo->setColour(juce::ComboBox::outlineColourId, LyricTheme::border);
    }
    addAndMakeVisible(entry->labelComponent.get());
    addAndMakeVisible(entry->control());
    rowOrder.push_back({ true, choices.size() });
    choices.push_back(std::move(entry));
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
    entry->labelComponent->setColour(juce::Label::textColourId, LyricTheme::text.withAlpha(0.82f));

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
    parameters = &apvts;
    for (auto& entry : sliders)
    {
        if (auto* parameter = apvts.getParameter(entry->paramId))
        {
            const auto defaultValue = parameter->convertFrom0to1(parameter->getDefaultValue());
            entry->slider->setDoubleClickReturnValue(true, defaultValue);
        }
        entry->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            apvts, entry->paramId, *entry->slider);
        const CreativeEffectDefinition* creative = nullptr;
        for (const auto& effect : creativeEffectDefinitions)
            if (entry->paramId == effect.id) creative = &effect;
        const bool percentage = creative != nullptr ? creative->unit == CreativeEffectUnit::percent
            : (entry->slider->getMinimum() == 0.0 && entry->slider->getMaximum() == 1.0)
              || entry->paramId == "text_brightness" || entry->paramId == "glow";
        const bool degrees = creative != nullptr ? creative->unit == CreativeEffectUnit::degrees
            : entry->paramId.contains("rotation") || entry->paramId.contains("hue");
        const bool multiplier = creative != nullptr ? creative->unit == CreativeEffectUnit::multiplier
            : entry->paramId == "sensitivity" || entry->paramId.endsWith("_sens")
                             || entry->paramId == "camera_zoom" || entry->paramId == "bg_scale"
                             || entry->paramId == "line_spacing";
        const bool stops = creative != nullptr && creative->unit == CreativeEffectUnit::stops;
        const bool seconds = creative != nullptr && creative->unit == CreativeEffectUnit::seconds;
        const bool pixels = entry->paramId == "shadow_offset_x" || entry->paramId == "shadow_offset_y";
        const bool count = creative != nullptr && creative->unit == CreativeEffectUnit::count;
        const bool hertz = creative != nullptr && creative->unit == CreativeEffectUnit::hertz;
        const bool lufs = creative != nullptr && creative->unit == CreativeEffectUnit::lufs;
        entry->slider->textFromValueFunction = [percentage, degrees, multiplier, pixels, stops, seconds, count, hertz, lufs](double value)
        {
            if (count) return juce::String(juce::roundToInt(value));
            if (hertz) return juce::String(value, 1).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + " Hz";
            if (lufs) return juce::String(juce::roundToInt(value)) + " LUFS";
            if (percentage) return juce::String(juce::roundToInt(value * 100.0)) + "%";
            if (degrees) return juce::String(juce::roundToInt(value)) + juce::String::charToString(0x00b0);
            if (std::abs(value) < 0.005) value = 0.0;
            const auto number = juce::String(value, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
            if (multiplier) return number + "x";
            if (stops) return number + " EV";
            if (seconds) return number + " s";
            if (pixels) return juce::String(juce::roundToInt(value)) + " px";
            return number;
        };
        entry->slider->valueFromTextFunction = [percentage](const juce::String& text)
        {
            return text.getDoubleValue() / (percentage ? 100.0 : 1.0);
        };
        entry->slider->updateText();
    }

    for (auto& entry : choices)
    {
        if (entry->isToggle)
            entry->toggleAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
                apvts, entry->paramId, *entry->toggle);
        else if (auto* parameter = apvts.getParameter(entry->paramId))
        {
            auto* combo = entry->combo.get();
            entry->comboAttachment = std::make_unique<juce::ParameterAttachment>(*parameter,
                [combo](float value)
                {
                    combo->setSelectedItemIndex(juce::jlimit(0, combo->getNumItems() - 1, juce::roundToInt(value)),
                                                juce::dontSendNotification);
                }, apvts.undoManager);
            combo->onChange = [attachment = entry->comboAttachment.get(), combo]
            {
                attachment->setValueAsCompleteGesture((float)combo->getSelectedItemIndex());
            };
            entry->comboAttachment->sendInitialUpdate();
        }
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

void PropertyInspector::showValues(const std::function<float(const juce::String&)>& valueFor)
{
    for (auto& entry : sliders)
        if (const float value = valueFor(entry->paramId); std::isfinite(value))
            entry->slider->setValue(value, juce::dontSendNotification);
    for (auto& entry : choices)
    {
        const float value = valueFor(entry->paramId);
        if (!std::isfinite(value)) continue;
        if (entry->isToggle) entry->toggle->setToggleState(value >= 0.5f, juce::dontSendNotification);
        else entry->combo->setSelectedItemIndex(juce::roundToInt(value), juce::dontSendNotification);
    }
    for (auto& entry : fontEntries)
    {
        if (!std::isfinite(valueFor(entry->paramId))) continue;
        entry->rawValue = juce::jlimit(0, 7, juce::roundToInt(valueFor(entry->paramId)));
        entry->combo->setSelectedId(entry->rawValue >= 6 ? 7 : entry->rawValue + 1,
                                    juce::dontSendNotification);
    }
    repaint();
}

void PropertyInspector::detachFromParameters()
{
    for (auto& entry : sliders)
        entry->attachment.reset();
    for (auto& entry : choices)
    {
        if (entry->combo) entry->combo->onChange = nullptr;
        entry->comboAttachment.reset();
        entry->toggleAttachment.reset();
    }
    for (auto& entry : fontEntries)
        entry->attachment.reset();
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
    for (auto& entry : choices)
    {
        const bool visible = entry->page == currentPage;
        entry->labelComponent->setVisible(visible);
        entry->control().setVisible(visible);
    }
    for (auto& row : creativeRows)
    {
        row->setVisible(currentPage == Page::creativeHub);
        row->refresh();
    }
    backButton->setVisible(isCreativePage(currentPage));
    audioRoutes->setVisible(currentPage == Page::react);
    if (currentPage == Page::react) audioRoutes->refresh();
    if (const auto* item = creativeItemFor(currentPage))
        backButton->pageName = item->name;
    resized();
    repaint();
}

bool PropertyInspector::isCreativePage(Page page) const
{
    return creativeItemFor(page) != nullptr;
}

const PropertyInspector::CreativeItem* PropertyInspector::creativeItemFor(Page page) const
{
    for (const auto& item : creativeItems)
        if (item.page == page) return &item;
    return nullptr;
}

bool PropertyInspector::isBypassed(const juce::String& bypassId) const
{
    if (parameters == nullptr) return false;
    const auto* value = parameters->getRawParameterValue(bypassId);
    return value != nullptr && value->load() >= 0.5f;
}

void PropertyInspector::toggleBypass(const juce::String& bypassId)
{
    if (parameters == nullptr) return;
    if (auto* parameter = parameters->getParameter(bypassId))
    {
        // One host gesture: undoable, and recorded in the edited snapshot.
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(isBypassed(bypassId) ? 0.0f : 1.0f);
        parameter->endChangeGesture();
    }
}

float PropertyInspector::controlValue(const juce::String& paramId) const
{
    for (const auto& entry : sliders)
        if (entry->paramId == paramId) return (float)entry->slider->getValue();
    for (const auto& entry : choices)
        if (entry->paramId == paramId)
            return entry->isToggle ? (entry->toggle->getToggleState() ? 1.0f : 0.0f)
                                   : (float)entry->combo->getSelectedItemIndex();
    return 0.0f;
}

void PropertyInspector::showPage(int pageId)
{
    currentPage = (Page)pageId;
    // Inside an effect the dropdown reads as a breadcrumb; choosing Creative
    // Effects in it (or the back link) returns to the list.
    if (const auto* item = creativeItemFor(currentPage))
        pageSelector.setText(juce::String("Creative Effects  /  ") + item->name, juce::dontSendNotification);
    else
        pageSelector.setSelectedId(pageId, juce::dontSendNotification);
    updatePageVisibility();
    setSize(getWidth(), getContentHeight());
    if (onLayoutChanged)
        onLayoutChanged();
}

void PropertyInspector::refreshCreativeList()
{
    if (currentPage == Page::creativeHub)
        for (auto& row : creativeRows)
            row->refresh();
}

void PropertyInspector::forEachVisibleControl(
    const std::function<void(juce::Label&, juce::Component&, const juce::String&)>& visitor) const
{
    // One traversal drives painting, child bounds and scroll height, keeping the
    // section spacing consistent even in the narrow Design rail.
    for (const auto& entry : fontEntries)
        if (entry->page == currentPage)
            visitor(*entry->labelComponent, *entry->combo, "TYPEFACE");
    for (const auto& row : rowOrder)
    {
        if (row.isChoice)
        {
            auto& entry = *choices[row.index];
            if (entry.page == currentPage)
                visitor(*entry.labelComponent, entry.control(), entry.sectionHeading);
        }
        else
        {
            const auto& entry = *sliders[row.index];
            if (entry.page == currentPage)
                visitor(*entry.labelComponent, *entry.slider, entry.sectionHeading);
        }
    }
}

juce::String PropertyInspector::getPageDescription() const
{
    switch (currentPage)
    {
        case Page::type:   return "Shape the words, then finish with Glow and Bloom. Colours live in Background / Foreground.";
        case Page::react:  return "Play audio in your DAW to tune the response. Start with Intensity.";
        case Page::motion: return "Frame with Zoom and Rotation. Add Shake for movement with the beat.";
        case Page::crt:    return "Build an analogue look. Start low and layer the textures.";
        case Page::scene:  return "Set the background, separate the lyric with shadow, then add light.";
        case Page::grade:  return "Grade the whole frame. Try muted tones for intimate tracks or vivid colour for pop.";
        case Page::prism:  return "Split colour and layer offset echoes for electronic, psychedelic or dream-pop looks.";
        case Page::atmosphere: return "Build a coloured backdrop, soften the edges or add a cinematic frame.";
        case Page::ink: return "Paint follows your foreground and background. Timed words soak in and leave a fading stain.";
        case Page::palette: return "Colours shared by every effect. Value: 0% black, 100% white (at zero Saturation).";
        case Page::cutPaper: return "Cut, layer and pose each word. Record cue timing for a stop-motion slide and tumble.";
        case Page::combine: return "Make the styles act on each other. All mixes are continuous, so snapshots blend between them.";
        case Page::creativeHub: return "Pick an effect to edit it. A lit dot means the effect is active in this look; click a dot to bypass the effect without changing its settings.";
        case Page::repetition: return "Repeated lines evolve each time they return, counted from the script (earlier lines do not need to have played). Single-word repeats are ignored unless enabled.";
        case Page::melisma: return "Held notes stretch the sung word. Record cue timing: a long cue on a short word holds the note.";
        case Page::beat: return "Pulse any control on the DAW's beat. Choose a target, depth, rate and pulse curve.";
        case Page::decode: return "Letters cycle through characters and resolve as the line arrives. Record cue timing to see it.";
        case Page::ransom: return "Letters break out into mismatched cutout type. Chaos decides how many letters rebel.";
        case Page::living: return "Tendrils grow from the letters while a line holds.";
        case Page::audioViz: return "Draw the audio into the scene: oscilloscope, colour-coded waveform and loudness art.";
    }
    return {};
}
