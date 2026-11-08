#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include "LookControls.h"
#include "FontLibrary.h"
#include "LookParams.h"
#include <cmath>
#include <functional>

// Timing Lab splits Lyric Video Maker's look in two (TIMING_LAB.md):
// - Clip Effects, one look per clip (a video clip or a lyric chunk): Quick,
//   Words, Colour (the lyric's colours, brightness, opacity, keep readable),
//   Visualizers, Light and Lens;
// - Project Design, once for the whole video: Scene & frame (backdrop,
//   camera, frame, grade), Movement (audio response, beat choreography,
//   repetition) and the background colour, with Transparent background.
// Both are kept as LookParams; a clip renders with its own look's clip
// settings and the project's design for the rest (merged). Lyric Video
// Maker's Medium stage (Watercolor, Cut-Paper Stage) is a lyric chunk's, as
// it was there (video clips have them as transitions, TimingTransitions).
namespace TimingLooks
{
inline bool isProjectPage(LookPage page)
{
    switch (page)
    {
        case LookPage::backdrop: case LookPage::camera: case LookPage::frame: case LookPage::grade:
        case LookPage::audio: case LookPage::beat: case LookPage::repetition:
            return true;
        default:
            return false;
    }
}

inline bool isBackgroundControl(const juce::String& id)
{
    return id == "background_hue" || id == "background_saturation" || id == "background_value" || id == "bg_transparent";
}

inline bool isProjectControl(const LookControl& control)
{
    return isProjectPage(control.page) || isBackgroundControl(control.id);
}

// Watercolor and the Cut-Paper Stage: Lyric Video Maker's Medium (a lyric
// chunk's; for video clips, transitions).
inline bool isTransitionPage(LookPage page) { return page == LookPage::watercolor || page == LookPage::cutPaper; }

// A setting of a clip's own look (Clip Effects).
// (Not the quick macros, Energy, Grit and Chaos: Timing Lab has none.)
inline bool isClipControl(const LookControl& control)
{
    return !isProjectControl(control) && control.page != LookPage::quick;
}

// Clip Effects' pages: those of a clip's look (Colour also has the
// project's background colour, shown in Project Design).
inline bool isClipPage(LookPage page) { return !isProjectPage(page); }

// Video clips take the look's light, lens, visualizers and the clip's
// opacity; the rest is about words.
inline bool appliesToVideo(const LookControl& control)
{
    if (isProjectControl(control)) return false;
    switch (control.page)
    {
        case LookPage::audioViz: case LookPage::levelMeters: case LookPage::loudness:
        case LookPage::spectrum: case LookPage::stereometer:
        case LookPage::crt: case LookPage::prism:
            return true;
        case LookPage::light:
            return juce::String(control.id) == "glow" || juce::String(control.id) == "bloom";
        case LookPage::colour:
            return juce::String(control.id) == "opacity";
        default:
            return false;
    }
}

// Every control at its default (the look Lyric Video Maker starts with).
inline LookParams controlDefaults()
{
    LookParams look;
    for (const auto& control : lookControls) control.ref(look) = control.defaultValue;
    look.fontChoice = 0;
    return look;
}

// `look` with its Medium (Watercolor, Cut-Paper Stage) at rest.
inline LookParams withoutMedium(LookParams look)
{
    for (const auto& control : lookControls)
        if (isTransitionPage(control.page)) control.ref(look) = control.defaultValue;
    return look;
}

// A new lyric chunk's look: the defaults without the CRT texture (Timing
// Lab's words usually sit over video, where scanlines and noise on the words
// alone look out of place).
inline LookParams defaultTextLook()
{
    auto look = controlDefaults();
    look.scanlines = look.warp = look.noise = look.chromatic = look.crtStatic = look.filmGrain = 0.0f;
    return look;
}

// A new video clip's look: as the footage is (no glow, no texture).
inline LookParams defaultVideoLook()
{
    auto look = defaultTextLook();
    look.glow = look.bloom = 0.0f;
    look.shadowBrightness = 0.0f;
    return look;
}

// The project's design to begin with: the defaults of its controls.
inline LookParams defaultDesign() { return controlDefaults(); }

// `look` with the project's design over it: what a clip renders with.
inline LookParams merged(const LookParams& clipLook, const LookParams& design)
{
    auto result = clipLook;
    for (const auto& control : lookControls)
        if (isProjectControl(control)) control.ref(result) = control.get(design);
    // No quick macros (a look from Lyric Video Maker's library may have them).
    result.effects.macroEnergy = result.effects.macroGrit = result.effects.macroChaos = 0.0f;
    result.customFont = design.customFont;
    result.lut = design.lut;
    return result;
}

// A look from the library on a clip: its clip settings (for a video clip,
// those that apply to video; for a lyric chunk, its typeface too) over the
// clip's own look. The project's design stays the project's.
inline LookParams appliedTo(const LookParams& clipLook, const LookParams& look, bool words)
{
    auto result = clipLook;
    for (const auto& control : lookControls)
        if (isClipControl(control) && (words || appliesToVideo(control)))
            control.ref(result) = control.get(look);
    if (words) result.fontChoice = look.fontChoice;
    return result;
}

// --- Looks in the project file: only what differs from a base look ------------------

inline const juce::Identifier fontAttribute { "font_choice" };

// Writes `look` into `node` as attributes (control id = value) for the
// controls that differ from `base` (of those `which` picks), removing the
// others, and the typeface when `withFont`.
inline void write(juce::ValueTree node, const LookParams& look, const LookParams& base, juce::UndoManager* undo,
                  const std::function<bool(const LookControl&)>& which = {}, bool withFont = true)
{
    for (const auto& control : lookControls)
    {
        if (which && !which(control)) continue;
        const juce::Identifier name(control.id);
        const float value = control.get(look);
        if (std::abs(value - control.get(base)) <= 1.0e-6f)
        {
            if (node.hasProperty(name)) node.removeProperty(name, undo);
        }
        else if (!node.hasProperty(name) || (float)node.getProperty(name) != value)
            node.setProperty(name, value, undo);
    }
    if (withFont)
    {
        if (look.fontChoice == base.fontChoice) node.removeProperty(fontAttribute, undo);
        else if ((int)node.getProperty(fontAttribute, -1) != look.fontChoice) node.setProperty(fontAttribute, look.fontChoice, undo);
    }
}

// `base` with `node`'s attributes over it.
inline LookParams read(const juce::ValueTree& node, const LookParams& base)
{
    auto look = base;
    if (!node.isValid()) return look;
    for (const auto& control : lookControls)
        if (const auto* value = node.getPropertyPointer(juce::Identifier(control.id)))
        {
            const float number = (float)*value;
            if (std::isfinite(number)) control.ref(look) = juce::jlimit(control.minimum, control.maximum, number);
        }
    if (node.hasProperty(fontAttribute)) look.fontChoice = FontLibrary::clampChoice((int)node.getProperty(fontAttribute));
    return look;
}
}
