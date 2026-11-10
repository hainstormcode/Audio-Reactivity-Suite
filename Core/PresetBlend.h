#pragma once
#include "LookParams.h"
#include "FontLibrary.h"
#include "LyricRenderContext.h"
#include "PresetManager.h"
#include "LookControls.h"
#include "AudioVisual.h"
#include <cmath>

// (Saved by number: new ones go at the end.)
enum class PresetTransition { blend, swipe, crt, tear, luma, whip, flash, stagger, gate, halftone, slit, zoom };
inline constexpr int lastTransition = (int)PresetTransition::zoom;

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
    std::vector<PresetBlendSlot> slots = std::vector<PresetBlendSlot>(2); // A new project starts with two.
    int activeSlot = 0;
};

namespace PresetBlend
{
inline const char* transitionName(PresetTransition mode)
{
    switch (mode)
    {
        case PresetTransition::swipe: return "Weighted swipe";
        case PresetTransition::crt: return "CRT channel";
        case PresetTransition::tear: return "Tape tear";
        case PresetTransition::luma: return "Luma dissolve";
        case PresetTransition::whip: return "Whip pan";
        case PresetTransition::flash: return "Flash through";
        case PresetTransition::stagger: return "Channel stagger";
        case PresetTransition::gate: return "Gate slip";
        case PresetTransition::halftone: return "Halftone dissolve";
        case PresetTransition::slit: return "Slit scan";
        case PresetTransition::zoom: return "Zoom through";
        default: return "Blend";
    }
}

// What a transition's amount is called (nullptr: it has none).
inline const char* transitionAmountName(PresetTransition mode)
{
    switch (mode)
    {
        case PresetTransition::crt: return "Static opacity";
        case PresetTransition::tear: return "Tear strength";
        case PresetTransition::luma: return "Edge hardness";
        case PresetTransition::whip: return "Motion blur";
        case PresetTransition::flash: return "Flash";
        case PresetTransition::stagger: return "Spacing";
        case PresetTransition::gate: return "Frame line";
        case PresetTransition::halftone: return "Dot size";
        case PresetTransition::slit: return "Sweep width";
        case PresetTransition::zoom: return "Blur";
        default: return nullptr;
    }
}

// A mark for a transition, on the dot between two snapshots.
inline const char* transitionMark(PresetTransition mode)
{
    switch (mode)
    {
        case PresetTransition::swipe: return ">";
        case PresetTransition::tear: return "=";
        case PresetTransition::crt: return "~";
        case PresetTransition::luma: return "L";
        case PresetTransition::whip: return "W";
        case PresetTransition::flash: return "F";
        case PresetTransition::stagger: return "C";
        case PresetTransition::gate: return "G";
        case PresetTransition::halftone: return "H";
        case PresetTransition::slit: return "S";
        case PresetTransition::zoom: return "Z";
        default: return "";
    }
}

inline LookParams fromPreset(const VisualPreset& preset, int fontChoice)
{
    LookParams result = preset.look;
    result.fontChoice = fontChoice;
    result.blendBank.reset();
    result.blendPosition = 0.0f;
    result.customFont.reset();
    result.lut.reset();
    return result;
}

inline VisualPreset toPreset(const LookParams& look, const juce::String& name)
{
    VisualPreset preset;
    preset.name = name;
    preset.look = look;
    preset.look.blendBank.reset();
    preset.look.blendPosition = 0.0f;
    preset.look.customFont.reset();
    preset.look.lut.reset();
    return preset;
}

// A look (preset) applied over `current` keeps Transparent background on:
// browsing looks for an overlay must not switch the transparency off. A look
// saved transparent switches it on.
inline void keepTransparency(LookParams& applied, const LookParams& current)
{
    applied.effects.bgTransparent = juce::jmax(applied.effects.bgTransparent, current.effects.bgTransparent);
}

// Overwrites every look control (the typeface and custom font are kept, and
// Transparent background stays on, see keepTransparency).
inline void applyPreset(LookParams& look, const VisualPreset& preset)
{
    const auto current = look;
    for (const auto& control : lookControls)
        control.ref(look) = control.get(preset.look);
    keepTransparency(look, current);
}

inline float interpolate(float a, float b, float t, bool circular = false)
{
    // Do not quantise to UI display precision. Automation retains floating-point
    // resolution, even on controls whose readouts display rounded numbers.
    if (!circular) return a + (b - a) * t;
    const float delta = std::remainder(b - a, 360.0f);
    return std::fmod(a + delta * t + 720.0f, 360.0f);
}

// True when the look, or any snapshot in its bank, shows a visualizer that
// is not bypassed: only then is audio analysed and copied for them.
inline bool showsVisualizers(const LookParams& look);
// True when the look, or any snapshot in its bank, has Transparent
// background on: the video then needs an alpha channel (MOV, not MP4).
inline bool usesTransparency(const LookParams& look);

inline LookParams interpolate(const LookParams& a, const LookParams& b, float t)
{
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    // Bypass switches are on/off, so they would flip at the midpoint while
    // the amounts blend: an effect bypassed at one end showed as a ghost for
    // half the blend. Each end's bypasses go into its amounts first (a
    // bypassed effect counts as off), so it fades in or out smoothly and is
    // never seen between two snapshots that both bypass it.
    auto from = a, to = b;
    applyBypass(from);
    applyBypass(to);
    clearBypass(from.effects);
    clearBypass(to.effects);
    LookParams result;
    for (const auto& control : lookControls)
    {
        // Menus and checkboxes switch at the midpoint; a blend must never pass
        // through unrelated menu items (e.g. other beat targets).
        if (control.stepped())
            control.ref(result) = t < 0.5f ? control.get(from) : control.get(to);
        else
            control.ref(result) = interpolate(control.get(from), control.get(to), t, control.circular());
    }
    // Blending out of Living Letters (towards a look without them, or with
    // them bypassed): the flowers lose their petals as the vines shrink.
    if ((from.effects.livAmount > 0.0f) != (to.effects.livAmount > 0.0f))
        result.effects.livFade = from.effects.livAmount > 0.0f ? 1.0f - t : t;
    // Transparent background is a checkbox, but between snapshots the
    // background fades in or out instead of switching at the midpoint.
    result.effects.bgTransparent = interpolate(from.effects.bgTransparent, to.effects.bgTransparent, t);
    result.fontChoice = t < 0.5f ? a.fontChoice : b.fontChoice;
    result.customFont = a.customFont; // Both come from the same project.
    result.lut = a.lut;
    return result;
}

// Swipe, tear and CRT show the two looks as they are, side by side or cut
// from one to the other, so Living Letters on one side only were there in
// full until the cut and gone after it. As in a blend, they shrink away over
// the transition (or grow in, entering): `t` is how far it has got.
inline void fadeLivingLetters(LookParams& first, LookParams& second, float t)
{
    auto from = first, to = second;
    applyBypass(from);
    applyBypass(to);
    const bool leaving = from.effects.livAmount > 0.0f;
    if (leaving == (to.effects.livAmount > 0.0f)) return;
    auto& look = leaving ? first : second;
    const float left = juce::jlimit(0.0f, 1.0f, leaving ? 1.0f - t : t);
    look.effects.livAmount *= left;
    look.effects.livFade = left;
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
    result.first.lut = result.second.lut = recipe.lut;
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
        for (const auto& control : lookControls)
            child.setProperty(control.id, control.get(slot.look), nullptr);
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
        slot.look.fontChoice = FontLibrary::clampChoice((int)child.getProperty("font_choice", 0));
        const auto read = [&](const char* id, float fallback)
        {
            const float value = child.getProperty(id, fallback);
            if (!std::isfinite(value)) return fallback;
            if (auto* parameter = parameters.getParameter(id))
                return juce::jlimit(parameter->getNormalisableRange().start,
                                    parameter->getNormalisableRange().end, value);
            return fallback;
        };
        for (const auto& control : lookControls)
            control.ref(slot.look) = read(control.id, control.get(slot.look));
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

inline bool PresetBlend::showsVisualizers(const LookParams& look)
{
    if (AudioVisual::active(look.effects)) return true;
    if (look.blendBank != nullptr)
        for (const auto& slot : look.blendBank->slots)
            if (AudioVisual::active(slot.look.effects)) return true;
    return false;
}

inline bool PresetBlend::usesTransparency(const LookParams& look)
{
    if (look.effects.bgTransparent > 0.0f) return true;
    // The entered snapshot renders from the look itself (see resolve).
    if (look.blendBank != nullptr && look.blendBank->slots.size() >= 2)
        for (size_t i = 0; i < look.blendBank->slots.size(); ++i)
            if ((int)i != look.blendBank->activeSlot && look.blendBank->slots[i].look.effects.bgTransparent > 0.0f)
                return true;
    return false;
}
