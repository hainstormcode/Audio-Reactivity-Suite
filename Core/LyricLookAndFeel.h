#pragma once

#include <tuple>

#include <juce_gui_extra/juce_gui_extra.h>
#include "Edition.h"
#include "LyricTextEditor.h"
#include <cmath>
#include <map>

// The design tokens of every surface (DESIGN.md, part 2): the original dark
// palette, with each product's accent taken from its icon (Lyric Video
// Maker's violet, Audio Playground's neon magenta). Colour is spent on what
// you can do next (the accent), what state things are in (success, record,
// warning) and which thing is which (snapshots, sections, look stages).
namespace LyricTheme
{
// Surfaces, darkest to lightest.
inline const juce::Colour stage        { 0xff07080a }; // Around the preview, Focus.
inline const juce::Colour canvas       { 0xff0a0b0f }; // Wells inside panels; the status bar.
inline const juce::Colour panel        { 0xff111318 }; // Docked panels, the app bar.
inline const juce::Colour raised       { 0xff181b22 }; // Controls: buttons, fields, rows, chips.
inline const juce::Colour elevated     { 0xff20242d }; // Hover, popovers, menus.
inline const juce::Colour borderSoft   { 0xff1d2027 }; // Dividers between panels.
inline const juce::Colour border       { 0xff2a2f3a }; // Control outlines.
inline const juce::Colour borderStrong { 0xff3a404c }; // Hovered outlines.
// Text.
inline const juce::Colour text         { 0xfff2f3f5 };
inline const juce::Colour muted        { 0xff9298a3 };
inline const juce::Colour subtle       { 0xff626975 };
// The accent, from the product's icon: act here, this one is chosen.
// Lyric Video Maker: violet (the middle of the icon's bars, brightened);
// Audio Playground: the neon magenta of the icon's rings.
inline const juce::Colour accent       { Edition::audioLab ? 0xffd944da : 0xff9387ff };
// The two ends of the icon's colours, for the mark in the app bar: the
// bars' orchid to blue, or the rings' magenta to the letters' plum.
inline const juce::Colour accentTop    { Edition::audioLab ? 0xffe25ae2 : 0xffb46cc6 };
inline const juce::Colour accentBottom { Edition::audioLab ? 0xff7c1d82 : 0xff3f5cc8 };
inline const juce::Colour onAccent     { 0xff0a0b0f }; // Text and icons on the accent.
// States.
inline const juce::Colour success      { 0xff65dca3 }; // Done: timed lines, a finished export.
inline const juce::Colour record       { 0xffff6f82 }; // Recording, the playhead, removing.
inline const juce::Colour warning      { 0xffffc56e }; // Needs a look.
inline const juce::Colour info         { 0xff62c8ff }; // Pointing at something: multi-selection, the caret.
inline const juce::Colour audio        = info;         // Comes from the sound: the waveform, the meters.
// Older names, kept for the surfaces that use them.
inline const juce::Colour danger       = record;
inline const juce::Colour accentBlue   = info;

// A steady colour per snapshot slot, shared by the snapshot strip and the
// timeline's Blend lane.
inline juce::Colour snapshotColour(int index)
{
    static const juce::Colour colours[] { juce::Colour(0xff9387ff), juce::Colour(0xff62c8ff), juce::Colour(0xffff8fb1),
                                          juce::Colour(0xff65dca3), juce::Colour(0xffffc56e), juce::Colour(0xffc39bff) };
    return colours[(size_t)juce::jmax(0, index) % std::size(colours)];
}

// A steady colour per song section name (chorus, verse 2, ...), shared by
// the script and the timeline.
inline juce::Colour sectionColour(const juce::String& section)
{
    const auto key = section.toLowerCase().upToFirstOccurrenceOf(" ", false, false);
    if (key == "chorus") return juce::Colour(0xffff8fb1);
    if (key == "verse") return juce::Colour(0xff7cc4ff);
    if (key == "bridge") return juce::Colour(0xffffc56e);
    if (key == "intro" || key == "outro") return juce::Colour(0xff9ce0b8);
    if (key == "pre-chorus") return juce::Colour(0xffc39bff);
    const auto hue = (float)(key.hashCode() & 0xffff) / 65535.0f;
    return juce::Colour::fromHSV(hue, 0.45f, 0.95f, 1.0f);
}

// A colour per stage of the look stack, in LookStage order (quick, words,
// colour, medium, visualizers, light, lens, scene, movement). Colour itself is
// drawn as a spectrum where it is marked.
inline juce::Colour stageColour(int stage)
{
    const juce::Colour colours[] { accent, juce::Colour(0xffe6e9f0), juce::Colour(0xffff8fb1),
                                   juce::Colour(0xffe2c49b), audio, juce::Colour(0xffffc56e),
                                   juce::Colour(0xffc39bff), juce::Colour(0xff9ce0b8), juce::Colour(0xffffa48a) };
    return colours[(size_t)juce::jlimit(0, (int)std::size(colours) - 1, stage)];
}

// The interface's typeface: the system's own (San Francisco on the Mac,
// Segoe UI on Windows). Named explicitly: JUCE's default sans-serif (Lucida
// Grande, Verdana) is also the lyrics' "Default Sans", which must not change.
inline const juce::String& uiFontName()
{
    static const juce::String name = []
    {
       #if JUCE_MAC
        // The system UI font by its token, if CoreText resolves it to itself
        // (not a fallback face); else Helvetica Neue, which every Mac has.
        const juce::Font system(juce::FontOptions(".AppleSystemUIFont", 12.0f, juce::Font::plain));
        const auto resolved = system.getTypefacePtr() != nullptr ? system.getTypefacePtr()->getName() : juce::String();
        if (resolved.isNotEmpty() && !resolved.containsIgnoreCase("Times") && !resolved.containsIgnoreCase("Lucida"))
            return juce::String(".AppleSystemUIFont");
        return juce::String("Helvetica Neue");
       #elif JUCE_WINDOWS
        return juce::String("Segoe UI");
       #else
        return juce::Font::getDefaultSansSerifFontName();
       #endif
    }();
    return name;
}

// A font of the interface at a size (bold or regular).
inline juce::FontOptions ui(float size, bool bold = false)
{
    return juce::FontOptions(uiFontName(), size, bold ? juce::Font::bold : juce::Font::plain);
}

// The type scale (DESIGN.md).
namespace Type
{
inline juce::FontOptions brand()      { return ui(15.0f, true); }
inline juce::FontOptions panelTitle() { return ui(13.0f, true); }
inline juce::FontOptions body()       { return ui(12.5f); }
inline juce::FontOptions button()     { return ui(12.5f, true); }
inline juce::FontOptions label()      { return ui(11.5f); }
inline juce::FontOptions caption()    { return ui(11.0f); }
inline juce::FontOptions overline()   { return ui(10.0f, true).withKerningFactor(0.06f); }
}

// A button's role (DESIGN.md, Components). Set with setStyle; a button without
// one is drawn by its colours as before (an accent fill is primary).
enum class ButtonStyle { primary, secondary, quiet, tab, toggle, record };

inline void setStyle(juce::Button& button, ButtonStyle style, const juce::String& icon = {}, bool iconOnly = false)
{
    static const char* const names[] { "primary", "secondary", "quiet", "tab", "toggle", "record" };
    button.getProperties().set("style", names[(int)style]);
    if (icon.isNotEmpty()) button.getProperties().set("icon", icon);
    else button.getProperties().remove("icon");
    button.getProperties().set("iconOnly", iconOnly);
    button.setMouseCursor(juce::MouseCursor::PointingHandCursor);
}
}

// Line icons drawn in code (1.5 px strokes, round caps) in a square box.
namespace LyricIcons
{
inline void draw(juce::Graphics& g, const juce::String& name, juce::Rectangle<float> box, juce::Colour colour)
{
    const float s = juce::jmin(box.getWidth(), box.getHeight());
    const auto c = box.getCentre();
    const float u = s / 16.0f; // Drawn on a 16-unit grid.
    const auto at = [&](float x, float y) { return juce::Point<float>(c.x + (x - 8.0f) * u, c.y + (y - 8.0f) * u); };
    const juce::PathStrokeType stroke(1.5f * juce::jmax(0.8f, u), juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    juce::Path p;
    g.setColour(colour);
    if (name == "play")
    {
        p.addTriangle(at(5.0f, 3.5f), at(5.0f, 12.5f), at(12.5f, 8.0f));
        g.fillPath(p);
    }
    else if (name == "stepBack" || name == "stepForward")
    {
        // A frame back or on: a bar and a triangle.
        const bool on = name == "stepForward";
        const float bar = on ? 11.5f : 3.0f;
        g.fillRoundedRectangle(juce::Rectangle<float>(at(bar, 4.0f), at(bar + 1.6f, 12.0f)), 0.6f * u);
        if (on) p.addTriangle(at(4.0f, 4.0f), at(4.0f, 12.0f), at(10.5f, 8.0f));
        else p.addTriangle(at(12.0f, 4.0f), at(12.0f, 12.0f), at(5.5f, 8.0f));
        g.fillPath(p);
    }
    else if (name == "rewind" || name == "fastForward")
    {
        // Two triangles, pointing back or on.
        if (name == "fastForward")
        {
            p.addTriangle(at(2.5f, 4.0f), at(2.5f, 12.0f), at(8.0f, 8.0f));
            p.addTriangle(at(8.0f, 4.0f), at(8.0f, 12.0f), at(13.5f, 8.0f));
        }
        else
        {
            p.addTriangle(at(13.5f, 4.0f), at(13.5f, 12.0f), at(8.0f, 8.0f));
            p.addTriangle(at(8.0f, 4.0f), at(8.0f, 12.0f), at(2.5f, 8.0f));
        }
        g.fillPath(p);
    }
    else if (name == "pause")
    {
        g.fillRoundedRectangle(juce::Rectangle<float>(at(4.5f, 3.5f), at(7.0f, 12.5f)), 1.0f * u);
        g.fillRoundedRectangle(juce::Rectangle<float>(at(9.0f, 3.5f), at(11.5f, 12.5f)), 1.0f * u);
    }
    else if (name == "record")
    {
        g.fillEllipse(juce::Rectangle<float>(at(4.0f, 4.0f), at(12.0f, 12.0f)));
    }
    else if (name == "search")
    {
        p.addEllipse(juce::Rectangle<float>(at(3.0f, 3.0f), at(11.0f, 11.0f)));
        p.startNewSubPath(at(10.0f, 10.0f));
        p.lineTo(at(13.0f, 13.0f));
        g.strokePath(p, stroke);
    }
    else if (name == "plus" || name == "minus")
    {
        p.startNewSubPath(at(3.5f, 8.0f));
        p.lineTo(at(12.5f, 8.0f));
        if (name == "plus")
        {
            p.startNewSubPath(at(8.0f, 3.5f));
            p.lineTo(at(8.0f, 12.5f));
        }
        g.strokePath(p, stroke);
    }
    else if (name == "fit")
    {
        // |<-->|
        p.startNewSubPath(at(2.5f, 4.0f)); p.lineTo(at(2.5f, 12.0f));
        p.startNewSubPath(at(13.5f, 4.0f)); p.lineTo(at(13.5f, 12.0f));
        p.startNewSubPath(at(5.0f, 8.0f)); p.lineTo(at(11.0f, 8.0f));
        p.startNewSubPath(at(7.0f, 6.0f)); p.lineTo(at(5.0f, 8.0f)); p.lineTo(at(7.0f, 10.0f));
        p.startNewSubPath(at(9.0f, 6.0f)); p.lineTo(at(11.0f, 8.0f)); p.lineTo(at(9.0f, 10.0f));
        g.strokePath(p, stroke);
    }
    else if (name == "focus" || name == "unfocus")
    {
        // Four corners: pointing out (focus) or in (back).
        const bool out = name == "focus";
        for (const auto& [sx, sy] : { std::pair { -1.0f, -1.0f }, std::pair { 1.0f, -1.0f },
                                      std::pair { -1.0f, 1.0f }, std::pair { 1.0f, 1.0f } })
        {
            const float corner = out ? 5.5f : 2.0f;
            const float cx = 8.0f + sx * corner, cy = 8.0f + sy * corner;
            const float arm = 3.5f * (out ? -1.0f : 1.0f);
            p.startNewSubPath(at(cx, cy + sy * arm));
            p.lineTo(at(cx, cy));
            p.lineTo(at(cx + sx * arm, cy));
        }
        g.strokePath(p, stroke);
    }
    else if (name == "chevronDown" || name == "chevronUp")
    {
        const float d = name == "chevronDown" ? 1.0f : -1.0f;
        p.startNewSubPath(at(4.5f, 8.0f - 2.0f * d));
        p.lineTo(at(8.0f, 8.0f + 1.8f * d));
        p.lineTo(at(11.5f, 8.0f - 2.0f * d));
        g.strokePath(p, stroke);
    }
    else if (name == "chevronLeft" || name == "chevronRight")
    {
        const float d = name == "chevronRight" ? 1.0f : -1.0f;
        p.startNewSubPath(at(8.0f - 2.0f * d, 4.5f));
        p.lineTo(at(8.0f + 1.8f * d, 8.0f));
        p.lineTo(at(8.0f - 2.0f * d, 11.5f));
        g.strokePath(p, stroke);
    }
    else if (name == "more")
    {
        for (const float x : { 3.5f, 8.0f, 12.5f })
            g.fillEllipse(juce::Rectangle<float>(2.2f * u, 2.2f * u).withCentre(at(x, 8.0f)));
    }
    else if (name == "looks")
    {
        // Four tiles.
        for (const auto& [x, y] : { std::pair { 2.5f, 2.5f }, std::pair { 9.0f, 2.5f },
                                    std::pair { 2.5f, 9.0f }, std::pair { 9.0f, 9.0f } })
            p.addRoundedRectangle(juce::Rectangle<float>(at(x, y), at(x + 4.5f, y + 4.5f)), 1.2f * u);
        g.strokePath(p, stroke);
    }
    else if (name == "export")
    {
        // An arrow out of a tray.
        p.startNewSubPath(at(8.0f, 10.0f)); p.lineTo(at(8.0f, 2.5f));
        p.startNewSubPath(at(5.0f, 5.5f)); p.lineTo(at(8.0f, 2.5f)); p.lineTo(at(11.0f, 5.5f));
        p.startNewSubPath(at(3.0f, 9.0f)); p.lineTo(at(3.0f, 13.0f)); p.lineTo(at(13.0f, 13.0f)); p.lineTo(at(13.0f, 9.0f));
        g.strokePath(p, stroke);
    }
    else if (name == "project")
    {
        // A folder.
        p.startNewSubPath(at(2.5f, 12.5f));
        p.lineTo(at(2.5f, 4.0f)); p.lineTo(at(6.5f, 4.0f)); p.lineTo(at(8.0f, 5.5f)); p.lineTo(at(13.5f, 5.5f));
        p.lineTo(at(13.5f, 12.5f)); p.closeSubPath();
        g.strokePath(p, stroke);
    }
    else if (name == "split")
    {
        // Two words pulled apart.
        p.addRoundedRectangle(juce::Rectangle<float>(at(1.5f, 5.0f), at(6.5f, 11.0f)), 1.2f * u);
        p.addRoundedRectangle(juce::Rectangle<float>(at(9.5f, 5.0f), at(14.5f, 11.0f)), 1.2f * u);
        g.strokePath(p, stroke);
    }
    else if (name == "music")
    {
        p.startNewSubPath(at(6.5f, 11.5f)); p.lineTo(at(6.5f, 3.0f)); p.lineTo(at(13.0f, 2.0f)); p.lineTo(at(13.0f, 10.5f));
        g.strokePath(p, stroke);
        g.fillEllipse(juce::Rectangle<float>(4.6f * u, 3.6f * u).withCentre(at(4.6f, 11.8f)));
        g.fillEllipse(juce::Rectangle<float>(4.6f * u, 3.6f * u).withCentre(at(11.1f, 10.8f)));
    }
    else if (name == "info")
    {
        p.addEllipse(juce::Rectangle<float>(at(2.0f, 2.0f), at(14.0f, 14.0f)));
        p.startNewSubPath(at(8.0f, 7.5f)); p.lineTo(at(8.0f, 11.5f));
        g.strokePath(p, stroke);
        g.fillEllipse(juce::Rectangle<float>(1.9f * u, 1.9f * u).withCentre(at(8.0f, 5.0f)));
    }
    else if (name == "close")
    {
        p.startNewSubPath(at(4.0f, 4.0f)); p.lineTo(at(12.0f, 12.0f));
        p.startNewSubPath(at(12.0f, 4.0f)); p.lineTo(at(4.0f, 12.0f));
        g.strokePath(p, stroke);
    }
    else if (name == "frame")
    {
        p.addRoundedRectangle(juce::Rectangle<float>(at(2.0f, 4.0f), at(14.0f, 12.0f)), 1.5f * u);
        g.strokePath(p, stroke);
    }
    else if (name == "dice")
    {
        p.addRoundedRectangle(juce::Rectangle<float>(at(2.5f, 2.5f), at(13.5f, 13.5f)), 2.5f * u);
        g.strokePath(p, stroke);
        for (const auto& [x, y] : { std::pair { 5.5f, 5.5f }, std::pair { 10.5f, 10.5f }, std::pair { 8.0f, 8.0f } })
            g.fillEllipse(juce::Rectangle<float>(2.0f * u, 2.0f * u).withCentre(at(x, y)));
    }
    else if (name == "move")
    {
        // The move tool: a cross with an arrowhead at each end.
        p.startNewSubPath(at(8.0f, 1.5f)); p.lineTo(at(8.0f, 14.5f));
        p.startNewSubPath(at(1.5f, 8.0f)); p.lineTo(at(14.5f, 8.0f));
        g.strokePath(p, stroke);
        juce::Path heads;
        for (const auto& [x, y, dx, dy] : { std::tuple { 8.0f, 0.8f, 0.0f, 1.0f }, std::tuple { 8.0f, 15.2f, 0.0f, -1.0f },
                                             std::tuple { 0.8f, 8.0f, 1.0f, 0.0f }, std::tuple { 15.2f, 8.0f, -1.0f, 0.0f } })
            heads.addTriangle(at(x, y), at(x + dx * 3.2f - dy * 2.4f, y + dy * 3.2f - dx * 2.4f), at(x + dx * 3.2f + dy * 2.4f, y + dy * 3.2f + dx * 2.4f));
        g.fillPath(heads);
    }
    else if (name == "magnet")
    {
        // Snap to the beat: a horseshoe magnet, tilted, its poles (apart from
        // its body) up and to the right.
        const auto turn = juce::AffineTransform::rotation(juce::MathConstants<float>::pi * 0.25f, c.x, c.y);
        const auto centre = at(8.0f, 9.0f);
        p.startNewSubPath(at(3.6f, 4.4f));
        p.lineTo(at(3.6f, 9.0f));
        p.addCentredArc(centre.x, centre.y, 4.4f * u, 4.4f * u, 0.0f, juce::MathConstants<float>::pi * 1.5f,
                        juce::MathConstants<float>::pi * 0.5f, false);
        p.lineTo(at(12.4f, 4.4f));
        g.strokePath(p, juce::PathStrokeType(3.0f * juce::jmax(0.8f, u), juce::PathStrokeType::curved, juce::PathStrokeType::butt), turn);
        juce::Path poles;
        poles.addRectangle(juce::Rectangle<float>(at(2.1f, 0.8f), at(5.1f, 3.5f)));
        poles.addRectangle(juce::Rectangle<float>(at(10.9f, 0.8f), at(13.9f, 3.5f)));
        g.fillPath(poles, turn);
    }
    else if (name == "sparkle")
    {
        // Vary: a four-point star.
        p.startNewSubPath(at(8.0f, 2.0f));
        p.quadraticTo(at(8.6f, 7.4f), at(14.0f, 8.0f));
        p.quadraticTo(at(8.6f, 8.6f), at(8.0f, 14.0f));
        p.quadraticTo(at(7.4f, 8.6f), at(2.0f, 8.0f));
        p.quadraticTo(at(7.4f, 7.4f), at(8.0f, 2.0f));
        p.closeSubPath();
        g.fillPath(p);
    }
}
}

class LyricLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LyricLookAndFeel()
    {
       #if JUCE_WINDOWS
        // Opaque, and no drop-shadow windows (getMenuWindowFlags): on Windows a
        // translucent menu is a layered window with four blurred shadow windows
        // built on every open, which made menus open about half a second late.
        setColour(juce::PopupMenu::backgroundColourId, LyricTheme::elevated);
       #else
        setColour(juce::PopupMenu::backgroundColourId, LyricTheme::elevated.withAlpha(0.99f)); // Non-opaque: rounded corners.
       #endif
        setColour(juce::PopupMenu::textColourId, LyricTheme::text);
        setColour(juce::PopupMenu::headerTextColourId, LyricTheme::subtle);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, LyricTheme::accent.withAlpha(0.24f));
        setColour(juce::PopupMenu::highlightedTextColourId, LyricTheme::text);
        setColour(juce::AlertWindow::backgroundColourId, LyricTheme::panel);
        setColour(juce::AlertWindow::textColourId, LyricTheme::text);
        setColour(juce::AlertWindow::outlineColourId, LyricTheme::border);
        setColour(juce::TooltipWindow::backgroundColourId, LyricTheme::elevated);
        setColour(juce::TooltipWindow::textColourId, LyricTheme::text);
        setColour(juce::TooltipWindow::outlineColourId, LyricTheme::border);
        setColour(juce::ScrollBar::thumbColourId, LyricTheme::subtle.withAlpha(0.72f));
        setColour(juce::ScrollBar::trackColourId, juce::Colours::transparentBlack);
        setColour(juce::TextEditor::backgroundColourId, LyricTheme::raised);
        setColour(juce::TextEditor::textColourId, LyricTheme::text);
        setColour(juce::TextEditor::outlineColourId, LyricTheme::border);
        setColour(juce::TextEditor::focusedOutlineColourId, LyricTheme::accent);
        setColour(juce::TextEditor::highlightColourId, LyricTheme::accent.withAlpha(0.3f));
        setColour(juce::TextEditor::highlightedTextColourId, LyricTheme::text);
        setColour(juce::CaretComponent::caretColourId, LyricTheme::info);
        setColour(juce::ComboBox::backgroundColourId, LyricTheme::raised);
        setColour(juce::ComboBox::outlineColourId, LyricTheme::border);
        setColour(juce::ComboBox::textColourId, LyricTheme::text);
        setColour(juce::ComboBox::arrowColourId, LyricTheme::muted);
        setColour(juce::Slider::trackColourId, LyricTheme::accent);
        setColour(juce::Slider::thumbColourId, LyricTheme::text);
        setColour(juce::Slider::textBoxTextColourId, LyricTheme::text);
        setColour(juce::Slider::textBoxBackgroundColourId, LyricTheme::canvas);
        setColour(juce::Slider::textBoxOutlineColourId, LyricTheme::borderSoft);
        setColour(juce::Slider::textBoxHighlightColourId, LyricTheme::accent.withAlpha(0.3f));
        setColour(juce::Label::textColourId, LyricTheme::text);
        setColour(juce::ToggleButton::textColourId, LyricTheme::muted);
        setColour(juce::ToggleButton::tickColourId, LyricTheme::accent);
        setColour(juce::ToggleButton::tickDisabledColourId, LyricTheme::subtle);
        setColour(juce::TextButton::buttonColourId, LyricTheme::raised);
        setColour(juce::TextButton::buttonOnColourId, LyricTheme::elevated);
        setColour(juce::TextButton::textColourOffId, LyricTheme::text);
        setColour(juce::TextButton::textColourOnId, LyricTheme::text);
        setColour(juce::ProgressBar::backgroundColourId, LyricTheme::raised);
        setColour(juce::ProgressBar::foregroundColourId, LyricTheme::accent);
        setColour(juce::ResizableWindow::backgroundColourId, LyricTheme::canvas);
        setColour(juce::DocumentWindow::textColourId, LyricTheme::text);
        setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        setColour(juce::ListBox::textColourId, LyricTheme::text);
        setColour(juce::DirectoryContentsDisplayComponent::highlightColourId, LyricTheme::accent.withAlpha(0.24f));
        setColour(juce::DirectoryContentsDisplayComponent::textColourId, LyricTheme::text);
    }

    // --- Buttons -----------------------------------------------------------------------------

    static LyricTheme::ButtonStyle styleOf(const juce::Button& button, juce::Colour background)
    {
        using LyricTheme::ButtonStyle;
        const auto name = button.getProperties()["style"].toString();
        if (name == "primary") return ButtonStyle::primary;
        if (name == "quiet") return ButtonStyle::quiet;
        if (name == "tab") return ButtonStyle::tab;
        if (name == "toggle") return ButtonStyle::toggle;
        if (name == "record") return ButtonStyle::record;
        if (name == "secondary") return ButtonStyle::secondary;
        // Unstyled: by its colour, as the surfaces set them.
        if (background == LyricTheme::accent) return ButtonStyle::primary;
        if (background.getAlpha() == 0) return ButtonStyle::quiet;
        return ButtonStyle::secondary;
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& background,
                              bool highlighted, bool down) override
    {
        using LyricTheme::ButtonStyle;
        const auto style = styleOf(button, button.findColour(juce::TextButton::buttonColourId));
        const bool on = button.getToggleState();
        const bool enabled = button.isEnabled();
        auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        const auto radius = juce::jmin(7.0f, bounds.getHeight() * 0.26f);
        const auto fill = [&](juce::Colour colour)
        {
            if (!enabled) colour = colour.withMultipliedAlpha(0.45f);
            else if (down) colour = colour.darker(0.12f);
            g.setColour(colour);
            g.fillRoundedRectangle(bounds, radius);
        };
        const auto outline = [&](juce::Colour colour)
        {
            g.setColour(enabled ? colour : colour.withMultipliedAlpha(0.5f));
            g.drawRoundedRectangle(bounds, radius, 1.0f);
        };

        switch (style)
        {
            case ButtonStyle::primary:
                if (!enabled) { fill(LyricTheme::raised); outline(LyricTheme::border); break; }
                fill(highlighted ? LyricTheme::accent.brighter(0.12f) : LyricTheme::accent);
                break;
            case ButtonStyle::quiet:
                if (highlighted || down) fill(down ? LyricTheme::elevated : LyricTheme::raised);
                break;
            case ButtonStyle::tab:
                if (on) { fill(LyricTheme::elevated); outline(LyricTheme::border); }
                else if (highlighted) fill(LyricTheme::raised);
                break;
            case ButtonStyle::toggle:
                if (on)
                {
                    // On: an accent tint with the accent outline.
                    fill(LyricTheme::raised.overlaidWith(LyricTheme::accent.withAlpha(highlighted ? 0.26f : 0.18f)));
                    outline(LyricTheme::accent.withAlpha(0.8f));
                }
                else
                {
                    fill(highlighted ? LyricTheme::elevated : LyricTheme::raised);
                    outline(highlighted ? LyricTheme::borderStrong : LyricTheme::border);
                }
                break;
            case ButtonStyle::record:
                if (on) fill(highlighted ? LyricTheme::record.brighter(0.1f) : LyricTheme::record);
                else
                {
                    fill(highlighted ? LyricTheme::elevated : LyricTheme::raised);
                    outline(highlighted ? LyricTheme::borderStrong : LyricTheme::border);
                }
                break;
            case ButtonStyle::secondary:
            default:
            {
                // The colour a surface gave it (a blend tint on the snapshot
                // chips), lightened when hovered.
                const auto base = background.getAlpha() == 0 ? LyricTheme::raised : background;
                fill(highlighted ? base.brighter(0.08f) : base);
                outline(highlighted ? LyricTheme::borderStrong : LyricTheme::border);
                break;
            }
        }
        // (No focus ring: buttons do not keep the keyboard focus. The editor
        // takes it back after a click, so Return never presses one again.)
    }

    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override
    {
        return juce::Font(LyricTheme::Type::button().withHeight(juce::jmin(12.5f, (float)buttonHeight * 0.44f)));
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool highlighted, bool down) override
    {
        using LyricTheme::ButtonStyle;
        juce::ignoreUnused(down);
        const auto style = styleOf(button, button.findColour(juce::TextButton::buttonColourId));
        const bool styled = button.getProperties().contains("style");
        const bool on = button.getToggleState();
        juce::Colour colour;
        switch (style)
        {
            case ButtonStyle::primary: colour = button.isEnabled() ? LyricTheme::onAccent : LyricTheme::subtle; break;
            case ButtonStyle::quiet: colour = highlighted ? LyricTheme::text : LyricTheme::muted; break;
            case ButtonStyle::tab: colour = on || highlighted ? LyricTheme::text : LyricTheme::muted; break;
            case ButtonStyle::toggle: colour = on ? LyricTheme::accent : highlighted ? LyricTheme::text : LyricTheme::muted; break;
            case ButtonStyle::record: colour = on ? juce::Colours::white : LyricTheme::text; break;
            case ButtonStyle::secondary:
            default: colour = LyricTheme::text; break;
        }
        // An unstyled button keeps the text colour its surface gave it.
        if (!styled && style != ButtonStyle::primary)
            colour = button.findColour(on ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
        if (!button.isEnabled()) colour = colour.withMultipliedAlpha(0.5f);

        const auto font = getTextButtonFont(button, button.getHeight());
        g.setFont(font);
        auto area = button.getLocalBounds().reduced(juce::jmin(10, button.getWidth() / 6), 0);
        const auto icon = button.getProperties()["icon"].toString();
        const bool iconOnly = (bool)button.getProperties()["iconOnly"];
        const float iconSize = juce::jmin(16.0f, (float)button.getHeight() * 0.56f);
        auto iconColour = colour;
        if (style == ButtonStyle::record && !on) iconColour = LyricTheme::record;
        // A neutral button whose icon carries the accent (Play).
        if ((bool)button.getProperties()["accentIcon"] && button.isEnabled()) iconColour = LyricTheme::accent;
        if (icon.isNotEmpty() && iconOnly)
        {
            LyricIcons::draw(g, icon, button.getLocalBounds().toFloat().withSizeKeepingCentre(iconSize, iconSize), iconColour);
            return;
        }
        if (icon.isNotEmpty())
        {
            // Icon and text, centred together.
            const int textWidth = juce::GlyphArrangement::getStringWidthInt(font, button.getButtonText());
            const int total = juce::jmin(area.getWidth(), (int)iconSize + 7 + textWidth);
            auto content = area.withSizeKeepingCentre(total, area.getHeight());
            LyricIcons::draw(g, icon, content.removeFromLeft((int)iconSize).toFloat().withSizeKeepingCentre(iconSize, iconSize), iconColour);
            content.removeFromLeft(7);
            g.setColour(colour);
            g.drawFittedText(button.getButtonText(), content, juce::Justification::centredLeft, 1, 0.85f);
            return;
        }
        g.setColour(colour);
        g.drawFittedText(button.getButtonText(), area, juce::Justification::centred, 1, 0.85f);
    }

    // Checkboxes are switches: a pill, the accent when on.
    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool down) override
    {
        juce::ignoreUnused(down);
        const bool on = button.getToggleState();
        const float alpha = button.isEnabled() ? 1.0f : 0.45f;
        const auto bounds = button.getLocalBounds().toFloat();
        const auto track = juce::Rectangle<float>(bounds.getX() + 1.0f, bounds.getCentreY() - 8.0f, 28.0f, 16.0f);
        g.setColour((on ? LyricTheme::accent : (highlighted ? LyricTheme::borderStrong : LyricTheme::border)).withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(track, 8.0f);
        const auto knob = juce::Rectangle<float>(12.0f, 12.0f).withCentre({ on ? track.getRight() - 8.0f : track.getX() + 8.0f, track.getCentreY() });
        g.setColour((on ? LyricTheme::onAccent : LyricTheme::text).withMultipliedAlpha(alpha));
        g.fillEllipse(knob);
        if (button.getButtonText().isNotEmpty())
        {
            g.setColour(button.findColour(juce::ToggleButton::textColourId).withMultipliedAlpha(alpha));
            g.setFont(LyricTheme::Type::label());
            g.drawFittedText(button.getButtonText(), button.getLocalBounds().withTrimmedLeft(38), juce::Justification::centredLeft, 1);
        }
    }

    // --- Menus ---------------------------------------------------------------------------------

    juce::Font getComboBoxFont(juce::ComboBox&) override { return juce::Font(LyricTheme::Type::body().withHeight(12.0f)); }
    juce::Font getPopupMenuFont() override { return juce::Font(LyricTheme::Type::body()); }

    // Menus float over the editor as their own windows, so they carry the
    // same surfaces and accent as the window.
    int getPopupMenuBorderSize() override { return 6; }

   #if JUCE_WINDOWS
    int getMenuWindowFlags() override { return 0; }
   #endif

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override
    {
        auto bounds = juce::Rectangle<float>(0.0f, 0.0f, (float)width, (float)height);
       #if JUCE_WINDOWS
        // An opaque window: every pixel is painted, corners included.
        g.fillAll(LyricTheme::elevated);
        g.setColour(LyricTheme::borderStrong);
        g.drawRect(bounds, 1.0f);
       #else
        g.setColour(LyricTheme::elevated);
        g.fillRoundedRectangle(bounds, 10.0f);
        g.setColour(LyricTheme::borderStrong.withAlpha(0.9f));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 10.0f, 1.0f);
       #endif
    }

    void getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator, int,
                                   int& idealWidth, int& idealHeight) override
    {
        if (isSeparator) { idealWidth = 40; idealHeight = 11; return; }
        idealHeight = 28;
        // Measured once per text: a long list (the looks) is sized again on every open.
        if (const auto known = popupTextWidths.find(text); known != popupTextWidths.end())
        {
            idealWidth = known->second;
            return;
        }
        idealWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(getPopupMenuFont(), text)) + 62;
        if (popupTextWidths.size() < 2000) popupTextWidths.emplace(text, idealWidth);
    }

    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                           bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                           bool hasSubMenu, const juce::String& text, const juce::String& shortcutKeyText,
                           const juce::Drawable* icon, const juce::Colour* textColour) override
    {
        juce::ignoreUnused(icon);
        if (isSeparator)
        {
            g.setColour(LyricTheme::border);
            g.fillRect(area.reduced(12, 0).withSizeKeepingCentre(area.getWidth() - 24, 1));
            return;
        }
        auto row = area.toFloat().reduced(2.0f, 1.0f);
        if (isHighlighted && isActive)
        {
            g.setColour(LyricTheme::accent.withAlpha(0.24f));
            g.fillRoundedRectangle(row, 6.0f);
        }
        auto content = area.reduced(12, 0);
        auto mark = content.removeFromLeft(16).toFloat();
        if (isTicked)
        {
            juce::Path check;
            const auto c = mark.getCentre();
            check.startNewSubPath(c.x - 4.0f, c.y);
            check.lineTo(c.x - 1.2f, c.y + 3.0f);
            check.lineTo(c.x + 4.0f, c.y - 3.5f);
            g.setColour(LyricTheme::accent);
            g.strokePath(check, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        content.removeFromLeft(6);
        if (hasSubMenu)
            LyricIcons::draw(g, "chevronRight", content.removeFromRight(14).toFloat().withSizeKeepingCentre(12.0f, 12.0f),
                             isHighlighted ? LyricTheme::text : LyricTheme::subtle);
        auto colour = textColour != nullptr ? *textColour : LyricTheme::text;
        if (!isActive) colour = LyricTheme::subtle;
        g.setColour(colour);
        g.setFont(getPopupMenuFont());
        g.drawFittedText(text, content, juce::Justification::centredLeft, 1);
        if (shortcutKeyText.isNotEmpty())
        {
            g.setColour(LyricTheme::subtle);
            g.drawText(shortcutKeyText, content, juce::Justification::centredRight, true);
        }
    }

    void drawPopupMenuSectionHeaderWithOptions(juce::Graphics& g, const juce::Rectangle<int>& area,
                                               const juce::String& sectionName, const juce::PopupMenu::Options&) override
    {
        g.setColour(LyricTheme::subtle);
        g.setFont(LyricTheme::Type::overline());
        g.drawFittedText(sectionName.toUpperCase(), area.reduced(14, 0).withTrimmedTop(4), juce::Justification::centredLeft, 1);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool isDown,
                      int buttonX, int buttonY, int buttonW, int buttonH,
                      juce::ComboBox& box) override
    {
        juce::ignoreUnused(buttonX, buttonY, buttonW, buttonH);
        auto bounds = juce::Rectangle<float>(0.5f, 0.5f, (float)width - 1.0f, (float)height - 1.0f);
        const bool hot = box.isMouseOver(true) && box.isEnabled();
        const auto background = box.findColour(juce::ComboBox::backgroundColourId);
        g.setColour(box.isEnabled() ? (hot ? background.brighter(0.06f) : background) : background.withMultipliedAlpha(0.45f));
        g.fillRoundedRectangle(bounds, 7.0f);
        g.setColour((isDown || box.hasKeyboardFocus(true) ? LyricTheme::accent
                     : hot ? LyricTheme::borderStrong : box.findColour(juce::ComboBox::outlineColourId))
                        .withMultipliedAlpha(box.isEnabled() ? 1.0f : 0.45f));
        g.drawRoundedRectangle(bounds, 7.0f, 1.0f);
        LyricIcons::draw(g, "chevronDown", juce::Rectangle<float>((float)width - 23.0f, (float)height * 0.5f - 6.0f, 12.0f, 12.0f),
                         box.findColour(juce::ComboBox::arrowColourId).withMultipliedAlpha(box.isEnabled() ? 1.0f : 0.4f));
    }

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override
    {
        box.setWantsKeyboardFocus(false); // The arrow keys stay the timeline's (a dropdown never takes them).
        label.setBounds(11, 1, box.getWidth() - 34, box.getHeight() - 2);
        label.setFont(getComboBoxFont(box));
    }

    // --- Fields ----------------------------------------------------------------------------------

    void fillTextEditorBackground(juce::Graphics& g, int width, int height,
                                   juce::TextEditor& editor) override
    {
        g.setColour(editor.findColour(juce::TextEditor::backgroundColourId));
        g.fillRoundedRectangle(0.5f, 0.5f, (float)width - 1.0f, (float)height - 1.0f, 7.0f);
    }

    void drawTextEditorOutline(juce::Graphics& g, int width, int height,
                                juce::TextEditor& editor) override
    {
        if (!editor.isEnabled()) return;
        const bool focused = editor.hasKeyboardFocus(true) && !editor.isReadOnly();
        g.setColour(editor.findColour(focused ? juce::TextEditor::focusedOutlineColourId : juce::TextEditor::outlineColourId));
        g.drawRoundedRectangle(0.5f, 0.5f, (float)width - 1.0f, (float)height - 1.0f, 7.0f, focused ? 1.3f : 1.0f);
    }

    juce::Label* createSliderTextBox(juce::Slider& slider) override
    {
        class SliderLabel final : public LyricEditableLabel
        {
        public:
            void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override {}
            std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
            {
                return createIgnoredAccessibilityHandler(*this);
            }
        };
        auto defaults = std::unique_ptr<juce::Label>(LookAndFeel_V4::createSliderTextBox(slider));
        auto* label = new SliderLabel();
        defaults->copyAllExplicitColoursTo(*label);
        label->setKeyboardType(juce::TextInputTarget::decimalKeyboard);
        label->setFont(LyricTheme::Type::label());
        label->setJustificationType(juce::Justification::centred);
        return label;
    }

    // A label with a background or an outline (a slider's value box) is a rounded field.
    void drawLabel(juce::Graphics& g, juce::Label& label) override
    {
        const auto background = label.findColour(juce::Label::backgroundColourId);
        const auto outlineColour = label.findColour(juce::Label::outlineColourId);
        const auto bounds = label.getLocalBounds().toFloat().reduced(0.5f);
        if (!background.isTransparent())
        {
            g.setColour(background);
            g.fillRoundedRectangle(bounds, 6.0f);
        }
        if (!label.isBeingEdited())
        {
            const float alpha = label.isEnabled() ? 1.0f : 0.5f;
            g.setColour(label.findColour(juce::Label::textColourId).withMultipliedAlpha(alpha));
            const auto font = getLabelFont(label);
            g.setFont(font);
            const auto area = getLabelBorderSize(label).subtractedFrom(label.getLocalBounds());
            g.drawFittedText(label.getText(), area, label.getJustificationType(),
                             juce::jmax(1, (int)((float)area.getHeight() / font.getHeight())),
                             label.getMinimumHorizontalScale());
        }
        if (!outlineColour.isTransparent())
        {
            g.setColour(label.isBeingEdited() ? LyricTheme::accent : outlineColour);
            g.drawRoundedRectangle(bounds, 6.0f, 1.0f);
        }
    }

    // --- Sliders ---------------------------------------------------------------------------------

    // No slider takes the scroll wheel or a trackpad's scroll: scrolling
    // over one scrolls what it is in (laid out here, so every slider is).
    // Nor the arrow keys: they never change a value, Left and Right always
    // move the playhead (a slider never has the keyboard's focus).
    juce::Slider::SliderLayout getSliderLayout(juce::Slider& slider) override
    {
        slider.setScrollWheelEnabled(false);
        slider.setWantsKeyboardFocus(false);
        return LookAndFeel_V4::getSliderLayout(slider);
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float minSliderPos, float maxSliderPos,
                          juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearHorizontal)
        {
            LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos,
                                             minSliderPos, maxSliderPos, style, slider);
            return;
        }

        const float centreY = (float)y + (float)height * 0.5f;
        auto track = juce::Rectangle<float>((float)x, centreY - 1.5f, (float)width, 3.0f);
        const float enabledAlpha = slider.isEnabled() ? 1.0f : 0.35f;
        const auto empty = LyricTheme::border.withMultipliedAlpha(enabledAlpha);
        const auto filled = slider.findColour(juce::Slider::trackColourId).withMultipliedAlpha(enabledAlpha);
        if ((bool)slider.getProperties().getWithDefault("hueTrack", false))
        {
            juce::ColourGradient rainbow(juce::Colour::fromHSV(0.0f, 0.65f, 0.85f, enabledAlpha),
                track.getX(), centreY, juce::Colour::fromHSV(1.0f, 0.65f, 0.85f, enabledAlpha),
                track.getRight(), centreY, false);
            for (int stop = 1; stop < 6; ++stop)
                rainbow.addColour(stop / 6.0, juce::Colour::fromHSV(stop / 6.0f, 0.65f, 0.85f, enabledAlpha));
            g.setGradientFill(rainbow);
            g.fillRoundedRectangle(track, 1.5f);
        }
        else if ((bool)slider.getProperties().getWithDefault("bipolar", false))
        {
            // A control whose middle is "as set" (-100% to +100%): filled
            // from the middle to the thumb, with a tick at the middle.
            g.setColour(empty);
            g.fillRoundedRectangle(track, 1.5f);
            const float middle = track.getCentreX();
            const float thumb = juce::jlimit(track.getX(), track.getRight(), sliderPos);
            g.setColour(filled);
            g.fillRoundedRectangle(track.withLeft(juce::jmin(middle, thumb)).withRight(juce::jmax(middle, thumb)), 1.5f);
            g.setColour(LyricTheme::muted.withMultipliedAlpha(enabledAlpha));
            g.fillRoundedRectangle(juce::Rectangle<float>(1.5f, 8.0f).withCentre({ middle, centreY }), 0.75f);
        }
        else
        {
            g.setColour(empty);
            g.fillRoundedRectangle(track, 1.5f);
            g.setColour(filled);
            g.fillRoundedRectangle(track.withRight(juce::jlimit(track.getX(), track.getRight(), sliderPos)), 1.5f);
        }

        const bool hot = slider.isMouseOverOrDragging() && slider.isEnabled();
        if (hot)
        {
            g.setColour(filled.withAlpha(0.18f));
            g.fillEllipse(juce::Rectangle<float>(22.0f, 22.0f).withCentre({ sliderPos, centreY }));
        }
        const auto thumb = juce::Rectangle<float>(12.0f, 12.0f).withCentre({ sliderPos, centreY });
        g.setColour(LyricTheme::canvas.withMultipliedAlpha(enabledAlpha));
        g.fillEllipse(thumb.expanded(1.5f));
        g.setColour(slider.findColour(juce::Slider::thumbColourId).withMultipliedAlpha(enabledAlpha));
        g.fillEllipse(thumb);
    }

    // --- Other surfaces -------------------------------------------------------------------------

    void drawProgressBar(juce::Graphics& g, juce::ProgressBar& bar,
                         int width, int height, double progress,
                         const juce::String& textToShow) override
    {
        auto bounds = juce::Rectangle<float>(0.0f, 0.0f, (float)width, (float)height).reduced(0.5f);
        const float radius = juce::jmin(4.0f, bounds.getHeight() * 0.5f);
        g.setColour(bar.findColour(juce::ProgressBar::backgroundColourId));
        g.fillRoundedRectangle(bounds, radius);

        g.setColour(bar.findColour(juce::ProgressBar::foregroundColourId));
        if (progress >= 0.0)
            g.fillRoundedRectangle(bounds.withWidth(bounds.getWidth() * juce::jlimit(0.0f, 1.0f, (float)progress)), radius);
        else
            // Unknown duration is a stationary marker, never a time-driven sweep.
            g.fillRoundedRectangle(bounds.withWidth(bounds.getWidth() * 0.25f), radius);

        if (textToShow.isNotEmpty())
        {
            g.setColour(LyricTheme::text);
            g.setFont(LyricTheme::Type::overline());
            g.drawText(textToShow, 0, 0, width, height, juce::Justification::centred, false);
        }
    }

    void drawScrollbar(juce::Graphics& g, juce::ScrollBar& bar,
                       int x, int y, int width, int height,
                       bool isVertical, int thumbStart, int thumbSize,
                       bool isMouseOver, bool isMouseDown) override
    {
        juce::ignoreUnused(bar);
        auto thumb = isVertical
            ? juce::Rectangle<float>((float)x + width * 0.3f, (float)thumbStart,
                                     width * 0.4f, (float)thumbSize)
            : juce::Rectangle<float>((float)thumbStart, (float)y + height * 0.3f,
                                     (float)thumbSize, height * 0.4f);
        g.setColour(LyricTheme::subtle.withAlpha(isMouseDown ? 0.9f : isMouseOver ? 0.7f : 0.42f));
        g.fillRoundedRectangle(thumb, juce::jmin(3.0f, isVertical ? thumb.getWidth() : thumb.getHeight()));
    }

    void drawCallOutBoxBackground(juce::CallOutBox& box, juce::Graphics& g, const juce::Path& path, juce::Image& cache) override
    {
        juce::ignoreUnused(box, cache);
        g.setColour(LyricTheme::elevated);
        g.fillPath(path);
        g.setColour(LyricTheme::borderStrong);
        g.strokePath(path, juce::PathStrokeType(1.0f));
    }

    int getCallOutBoxBorderSize(const juce::CallOutBox&) override { return 16; }
    float getCallOutBoxCornerSize(const juce::CallOutBox&) override { return 10.0f; }

    // The app's menu bar inside the window (Windows; the Mac's is the system's).
    void drawMenuBarBackground(juce::Graphics& g, int width, int height, bool, juce::MenuBarComponent&) override
    {
        g.fillAll(LyricTheme::panel);
        g.setColour(LyricTheme::borderSoft);
        g.drawHorizontalLine(height - 1, 0.0f, (float)width);
    }

    void drawMenuBarItem(juce::Graphics& g, int width, int height, int itemIndex, const juce::String& itemText,
                         bool isMouseOverItem, bool isMenuOpen, bool isMouseOverBar, juce::MenuBarComponent& bar) override
    {
        juce::ignoreUnused(itemIndex, isMouseOverBar);
        const bool hot = isMenuOpen || isMouseOverItem;
        if (hot)
        {
            g.setColour(isMenuOpen ? LyricTheme::elevated : LyricTheme::raised);
            g.fillRoundedRectangle(juce::Rectangle<float>(0.0f, 0.0f, (float)width, (float)height).reduced(2.0f, 3.0f), 5.0f);
        }
        g.setColour(hot ? LyricTheme::text : LyricTheme::muted);
        g.setFont(getMenuBarFont(bar, itemIndex, itemText));
        g.drawFittedText(itemText, 0, 0, width, height, juce::Justification::centred, 1);
    }

    juce::Font getMenuBarFont(juce::MenuBarComponent&, int, const juce::String&) override { return juce::Font(LyricTheme::ui(12.5f)); }

    juce::Font getAlertWindowTitleFont() override { return juce::Font(LyricTheme::ui(15.0f, true)); }
    juce::Font getAlertWindowMessageFont() override { return juce::Font(LyricTheme::ui(13.0f)); }
    juce::Font getAlertWindowFont() override { return juce::Font(LyricTheme::ui(12.5f)); }
    juce::Font getLabelFont(juce::Label& label) override { return label.getFont(); }

    void drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height) override
    {
        const auto bounds = juce::Rectangle<float>(0.0f, 0.0f, (float)width, (float)height);
        g.setColour(LyricTheme::elevated);
        g.fillRoundedRectangle(bounds, 6.0f);
        g.setColour(LyricTheme::borderStrong);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, 1.0f);
        g.setColour(LyricTheme::text);
        g.setFont(LyricTheme::Type::label());
        g.drawFittedText(text, juce::Rectangle<int>(width, height).reduced(9, 5), juce::Justification::centredLeft, 4);
    }

private:
    std::map<juce::String, int> popupTextWidths; // Popup item text -> its ideal width.
};
