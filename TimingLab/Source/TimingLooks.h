#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include "LookControls.h"
#include "FontLibrary.h"
#include "LayerKind.h"
#include "StartupDefaults.h"
#include "LookParams.h"
#include <cmath>
#include <functional>

// Timing Lab splits Lyric Video Maker's look in two (TIMING_LAB.md):
// - Clip Effects, one look per clip (a video clip, a lyric chunk or a
//   visualizer clip): Quick, Words, Colour (the lyric's colours, brightness,
//   opacity, keep readable), Light and Lens; a visualizer clip's are Audio
//   Playground's (Colour, Visualizers, Light, Lens), as a lyric chunk's are
//   Lyric Video Maker's. Visualizers are a visualizer track's alone: words
//   and video have none;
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

// A setting of a clip's own look (Clip Effects). The Macros page (Input
// gain, Energy, Grit and Chaos) is a lyric chunk's (not a video clip's:
// appliesToVideo).
inline bool isClipControl(const LookControl& control)
{
    return !isProjectControl(control);
}

// Clip Effects' pages: those of a clip's look (Colour also has the
// project's background colour, shown in Project Design).
inline bool isClipPage(LookPage page) { return !isProjectPage(page); }

// The visualizers' pages (Scope & waveform, Level meters, Loudness art,
// Spectrum, Stereometer): a visualizer clip's alone.
inline bool isVisualizerPage(LookPage page)
{
    switch (page)
    {
        case LookPage::audioViz: case LookPage::levelMeters: case LookPage::loudness:
        case LookPage::spectrum: case LookPage::stereometer:
            return true;
        default:
            return false;
    }
}

// A video clip's own colour grade (its Clip Effects in place of the
// lyric's Colour page): the Colour grade page's controls, but the LUT's
// strength (the LUT is the project's). The project's grade still goes over
// the whole frame after.
inline bool isClipGradeControl(const LookControl& control)
{
    return control.page == LookPage::grade && juce::String(control.id) != "grade_lut_amount";
}

// Clips with a colour grade of their own: every picture but a lyric chunk's
// (video clips, cut-outs and pictures, and visualizer clips).
inline bool hasOwnGrade(LayerKind kind) { return kind == LayerKind::video || kind == LayerKind::visualizer; }

// Video clips take the look's light, lens and its own colour grade; the
// rest is about words (the lyric's colours: video has none).
inline bool appliesToVideo(const LookControl& control)
{
    if (isClipGradeControl(control)) return true;
    if (isProjectControl(control)) return false;
    switch (control.page)
    {
        case LookPage::crt: case LookPage::prism:
            return true;
        case LookPage::light:
            return juce::String(control.id) == "glow" || juce::String(control.id) == "bloom" || juce::String(control.id) == "blur"
                || juce::String(control.id) == "sharpen";
        default:
            return false;
    }
}

// A visualizer clip takes what Audio Playground's look stack has (its
// pages and controls), but for what is the project's.
inline bool appliesToVisualizer(const LookControl& control)
{
    if (isClipGradeControl(control)) return true; // (Its own grade, as a video clip's.)
    if (isProjectControl(control) || !EditionDetail::pageInAudioLab(control.page)) return false;
    for (const auto* id : EditionDetail::audioLabDropped)
        if (EditionDetail::same(id, control.id)) return false;
    return true;
}

// Whether a setting of a clip's look does anything on a layer of this kind
// (Clip Effects shows it, edits and looks reach it there).
inline bool appliesTo(const LookControl& control, LayerKind kind)
{
    switch (kind)
    {
        case LayerKind::text: return isClipControl(control) && !isVisualizerPage(control.page);
        case LayerKind::visualizer: return appliesToVisualizer(control);
        case LayerKind::audio: return false;
        case LayerKind::video:
        case LayerKind::subject:
        default: return appliesToVideo(control);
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

// A new visualizer clip's look: Audio Playground's as it starts (clean, at
// full brightness), with its spectrum turned up so the clip shows something.
inline LookParams defaultVisualizerLook()
{
    LookParams look;
    for (const auto& control : lookControls) control.ref(look) = startupDefaultValueOf(true, control.id, control.defaultValue);
    look.fontChoice = 0;
    look.effects.spAmount = 1.0f;
    return look;
}

// `look` without visualizers (a lyric chunk's or a video clip's: a
// visualizer track's alone draws them). Projects from before visualizer
// tracks had them on clips: they no longer show there.
inline LookParams withoutVisualizers(LookParams look)
{
    for (const auto& control : lookControls)
        if (isVisualizerPage(control.page)) control.ref(look) = control.defaultValue;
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
    // (The Macros page, Input gain, Energy, Grit and Chaos, is the clip's
    // own: a lyric chunk's. A video clip's look has none: resolvedLook.)
    result.customFont = design.customFont;
    result.lut = design.lut;
    return result;
}

// A look from the library on a clip: its clip settings that apply to the
// clip's kind (for a lyric chunk, its typeface too) over the clip's own
// look. The project's design stays the project's.
inline LookParams appliedTo(const LookParams& clipLook, const LookParams& look, LayerKind kind)
{
    auto result = clipLook;
    // (Not a video clip's grade: a look's grade is the project's design.)
    for (const auto& control : lookControls)
        if (appliesTo(control, kind) && !isProjectControl(control))
            control.ref(result) = control.get(look);
    if (kind == LayerKind::text) result.fontChoice = look.fontChoice;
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
    if (!node.isValid() || node.getNumProperties() == 0) return look;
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
