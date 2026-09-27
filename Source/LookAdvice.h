#pragma once

#include "LookControls.h"
#include "MaterialPalette.h"
#include <functional>
#include <vector>

// What the look stack tells people about their look: why a control has no
// visible effect (and the one-click fix), how a page combines with the other
// stages, what "without this" looks like (before/after and solo), and the
// ranges that randomise uses. Plain rules over control values, so the Design
// panel, the preview overrides and the tests all agree.
namespace LookAdvice
{
using ValueOf = std::function<float(const juce::String&)>;

inline ValueOf valuesOf(const LookParams& look)
{
    return [&look](const juce::String& id)
    {
        const auto* control = findControl(id);
        return control != nullptr ? control->get(look) : 0.0f;
    };
}

inline juce::StringArray activeIdsOf(const LookPageInfo& page)
{
    auto ids = juce::StringArray::fromTokens(page.activeIds, ",", "");
    ids.removeEmptyStrings();
    return ids;
}

// An effect page is on when any of its amounts is above zero.
inline bool pageOn(const LookPageInfo& page, const ValueOf& value)
{
    for (const auto& id : activeIdsOf(page))
        if (std::abs(value(id)) > 0.005f) return true;
    return false;
}

inline bool pageBypassed(const LookPageInfo& page, const ValueOf& value)
{
    return page.bypassId != nullptr && value(page.bypassId) >= 0.5f;
}

// The amount that turns an effect page on from its page (for one-click fixes).
inline std::pair<juce::String, float> pageSwitch(const LookPageInfo& page)
{
    const auto ids = activeIdsOf(page);
    if (ids.isEmpty()) return {};
    const auto& id = ids[0];
    if (id == "ran_chaos") return { id, 0.8f };
    if (id == "scanlines") return { id, 0.4f };
    if (id.endsWith("_target")) return {};
    if (id == "sc_amount" || id == "wf_amount" || id == "lu_amount" || id == "prism_amount" || id == "vm_amount"
        || id == "vu_amount" || id == "sp_amount" || id == "st_amount") return { id, 0.7f };
    return { id, 1.0f };
}

struct Hint
{
    juce::String text;      // Empty: the control has a visible effect.
    juce::String fixId;     // Control the fix sets ("" = no one-click fix).
    float fixValue = 0.0f;
    juce::String fixLabel;  // What clicking the hint does.
    bool isEmpty() const { return text.isEmpty(); }
};

// Why a control currently has no visible effect. `scriptHasMarks` says
// whether any script word is marked (for the emphasis controls).
inline Hint whyInactive(const LookControl& control, const ValueOf& value, bool scriptHasMarks = true)
{
    const juce::String id = control.id;
    const auto& page = pageInfo(control.page);
    if (control.hidden) return {};

    // Effect pages: the effect itself must be on and not bypassed.
    if (page.bypassId != nullptr)
    {
        if (pageBypassed(page, value))
            return { juce::String(page.name) + " is bypassed", page.bypassId, 0.0f, "Turn it back on" };
        const auto ids = activeIdsOf(page);
        const bool isSwitch = ids.contains(id);
        if (!isSwitch && !pageOn(page, value) && control.page != LookPage::beat)
        {
            const auto [switchId, switchValue] = pageSwitch(page);
            return { "Turn on " + juce::String(page.name) + " first", switchId, switchValue, "Turn it on" };
        }
    }

    struct Need { const char* id; const char* needs; float fix; const char* text; };
    static constexpr Need needs[] {
        { "text_hue", "text_saturation", 0.6f, "Needs Saturation" },
        { "background_hue", "background_saturation", 0.5f, "Needs background Saturation" },
        { "background_saturation", "background_value", 0.35f, "Needs background Value (black has no colour)" },
        { "light_leak_hue", "light_leak", 0.4f, "Needs Light leak" },
        { "static_brightness", "crt_static", 0.3f, "Needs Static" },
        { "shadow_offset_x", "shadow_brightness", 0.5f, "Needs Shadow" },
        { "shadow_offset_y", "shadow_brightness", 0.5f, "Needs Shadow" },
        { "shadow_blur", "shadow_brightness", 0.5f, "Needs Shadow" },
        { "prism_angle", "prism_amount", 0.3f, "Needs Split" },
        { "echo_spread", "echo_amount", 0.3f, "Needs Echo" },
        { "gradient_hue", "gradient_amount", 0.5f, "Needs Gradient" },
        { "gradient_angle", "gradient_amount", 0.5f, "Needs Gradient" },
        { "sc_hue", "sc_colour", 0.7f, "Needs Colour" },
        { "lu_hue", "lu_colour", 0.7f, "Needs Colour" },
        { "vu_hue", "vu_colour", 0.7f, "Needs Colour" },
        { "sp_hue", "sp_colour", 0.7f, "Needs Colour" },
        { "st_hue", "st_colour", 0.7f, "Needs Colour" },
        { "liv_hue", "liv_colour", 0.7f, "Needs Vine colour" },
        { "bass_sens", "sensitivity", 1.0f, "Needs Intensity" },
        { "mid_sens", "sensitivity", 1.0f, "Needs Intensity" },
        { "treble_sens", "sensitivity", 1.0f, "Needs Intensity" },
    };
    for (const auto& need : needs)
        if (id == need.id && std::abs(value(need.needs)) < 0.005f)
            return { need.text, need.needs, need.fix, "Turn it on" };

    if (id == "bg_rotation" || id == "bg_scale" || id == "bg_blur")
        if (value("shadow_brightness") < 0.01f && value("light_leak") < 0.001f)
            return { "Moves the shadow and light leak: turn one on", "light_leak", 0.4f, "Add a light leak" };
    if (id == "rep_wear" && value("rep_direction") >= 0.0f)
        return { "Only when Direction is negative", "rep_direction", -1.0f, "Make repeats degrade" };
    if ((id == "rep_size" || id == "rep_glow" || id == "rep_tremor") && value("rep_direction") <= 0.0f)
        return { "Only when Direction is positive", "rep_direction", 1.0f, "Make repeats intensify" };
    // Level meter settings that belong to one style.
    if ((id == "vm_top_hue" || id == "vm_bottom_hue") && std::lround(value("vm_style")) != 1)
        return { "Only for the Gradient style", "vm_style", 1.0f, "Use Gradient" };
    if (id == "vm_hologram" && std::lround(value("vm_style")) != 2)
        return { "Only for the Background style", "vm_style", 2.0f, "Use Background" };
    if ((id == "emph_size" || id == "emph_bright") && !scriptHasMarks)
        return { "Mark words in the script (right-click a line)", {}, 0.0f, {} };
    if (id == "ink_stain" && value("cut_amount") >= 1.0f && value("ink_amount") > 0.0f)
        return { "Mostly hidden under 100% Cut-Paper", {}, 0.0f, {} };
    if (id == "text_brightness" && value("opacity") < 0.01f)
        return { "Opacity is 0: the lyric is invisible", "opacity", 1.0f, "Restore Opacity" };
    if (control.page == LookPage::beat && id.startsWith("beat") && id.length() > 5
        && juce::CharacterFunctions::isDigit(id[4]) && !id.endsWith("_target"))
    {
        const auto slot = "beat" + juce::String::charToString(id[4]);
        if (value(slot + "_target") < 0.5f)
            return { "Choose a Target for this pulse first", {}, 0.0f, {} };
        // Following a band level has no tempo grid.
        const bool gridControl = id.endsWith("_rate") || id.endsWith("_triplet") || id.endsWith("_attack")
                              || id.endsWith("_curve") || id.endsWith("_offset");
        if (gridControl && value(slot + "_source") >= 0.5f)
            return { "Only for pulses on the beat (this one follows a level)", slot + "_source", 0.0f, "Pulse on the beat" };
    }
    return {};
}

// Contrast of the lyric against the background (luminance ratio), as set
// and as shown (after the readability guard).
struct Contrast
{
    float asSet = 1.0f, shown = 1.0f;
    bool adjusted() const { return std::abs(asSet - shown) > 0.05f; }
};

inline Contrast contrastOf(const ValueOf& value)
{
    const auto luma = [](const MaterialColour& c)
    {
        const auto linear = [](float v) { return std::pow(juce::jlimit(0.0f, 1.0f, v), 2.2f); };
        return linear(c[0]) * 0.2126f + linear(c[1]) * 0.7152f + linear(c[2]) * 0.0722f;
    };
    const auto ratio = [&](const MaterialPalette& p)
    {
        const float a = luma(p.foreground), b = luma(p.background);
        return (juce::jmax(a, b) + 0.05f) / (juce::jmin(a, b) + 0.05f);
    };
    CreativeEffects e;
    e.foregroundValue = value("foreground_value");
    e.backgroundHue = value("background_hue");
    e.backgroundSaturation = value("background_saturation");
    e.backgroundValue = value("background_value");
    e.contrastGuard = 0.0f;
    Contrast result;
    result.asSet = ratio(MaterialPalette(value("text_hue"), value("text_saturation"), e));
    e.contrastGuard = value("contrast_guard");
    result.shown = ratio(MaterialPalette(value("text_hue"), value("text_saturation"), e));
    return result;
}

// A short note on how a page combines with the rest of the look right now
// (empty when there is nothing special to say).
inline juce::String interactionBadge(LookPage page, const ValueOf& value)
{
    const bool ink = value("ink_amount") > 0.0f && value("byp_ink") < 0.5f;
    const bool paper = value("cut_amount") > 0.0f && value("byp_cut") < 0.5f;
    const bool material = ink || paper;
    const bool lightPaper = value("background_value") > 0.5f;
    switch (page)
    {
        case LookPage::light:
            if (value("glow") <= 0.01f) return {};
            if (paper && lightPaper) return "On light paper, glow lifts the cutouts";
            if (ink) return "Glow is a pigment halo on Watercolor";
            return {};
        case LookPage::crt:
            return material && pageOn(pageInfo(page), value) ? "Also textures the paint and paper" : juce::String();
        case LookPage::watercolor:
            return ink && paper ? "Painted under the paper cutouts" : juce::String();
        case LookPage::living:
            return value("liv_amount") > 0.0f && material ? (paper ? "Grows as card on the paper" : "Grows in paint")
                                                           : juce::String();
        case LookPage::audioViz:
        case LookPage::levelMeters:
        case LookPage::vuMeter:
        case LookPage::loudnessDial:
        case LookPage::spectrum:
        case LookPage::stereometer:
            return pageOn(pageInfo(page), value) && material ? (paper ? "Laid as card behind the words" : "Painted behind the words")
                                                               : juce::String();
        case LookPage::prism:
            return pageOn(pageInfo(page), value) && material ? "Prints off-register on the material" : juce::String();
        case LookPage::colour:
            return value("contrast_guard") >= 0.5f && contrastOf(value).adjusted() ? "Lyric adjusted to stay readable"
                                                                                  : juce::String();
        case LookPage::beat:
        {
            int pulses = 0;
            for (int k = 1; k <= 4; ++k)
                if (value("beat" + juce::String(k) + "_target") >= 0.5f) ++pulses;
            return pulses > 0 ? juce::String(pulses) + (pulses == 1 ? " control moving" : " controls moving") : juce::String();
        }
        case LookPage::backdrop:
            return material && value("gradient_amount") > 0.0f ? "Colours the paper" : juce::String();
        default: return {};
    }
}

// Short tips for combinations, shown once the first time they happen:
// (key, text). `timed` says whether any script line has a cue time.
inline std::vector<std::pair<juce::String, juce::String>> firstUseTips(const ValueOf& value, bool timed)
{
    std::vector<std::pair<juce::String, juce::String>> tips;
    const auto on = [&](LookPage page) { return pageOn(pageInfo(page), value) && !pageBypassed(pageInfo(page), value); };
    const bool ink = on(LookPage::watercolor), paper = on(LookPage::cutPaper);
    if (paper && value("glow") > 0.05f && value("background_value") > 0.5f)
        tips.push_back({ "paper-glow", "Cut-Paper is on: glow now lifts the cutouts off the page instead of shining" });
    if (ink && paper)
        tips.push_back({ "ink-paper", "Watercolor and Cut-Paper together: the cutouts sit on a painting of themselves" });
    if ((ink || paper) && on(LookPage::crt))
        tips.push_back({ "crt-material", "CRT texture films the paint and paper too: scanlines and curvature go over them" });
    if (on(LookPage::melisma) && !timed)
        tips.push_back({ "melisma-timing", "Melisma stretches held notes on timed lines: record the timing to see it move" });
    if (on(LookPage::decode) && !timed)
        tips.push_back({ "decode-timing", "Decode resolves each line as it arrives: time the script to see it in place" });
    if (on(LookPage::repetition))
        tips.push_back({ "repetition", "Repetition changes a line each time it comes back: try it on a chorus" });
    if (on(LookPage::living) && value("glow") > 0.05f)
        tips.push_back({ "vines-glow", "Living Letters' vines take the Light page's glow as well" });
    if ((on(LookPage::audioViz) || on(LookPage::levelMeters) || on(LookPage::vuMeter) || on(LookPage::loudnessDial)
         || on(LookPage::spectrum) || on(LookPage::stereometer)) && (ink || paper))
        tips.push_back({ "viz-material", "Visualizations are drawn in the medium: painted on Watercolor, cut as card on paper" });
    if (on(LookPage::beat))
        tips.push_back({ "beat-tempo", "Beat pulses follow your DAW's tempo while it plays (120 BPM when it has none)" });
    if (value("contrast_guard") >= 0.5f && contrastOf(value).adjusted())
        tips.push_back({ "guard", "Keep readable adjusted the lyric colour so it reads: turn it off on the Colour page to use it as set" });
    return tips;
}

// The value that removes a control's contribution (before/after views).
inline float neutralValue(const LookControl& control)
{
    const juce::String id = control.id;
    if (id == "glow" || id == "bloom" || id == "shadow_brightness" || id == "sensitivity"
        || id == "scanlines" || id == "warp" || id == "noise" || id == "chromatic" || id == "film_grain")
        return 0.0f;
    return control.defaultValue;
}

// Before/after: the look without one page (effect pages are bypassed; fixed
// pages return to neutral values). The Words and Colour pages cannot be
// removed and are left as they are.
inline void withoutPage(LookParams& look, LookPage page)
{
    const auto& info = pageInfo(page);
    if (info.bypassId != nullptr)
    {
        if (const auto* bypass = findControl(info.bypassId)) bypass->ref(look) = 1.0f;
        return;
    }
    if (page == LookPage::type || page == LookPage::colour) return;
    for (const auto& control : lookControls)
        if (control.page == page && !control.hidden)
            control.ref(look) = neutralValue(control);
}

// Solo: only this effect page's effect stays on (every other effect is
// bypassed; the fixed pages stay as they are).
inline void soloPage(LookParams& look, LookPage page)
{
    for (const auto& info : lookPages)
        if (info.bypassId != nullptr && info.page != page)
            if (const auto* bypass = findControl(info.bypassId)) bypass->ref(look) = 1.0f;
}

// Randomise: the range a control is drawn from, chosen to give usable,
// readable looks rather than the full extreme of every control.
struct Range { float low, high; };

inline Range randomRange(const LookControl& control)
{
    const juce::String id = control.id;
    const float span = control.maximum - control.minimum;
    struct Special { const char* id; float low, high; };
    static constexpr Special special[] {
        { "text_size", 90.0f, 210.0f }, { "tracking", -2.0f, 6.0f }, { "line_spacing", 1.0f, 1.7f },
        { "glow", 0.0f, 1.1f }, { "bloom", 0.0f, 0.5f }, { "text_brightness", 0.6f, 1.2f }, { "opacity", 0.85f, 1.0f },
        { "shadow_offset_x", -8.0f, 8.0f }, { "shadow_offset_y", -2.0f, 10.0f }, { "shadow_blur", 2.0f, 16.0f },
        { "shadow_brightness", 0.0f, 0.5f },
        { "camera_zoom", 0.95f, 1.35f }, { "camera_rotation", -6.0f, 6.0f }, { "shake", 0.0f, 0.35f },
        { "sensitivity", 0.5f, 1.4f }, { "bass_sens", 0.6f, 1.4f }, { "mid_sens", 0.6f, 1.4f }, { "treble_sens", 0.6f, 1.4f },
        { "grade_exposure", -0.4f, 0.4f }, { "grade_contrast", 0.85f, 1.3f }, { "grade_saturation", 0.6f, 1.4f },
        { "grade_warmth", -0.4f, 0.4f }, { "letterbox_amount", 0.0f, 0.12f }, { "vignette_amount", 0.0f, 0.8f },
        { "bg_scale", 0.7f, 1.4f }, { "static_brightness", 0.2f, 0.5f },
    };
    for (const auto& s : special)
        if (id == s.id) return { s.low, s.high };
    if (control.circular()) return { control.minimum, control.maximum };
    if (control.unit == ControlUnit::percent && control.minimum >= 0.0f)
        return { control.minimum, control.minimum + 0.6f * span };
    return { control.minimum + 0.1f * span, control.minimum + 0.7f * span };
}

// Controls randomise leaves alone: macros, bypass dots, Beat choreography's
// slots (random targets rarely help) and the readability switch.
inline bool randomisable(const LookControl& control)
{
    const juce::String id = control.id;
    return !control.hidden && control.page != LookPage::quick && control.page != LookPage::beat
        && id != "contrast_guard" && id != "auto_wrap";
}
}
