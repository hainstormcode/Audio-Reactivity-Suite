#pragma once

#include "LookParams.h"
#include "LyricRenderContext.h"
#include "LookControls.h"
#include "MaterialMath.h"
#include <cmath>
#include <vector>

// Look modifiers run on each look just before it renders (so every snapshot
// carries its own settings and blends stay continuous). They change the
// look's numbers only; they never write host parameters.
namespace LookModifiers
{
// Every continuous look control as a modulation target (index 0 is "None"),
// in the look stack's order (see LookControls.h).
struct Target
{
    juce::String id, name;
    const LookControl* control = nullptr;
    float minimum = 0.0f, maximum = 1.0f;
    bool circular = false; // Hues and angles wrap instead of clamping.

    float get(const LookParams& p) const { return control->get(p); }
    void set(LookParams& p, float v) const
    {
        if (circular)
        {
            const float span = maximum - minimum;
            v = minimum + std::fmod(std::fmod(v - minimum, span) + span, span);
        }
        else
            v = juce::jlimit(minimum, maximum, v);
        control->ref(p) = v;
    }
};

inline const std::vector<Target>& targets()
{
    static const std::vector<Target> list = []
    {
        std::vector<Target> result;
        result.push_back({ "", "None" });
        // Saved looks keep their targets by index: a control added later goes
        // at the end (whatever its place in the stack), so none moves.
        static constexpr const char* addedLater[] { "blur", "sharpen" };
        const auto later = [](const char* id)
        {
            for (const auto* added : addedLater)
                if (juce::String(added) == id) return true;
            return false;
        };
        const auto add = [&result](const LookControl& control)
        {
            result.push_back({ control.id, juce::String(pageInfo(control.page).name) + " > " + control.name, &control,
                               control.minimum, control.maximum, control.circular() });
        };
        for (const auto& control : lookControls)
        {
            if (control.stepped() || control.hidden || control.page == LookPage::beat || later(control.id)) continue;
            add(control);
        }
        for (const auto* id : addedLater)
            for (const auto& control : lookControls)
                if (juce::String(control.id) == id) add(control);
        return result;
    }();
    return list;
}

// Index of a target in targets() (0 if none).
inline int targetIndex(const juce::String& id)
{
    const auto& list = targets();
    for (size_t i = 1; i < list.size(); ++i)
        if (list[i].id == id) return (int)i;
    return 0;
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
    p.shake = juce::jlimit(0.0f, 1.0f, p.shake + 0.8f * tremor * intensify); // Tremor (not a look control).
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

// Audio band levels for this frame (0-1, before sensitivity).
struct Bands
{
    float bass = 0.0f, mid = 0.0f, treble = 0.0f;
};

// Beat choreography: each slot pushes its target on the tempo grid, or
// follows the level of one audio band continuously.
inline void applyBeat(LookParams& p, const LyricRenderContext& context, const Bands& bands)
{
    auto& e = p.effects;
    if (e.beatAmount <= 0.0f) return;
    // Host musical time, or 120 BPM on song time when the host has none.
    const double beat = context.beatValid ? context.beat : context.timelineTime * 2.0;
    const struct { float target, source, depth, rate, triplet, attack, curve, offset; } slots[] {
        { e.beat1Target, e.beat1Source, e.beat1Depth, e.beat1Rate, e.beat1Triplet, e.beat1Attack, e.beat1Curve, e.beat1Offset },
        { e.beat2Target, e.beat2Source, e.beat2Depth, e.beat2Rate, e.beat2Triplet, e.beat2Attack, e.beat2Curve, e.beat2Offset },
        { e.beat3Target, e.beat3Source, e.beat3Depth, e.beat3Rate, e.beat3Triplet, e.beat3Attack, e.beat3Curve, e.beat3Offset },
        { e.beat4Target, e.beat4Source, e.beat4Depth, e.beat4Rate, e.beat4Triplet, e.beat4Attack, e.beat4Curve, e.beat4Offset },
    };
    const float amount = e.beatAmount;
    const auto& list = targets();
    for (const auto& slot : slots)
    {
        const int index = (int)std::lround(slot.target);
        if (index <= 0 || index >= (int)list.size() || slot.depth == 0.0f) continue;
        float envelope = 0.0f;
        const int source = (int)std::lround(slot.source);
        if (source == 0)
        {
            const double step = stepBeats(slot.rate, slot.triplet >= 0.5f);
            const double position = beat / step - (double)slot.offset;
            const float phase = (float)(position - std::floor(position));
            envelope = pulseEnvelope(phase, slot.attack, slot.curve);
        }
        else
        {
            const float level = source == 1 ? bands.bass * p.bassSens
                              : source == 2 ? bands.mid * p.midSens : bands.treble * p.trebleSens;
            envelope = juce::jlimit(0.0f, 1.0f, level * p.sensitivity);
        }
        const auto& target = list[(size_t)index];
        target.set(p, target.get(p) + slot.depth * amount * envelope * (target.maximum - target.minimum));
    }
}

// Quick macros: each moves several controls from where the look sets them
// (0 = unchanged). Applied first, so bypass and modifiers act on the result.
inline void applyMacros(LookParams& p)
{
    auto& e = p.effects;
    const auto clamp01 = [](float v) { return juce::jlimit(0.0f, 1.0f, v); };
    if (const float x = e.macroEnergy; x != 0.0f)
    {
        p.glow = juce::jlimit(0.0f, 3.0f, p.glow * (1.0f + 0.9f * x) + 0.25f * juce::jmax(0.0f, x));
        p.bloom = clamp01(p.bloom * (1.0f + 0.6f * x) + 0.1f * juce::jmax(0.0f, x));
        p.sensitivity = juce::jlimit(0.0f, 2.0f, p.sensitivity * (1.0f + 0.6f * x));
        p.textBrightness = juce::jlimit(0.0f, 2.0f, p.textBrightness * (1.0f + 0.25f * x));
        e.beatAmount = juce::jlimit(0.0f, 1.8f, e.beatAmount * (1.0f + 0.8f * x));
    }
    // Grit and Chaos move each control part of the way towards the
    // end of its range, so the control itself keeps working at any setting.
    const auto toward = [](float v, float amount, float lo = 0.0f, float hi = 1.0f)
    {
        return amount >= 0.0f ? v + (hi - v) * amount : v + (v - lo) * amount;
    };
    if (const float x = e.macroGrit; x != 0.0f)
    {
        // On paint and paper, grit roughens the medium rather than adding
        // TV snow over it (which would hide the paper's own texture).
        const float screen = x > 0.0f ? 1.0f - clamp01(juce::jmax(e.inkAmount, e.cutAmount)) : 1.0f;
        p.noise = toward(p.noise, 0.25f * x * screen);
        p.crtStatic = toward(p.crtStatic, 0.3f * x * screen);
        p.filmGrain = toward(p.filmGrain, 0.35f * x);
        e.inkPaper = toward(e.inkPaper, 0.5f * x);
        e.cutGrain = toward(e.cutGrain, 0.5f * x);
        e.cutRoughness = toward(e.cutRoughness, 0.5f * x);
        e.inkBleed = toward(e.inkBleed, 0.2f * x);
    }
    if (const float x = e.macroChaos; x != 0.0f)
    {
        e.ranChaos = toward(e.ranChaos, 0.6f * x);
        e.cutScatter = toward(e.cutScatter, 0.6f * x);
        e.cutTumble = toward(e.cutTumble, 0.6f * x);
        e.decSymbols = toward(e.decSymbols, 0.5f * x);
        e.livCurl = toward(e.livCurl, 0.5f * x);
    }
}

// Drop markers on the timeline: a one-shot hit that decays over about a
// second. Kinds: 0 flash, 1 zoom punch, 2 glitch, 3 glow burst.
inline void applyDrop(LookParams& p, const LyricRenderContext& context)
{
    auto& e = p.effects;
    if (context.sinceDrop < 0.0 || context.sinceDrop > 1.5 || e.dropAmount <= 0.0f) return;
    const float hit = std::exp(-(float)context.sinceDrop * 4.5f) * e.dropAmount;
    switch (context.dropKind)
    {
        case 1: p.cameraZoom = juce::jlimit(0.5f, 2.5f, p.cameraZoom * (1.0f + 0.22f * hit)); p.shake = juce::jmin(1.0f, p.shake + 0.4f * hit); break;
        case 2: p.chromatic = juce::jmin(1.0f, p.chromatic + 0.7f * hit); p.crtStatic = juce::jmin(1.0f, p.crtStatic + 0.45f * hit);
                e.prismAmount = juce::jmin(1.0f, e.prismAmount + 0.35f * hit); break;
        case 3: p.glow = juce::jmin(3.0f, p.glow + 1.4f * hit); p.bloom = juce::jmin(1.0f, p.bloom + 0.5f * hit); break;
        default: e.gradeExposure = juce::jmin(2.0f, e.gradeExposure + 1.3f * hit); break;
    }
}

// Applied to every look before it renders (after the macros and bypass).
inline void apply(LookParams& p, const LyricRenderContext& context, const Bands& bands = {})
{
    applyRepetition(p, context);
    applyBeat(p, context, bands);
    applyDrop(p, context);
}
}
