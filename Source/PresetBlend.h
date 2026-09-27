#pragma once
#include "LookParams.h"
#include "LyricRenderContext.h"
#include "PresetManager.h"
#include <cmath>

enum class PresetTransition { blend, swipe, crt, tear };
inline constexpr int lastTransition = (int)PresetTransition::tear;

struct PresetBlendSlot
{
    juce::String name { "Default" };
    LookParams look;
    PresetTransition transition = PresetTransition::blend; // To the next slot.
    // Strength of that transition's effect: CRT channel static opacity, Tape
    // tear displacement. 1 is the original look.
    float transitionAmount = 1.0f;
    // Restore-time placeholders, resolved by the processor before the bank is
    // published: legacy "Live look" slots snapshot the current parameters and
    // new slots take the plugin's default look.
    bool legacyLive = false;
    bool pendingDefault = true;
};

// Every slot owns a complete look. The entered slot is the one Design edits:
// it renders from the live parameters, which are written back into the slot
// when another slot is entered.
struct PresetBlendBank
{
    static constexpr int maximumSlots = 32;
    std::vector<PresetBlendSlot> slots = std::vector<PresetBlendSlot>(3);
    int activeSlot = 0;
};

namespace PresetBlend
{
// Every visual field once: parameter ID, preset-file attribute, and the
// matching LookParams / VisualPreset members. Code that copies looks between
// parameters, presets and LookParams loops over this table.
struct Field
{
    const char* id;
    const char* presetAttribute;
    float LookParams::* member;
    float VisualPreset::* presetMember;
    bool circular;
};
inline constexpr Field fields[] {
    { "glow", "glow", &LookParams::glow, &VisualPreset::glow, false },
    { "bloom", "bloom", &LookParams::bloom, &VisualPreset::bloom, false },
    { "scanlines", "scanlines", &LookParams::scanlines, &VisualPreset::scanlines, false },
    { "warp", "warp", &LookParams::warp, &VisualPreset::warp, false },
    { "noise", "noise", &LookParams::noise, &VisualPreset::noise, false },
    { "chromatic", "chromatic", &LookParams::chromatic, &VisualPreset::chromatic, false },
    { "bg_brightness", "bgBrightness", &LookParams::bgBrightness, &VisualPreset::bgBrightness, false },
    { "text_size", "textSize", &LookParams::textSize, &VisualPreset::textSize, false },
    { "text_brightness", "textBrightness", &LookParams::textBrightness, &VisualPreset::textBrightness, false },
    { "opacity", "opacity", &LookParams::opacity, &VisualPreset::opacity, false },
    { "shake", "shake", &LookParams::shake, &VisualPreset::shake, false },
    { "sensitivity", "sensitivity", &LookParams::sensitivity, &VisualPreset::sensitivity, false },
    { "crt_static", "crtStatic", &LookParams::crtStatic, &VisualPreset::crtStatic, false },
    { "static_brightness", "staticBrightness", &LookParams::staticBrightness, &VisualPreset::staticBrightness, false },
    { "text_hue", "textHue", &LookParams::textHue, &VisualPreset::textHue, true },
    { "text_saturation", "textSaturation", &LookParams::textSaturation, &VisualPreset::textSaturation, false },
    { "bg_rotation", "bgRotation", &LookParams::bgRotation, &VisualPreset::bgRotation, true },
    { "bg_scale", "bgScale", &LookParams::bgScale, &VisualPreset::bgScale, false },
    { "bg_blur", "bgBlur", &LookParams::bgBlur, &VisualPreset::bgBlur, false },
    { "tracking", "tracking", &LookParams::tracking, &VisualPreset::tracking, false },
    { "camera_zoom", "cameraZoom", &LookParams::cameraZoom, &VisualPreset::cameraZoom, false },
    { "camera_rotation", "cameraRotation", &LookParams::cameraRotation, &VisualPreset::cameraRotation, true },
    { "spectrum_influence", "spectrumInfluence", &LookParams::spectrumInfluence, &VisualPreset::spectrumInfluence, false },
    { "bass_sens", "bassSens", &LookParams::bassSens, &VisualPreset::bassSens, false },
    { "mid_sens", "midSens", &LookParams::midSens, &VisualPreset::midSens, false },
    { "treble_sens", "trebleSens", &LookParams::trebleSens, &VisualPreset::trebleSens, false },
    { "color_tint", "colorTint", &LookParams::colorTint, &VisualPreset::colorTint, false },
    { "shadow_offset_x", "shadowOffsetX", &LookParams::shadowOffsetX, &VisualPreset::shadowOffsetX, false },
    { "shadow_offset_y", "shadowOffsetY", &LookParams::shadowOffsetY, &VisualPreset::shadowOffsetY, false },
    { "shadow_blur", "shadowBlur", &LookParams::shadowBlur, &VisualPreset::shadowBlur, false },
    { "shadow_brightness", "shadowBrightness", &LookParams::shadowBrightness, &VisualPreset::shadowBrightness, false },
    { "film_grain", "filmGrain", &LookParams::filmGrain, &VisualPreset::filmGrain, false },
    { "light_leak", "lightLeak", &LookParams::lightLeak, &VisualPreset::lightLeak, false },
    { "light_leak_hue", "lightLeakHue", &LookParams::lightLeakHue, &VisualPreset::lightLeakHue, true },
    { "line_spacing", "lineSpacing", &LookParams::lineSpacing, &VisualPreset::lineSpacing, false },
};

inline const char* transitionName(PresetTransition mode)
{
    switch (mode)
    {
        case PresetTransition::swipe: return "Weighted swipe";
        case PresetTransition::crt: return "CRT channel";
        case PresetTransition::tear: return "Tape tear";
        default: return "Blend";
    }
}

inline LookParams fromPreset(const VisualPreset& preset, int fontChoice)
{
    LookParams result;
    for (const auto& field : fields)
        result.*(field.member) = preset.*(field.presetMember);
    result.fontChoice = fontChoice;
    result.effects = preset.effects;
    return result;
}

inline VisualPreset toPreset(const LookParams& look, const juce::String& name)
{
    VisualPreset preset;
    preset.name = name;
    for (const auto& field : fields)
        preset.*(field.presetMember) = look.*(field.member);
    preset.effects = look.effects;
    return preset;
}

// Overwrites every preset-stored field of a look (font etc. are kept).
inline void applyPreset(LookParams& look, const VisualPreset& preset)
{
    for (const auto& field : fields)
        look.*(field.member) = preset.*(field.presetMember);
    look.effects = preset.effects;
}

inline float interpolate(float a, float b, float t, bool circular = false)
{
    // Do not quantise to UI display precision. Automation retains floating-point
    // resolution, even on controls whose readouts display rounded numbers.
    if (!circular) return a + (b - a) * t;
    const float delta = std::remainder(b - a, 360.0f);
    return std::fmod(a + delta * t + 720.0f, 360.0f);
}

inline LookParams interpolate(const LookParams& a, const LookParams& b, float t)
{
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    LookParams result;
    for (const auto& field : fields)
        result.*(field.member) = interpolate(a.*(field.member), b.*(field.member), t, field.circular);
    for (const auto& effect : creativeEffectDefinitions)
    {
        // Menus and checkboxes switch at the midpoint; a blend must never pass
        // through unrelated menu items (e.g. other beat targets).
        if (effect.unit == CreativeEffectUnit::choice || effect.unit == CreativeEffectUnit::toggle)
            result.effects.*(effect.member) = t < 0.5f ? a.effects.*(effect.member) : b.effects.*(effect.member);
        else
            result.effects.*(effect.member) = interpolate(a.effects.*(effect.member), b.effects.*(effect.member),
                                                         t, effect.unit == CreativeEffectUnit::degrees);
    }
    result.fontChoice = t < 0.5f ? a.fontChoice : b.fontChoice;
    result.customFont = a.customFont; // Both come from the same project.
    return result;
}

struct Segment
{
    LookParams first, second;
    float fraction = 0.0f;
    PresetTransition transition = PresetTransition::blend;
    float amount = 1.0f;
};

inline Segment resolve(const LookParams& recipe)
{
    LookParams live = recipe;
    live.blendBank.reset();
    live.blendPosition = 0.0f;
    Segment result { live, live };
    if (recipe.blendBank == nullptr || recipe.blendBank->slots.size() < 2) return result;
    const auto& slots = recipe.blendBank->slots;
    const float normalized = std::isfinite(recipe.blendPosition) ? juce::jlimit(0.0f, 1.0f, recipe.blendPosition) : 0.0f;
    const float position = normalized * (float)(slots.size() - 1);
    const auto index = juce::jmin((size_t)position, slots.size() - 2);
    const auto active = (size_t)recipe.blendBank->activeSlot;
    result.first = index == active ? live : slots[index].look;
    result.second = index + 1 == active ? live : slots[index + 1].look;
    result.first.blendBank.reset();
    result.second.blendBank.reset();
    // Stored looks use this project's custom font, like the live look.
    result.first.customFont = result.second.customFont = recipe.customFont;
    result.first.blendPosition = result.second.blendPosition = 0.0f;
    result.fraction = position - (float)index;
    result.transition = slots[index].transition;
    result.amount = slots[index].transitionAmount;
    return result;
}

inline juce::ValueTree toState(const PresetBlendBank& bank)
{
    juce::ValueTree state("PresetBlend");
    state.setProperty("active", bank.activeSlot, nullptr);
    for (const auto& slot : bank.slots)
    {
        juce::ValueTree child("Slot");
        child.setProperty("name", slot.name, nullptr);
        if (slot.legacyLive) child.setProperty("live", true, nullptr);
        if (slot.pendingDefault) child.setProperty("pending_default", true, nullptr);
        child.setProperty("transition", (int)slot.transition, nullptr);
        child.setProperty("transition_amount", slot.transitionAmount, nullptr);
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
    if (!state.hasType("PresetBlend") || state.getNumChildren() < 1) return bank;
    const bool legacy = !state.hasProperty("active");
    bank.slots.clear();
    for (const auto& child : state)
    {
        if (!child.hasType("Slot") || bank.slots.size() >= PresetBlendBank::maximumSlots) continue;
        PresetBlendSlot slot;
        slot.name = child.getProperty("name", "Default").toString().substring(0, 160);
        slot.legacyLive = child.getProperty("live", legacy);
        slot.pendingDefault = child.getProperty("pending_default", false);
        slot.transition = (PresetTransition)juce::jlimit(0, lastTransition, (int)child.getProperty("transition", 0));
        {
            const float amount = child.getProperty("transition_amount", 1.0f);
            slot.transitionAmount = std::isfinite(amount) ? juce::jlimit(0.0f, 1.0f, amount) : 1.0f;
        }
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
    if (bank.slots.empty()) return {};
    if (legacy)
    {
        // Legacy banks followed the parameters in every Live look slot. Enter
        // the first one so the current parameters stay visible and editable.
        const auto live = std::find_if(bank.slots.begin(), bank.slots.end(),
                                       [](const auto& slot) { return slot.legacyLive; });
        bank.activeSlot = live != bank.slots.end() ? (int)(live - bank.slots.begin()) : 0;
    }
    else bank.activeSlot = juce::jlimit(0, (int)bank.slots.size() - 1, (int)state.getProperty("active", 0));
    return bank;
}
}
