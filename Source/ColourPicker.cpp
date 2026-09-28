#include "ColourPicker.h"
#include <cmath>

namespace
{
constexpr int margin = 22;
constexpr int headerHeight = 64;
constexpr int fieldHeight = 176;
constexpr int stripHeight = 18;
constexpr int previewHeight = 40;
constexpr int swatchRowHeight = 30;
constexpr int buttonRowHeight = 34;
constexpr int gap = 12;
}

ColourPickerOverlay::ColourPickerOverlay(juce::AudioProcessorValueTreeState& state, ColourSpec colourSpec,
                                         juce::Rectangle<int> panelArea, juce::Rectangle<int> keepVisible,
                                         std::function<float(const juce::String&)> current)
    : parameters(state), spec(std::move(colourSpec)), currentValue(std::move(current)), panel(panelArea), clear(keepVisible)
{
    setTitle("Colour picker");
    setWantsKeyboardFocus(true);
    for (const auto& id : { spec.hueId, spec.saturationId, spec.valueId, spec.mixId })
        if (id.isNotEmpty()) original[id] = read(id);
    hue = read(spec.hueId);
    if (spec.saturationId.isNotEmpty()) saturation = read(spec.saturationId);
    if (spec.valueId.isNotEmpty()) value = read(spec.valueId);
    if (spec.mixId.isNotEmpty()) mix = read(spec.mixId);

    addAndMakeVisible(hexEditor);
    hexEditor.setTitle("Colour as hex");
    hexEditor.setFont(juce::FontOptions(13.0f));
    hexEditor.setIndents(10, 8);
    hexEditor.setInputRestrictions(7, "#0123456789abcdefABCDEF");
    hexEditor.setColour(juce::TextEditor::backgroundColourId, LyricTheme::raised);
    hexEditor.setColour(juce::TextEditor::textColourId, LyricTheme::text);
    hexEditor.setColour(juce::TextEditor::outlineColourId, LyricTheme::border);
    hexEditor.setColour(juce::TextEditor::focusedOutlineColourId, LyricTheme::accent);
    hexEditor.setTooltip("Type a colour as #RRGGBB and press Return");
    hexEditor.onReturnKey = [this]
    {
        const auto text = hexEditor.getText().trim().removeCharacters("#");
        if (text.length() == 6)
        {
            gesture(true);
            applyColour(juce::Colour::fromString("ff" + text));
            gesture(false);
        }
    };
    hexEditor.onEscapeKey = [this] { close(false); };

    doneButton.setColour(juce::TextButton::buttonColourId, LyricTheme::accent);
    doneButton.setColour(juce::TextButton::textColourOffId, LyricTheme::canvas);
    cancelButton.setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
    cancelButton.setColour(juce::TextButton::textColourOffId, LyricTheme::text);
    doneButton.onClick = [this] { close(true); };
    cancelButton.onClick = [this] { close(false); };
    addAndMakeVisible(doneButton);
    addAndMakeVisible(cancelButton);
    hexEditor.setText("#" + currentColour().toDisplayString(false), false);
}

ColourPickerOverlay::~ColourPickerOverlay() = default;

void ColourPickerOverlay::setPanelArea(juce::Rectangle<int> area, juce::Rectangle<int> keepClear)
{
    panel = area;
    clear = keepClear;
    resized();
    repaint();
}

float ColourPickerOverlay::read(const juce::String& id) const
{
    if (currentValue)
        if (const float value = currentValue(id); std::isfinite(value)) return value;
    if (const auto* raw = parameters.getRawParameterValue(id)) return raw->load();
    return 0.0f;
}

void ColourPickerOverlay::write(const juce::String& id, float newValue)
{
    if (id.isEmpty()) return;
    if (auto* parameter = parameters.getParameter(id))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(newValue));
    if (onWrite) onWrite(id, newValue);
}

void ColourPickerOverlay::gesture(bool begin)
{
    for (const auto& id : { spec.hueId, spec.saturationId, spec.valueId, spec.mixId })
        if (id.isNotEmpty())
            if (auto* parameter = parameters.getParameter(id))
                begin ? parameter->beginChangeGesture() : parameter->endChangeGesture();
}

juce::Colour ColourPickerOverlay::currentColour() const
{
    switch (spec.mode())
    {
        case ColourSpec::Mode::hsv: return juce::Colour::fromHSV(hue / 360.0f, saturation, value, 1.0f);
        case ColourSpec::Mode::mix:
            return juce::Colours::white.interpolatedWith(juce::Colour::fromHSV(hue / 360.0f, 0.8f, 1.0f, 1.0f), mix);
        case ColourSpec::Mode::hueOnly: break;
    }
    return juce::Colour::fromHSV(hue / 360.0f, 0.8f, 1.0f, 1.0f);
}

void ColourPickerOverlay::publish()
{
    write(spec.hueId, hue);
    if (spec.saturationId.isNotEmpty()) write(spec.saturationId, saturation);
    if (spec.valueId.isNotEmpty()) write(spec.valueId, value);
    if (spec.mixId.isNotEmpty()) write(spec.mixId, mix);
    hexEditor.setText("#" + currentColour().toDisplayString(false), false);
    repaint();
}

void ColourPickerOverlay::applyColour(juce::Colour colour)
{
    // A grey keeps the current hue (greys have none).
    if (colour.getSaturation() > 0.01f) hue = colour.getHue() * 360.0f;
    saturation = colour.getSaturation();
    value = colour.getBrightness();
    mix = colour.getSaturation();
    publish();
}

const std::array<juce::Colour, 12>& ColourPickerOverlay::swatches()
{
    static const std::array<juce::Colour, 12> colours {
        juce::Colour(0xffffffff), juce::Colour(0xff111111), juce::Colour(0xffff4d4d), juce::Colour(0xffff9f40),
        juce::Colour(0xffffd23f), juce::Colour(0xff7be07b), juce::Colour(0xff3fd6c6), juce::Colour(0xff4aa8ff),
        juce::Colour(0xff7c6cff), juce::Colour(0xffd96cff), juce::Colour(0xffff6fb5), juce::Colour(0xfff3e6cf)
    };
    return colours;
}

juce::Rectangle<int> ColourPickerOverlay::fieldArea() const
{
    if (spec.mode() == ColourSpec::Mode::hueOnly) return {};
    return { panel.getX() + margin, panel.getY() + headerHeight, panel.getWidth() - margin * 2, fieldHeight };
}

juce::Rectangle<int> ColourPickerOverlay::stripArea() const
{
    if (spec.mode() == ColourSpec::Mode::mix) return {};
    const int top = spec.mode() == ColourSpec::Mode::hueOnly ? panel.getY() + headerHeight : fieldArea().getBottom() + gap;
    return { panel.getX() + margin, top, panel.getWidth() - margin * 2,
             spec.mode() == ColourSpec::Mode::hueOnly ? stripHeight * 2 : stripHeight };
}

juce::Rectangle<int> ColourPickerOverlay::swatchArea(int index) const
{
    const int top = (stripArea().isEmpty() ? fieldArea().getBottom() : stripArea().getBottom()) + gap + previewHeight + gap;
    const int width = panel.getWidth() - margin * 2;
    const int size = juce::jmin(swatchRowHeight - 6, (width - 11 * 6) / 12);
    const int step = (width - size) / 11;
    return { panel.getX() + margin + index * step, top + (swatchRowHeight - size) / 2, size, size };
}

void ColourPickerOverlay::resized()
{
    const int previewTop = (stripArea().isEmpty() ? fieldArea().getBottom() : stripArea().getBottom()) + gap;
    hexEditor.setBounds(panel.getX() + margin + 96, previewTop + 4, panel.getWidth() - margin * 2 - 96, previewHeight - 8);
    const int buttonsTop = previewTop + previewHeight + gap + swatchRowHeight + gap + 4;
    doneButton.setBounds(panel.getRight() - margin - 96, buttonsTop, 96, buttonRowHeight);
    cancelButton.setBounds(doneButton.getX() - 8 - 84, buttonsTop, 84, buttonRowHeight);
    panel.setHeight(buttonsTop + buttonRowHeight + margin - panel.getY());
}

void ColourPickerOverlay::paint(juce::Graphics& g)
{
    // Dim the editor, leaving the preview clear so the colour shows live.
    juce::Path dim;
    dim.addRectangle(getLocalBounds().toFloat());
    if (!clear.isEmpty()) dim.addRectangle(clear.toFloat());
    dim.setUsingNonZeroWinding(false);
    g.setColour(LyricTheme::canvas.withAlpha(0.72f));
    g.fillPath(dim);

    g.setColour(LyricTheme::panel);
    g.fillRoundedRectangle(panel.toFloat(), 12.0f);
    g.setColour(LyricTheme::border);
    g.drawRoundedRectangle(panel.toFloat().reduced(0.5f), 12.0f, 1.0f);
    g.setColour(LyricTheme::text);
    g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
    g.drawText("Choose a colour", panel.getX() + margin, panel.getY() + 16, panel.getWidth() - margin * 2, 26,
               juce::Justification::centredLeft);
    g.setColour(LyricTheme::muted);
    g.setFont(juce::FontOptions(12.0f));
    g.drawText(spec.name, panel.getX() + margin, panel.getY() + 40, panel.getWidth() - margin * 2, 18,
               juce::Justification::centredLeft, true);

    const auto field = fieldArea();
    if (!field.isEmpty())
    {
        const bool hsv = spec.mode() == ColourSpec::Mode::hsv;
        if (!fieldImage.isValid() || (hsv && std::abs(fieldImageHue - hue) > 0.01f))
        {
            constexpr int w = 160, h = 110;
            fieldImage = juce::Image(juce::Image::RGB, w, h, false);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const float fx = (float)x / (w - 1), fy = 1.0f - (float)y / (h - 1);
                    const auto colour = hsv ? juce::Colour::fromHSV(hue / 360.0f, fx, fy, 1.0f)
                                            : juce::Colours::white.interpolatedWith(juce::Colour::fromHSV(fx, 0.8f, 1.0f, 1.0f), fy);
                    fieldImage.setPixelAt(x, y, colour);
                }
            fieldImageHue = hue;
        }
        {
            juce::Graphics::ScopedSaveState state(g);
            juce::Path clip;
            clip.addRoundedRectangle(field.toFloat(), 6.0f);
            g.reduceClipRegion(clip);
            g.drawImage(fieldImage, field.toFloat(), juce::RectanglePlacement::stretchToFit);
        }
        const float mx = hsv ? saturation : hue / 360.0f, my = hsv ? value : mix;
        const juce::Point<float> marker { (float)field.getX() + mx * (float)field.getWidth(),
                                          (float)field.getY() + (1.0f - my) * (float)field.getHeight() };
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.drawEllipse(juce::Rectangle<float>(14.0f, 14.0f).withCentre(marker), 3.0f);
        g.setColour(juce::Colours::white);
        g.drawEllipse(juce::Rectangle<float>(14.0f, 14.0f).withCentre(marker), 1.5f);
    }
    const auto strip = stripArea();
    if (!strip.isEmpty())
    {
        juce::ColourGradient rainbow(juce::Colour::fromHSV(0.0f, 0.9f, 1.0f, 1.0f), (float)strip.getX(), 0.0f,
                                     juce::Colour::fromHSV(1.0f, 0.9f, 1.0f, 1.0f), (float)strip.getRight(), 0.0f, false);
        for (int k = 1; k < 6; ++k)
            rainbow.addColour(k / 6.0, juce::Colour::fromHSV((float)k / 6.0f, 0.9f, 1.0f, 1.0f));
        g.setGradientFill(rainbow);
        g.fillRoundedRectangle(strip.toFloat(), 5.0f);
        const float x = (float)strip.getX() + hue / 360.0f * (float)strip.getWidth();
        const auto knob = juce::Rectangle<float>(8.0f, (float)strip.getHeight() + 6.0f).withCentre({ x, (float)strip.getCentreY() });
        g.setColour(juce::Colours::white);
        g.drawRoundedRectangle(knob, 3.0f, 2.0f);
    }
    // Before and after.
    const auto previewRow = hexEditor.getBounds().withX(panel.getX() + margin).withWidth(84);
    auto chips = previewRow.toFloat();
    const auto before = chips.removeFromLeft(chips.getWidth() * 0.5f);
    const auto originalColour = [&]
    {
        const auto valueOf = [&](const juce::String& id) { const auto it = original.find(id); return it != original.end() ? it->second : 0.0f; };
        return colourOf(spec, valueOf);
    }();
    g.setColour(originalColour);
    g.fillRoundedRectangle(before, 4.0f);
    g.setColour(currentColour());
    g.fillRoundedRectangle(chips, 4.0f);
    g.setColour(LyricTheme::border);
    g.drawRoundedRectangle(previewRow.toFloat(), 4.0f, 1.0f);
    for (int i = 0; i < (int)swatches().size(); ++i)
    {
        const auto area = swatchArea(i).toFloat();
        g.setColour(swatches()[(size_t)i]);
        g.fillEllipse(area);
        g.setColour(LyricTheme::border);
        g.drawEllipse(area, 1.0f);
    }
}

void ColourPickerOverlay::pickAt(juce::Point<int> position, Drag target)
{
    if (target == Drag::field)
    {
        const auto field = fieldArea();
        const float fx = juce::jlimit(0.0f, 1.0f, (float)(position.x - field.getX()) / (float)field.getWidth());
        const float fy = juce::jlimit(0.0f, 1.0f, 1.0f - (float)(position.y - field.getY()) / (float)field.getHeight());
        if (spec.mode() == ColourSpec::Mode::hsv) { saturation = fx; value = fy; }
        else { hue = fx * 360.0f; mix = fy; }
    }
    else if (target == Drag::strip)
    {
        const auto strip = stripArea();
        hue = juce::jlimit(0.0f, 359.9f, (float)(position.x - strip.getX()) / (float)strip.getWidth() * 360.0f);
    }
    publish();
}

void ColourPickerOverlay::mouseDown(const juce::MouseEvent& e)
{
    const auto position = e.getPosition();
    if (!panel.contains(position)) { close(true); return; }
    for (int i = 0; i < (int)swatches().size(); ++i)
        if (swatchArea(i).expanded(2).contains(position))
        {
            gesture(true);
            applyColour(swatches()[(size_t)i]);
            gesture(false);
            return;
        }
    dragging = fieldArea().contains(position) ? Drag::field
             : stripArea().expanded(0, 4).contains(position) ? Drag::strip : Drag::none;
    if (dragging != Drag::none)
    {
        gesture(true);
        pickAt(position, dragging);
    }
}

void ColourPickerOverlay::mouseDrag(const juce::MouseEvent& e)
{
    if (dragging != Drag::none) pickAt(e.getPosition(), dragging);
}

void ColourPickerOverlay::mouseUp(const juce::MouseEvent&)
{
    if (dragging != Drag::none) gesture(false);
    dragging = Drag::none;
}

bool ColourPickerOverlay::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey) { close(false); return true; }
    if (key == juce::KeyPress::returnKey) { close(true); return true; }
    return false;
}

void ColourPickerOverlay::close(bool keep)
{
    if (closing) return;
    closing = true;
    if (!keep)
    {
        gesture(true);
        for (const auto& [id, restored] : original) write(id, restored);
        gesture(false);
    }
    setVisible(false);
    if (onClose) onClose();
}
