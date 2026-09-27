#pragma once

#include "LookControls.h"
#include "MaterialPalette.h"
#include <functional>
#include <vector>

// What the look stack tells people about their look: how a page combines
// with the other stages, what "without this" looks like (before/after and solo), and the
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
        || id == "sp_amount" || id == "st_amount") return { id, 0.7f };
    return { id, 1.0f };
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
        case LookPage::loudness:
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
    if ((on(LookPage::audioViz) || on(LookPage::levelMeters) || on(LookPage::loudness)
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
