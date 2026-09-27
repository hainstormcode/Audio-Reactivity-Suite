#pragma once

#include "LookParams.h"
#include "LyricRenderContext.h"
#include "PresetBlend.h"
#include "MaterialMath.h"
#include <cmath>
#include <vector>

// Look modifiers run on each look just before it renders (so every snapshot
// carries its own settings and blends stay continuous). They change the
// look's numbers only; they never write host parameters.
namespace LookModifiers
{
// Every continuous visual control, with its range, as a modulation target.
// Index 0 is "None". Append-only: saved projects store these indices.
struct Target
{
    juce::String id, name;
    float LookParams::* field = nullptr;
    float CreativeEffects::* effect = nullptr;
    float minimum = 0.0f, maximum = 1.0f;
    bool circular = false; // Hues and angles wrap instead of clamping.

    float get(const LookParams& p) const { return field != nullptr ? p.*field : p.effects.*effect; }
    void set(LookParams& p, float v) const
    {
        if (circular)
        {
            const float span = maximum - minimum;
            v = minimum + std::fmod(std::fmod(v - minimum, span) + span, span);
        }
        else
            v = juce::jlimit(minimum, maximum, v);
        if (field != nullptr) p.*field = v; else p.effects.*effect = v;
    }
};

inline const std::vector<Target>& targets()
{
    static const std::vector<Target> list = []
    {
        struct Range { const char* id; const char* name; float minimum, maximum; };
        static constexpr Range fieldRanges[] {
            { "glow", "Glow", 0, 3 }, { "bloom", "Bloom", 0, 1 }, { "scanlines", "Scanlines", 0, 1 },
            { "warp", "Curvature", 0, 1 }, { "noise", "Noise", 0, 1 }, { "chromatic", "RGB split", 0, 1 },
            { "bg_brightness", "Background brightness", 0, 1 }, { "text_size", "Text size", 30, 400 },
            { "text_brightness", "Text brightness", 0, 2 }, { "opacity", "Opacity", 0, 1 },
            { "shake", "Shake", 0, 1 }, { "sensitivity", "Audio intensity", 0, 2 },
            { "crt_static", "Static", 0, 1 }, { "static_brightness", "Static level", 0, 1 },
            { "text_hue", "Foreground hue", 0, 360 }, { "text_saturation", "Foreground saturation", 0, 1 },
            { "bg_rotation", "Background rotation", 0, 360 }, { "bg_scale", "Background scale", 0.1f, 2 },
            { "bg_blur", "Background blur", 0, 1 }, { "tracking", "Letter width", -10, 50 },
            { "camera_zoom", "Camera zoom", 0.5f, 2 }, { "camera_rotation", "Camera rotation", -180, 180 },
            { "spectrum_influence", "Spectrum", 0, 1 }, { "bass_sens", "Bass", 0, 2 },
            { "mid_sens", "Mids", 0, 2 }, { "treble_sens", "Treble", 0, 2 },
            { "color_tint", "Scene tint", 0, 1 }, { "shadow_offset_x", "Shadow horizontal", -20, 20 },
            { "shadow_offset_y", "Shadow vertical", -20, 20 }, { "shadow_blur", "Shadow softness", 0, 20 },
            { "shadow_brightness", "Shadow brightness", 0, 1 }, { "film_grain", "Film grain", 0, 1 },
            { "light_leak", "Light leak", 0, 1 }, { "light_leak_hue", "Light leak hue", 0, 360 },
            { "line_spacing", "Line height", 0.5f, 3 },
        };
        std::vector<Target> result;
        result.push_back({ "", "None" });
        for (const auto& field : PresetBlend::fields)
            for (const auto& range : fieldRanges)
                if (juce::String(field.id) == range.id)
                    result.push_back({ range.id, range.name, field.member, nullptr,
                                       range.minimum, range.maximum, field.circular });
        for (const auto& effect : creativeEffectDefinitions)
        {
            if (isSteppedUnit(effect.unit) || effect.page == CreativeEffectPage::beat) continue;
            const juce::String group = effect.page == CreativeEffectPage::watercolor ? "Watercolor: "
                                     : effect.page == CreativeEffectPage::cutPaper ? "Paper: "
                                     : effect.page == CreativeEffectPage::grade ? "Grade: "
                                     : effect.page == CreativeEffectPage::palette ? "Palette: "
                                     : effect.page == CreativeEffectPage::combine ? "Mix: "
                                     : effect.page == CreativeEffectPage::repetition ? "Repetition: "
                                     : effect.page == CreativeEffectPage::melisma ? "Melisma: "
                                     : effect.page == CreativeEffectPage::decode ? "Decode: "
                                     : effect.page == CreativeEffectPage::ransom ? "Ransom: "
                                     : effect.page == CreativeEffectPage::living ? "Living: "
                                     : effect.page == CreativeEffectPage::audioViz ? "Visualizer: " : "";
            result.push_back({ effect.id, group + effect.name, nullptr, effect.member,
                               effect.minimum, effect.maximum,
                               effect.unit == CreativeEffectUnit::degrees && effect.maximum - effect.minimum >= 359.0f });
        }
        return result;
    }();
    return list;
}

// Controls removed from the editor. Their host parameters and target indices
// stay for automation/project compatibility, but they no longer do anything.
inline bool retired(const juce::String& id)
{
    return id == "bg_brightness" || id == "liv_bloom"
        || id == "layout_pose" || id == "signal_over_materials" || id == "ink_glow_stain" // Style mix: now automatic.
        || id == "spectrum_influence"; // Fixed at 50% (see LookFrame::resolveLook).
}

inline const Target* targetById(const char* id)
{
    for (const auto& target : targets())
        if (target.id == id) return &target;
    return nullptr;
}

inline void add(LookParams& p, const char* id, float delta)
{
    if (const auto* target = targetById(id)) target->set(p, target->get(p) + delta);
}

inline void scale(LookParams& p, const char* id, float factor)
{
    if (const auto* target = targetById(id)) target->set(p, target->get(p) * factor);
}

// Repetition awareness: the k-th return of a line intensifies or degrades.
inline void applyRepetition(LookParams& p, const LyricRenderContext& context)
{
    const auto& e = p.effects;
    if (e.repAmount <= 0.0f || !context.timed || context.repeatIndex <= 0) return;
    if (context.wordCount <= 1 && e.repSingle < 0.5f) return; // Ad-libs don't count.
    const float build = juce::jmax(1.0f, std::round(e.repBuild));
    const float progress = juce::jmin(1.0f, (float)context.repeatIndex / build);
    const float strength = e.repAmount * progress;
    const float intensify = juce::jmax(0.0f, e.repDirection) * strength;
    const float degrade = juce::jmax(0.0f, -e.repDirection) * strength;
    const float repeatHue = e.repHue * (float)juce::jmin(context.repeatIndex, (int)build) * e.repAmount;
    const float echo = e.repEcho * strength;
    const float wear = e.repWear * degrade;
    const float skew = (MaterialMath::hash(context.repeatIndex, 97) - 0.5f) * 6.0f * wear;
    const float intensifySize = e.repSize, intensifyGlow = e.repGlow, tremor = e.repTremor;

    scale(p, "text_size", 1.0f + 0.6f * intensifySize * intensify);
    add(p, "glow", 1.2f * intensifyGlow * intensify);
    add(p, "bloom", 0.4f * intensifyGlow * intensify);
    scale(p, "text_brightness", 1.0f + 0.5f * intensifyGlow * intensify - 0.35f * wear);
    add(p, "shake", 0.8f * tremor * intensify);
    add(p, "text_hue", repeatHue);
    if (p.effects.echoAmount < echo) { p.effects.echoAmount = echo; p.effects.echoSpread = 0.2f + 0.3f * progress; }
    // Photocopy of a photocopy.
    add(p, "film_grain", 0.7f * wear);
    add(p, "noise", 0.25f * wear);
    add(p, "chromatic", 0.25f * wear);
    add(p, "camera_rotation", skew);
    scale(p, "grade_contrast", 1.0f - 0.45f * wear);
    scale(p, "grade_saturation", 1.0f - 0.7f * wear);
    add(p, "grade_warmth", 0.35f * wear);
}

// Pulse envelope over one step: rise over the attack, then fall with a
// shape between a sharp decay (curve 0) and a smooth glide (curve 1).
inline float pulseEnvelope(float phase, float attack, float curve)
{
    const float rise = 0.01f + attack * 0.49f;
    if (phase < rise)
        return MaterialMath::smooth(0.0f, 1.0f, phase / rise);
    const float fall = (phase - rise) / (1.0f - rise);
    const float sharp = std::pow(1.0f - fall, 3.0f);
    const float smoothFall = 0.5f + 0.5f * std::cos(fall * juce::MathConstants<float>::pi);
    return sharp + (smoothFall - sharp) * curve;
}

// Beats (quarter notes) per step for each Rate menu item.
inline double stepBeats(float rateIndex, bool triplet)
{
    static constexpr double beats[] { 8.0, 4.0, 2.0, 1.0, 0.5, 0.25 };
    const double step = beats[juce::jlimit(0, 5, (int)std::lround(rateIndex))];
    return triplet ? step * 2.0 / 3.0 : step;
}

// Beat choreography: each pulse slot pushes its target on the tempo grid.
inline void applyBeat(LookParams& p, const LyricRenderContext& context)
{
    auto& e = p.effects;
    if (e.beatAmount <= 0.0f) return;
    // Host musical time, or 120 BPM on song time when the host has none.
    const double beat = context.beatValid ? context.beat : context.timelineTime * 2.0;
    const struct { float target, depth, rate, triplet, attack, curve, offset; } slots[] {
        { e.beat1Target, e.beat1Depth, e.beat1Rate, e.beat1Triplet, e.beat1Attack, e.beat1Curve, e.beat1Offset },
        { e.beat2Target, e.beat2Depth, e.beat2Rate, e.beat2Triplet, e.beat2Attack, e.beat2Curve, e.beat2Offset },
        { e.beat3Target, e.beat3Depth, e.beat3Rate, e.beat3Triplet, e.beat3Attack, e.beat3Curve, e.beat3Offset },
        { e.beat4Target, e.beat4Depth, e.beat4Rate, e.beat4Triplet, e.beat4Attack, e.beat4Curve, e.beat4Offset },
    };
    const float amount = e.beatAmount;
    const auto& list = targets();
    for (const auto& slot : slots)
    {
        const int index = (int)std::lround(slot.target);
        if (index <= 0 || index >= (int)list.size() || slot.depth == 0.0f) continue;
        const double step = stepBeats(slot.rate, slot.triplet >= 0.5f);
        const double position = beat / step - (double)slot.offset;
        const float phase = (float)(position - std::floor(position));
        const float envelope = pulseEnvelope(phase, slot.attack, slot.curve);
        const auto& target = list[(size_t)index];
        target.set(p, target.get(p) + slot.depth * amount * envelope * (target.maximum - target.minimum));
    }
}

// Applied to every look before it renders.
inline void apply(LookParams& p, const LyricRenderContext& context)
{
    applyRepetition(p, context);
    applyBeat(p, context);
}
}
