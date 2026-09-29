#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LookControls.h"
#include "LyricLookAndFeel.h"
#include "LyricTextEditor.h"

// Colours are chosen with a picker instead of hue sliders. A colour is a hue
// control plus, where the look has them, the controls that go with it:
// saturation and value (the lyric and background colours), or a "colour mix"
// amount (visualizations, vines, split toning: 0 is the lyric's own colour).
struct ColourSpec
{
    juce::String name;      // Shown as the picker's title.
    juce::String hueId, saturationId, valueId, mixId;
    enum class Mode { hsv, mix, hueOnly };
    Mode mode() const
    {
        return saturationId.isNotEmpty() ? Mode::hsv : mixId.isNotEmpty() ? Mode::mix : Mode::hueOnly;
    }
};

// True for controls shown as a colour swatch (hues, not angles or drift).
inline bool isColourControl(const LookControl& control)
{
    const juce::String id = control.id;
    return control.unit == ControlUnit::degrees && id.endsWith("hue") && !id.startsWith("rep_");
}

inline ColourSpec colourSpecFor(const LookControl& control)
{
    ColourSpec spec;
    spec.name = juce::String(pageInfo(control.page).name) + "  /  " + control.name;
    spec.hueId = control.id;
    const auto& id = spec.hueId;
    if (id == "text_hue") { spec.saturationId = "text_saturation"; spec.valueId = "foreground_value"; spec.name = Edition::lyrics ? "Lyric colour" : "Foreground colour"; }
    else if (id == "background_hue") { spec.saturationId = "background_saturation"; spec.valueId = "background_value"; spec.name = "Background colour"; }
    else if (id == "liv_hue") spec.mixId = "liv_colour";
    else if (id == "sc_hue") spec.mixId = "sc_colour";
    else if (id == "lu_hue") spec.mixId = "lu_colour";
    else if (id == "sp_hue") spec.mixId = "sp_colour";
    else if (id == "st_hue") spec.mixId = "st_colour";
    else if (id == "grade_shadow_hue") spec.mixId = "grade_shadow_amount";
    else if (id == "grade_highlight_hue") spec.mixId = "grade_highlight_amount";
    return spec;
}

// The colour a spec shows with the look's current values.
inline juce::Colour colourOf(const ColourSpec& spec, const std::function<float(const juce::String&)>& value)
{
    const float hue = value(spec.hueId) / 360.0f;
    switch (spec.mode())
    {
        case ColourSpec::Mode::hsv: return juce::Colour::fromHSV(hue, value(spec.saturationId), value(spec.valueId), 1.0f);
        case ColourSpec::Mode::mix:
            return juce::Colours::white.interpolatedWith(juce::Colour::fromHSV(hue, 0.8f, 1.0f, 1.0f),
                                                         juce::jlimit(0.0f, 1.0f, value(spec.mixId)));
        case ColourSpec::Mode::hueOnly: break;
    }
    return juce::Colour::fromHSV(hue, 0.8f, 1.0f, 1.0f);
}

// A colour control's row in the Design panel: a swatch that opens the picker.
class ColourSwatchButton final : public juce::Button
{
public:
    ColourSwatchButton() : juce::Button("Colour") { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    std::function<juce::Colour()> colourNow;
    std::function<void()> onMenu;

    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(1.0f, 3.0f);
        const auto colour = colourNow ? colourNow() : juce::Colours::grey;
        g.setColour(LyricTheme::raised);
        g.fillRoundedRectangle(bounds, 6.0f);
        auto chip = bounds.reduced(4.0f).removeFromLeft(bounds.getHeight() * 1.6f);
        g.setColour(colour);
        g.fillRoundedRectangle(chip, 4.0f);
        g.setColour(LyricTheme::border);
        g.drawRoundedRectangle(chip, 4.0f, 1.0f);
        g.setColour(over || down ? LyricTheme::text : LyricTheme::muted);
        g.setFont(juce::FontOptions(11.5f));
        g.drawText("#" + colour.toDisplayString(false), bounds.withTrimmedLeft(chip.getRight() - bounds.getX() + 8.0f),
                   juce::Justification::centredLeft, false);
        g.setColour(over ? LyricTheme::accent : LyricTheme::borderSoft);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, 1.0f);
    }
    void clicked(const juce::ModifierKeys& modifiers) override
    {
        if (modifiers.isPopupMenu()) { if (onMenu) onMenu(); }
        else if (onClick) onClick();
    }
};

// The colour picker, drawn over the editor in the same style as the Save
// look dialog. It leaves the preview uncovered so changes show live; Done
// keeps them, Cancel (or Escape) puts the colour back.
class ColourPickerOverlay final : public juce::Component
{
public:
    // `current` reads the look being edited (which can differ from the host
    // parameters after entering a snapshot); changes go through the host.
    ColourPickerOverlay(juce::AudioProcessorValueTreeState& state, ColourSpec colourSpec,
                        juce::Rectangle<int> panelArea, juce::Rectangle<int> keepVisible,
                        std::function<float(const juce::String&)> current = {});
    ~ColourPickerOverlay() override;

    std::function<void()> onClose;
    std::function<void(const juce::String& id, float value)> onWrite; // Each value written.

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void setPanelArea(juce::Rectangle<int> area, juce::Rectangle<int> keepClear);

private:
    juce::AudioProcessorValueTreeState& parameters;
    const ColourSpec spec;
    std::function<float(const juce::String&)> currentValue;
    juce::Rectangle<int> panel, clear;
    float hue = 0.0f, saturation = 1.0f, value = 1.0f, mix = 1.0f;
    std::map<juce::String, float> original;
    enum class Drag { none, field, strip } dragging = Drag::none;
    juce::Image fieldImage;
    float fieldImageHue = -1.0f;
    LyricTextEditor hexEditor;
    juce::TextButton cancelButton { "Cancel" }, doneButton { "Done" };
    bool closing = false;

    juce::Rectangle<int> fieldArea() const;
    juce::Rectangle<int> stripArea() const;
    juce::Rectangle<int> swatchArea(int index) const;
    juce::Colour currentColour() const;
    float read(const juce::String& id) const;
    void write(const juce::String& id, float newValue);
    void gesture(bool begin);
    void pickAt(juce::Point<int> position, Drag target);
    void applyColour(juce::Colour colour);
    void publish();
    void close(bool keep);
    static const std::array<juce::Colour, 12>& swatches();
};
