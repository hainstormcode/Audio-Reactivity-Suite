#pragma once
#include "CrtRenderer.h"
#include "PresetManager.h"
#include <cmath>

enum class PresetTransition { blend, swipe, crt };

struct PresetBlendSlot
{
    juce::String name { "Live look" };
    bool live = true;
    CrtParams look;
    PresetTransition transition = PresetTransition::blend; // To the next slot.
};

struct PresetBlendBank
{
    static constexpr int maximumSlots = 32;
    std::vector<PresetBlendSlot> slots = std::vector<PresetBlendSlot>(3);
};

namespace PresetBlend
{
struct Field
{
    const char* id;
    float CrtParams::* member;
    float VisualPreset::* presetMember;
    bool circular;
};
inline constexpr Field fields[] {
    { "glow", &CrtParams::glow, &VisualPreset::glow, false },
    { "bloom", &CrtParams::bloom, &VisualPreset::bloom, false },
    { "scanlines", &CrtParams::scanlines, &VisualPreset::scanlines, false },
    { "warp", &CrtParams::warp, &VisualPreset::warp, false },
    { "noise", &CrtParams::noise, &VisualPreset::noise, false },
    { "chromatic", &CrtParams::chromatic, &VisualPreset::chromatic, false },
    { "bg_brightness", &CrtParams::bgBrightness, &VisualPreset::bgBrightness, false },
    { "text_size", &CrtParams::textSize, &VisualPreset::textSize, false },
    { "text_brightness", &CrtParams::textBrightness, &VisualPreset::textBrightness, false },
    { "opacity", &CrtParams::opacity, &VisualPreset::opacity, false },
    { "shake", &CrtParams::shake, &VisualPreset::shake, false },
    { "sensitivity", &CrtParams::sensitivity, &VisualPreset::sensitivity, false },
    { "crt_static", &CrtParams::crtStatic, &VisualPreset::crtStatic, false },
    { "static_brightness", &CrtParams::staticBrightness, &VisualPreset::staticBrightness, false },
    { "text_hue", &CrtParams::textHue, &VisualPreset::textHue, true },
    { "text_saturation", &CrtParams::textSaturation, &VisualPreset::textSaturation, false },
    { "bg_rotation", &CrtParams::bgRotation, &VisualPreset::bgRotation, true },
    { "bg_scale", &CrtParams::bgScale, &VisualPreset::bgScale, false },
    { "bg_blur", &CrtParams::bgBlur, &VisualPreset::bgBlur, false },
    { "tracking", &CrtParams::tracking, &VisualPreset::tracking, false },
    { "camera_zoom", &CrtParams::cameraZoom, &VisualPreset::cameraZoom, false },
    { "camera_rotation", &CrtParams::cameraRotation, &VisualPreset::cameraRotation, true },
    { "spectrum_influence", &CrtParams::spectrumInfluence, &VisualPreset::spectrumInfluence, false },
    { "bass_sens", &CrtParams::bassSens, &VisualPreset::bassSens, false },
    { "mid_sens", &CrtParams::midSens, &VisualPreset::midSens, false },
    { "treble_sens", &CrtParams::trebleSens, &VisualPreset::trebleSens, false },
    { "color_tint", &CrtParams::colorTint, &VisualPreset::colorTint, false },
    { "shadow_offset_x", &CrtParams::shadowOffsetX, &VisualPreset::shadowOffsetX, false },
    { "shadow_offset_y", &CrtParams::shadowOffsetY, &VisualPreset::shadowOffsetY, false },
    { "shadow_blur", &CrtParams::shadowBlur, &VisualPreset::shadowBlur, false },
    { "shadow_brightness", &CrtParams::shadowBrightness, &VisualPreset::shadowBrightness, false },
    { "film_grain", &CrtParams::filmGrain, &VisualPreset::filmGrain, false },
    { "light_leak", &CrtParams::lightLeak, &VisualPreset::lightLeak, false },
    { "light_leak_hue", &CrtParams::lightLeakHue, &VisualPreset::lightLeakHue, true },
    { "line_spacing", &CrtParams::lineSpacing, &VisualPreset::lineSpacing, false },
};

inline const char* transitionName(PresetTransition mode)
{
    switch (mode)
    {
        case PresetTransition::swipe: return "Weighted swipe";
        case PresetTransition::crt: return "CRT channel";
        default: return "Blend";
    }
}

inline CrtParams fromPreset(const VisualPreset& preset, int fontChoice)
{
    CrtParams result;
    for (const auto& field : fields)
        result.*(field.member) = preset.*(field.presetMember);
    result.fontChoice = fontChoice;
    result.effects = preset.effects;
    return result;
}

inline float interpolate(float a, float b, float t, bool circular = false)
{
    // Do not quantise to UI display precision. Automation retains floating-point
    // resolution, even on controls whose readouts display rounded numbers.
    if (!circular) return a + (b - a) * t;
    const float delta = std::remainder(b - a, 360.0f);
    return std::fmod(a + delta * t + 720.0f, 360.0f);
}

inline CrtParams interpolate(const CrtParams& a, const CrtParams& b, float t)
{
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    CrtParams result;
    for (const auto& field : fields)
        result.*(field.member) = interpolate(a.*(field.member), b.*(field.member), t, field.circular);
    for (const auto& effect : creativeEffectDefinitions)
        result.effects.*(effect.member) = interpolate(a.effects.*(effect.member), b.effects.*(effect.member),
                                                     t, effect.unit == CreativeEffectUnit::degrees);
    result.fontChoice = t < 0.5f ? a.fontChoice : b.fontChoice;
    return result;
}

struct Segment
{
    CrtParams first, second;
    float fraction = 0.0f;
    PresetTransition transition = PresetTransition::blend;
};

inline Segment resolve(const CrtParams& recipe)
{
    CrtParams live = recipe;
    live.blendBank.reset();
    live.blendPosition = 0.0f;
    Segment result { live, live };
    if (recipe.blendBank == nullptr || recipe.blendBank->slots.size() < 2) return result;
    const auto& slots = recipe.blendBank->slots;
    const float normalized = std::isfinite(recipe.blendPosition) ? juce::jlimit(0.0f, 1.0f, recipe.blendPosition) : 0.0f;
    const float position = normalized * (float)(slots.size() - 1);
    const auto index = juce::jmin((size_t)position, slots.size() - 2);
    result.first = slots[index].live ? live : slots[index].look;
    result.second = slots[index + 1].live ? live : slots[index + 1].look;
    result.first.blendBank.reset();
    result.second.blendBank.reset();
    result.first.blendPosition = result.second.blendPosition = 0.0f;
    result.fraction = position - (float)index;
    result.transition = slots[index].transition;
    return result;
}

inline juce::ValueTree toState(const PresetBlendBank& bank)
{
    juce::ValueTree state("PresetBlend");
    for (const auto& slot : bank.slots)
    {
        juce::ValueTree child("Slot");
        child.setProperty("name", slot.name, nullptr);
        child.setProperty("live", slot.live, nullptr);
        child.setProperty("transition", (int)slot.transition, nullptr);
        child.setProperty("font_choice", slot.look.fontChoice, nullptr);
        for (const auto& field : fields)
            child.setProperty(field.id, slot.look.*(field.member), nullptr);
        for (const auto& effect : creativeEffectDefinitions)
            child.setProperty(effect.id, slot.look.effects.*(effect.member), nullptr);
        state.appendChild(child, nullptr);
    }
    return state;
}

inline PresetBlendBank fromState(const juce::ValueTree& state,
                                const juce::AudioProcessorValueTreeState& parameters)
{
    PresetBlendBank bank;
    if (!state.hasType("PresetBlend") || state.getNumChildren() < 2) return bank;
    bank.slots.clear();
    for (const auto& child : state)
    {
        if (!child.hasType("Slot") || bank.slots.size() >= PresetBlendBank::maximumSlots) continue;
        PresetBlendSlot slot;
        slot.name = child.getProperty("name", "Live look").toString().substring(0, 160);
        slot.live = child.getProperty("live", true);
        slot.transition = (PresetTransition)juce::jlimit(0, 2, (int)child.getProperty("transition", 0));
        slot.look.fontChoice = juce::jlimit(0, 7, (int)child.getProperty("font_choice", 0));
        const auto read = [&](const char* id, float fallback)
        {
            const float value = child.getProperty(id, fallback);
            if (!std::isfinite(value)) return fallback;
            if (auto* parameter = parameters.getParameter(id))
                return juce::jlimit(parameter->getNormalisableRange().start,
                                    parameter->getNormalisableRange().end, value);
            return fallback;
        };
        for (const auto& field : fields)
            slot.look.*(field.member) = read(field.id, slot.look.*(field.member));
        for (const auto& effect : creativeEffectDefinitions)
            slot.look.effects.*(effect.member) = read(effect.id, effect.defaultValue);
        bank.slots.push_back(std::move(slot));
    }
    if (bank.slots.size() < 2) return {};
    return bank;
}
}
