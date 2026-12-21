#pragma once

#include "LookParams.h"
#include "Edition.h"
#include <array>
#include <cmath>

// Every control of a look, once, in the order the look is built (the render
// order): Quick macros, Words, Colour, Medium, Visualizers, Light, Lens, Scene &
// frame, Movement. The parameter layout, the Design panel, presets,
// snapshots, search, randomise and the beat-target menu all read this table,
// so a control added here appears everywhere in the right place.

enum class LookStage { quick, words, colour, medium, artwork, light, lens, scene, movement };

enum class LookPage
{
    quick,
    type, melisma, decode, ransom, fontSpam, living, // Words
    colour,                                         // Colour
    watercolor, cutPaper,                           // Medium
    audioViz, levelMeters, loudness,                // Visualizers
    spectrum, stereometer,
    light,                                          // Light
    crt, prism,                                     // Lens
    backdrop, camera, frame, grade,                 // Scene & frame
    audio, beat, repetition                         // Movement
};

enum class ControlUnit
{
    percent, multiplier, degrees, stops, seconds, pixels, plain,
    count,   // Whole numbers (stepped).
    toggle,  // Checkbox: 0 off, 1 on (stepped).
    choice,  // Menu: 0..n-1 (stepped); labels in `choices`.
    hertz, lufs,
    decibels, decibelsPerOctave
};

struct LookControl
{
    const char* id;
    const char* name;
    LookPage page;
    const char* section;   // Heading shown above this control ("" = none).
    const char* tooltip;
    float minimum, maximum, defaultValue;
    ControlUnit unit;
    float LookParams::* field;          // Either a LookParams field...
    float CreativeEffects::* effect;    // ...or a CreativeEffects member.
    // Menu labels for choice units, separated by '|'. "@targets" lists the
    // modulation targets (LookModifiers.h).
    const char* choices;
    bool hidden;   // Bypass switches: shown as the dots on the look stack.

    float get(const LookParams& p) const { return field != nullptr ? p.*field : p.effects.*effect; }
    float& ref(LookParams& p) const { return field != nullptr ? p.*field : p.effects.*effect; }
    bool stepped() const { return unit == ControlUnit::count || unit == ControlUnit::toggle || unit == ControlUnit::choice; }
    // Hues and full-turn angles wrap instead of clamping.
    bool circular() const { return unit == ControlUnit::degrees && maximum - minimum >= 359.0f; }
};

// Every control of Lyric Video Maker. `lookControls` (below) is the edition's own list:
// all of these for Lyric Video Maker, the visualizer-related ones for Audio Playground.
inline constexpr auto allLookControls = std::to_array<LookControl>({
    // --- quick
    { "input_gain", "Input gain", LookPage::quick, "INPUT",
      "How loud the sound is to this chunk's effects: its audio response, beat pulses and visualizers hear the song this much louder or quieter. 0 dB leaves it as it is; the song you hear does not change.",
      -24.0f, 24.0f, 0.0f, ControlUnit::decibels, nullptr, &CreativeEffects::inputGain, nullptr, false },
    { "macro_energy", "Energy", LookPage::quick, "MACROS",
      "One knob for how lively the look is: glow, audio response and beat pulses. 0 leaves the look as set.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::macroEnergy, nullptr, false },
    { "macro_grit", "Grit", LookPage::quick, "",
      "Texture across every medium: noise, static, grain, paper tooth and rough edges.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::macroGrit, nullptr, false },
    { "macro_chaos", "Chaos", LookPage::quick, "",
      "How unruly the words are: ransom letters, scattered and tumbling paper, decode symbols, curling vines.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::macroChaos, nullptr, false },
    // --- type
    { "text_size", "Size", LookPage::type, "TYPE & SPACING",
      "Lyric type size, scaled to the output frame",
      30.0f, 400.0f, 60.0f, ControlUnit::plain, &LookParams::textSize, nullptr, nullptr, false },
    { "tracking", "Letter width", LookPage::type, "",
      "Expand or condense the lyric letterforms",
      -10.0f, 50.0f, 0.0f, ControlUnit::plain, &LookParams::tracking, nullptr, nullptr, false },
    { "line_spacing", "Line height", LookPage::type, "",
      "Wrapped-line spacing as a multiple of the type size",
      0.5f, 3.0f, 1.2f, ControlUnit::multiplier, &LookParams::lineSpacing, nullptr, nullptr, false },
    { "auto_wrap", "Auto wrap", LookPage::type, "LAYOUT",
      "Break long lines onto several rows that fit the frame, and shrink the type if they still do not, like Cut-Paper Stage. A short line or single word that stays on one row keeps the size you set. Off keeps each script line on one row.",
      0.0f, 1.0f, 1.0f, ControlUnit::toggle, nullptr, &CreativeEffects::autoWrap, nullptr, false },
    { "emph_size", "Emphasis size", LookPage::type, "EMPHASIS",
      "How much bigger emphasized words are (mark words in the script: right-click a line).",
      1.0f, 2.5f, 1.4f, ControlUnit::multiplier, nullptr, &CreativeEffects::emphSize, nullptr, false },
    { "emph_bright", "Emphasis light", LookPage::type, "",
      "Extra brightness for emphasized words.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::emphBright, nullptr, false },
    // --- melisma
    { "byp_mel", "Bypass Melisma", LookPage::melisma, "",
      "Mute Melisma without changing its settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypMel, nullptr, true },
    { "mel_amount", "Melisma", LookPage::melisma, "HELD NOTES",
      "Stretch the held part of a word while the line is held. Timed cues only: a long cue on a short line is a held note.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::melAmount, nullptr, false },
    { "mel_onset", "Hold after", LookPage::melisma, "",
      "Seconds after the held word is reached before it starts to stretch. The held word is taken to be reached 55% of the way through the line; earlier words arrive evenly before it.",
      0.05f, 2.0f, 0.4f, ControlUnit::seconds, nullptr, &CreativeEffects::melOnset, nullptr, false },
    { "mel_stretch", "Stretch", LookPage::melisma, "",
      "How wide the held letters grow by the end of the line.",
      1.0f, 6.0f, 2.5f, ControlUnit::multiplier, nullptr, &CreativeEffects::melStretch, nullptr, false },
    { "mel_target", "Stretch", LookPage::melisma, "WHAT STRETCHES",
      "Which letters hold the note.",
      0.0f, 3.0f, 0.0f, ControlUnit::choice, nullptr, &CreativeEffects::melTarget, "Last vowel|All vowels|Whole word|Last letter", false },
    { "mel_word", "Held word", LookPage::melisma, "",
      "Stretch only the last word of the line (where singers usually hold), or every word.",
      0.0f, 1.0f, 0.0f, ControlUnit::choice, nullptr, &CreativeEffects::melWord, "Last word|Every word", false },
    { "mel_vibrato", "Vibrato", LookPage::melisma, "VOICE",
      "Wobble the held letters like a singer's vibrato; treble makes it shimmer.",
      0.0f, 1.0f, 0.35f, ControlUnit::percent, nullptr, &CreativeEffects::melVibrato, nullptr, false },
    { "mel_release", "Release", LookPage::melisma, "",
      "Snap the letters back with a little overshoot as the line ends. 0% holds the stretch until the next line.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::melRelease, nullptr, false },
    // --- decode
    { "byp_dec", "Bypass Decode", LookPage::decode, "",
      "Mute Decode without changing its settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypDec, nullptr, true },
    { "dec_amount", "Decode", LookPage::decode, "RESOLVE",
      "Share of letters that cycle through other characters before landing. Timed cues only.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::decAmount, nullptr, false },
    { "dec_time", "Resolve time", LookPage::decode, "",
      "Seconds until the last letter lands.",
      0.1f, 3.0f, 0.8f, ControlUnit::seconds, nullptr, &CreativeEffects::decTime, nullptr, false },
    { "dec_stagger", "Stagger", LookPage::decode, "",
      "0%: every letter lands together. 100%: letters land one after another across the resolve time.",
      0.0f, 1.0f, 0.6f, ControlUnit::percent, nullptr, &CreativeEffects::decStagger, nullptr, false },
    { "dec_order", "Order", LookPage::decode, "",
      "Which letters land first.",
      0.0f, 3.0f, 0.0f, ControlUnit::choice, nullptr, &CreativeEffects::decOrder, "Left to right|Right to left|Center out|Random", false },
    { "dec_rate", "Flip rate", LookPage::decode, "",
      "How many times per second a decoding letter changes character.",
      2.0f, 40.0f, 16.0f, ControlUnit::hertz, nullptr, &CreativeEffects::decRate, nullptr, false },
    { "dec_symbols", "Symbols", LookPage::decode, "",
      "Mix digits and symbols into the cycling characters.",
      0.0f, 1.0f, 0.3f, ControlUnit::percent, nullptr, &CreativeEffects::decSymbols, nullptr, false },
    { "dec_flap", "Split-flap", LookPage::decode, "MECHANISM",
      "Departure-board tiles: letters sit on split cards that fold as they flip.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::decFlap, nullptr, false },
    { "dec_reel", "Reel", LookPage::decode, "",
      "Slot-machine reels: characters roll vertically before landing.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::decReel, nullptr, false },
    // --- ransom
    { "byp_ran", "Bypass Ransom & Chaos", LookPage::ransom, "",
      "Mute Ransom & Chaos without changing its settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypRan, nullptr, true },
    { "ran_chaos", "Chaos", LookPage::ransom, "RANSOM",
      "Share of letters that break out into mismatched cutout type. Raise it slowly: letters rebel one by one.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::ranChaos, nullptr, false },
    { "ran_fonts", "Font mix", LookPage::ransom, "",
      "How many different typefaces the rebel letters borrow from (built-ins, plus your custom font).",
      0.0f, 1.0f, 0.8f, ControlUnit::percent, nullptr, &CreativeEffects::ranFonts, nullptr, false },
    { "ran_size", "Size jitter", LookPage::ransom, "",
      "Random size differences between letters.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::ranSize, nullptr, false },
    { "ran_baseline", "Baseline", LookPage::ransom, "",
      "Letters hop above and below the line.",
      0.0f, 1.0f, 0.4f, ControlUnit::percent, nullptr, &CreativeEffects::ranBaseline, nullptr, false },
    { "ran_tilt", "Tilt", LookPage::ransom, "",
      "Letters lean at different angles.",
      0.0f, 1.0f, 0.4f, ControlUnit::percent, nullptr, &CreativeEffects::ranTilt, nullptr, false },
    { "ran_case", "Case flip", LookPage::ransom, "",
      "Share of rebel letters that swap upper and lower case.",
      0.0f, 1.0f, 0.3f, ControlUnit::percent, nullptr, &CreativeEffects::ranCase, nullptr, false },
    { "ran_scraps", "Paper scraps", LookPage::ransom, "SCRAPS",
      "Rough paper scraps behind rebel letters, as if cut from magazines.",
      0.0f, 1.0f, 0.6f, ControlUnit::percent, nullptr, &CreativeEffects::ranScraps, nullptr, false },
    { "ran_knockout", "Knockout", LookPage::ransom, "",
      "Share of scraps printed the other way round: a dark letter on a light scrap.",
      0.0f, 1.0f, 0.35f, ControlUnit::percent, nullptr, &CreativeEffects::ranKnockout, nullptr, false },
    { "ran_shuffle", "Reshuffle", LookPage::ransom, "",
      "When the letters are cut again: once per line, or on the song's bars and beats.",
      0.0f, 3.0f, 0.0f, ControlUnit::choice, nullptr, &CreativeEffects::ranShuffle, "Per line|Every bar|Every beat|Every half beat", false },
    // --- font spam
    { "byp_fsp", "Bypass Font spam", LookPage::fontSpam, "",
      "Mute Font spam without changing its settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypFsp, nullptr, true },
    { "fsp_amount", "Font spam", LookPage::fontSpam, "FONT SPAM",
      "The typeface keeps changing, through the fonts ticked in Fonts in the cycle below (all of them at first, your custom font too). The words stay on one row while it is on (Auto wrap is set aside), so the line does not jump between rows as the fonts change. The same moment always shows the same font, so exports match the preview.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::fspAmount, nullptr, false },
    { "fsp_rate", "Fonts per second", LookPage::fontSpam, "",
      "How many fonts a second: 1 to 60. Never more than one per video frame (at 30 fps, 30 and up change it on every frame).",
      1.0f, 60.0f, 15.0f, ControlUnit::count, nullptr, &CreativeEffects::fspRate, nullptr, false },
    { "fsp_skip_a", "Fonts left out A", LookPage::fontSpam, "",
      "Font spam's list (part A): the fonts it leaves out, ticked in Fonts in the cycle on this page.",
      0.0f, 65535.0f, 0.0f, ControlUnit::count, nullptr, &CreativeEffects::fspSkipA, nullptr, true },
    { "fsp_skip_b", "Fonts left out B", LookPage::fontSpam, "",
      "Font spam's list (part B): the fonts it leaves out, ticked in Fonts in the cycle on this page.",
      0.0f, 65535.0f, 0.0f, ControlUnit::count, nullptr, &CreativeEffects::fspSkipB, nullptr, true },
    { "fsp_skip_c", "Fonts left out C", LookPage::fontSpam, "",
      "Font spam's list (part C): the fonts it leaves out, ticked in Fonts in the cycle on this page.",
      0.0f, 65535.0f, 0.0f, ControlUnit::count, nullptr, &CreativeEffects::fspSkipC, nullptr, true },
    // --- living
    { "byp_liv", "Bypass Living Letters", LookPage::living, "",
      "Mute Living Letters without changing its settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypLiv, nullptr, true },
    { "liv_amount", "Growth", LookPage::living, "GROWTH",
      "Tendrils grow out of the letters while the line holds. Untimed text shows the fully grown line.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::livAmount, nullptr, false },
    { "liv_time", "Grow time", LookPage::living, "",
      "Seconds for the tendrils to reach full length.",
      0.2f, 6.0f, 2.0f, ControlUnit::seconds, nullptr, &CreativeEffects::livTime, nullptr, false },
    { "liv_tendrils", "Tendrils", LookPage::living, "",
      "How many tendrils sprout from each letter.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::livTendrils, nullptr, false },
    { "liv_reach", "Reach", LookPage::living, "",
      "How far the tendrils travel from the letters.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::livReach, nullptr, false },
    { "liv_curl", "Curl", LookPage::living, "SHAPE",
      "Straight shoots at 0%, spiraling vines at 100%.",
      0.0f, 1.0f, 0.6f, ControlUnit::percent, nullptr, &CreativeEffects::livCurl, nullptr, false },
    { "liv_branch", "Branching", LookPage::living, "",
      "How often tendrils fork into side shoots.",
      0.0f, 1.0f, 0.35f, ControlUnit::percent, nullptr, &CreativeEffects::livBranch, nullptr, false },
    { "liv_leaves", "Leaves", LookPage::living, "",
      "Leaves along the tendrils.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::livLeaves, nullptr, false },
    { "liv_flowers", "Flowers", LookPage::living, "",
      "Tiny flowers in different colors open at the tips once a tendril has fully grown: how many tips bloom.",
      0.0f, 1.0f, 0.7f, ControlUnit::percent, nullptr, &CreativeEffects::livFlowers, nullptr, false },
    { "liv_flower_size", "Flower size", LookPage::living, "",
      "How big the flowers are, relative to the letters.",
      0.3f, 4.0f, 1.0f, ControlUnit::multiplier, nullptr, &CreativeEffects::livFlowerSize, nullptr, false },
    { "liv_tremble", "Bass tremble", LookPage::living, "",
      "The tendrils shiver slightly with the bass.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::livTremble, nullptr, false },
    { "liv_hue", "Vine color", LookPage::living, "COLOR & TIME",
      "Color of the tendrils (raise Vine color to see it).",
      0.0f, 360.0f, 120.0f, ControlUnit::degrees, nullptr, &CreativeEffects::livHue, nullptr, false },
    { "liv_colour", "Color mix", LookPage::living, "",
      "0%: tendrils share the lyric color. 100%: fully in the vine hue.",
      0.0f, 1.0f, 0.7f, ControlUnit::percent, nullptr, &CreativeEffects::livColour, nullptr, false },
    { "liv_wilt", "Wilt", LookPage::living, "",
      "Tendrils droop and shrink back as the line ends.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::livWilt, nullptr, false },
    // --- colour
    { "text_hue", "Color", LookPage::colour, "FOREGROUND",
      "Lyric color, shared by every medium. Raise Saturation to see it.",
      0.0f, 360.0f, 0.0f, ControlUnit::degrees, &LookParams::textHue, nullptr, nullptr, false },
    { "text_saturation", "Saturation", LookPage::colour, "",
      "Lyric color intensity. Zero gives white, gray or black, depending on Lightness.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, &LookParams::textSaturation, nullptr, nullptr, false },
    { "foreground_value", "Lightness", LookPage::colour, "",
      "How light the lyric color is, from black (0%) to the full color (100%; white when Saturation is zero). This sets the color, not the opacity.",
      0.0f, 1.0f, 1.0f, ControlUnit::percent, nullptr, &CreativeEffects::foregroundValue, nullptr, false },
    { "background_hue", "Color", LookPage::colour, "BACKGROUND",
      "Background hue, shared by CRT, Watercolor and Cut-Paper Stage. Raise Saturation and Lightness to see color.",
      0.0f, 360.0f, 0.0f, ControlUnit::degrees, nullptr, &CreativeEffects::backgroundHue, nullptr, false },
    { "background_saturation", "Saturation", LookPage::colour, "",
      "Background color intensity. Zero gives neutral black, gray or white, depending on Lightness.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::backgroundSaturation, nullptr, false },
    { "background_value", "Lightness", LookPage::colour, "",
      "How light the background color is, from black (0%) to the full color (100%; white when Saturation is zero). Material blends never replace this color.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::backgroundValue, nullptr, false },
    { "bg_transparent", "Transparent background", LookPage::colour, "",
      "Make the background see-through, for overlays in a video editor. The preview shows a checkerboard wherever the video will be transparent; glow, shadows, textures, paper and every other effect keep their partial transparency. Letterbox bars stay solid. Exports then use MOV (ProRes 4444 with alpha): MP4 cannot carry transparency.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bgTransparent, nullptr, false },
    { "text_brightness", "Brightness", LookPage::colour, "LYRIC",
      "Brightness of the lyric; 100% is the reference level",
      0.0f, 2.0f, 0.8f, ControlUnit::percent, &LookParams::textBrightness, nullptr, nullptr, false },
    { "opacity", "Opacity", LookPage::colour, "",
      "Overall lyric opacity",
      0.0f, 1.0f, 1.0f, ControlUnit::percent, &LookParams::opacity, nullptr, nullptr, false },
    { "contrast_guard", "Keep readable", LookPage::colour, "READABILITY",
      "When the lyric and background colors are too close, adjust the lyric brightness so the words stay readable (3:1 contrast).",
      0.0f, 1.0f, 1.0f, ControlUnit::toggle, nullptr, &CreativeEffects::contrastGuard, nullptr, false },
    // --- watercolor
    { "byp_ink", "Bypass Watercolor", LookPage::watercolor, "",
      "Mute Watercolor without changing its settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypInk, nullptr, true },
    { "ink_amount", "Watercolor blend", LookPage::watercolor, "WET PAINT",
      "Blend into watercolor using your Background / Foreground colors. At 100% it replaces the CRT surface; CRT texture, camera framing and final grading still apply.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::inkAmount, nullptr, false },
    { "ink_absorb", "Absorb time", LookPage::watercolor, "",
      "Seconds for each timed lyric to soak into the page. Short cues finish their arrival sooner. Untimed words show the settled paint.",
      0.05f, 3.0f, 0.8f, ControlUnit::seconds, nullptr, &CreativeEffects::inkAbsorb, nullptr, false },
    { "ink_bleed", "Edge bleed", LookPage::watercolor, "",
      "Let pigment soak outward in a broad, faded watercolor wash with uneven edges and pooling. Lower values keep small type crisp.",
      0.0f, 1.0f, 0.45f, ControlUnit::percent, nullptr, &CreativeEffects::inkBleed, nullptr, false },
    { "ink_direction", "Arrival angle", LookPage::watercolor, "",
      "Direction in which a timed word soaks in: 0 degrees is left to right, 90 is top to bottom. Record cue timing to see the arrival.",
      0.0f, 360.0f, 0.0f, ControlUnit::degrees, nullptr, &CreativeEffects::inkDirection, nullptr, false },
    { "ink_hue", "Paint color", LookPage::watercolor, "PIGMENT",
      "Tint the main pigment relative to the foreground hue; 218 degrees keeps its original hue. Neutral black, gray and white foregrounds remain neutral.",
      0.0f, 360.0f, 218.0f, ControlUnit::degrees, nullptr, &CreativeEffects::inkHue, nullptr, false },
    { "ink_accent_hue", "Bloom color", LookPage::watercolor, "",
      "Tint carried into the wet edge, relative to the foreground hue. Raise foreground Saturation and Separation for two-tone blooms. Neutral paint remains neutral.",
      0.0f, 360.0f, 325.0f, ControlUnit::degrees, nullptr, &CreativeEffects::inkAccentHue, nullptr, false },
    { "ink_separation", "Separation", LookPage::watercolor, "",
      "Let the second pigment travel beyond the main paint and pool along the letter edges.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::inkSeparation, nullptr, false },
    { "ink_paper", "Paper tooth", LookPage::watercolor, "PAPER & SOUND",
      "Add stationary paper fibers and uneven pigment absorption. The paper does not shimmer between frames.",
      0.0f, 1.0f, 0.45f, ControlUnit::percent, nullptr, &CreativeEffects::inkPaper, nullptr, false },
    { "ink_stain", "Stain hold", LookPage::watercolor, "",
      "Seconds for the previous timed lyric's faint stain to fade beneath the next word. Zero leaves a clean page at every cue.",
      0.0f, 5.0f, 1.2f, ControlUnit::seconds, nullptr, &CreativeEffects::inkStain, nullptr, false },
    { "ink_audio", "Audio bloom", LookPage::watercolor, "",
      "Bass expands the wet pigment; treble roughens its edge. Zero keeps the paint independent of audio. Band sensitivity and Intensity also apply.",
      0.0f, 1.0f, 0.35f, ControlUnit::percent, nullptr, &CreativeEffects::inkAudio, nullptr, false },
    // --- cutPaper
    { "byp_cut", "Bypass Cut-Paper Stage", LookPage::cutPaper, "",
      "Mute Cut-Paper Stage without changing its settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypCut, nullptr, true },
    { "cut_amount", "Paper blend", LookPage::cutPaper, "CUTOUTS",
      "Turn the lyrics into individually cut and posed words, using your Background / Foreground palette. With Watercolor on, the cutouts are glued onto a watercolor painting of the same words. CRT texture, camera framing and grading still apply.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::cutAmount, nullptr, false },
    { "cut_roughness", "Cut roughness", LookPage::cutPaper, "",
      "Roughen the cut letter edges while keeping the word readable. The cut is fixed to the paper, not shimmering noise.",
      0.0f, 1.0f, 0.4f, ControlUnit::percent, nullptr, &CreativeEffects::cutRoughness, nullptr, false },
    { "cut_layers", "Paper layers", LookPage::cutPaper, "",
      "Separate layered cut edges and a soft contact shadow. Shadows adapt to light and dark backgrounds.",
      0.0f, 1.0f, 0.45f, ControlUnit::percent, nullptr, &CreativeEffects::cutLayers, nullptr, false },
    { "cut_print", "Print offset", LookPage::cutPaper, "",
      "Misregister a second impression of each word. It uses a related foreground color, or a neutral tint for black and white.",
      0.0f, 1.0f, 0.25f, ControlUnit::percent, nullptr, &CreativeEffects::cutPrint, nullptr, false },
    { "cut_scatter", "Layout scatter", LookPage::cutPaper, "STAGING",
      "Shift and angle individual words into a handmade editorial layout. Zero keeps the words aligned; long lines wrap to fit.",
      0.0f, 1.0f, 0.35f, ControlUnit::percent, nullptr, &CreativeEffects::cutScatter, nullptr, false },
    { "cut_arrival", "Arrival time", LookPage::cutPaper, "",
      "Seconds for the cutouts to slide and settle into place. Short cues arrive sooner. Untimed preview text shows the settled stage.",
      0.05f, 2.0f, 0.45f, ControlUnit::seconds, nullptr, &CreativeEffects::cutArrival, nullptr, false },
    { "cut_direction", "Arrival angle", LookPage::cutPaper, "",
      "Direction of travel: 0 degrees moves right, 90 moves down. The words enter from the opposite edge.",
      0.0f, 360.0f, 90.0f, ControlUnit::degrees, nullptr, &CreativeEffects::cutDirection, nullptr, false },
    { "cut_tumble", "Tumble", LookPage::cutPaper, "",
      "Rotate each word as it arrives, then pin it into its final pose. Zero gives a clean slide.",
      0.0f, 1.0f, 0.35f, ControlUnit::percent, nullptr, &CreativeEffects::cutTumble, nullptr, false },
    { "cut_pose", "Pose hold", LookPage::cutPaper, "TEXTURE & SOUND",
      "Hold each stop-motion pose for this many seconds. Lower values make the arrival smoother. Cue timing and seeking stay deterministic.",
      0.03f, 0.4f, 0.16f, ControlUnit::seconds, nullptr, &CreativeEffects::cutPose, nullptr, false },
    { "cut_grain", "Paper grain", LookPage::cutPaper, "",
      "Stationary paper fibers on the background and cutouts, using the shared palette rather than a fixed paper color.",
      0.0f, 1.0f, 0.35f, ControlUnit::percent, nullptr, &CreativeEffects::cutGrain, nullptr, false },
    { "cut_audio", "Audio nudge", LookPage::cutPaper, "",
      "Bass nudges the word poses; treble adds a small angular flutter. Zero keeps the stage independent of audio. Intensity and band sensitivities apply.",
      0.0f, 1.0f, 0.3f, ControlUnit::percent, nullptr, &CreativeEffects::cutAudio, nullptr, false },
    // --- audioViz
    { "byp_viz", "Bypass Audio visualization", LookPage::audioViz, "",
      "Mute the audio visualizations without changing their settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypViz, nullptr, true },
    { "sc_amount", "Oscilloscope", LookPage::audioViz, "OSCILLOSCOPE",
      "Draw the live waveform as a glowing scope trace. The CRT look (glow, scanlines, curvature) applies to it.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::scAmount, nullptr, false },
    { "sc_xy", "XY (Lissajous)", LookPage::audioViz, "",
      "Morph from a time trace to a stereo Lissajous figure (left against right).",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::scXY, nullptr, false },
    { "sc_circle", "Circle", LookPage::audioViz, "",
      "Wrap the trace into a circle around the center.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::scCircle, nullptr, false },
    { "sc_size", "Size", LookPage::audioViz, "",
      "Width of the scope on screen.",
      0.1f, 1.0f, 0.6f, ControlUnit::percent, nullptr, &CreativeEffects::scSize, nullptr, false },
    { "sc_y", "Position", LookPage::audioViz, "",
      "Vertical position: -100% top, 0% center, +100% bottom.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::scY, nullptr, false },
    { "sc_gain", "Gain", LookPage::audioViz, "",
      "Amplify quiet audio so the trace moves more.",
      0.25f, 4.0f, 1.0f, ControlUnit::multiplier, nullptr, &CreativeEffects::scGain, nullptr, false },
    { "sc_width", "Thickness", LookPage::audioViz, "",
      "Line thickness of the trace.",
      0.0f, 1.0f, 0.3f, ControlUnit::percent, nullptr, &CreativeEffects::scWidth, nullptr, false },
    { "sc_trails", "Trails", LookPage::audioViz, "",
      "Phosphor persistence: fading copies of the last moments of sound.",
      0.0f, 1.0f, 0.4f, ControlUnit::percent, nullptr, &CreativeEffects::scTrails, nullptr, false },
    { "sc_hue", "Color", LookPage::audioViz, "",
      "Trace color (Color mix sets how much of it shows).",
      0.0f, 360.0f, 160.0f, ControlUnit::degrees, nullptr, &CreativeEffects::scHue, nullptr, false },
    { "sc_colour", "Color mix", LookPage::audioViz, "",
      "0%: the trace uses the lyric color. 100%: fully in the color above.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::scColour, nullptr, false },
    { "wf_amount", "Waveform", LookPage::audioViz, "WAVEFORM",
      "A scrolling waveform of the last seconds, color-coded by frequency: lows red, mids green, highs blue.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::wfAmount, nullptr, false },
    { "wf_ring", "Ring", LookPage::audioViz, "",
      "Morph from a band across the frame to a ring around the lyrics.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::wfRing, nullptr, false },
    { "wf_height", "Height", LookPage::audioViz, "",
      "How tall the waveform reaches.",
      0.0f, 1.0f, 0.4f, ControlUnit::percent, nullptr, &CreativeEffects::wfHeight, nullptr, false },
    { "wf_y", "Position", LookPage::audioViz, "",
      "Band position: -100% top, 0% center, +100% bottom. Also sizes the ring.",
      -1.0f, 1.0f, 0.7f, ControlUnit::percent, nullptr, &CreativeEffects::wfY, nullptr, false },
    { "wf_seconds", "History", LookPage::audioViz, "",
      "Seconds of sound shown across the band or around the ring.",
      1.0f, 10.0f, 4.0f, ControlUnit::seconds, nullptr, &CreativeEffects::wfSeconds, nullptr, false },
    { "wf_mirror", "Mirror", LookPage::audioViz, "",
      "Draw the waveform above and below its center line.",
      0.0f, 1.0f, 1.0f, ControlUnit::toggle, nullptr, &CreativeEffects::wfMirror, nullptr, false },
    { "wf_colour", "Color coding", LookPage::audioViz, "",
      "0%: lyric color only. 100%: full frequency colors.",
      0.0f, 1.0f, 0.8f, ControlUnit::percent, nullptr, &CreativeEffects::wfColour, nullptr, false },
    // --- levelMeters
    { "byp_meter", "Bypass Level meters", LookPage::levelMeters, "",
      "Mute the level meters without changing their settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypMeter, nullptr, true },
    { "vm_amount", "Level meters", LookPage::levelMeters, "SIDE METERS",
      "Two peak meters at the sides of the frame: the left and right channels in dBFS.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::vmAmount, nullptr, false },
    { "vm_style", "Style", LookPage::levelMeters, "",
      "Color bars: green, yellow from -18 dB, red at 0 dB. Gradient: your two hues from bottom to top. Background: the meter lightens a dark background or darkens a light one.",
      0.0f, 2.0f, 0.0f, ControlUnit::choice, nullptr, &CreativeEffects::vmStyle, "Color bars|Gradient|Background", false },
    { "vm_width", "Width", LookPage::levelMeters, "",
      "How wide each meter is.",
      0.0f, 1.0f, 0.35f, ControlUnit::percent, nullptr, &CreativeEffects::vmWidth, nullptr, false },
    { "vm_length", "Length", LookPage::levelMeters, "",
      "How much of the frame's height the meters span.",
      0.2f, 1.0f, 0.7f, ControlUnit::percent, nullptr, &CreativeEffects::vmLength, nullptr, false },
    { "vm_floor", "Range", LookPage::levelMeters, "",
      "The quietest level shown at the bottom of the meter (0 dB is the top).",
      -72.0f, -24.0f, -48.0f, ControlUnit::decibels, nullptr, &CreativeEffects::vmFloor, nullptr, false },
    { "vm_hold", "Peak hold", LookPage::levelMeters, "",
      "Keep a line at the loudest peak of the last moment and a half.",
      0.0f, 1.0f, 1.0f, ControlUnit::toggle, nullptr, &CreativeEffects::vmHold, nullptr, false },
    { "vm_hologram", "Hologram", LookPage::levelMeters, "BACKGROUND STYLE",
      "Background style: scanlines, bright edges and a color fringe, like a projected hologram.",
      0.0f, 1.0f, 1.0f, ControlUnit::toggle, nullptr, &CreativeEffects::vmHologram, nullptr, false },
    { "vm_bottom_hue", "Bottom color", LookPage::levelMeters, "GRADIENT STYLE",
      "Gradient style: the color at the bottom of the meter.",
      0.0f, 360.0f, 190.0f, ControlUnit::degrees, nullptr, &CreativeEffects::vmBottomHue, nullptr, false },
    { "vm_top_hue", "Top color", LookPage::levelMeters, "",
      "Gradient style: the color at the top of the meter.",
      0.0f, 360.0f, 300.0f, ControlUnit::degrees, nullptr, &CreativeEffects::vmTopHue, nullptr, false },
    // --- loudness
    { "byp_loud", "Bypass Loudness art", LookPage::loudness, "",
      "Mute the loudness art without changing its settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypLoud, nullptr, true },
    { "lu_target", "Target", LookPage::loudness, "LOUDNESS",
      "Reference loudness for everything on this page. Louder passages flare past the sun's ring, light the skyline's windows and turn the colors loud.",
      -30.0f, -6.0f, -14.0f, ControlUnit::lufs, nullptr, &CreativeEffects::luTarget, nullptr, false },
    { "lu_amount", "Sun / moon", LookPage::loudness, "SUN / MOON",
      "Visualize loudness (LUFS, ITU-R BS.1770) as a sun or a moon behind the lyrics.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::luAmount, nullptr, false },
    { "lu_style", "Style", LookPage::loudness, "",
      "0%: a sun whose size follows momentary loudness, flaring past the Target. 100%: a crescent moon whose halo glows past the Target. In between, one turns into the other.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::luStyle, nullptr, false },
    { "lu_size", "Size", LookPage::loudness, "",
      "Size of the sun or moon.",
      0.0f, 1.0f, 0.6f, ControlUnit::percent, nullptr, &CreativeEffects::luSize, nullptr, false },
    { "lu_glow", "Glow", LookPage::loudness, "",
      "How brightly the sun and the moon shine: 50% is the usual light, 100% about twice as much. Towards 0% the sun becomes a dimmer, crisp disc and the moon a faint one.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::luGlow, nullptr, false },
    { "lu_edge", "Edge glow", LookPage::loudness, "",
      "Brightness and glow of the sun's ring and the moon's halo: 0% leaves a faint ring and no halo; 100% a bright, glowing ring and a wide halo.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::luEdge, nullptr, false },
    { "lu_hue", "Color", LookPage::loudness, "",
      "Color of the loudness art (Color mix sets how much of it shows).",
      0.0f, 360.0f, 40.0f, ControlUnit::degrees, nullptr, &CreativeEffects::luHue, nullptr, false },
    { "lu_colour", "Color mix", LookPage::loudness, "",
      "0%: lyric color. 100%: fully in the color above.",
      0.0f, 1.0f, 0.6f, ControlUnit::percent, nullptr, &CreativeEffects::luColour, nullptr, false },
    { "sk_amount", "Skyline", LookPage::loudness, "SKYLINE",
      "A night city along the bottom: each tower is half a second of the song's loudness, scrolling in from the right in front of a dimmer skyline. Louder passages build taller towers.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::skAmount, nullptr, false },
    { "sk_height", "Height", LookPage::loudness, "",
      "How tall the loudest buildings reach.",
      0.1f, 1.0f, 0.45f, ControlUnit::percent, nullptr, &CreativeEffects::skHeight, nullptr, false },
    { "sk_seconds", "History", LookPage::loudness, "",
      "Seconds of the song across the skyline.",
      10.0f, 60.0f, 30.0f, ControlUnit::seconds, nullptr, &CreativeEffects::skSeconds, nullptr, false },
    { "sk_windows", "Lit windows", LookPage::loudness, "",
      "Windows flicker on and off with the music: louder moments light more of them, and towers that passed the Target light up most.",
      0.0f, 1.0f, 1.0f, ControlUnit::toggle, nullptr, &CreativeEffects::skWindows, nullptr, false },
    { "sk_diverse", "Window color diversity", LookPage::loudness, "",
      "Buildings with yellow windows that light with the bass, and buildings with orange windows that light with the mids.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::skDiverse, nullptr, false },
    { "sk_yellow", "Yellow share", LookPage::loudness, "",
      "With Window color diversity on: how many buildings have yellow (bass) windows; the rest are orange (mids).",
      0.0f, 1.0f, 0.85f, ControlUnit::percent, nullptr, &CreativeEffects::skYellow, nullptr, false },
    { "sk_shift", "Color follows loudness", LookPage::loudness, "",
      "Blend from the quiet color to the loud color as the song's overall (integrated) loudness nears the Target. Off: the quiet color only.",
      0.0f, 1.0f, 1.0f, ControlUnit::toggle, nullptr, &CreativeEffects::skShift, nullptr, false },
    { "sk_quiet_hue", "Quiet color", LookPage::loudness, "",
      "The skyline's color in quiet songs (or always, with Color follows loudness off).",
      0.0f, 360.0f, 220.0f, ControlUnit::degrees, nullptr, &CreativeEffects::skQuietHue, nullptr, false },
    { "sk_loud_hue", "Loud color", LookPage::loudness, "",
      "The skyline's color once the song is as loud as the Target.",
      0.0f, 360.0f, 330.0f, ControlUnit::degrees, nullptr, &CreativeEffects::skLoudHue, nullptr, false },
    { "au_amount", "Aurora", LookPage::loudness, "AURORA",
      "Curtains of light across the top: their height follows the last few seconds of loudness, their shimmer the moment.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::auAmount, nullptr, false },
    { "au_height", "Height", LookPage::loudness, "",
      "How far down the curtains reach at full loudness.",
      0.1f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::auHeight, nullptr, false },
    { "au_shimmer", "Shimmer", LookPage::loudness, "",
      "How fast and strongly the curtains ripple with the music.",
      0.0f, 1.0f, 0.4f, ControlUnit::percent, nullptr, &CreativeEffects::auShimmer, nullptr, false },
    { "au_glow", "Reactive glow", LookPage::loudness, "",
      "How much brighter the curtains glow as the music hits: 0% keeps a steady brightness.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::auGlow, nullptr, false },
    { "au_shift", "Color follows loudness", LookPage::loudness, "",
      "Blend from the quiet color to the loud color as the song's overall (integrated) loudness nears the Target. Off: the quiet color only.",
      0.0f, 1.0f, 1.0f, ControlUnit::toggle, nullptr, &CreativeEffects::auShift, nullptr, false },
    { "au_quiet_hue", "Quiet color", LookPage::loudness, "",
      "The aurora's color in quiet songs (or always, with Color follows loudness off).",
      0.0f, 360.0f, 150.0f, ControlUnit::degrees, nullptr, &CreativeEffects::auQuietHue, nullptr, false },
    { "au_loud_hue", "Loud color", LookPage::loudness, "",
      "The aurora's color once the song is as loud as the Target.",
      0.0f, 360.0f, 290.0f, ControlUnit::degrees, nullptr, &CreativeEffects::auLoudHue, nullptr, false },
    // --- spectrum
    { "byp_spec", "Bypass Spectrum", LookPage::spectrum, "",
      "Mute the spectrum without changing its settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypSpec, nullptr, true },
    { "sp_amount", "Spectrum", LookPage::spectrum, "SPECTRUM",
      "The frequency spectrum on a logarithmic scale, 20 Hz to 20 kHz, as a line across the frame.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::spAmount, nullptr, false },
    { "sp_fft", "FFT size", LookPage::spectrum, "",
      "More points resolve low notes more finely but react a little more slowly.",
      0.0f, 2.0f, 1.0f, ControlUnit::choice, nullptr, &CreativeEffects::spFft, "1024|2048|4096", false },
    { "sp_smooth", "Smoothing", LookPage::spectrum, "",
      "Averages the last moments of sound: 0% jumps with every hit, 100% flows slowly.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::spSmooth, nullptr, false },
    { "sp_tilt", "Tilt", LookPage::spectrum, "",
      "Raises the highs by this many dB per octave so a full mix reads level across the frame (4.5 dB is usual).",
      0.0f, 6.0f, 4.5f, ControlUnit::decibelsPerOctave, nullptr, &CreativeEffects::spTilt, nullptr, false },
    { "sp_height", "Height", LookPage::spectrum, "",
      "How tall the spectrum reaches.",
      0.1f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::spHeight, nullptr, false },
    { "sp_width", "Thickness", LookPage::spectrum, "",
      "Line thickness.",
      0.0f, 1.0f, 0.3f, ControlUnit::percent, nullptr, &CreativeEffects::spWidth, nullptr, false },
    { "sp_hue", "Color", LookPage::spectrum, "",
      "Color of the line (Color mix sets how much of it shows).",
      0.0f, 360.0f, 200.0f, ControlUnit::degrees, nullptr, &CreativeEffects::spHue, nullptr, false },
    { "sp_colour", "Color mix", LookPage::spectrum, "",
      "0%: lyric color. 100%: fully in the color above.",
      0.0f, 1.0f, 0.6f, ControlUnit::percent, nullptr, &CreativeEffects::spColour, nullptr, false },
    // --- stereometer
    { "byp_stereo", "Bypass Stereometer", LookPage::stereometer, "",
      "Mute the stereometer without changing its settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypStereo, nullptr, true },
    { "st_amount", "Stereometer", LookPage::stereometer, "STEREOMETER",
      "How wide the sound is: mono sound makes a vertical line, wide sound spreads sideways, out-of-phase sound lies flat.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::stAmount, nullptr, false },
    { "st_mode", "Display", LookPage::stereometer, "",
      "Polar: a half circle of sample dots. Lissajous: the classic goniometer diamond.",
      0.0f, 1.0f, 0.0f, ControlUnit::choice, nullptr, &CreativeEffects::stMode, "Polar|Lissajous", false },
    { "st_size", "Size", LookPage::stereometer, "",
      "Size of the stereometer: at 100% it is nearly twice the frame's height.",
      0.05f, 1.0f, 0.16f, ControlUnit::percent, nullptr, &CreativeEffects::stSize, nullptr, false },
    { "st_x", "Horizontal", LookPage::stereometer, "",
      "Position across the frame: -100% left, +100% right.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::stX, nullptr, false },
    { "st_y", "Vertical", LookPage::stereometer, "",
      "Position up the frame: -100% top, +100% bottom.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::stY, nullptr, false },
    { "st_labels", "L / R labels", LookPage::stereometer, "",
      "Show the L and R labels at the left and right channel guides.",
      0.0f, 1.0f, 1.0f, ControlUnit::toggle, nullptr, &CreativeEffects::stLabels, nullptr, false },
    { "st_hue", "Color", LookPage::stereometer, "",
      "Color of the dots (Color mix sets how much of it shows).",
      0.0f, 360.0f, 180.0f, ControlUnit::degrees, nullptr, &CreativeEffects::stHue, nullptr, false },
    { "st_colour", "Color mix", LookPage::stereometer, "",
      "0%: lyric color. 100%: fully in the color above.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::stColour, nullptr, false },
    // --- light
    { "glow", "Glow", LookPage::light, "GLOW & BLOOM",
      "Soft light around the letters. On Watercolor it is a pigment halo; on light paper the cutouts lift off the page. Values above 100% intensify it.",
      0.0f, 3.0f, 0.5f, ControlUnit::percent, &LookParams::glow, nullptr, nullptr, false },
    { "bloom", "Bloom", LookPage::light, "",
      "A wider, fainter halo around bright areas",
      0.0f, 1.0f, 0.3f, ControlUnit::percent, &LookParams::bloom, nullptr, nullptr, false },
    { "blur", "Blur", LookPage::light, "BLUR & SHARPEN",
      "A Gaussian blur of the whole picture: soft focus at low values, out of focus at high ones",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::blur, nullptr, false },
    { "sharpen", "Sharpen", LookPage::light, "",
      "Crisper edges and fine detail across the whole picture (an unsharp mask); high values add a halo along edges",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::sharpen, nullptr, false },
    { "shadow_brightness", "Shadow", LookPage::light, "SHADOW",
      "How strong the lyric shadow is. Zero turns it off.",
      0.0f, 1.0f, 0.3f, ControlUnit::percent, &LookParams::shadowBrightness, nullptr, nullptr, false },
    { "shadow_offset_x", "Horizontal", LookPage::light, "",
      "Horizontal shadow offset in output pixels",
      -20.0f, 20.0f, 2.0f, ControlUnit::pixels, &LookParams::shadowOffsetX, nullptr, nullptr, false },
    { "shadow_offset_y", "Vertical", LookPage::light, "",
      "Vertical shadow offset in output pixels",
      -20.0f, 20.0f, 2.0f, ControlUnit::pixels, &LookParams::shadowOffsetY, nullptr, nullptr, false },
    { "shadow_blur", "Softness", LookPage::light, "",
      "Shadow softness",
      0.0f, 20.0f, 4.0f, ControlUnit::plain, &LookParams::shadowBlur, nullptr, nullptr, false },
    // --- crt
    { "byp_crt", "Bypass CRT texture", LookPage::crt, "",
      "Mute CRT texture without changing its settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypCrt, nullptr, true },
    { "scanlines", "Scanlines", LookPage::crt, "SCREEN",
      "CRT scanline intensity",
      0.0f, 1.0f, 0.2f, ControlUnit::percent, &LookParams::scanlines, nullptr, nullptr, false },
    { "warp", "Curvature", LookPage::crt, "",
      "CRT screen curvature",
      0.0f, 1.0f, 0.1f, ControlUnit::percent, &LookParams::warp, nullptr, nullptr, false },
    { "chromatic", "RGB split", LookPage::crt, "",
      "Separate the red, green and blue channels at edges",
      0.0f, 1.0f, 0.1f, ControlUnit::percent, &LookParams::chromatic, nullptr, nullptr, false },
    { "noise", "Noise", LookPage::crt, "TEXTURE",
      "Fine analog noise",
      0.0f, 1.0f, 0.05f, ControlUnit::percent, &LookParams::noise, nullptr, nullptr, false },
    { "crt_static", "Static", LookPage::crt, "",
      "CRT static amount",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, &LookParams::crtStatic, nullptr, nullptr, false },
    { "static_brightness", "Static level", LookPage::crt, "",
      "Static brightness",
      0.0f, 1.0f, 0.3f, ControlUnit::percent, &LookParams::staticBrightness, nullptr, nullptr, false },
    { "film_grain", "Film grain", LookPage::crt, "",
      "Cinematic grain texture",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, &LookParams::filmGrain, nullptr, nullptr, false },
    // --- prism
    { "byp_prism", "Bypass Prism & echo", LookPage::prism, "",
      "Mute Prism & echo without changing its settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypPrism, nullptr, true },
    { "prism_amount", "Split", LookPage::prism, "COLOR SPLIT",
      "Separate color channels along the chosen direction for a prismatic edge. Zero disables the split.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::prismAmount, nullptr, false },
    { "prism_angle", "Direction", LookPage::prism, "",
      "Rotate the direction of the color-channel split. Increase Split to reveal the effect.",
      0.0f, 360.0f, 0.0f, ControlUnit::degrees, nullptr, &CreativeEffects::prismAngle, nullptr, false },
    { "echo_amount", "Echo", LookPage::prism, "OFFSET ECHO",
      "Blend in spatially offset, colored copies of the lyrics. This is a static offset, not a time delay or motion trail.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::echoAmount, nullptr, false },
    { "echo_spread", "Spread", LookPage::prism, "",
      "Set the distance between the lyrics and their colored copies. Increase Echo to reveal the effect.",
      0.0f, 1.0f, 0.35f, ControlUnit::percent, nullptr, &CreativeEffects::echoSpread, nullptr, false },
    // --- backdrop
    { "gradient_amount", "Gradient", LookPage::backdrop, "BACKDROP",
      "Add a colored gradient behind the lyrics. Zero leaves the existing background unchanged.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::gradientAmount, nullptr, false },
    { "gradient_hue", "Color", LookPage::backdrop, "",
      "Choose the backdrop gradient color. Increase Gradient to reveal the effect.",
      0.0f, 360.0f, 240.0f, ControlUnit::degrees, nullptr, &CreativeEffects::gradientHue, nullptr, false },
    { "gradient_angle", "Angle", LookPage::backdrop, "",
      "Rotate the backdrop gradient direction. Increase Gradient to reveal the effect.",
      0.0f, 360.0f, 45.0f, ControlUnit::degrees, nullptr, &CreativeEffects::gradientAngle, nullptr, false },
    { "bg_rotation", "Rotate", LookPage::backdrop, "BACKDROP TRANSFORM",
      "Rotates the backdrop layers (lyric shadow and light leak) around the frame center",
      0.0f, 360.0f, 0.0f, ControlUnit::degrees, &LookParams::bgRotation, nullptr, nullptr, false },
    { "bg_scale", "Scale", LookPage::backdrop, "",
      "Magnifies the backdrop layers (lyric shadow and light leak); 1x is the original scale",
      0.1f, 2.0f, 1.0f, ControlUnit::multiplier, &LookParams::bgScale, nullptr, nullptr, false },
    { "bg_blur", "Blur", LookPage::backdrop, "",
      "Softens the backdrop: blurs the lyric shadow and spreads the light leak",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, &LookParams::bgBlur, nullptr, nullptr, false },
    { "light_leak", "Light leak", LookPage::backdrop, "LIGHT LEAK & TINT",
      "Glow bleeding in from the corners, like light leaking into a film camera",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, &LookParams::lightLeak, nullptr, nullptr, false },
    { "light_leak_hue", "Leak color", LookPage::backdrop, "",
      "Light-leak color",
      0.0f, 360.0f, 30.0f, ControlUnit::degrees, &LookParams::lightLeakHue, nullptr, nullptr, false },
    { "color_tint", "Scene tint", LookPage::backdrop, "",
      "Overall scene color tint",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, &LookParams::colorTint, nullptr, nullptr, false },
    // --- camera
    { "camera_zoom", "Zoom", LookPage::camera, "CAMERA",
      "Camera magnification; 1x shows the original framing",
      0.5f, 2.0f, 1.0f, ControlUnit::multiplier, &LookParams::cameraZoom, nullptr, nullptr, false },
    { "camera_rotation", "Rotation", LookPage::camera, "",
      "Rotate the camera; 0 degrees is level",
      -180.0f, 180.0f, 0.0f, ControlUnit::degrees, &LookParams::cameraRotation, nullptr, nullptr, false },
    { "vignette_amount", "Vignette", LookPage::frame, "FRAME",
      "Add soft shading around the edges to draw attention to the lyrics. Zero adds no extra shading.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::vignetteAmount, nullptr, false },
    { "letterbox_amount", "Letterbox", LookPage::frame, "",
      "Frame with background-colored bars at the top and bottom. The percentage is the height of each bar.",
      0.0f, 0.22f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::letterboxAmount, nullptr, false },
    // --- grade
    { "grade_exposure", "Exposure", LookPage::grade, "GRADE",
      "Brighten or darken the finished image in stops. Zero keeps the original exposure.",
      -2.0f, 2.0f, 0.0f, ControlUnit::stops, nullptr, &CreativeEffects::gradeExposure, nullptr, false },
    { "grade_contrast", "Contrast", LookPage::grade, "",
      "Adjust the separation between dark and light tones. 1x keeps the original contrast.",
      0.5f, 2.0f, 1.0f, ControlUnit::multiplier, nullptr, &CreativeEffects::gradeContrast, nullptr, false },
    { "grade_saturation", "Saturation", LookPage::grade, "",
      "Control color intensity: 0% is monochrome, 100% keeps the original color.",
      0.0f, 2.0f, 1.0f, ControlUnit::percent, nullptr, &CreativeEffects::gradeSaturation, nullptr, false },
    { "grade_warmth", "Warmth", LookPage::grade, "",
      "Shift the image toward cool blue or warm amber. Zero leaves the color balance unchanged.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::gradeWarmth, nullptr, false },
    { "grade_tint", "Tint", LookPage::grade, "",
      "Shift the image toward green (negative) or magenta (positive).",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::gradeTint, nullptr, false },
    { "grade_vibrance", "Vibrance", LookPage::grade, "",
      "Richer color in the muted areas, leaving already strong colors (and skin-like tones) mostly alone.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::gradeVibrance, nullptr, false },
    { "grade_shadows", "Shadows", LookPage::grade, "TONE",
      "Lift (positive) or crush (negative) the darkest tones.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::gradeShadows, nullptr, false },
    { "grade_midtones", "Midtones", LookPage::grade, "",
      "Brighten or darken the middle tones without moving black and white.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::gradeMidtones, nullptr, false },
    { "grade_highlights", "Highlights", LookPage::grade, "",
      "Brighten or pull down the brightest tones.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::gradeHighlights, nullptr, false },
    { "grade_fade", "Fade", LookPage::grade, "",
      "Faded film: raise the blacks and soften the whites.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::gradeFade, nullptr, false },
    { "grade_shadow_hue", "Shadow color", LookPage::grade, "SPLIT TONING",
      "The color pushed into the dark tones.",
      0.0f, 360.0f, 215.0f, ControlUnit::degrees, nullptr, &CreativeEffects::gradeShadowHue, nullptr, false },
    { "grade_shadow_amount", "Shadow tint", LookPage::grade, "",
      "How strongly the dark tones take the shadow color.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::gradeShadowAmount, nullptr, false },
    { "grade_highlight_hue", "Highlight color", LookPage::grade, "",
      "The color pushed into the bright tones.",
      0.0f, 360.0f, 40.0f, ControlUnit::degrees, nullptr, &CreativeEffects::gradeHighlightHue, nullptr, false },
    { "grade_highlight_amount", "Highlight tint", LookPage::grade, "",
      "How strongly the bright tones take the highlight color.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::gradeHighlightAmount, nullptr, false },
    { "grade_balance", "Balance", LookPage::grade, "",
      "Where shadows end and highlights begin: negative gives more to the highlight color, positive to the shadows.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::gradeBalance, nullptr, false },
    { "curve_black", "Curve: black point", LookPage::grade, "CURVES",
      "The master curve at black: up lifts the darkest tones (a faded, matte look), down has no further to go. Drag the points of the curve above.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::curveBlack, nullptr, false },
    { "curve_shadows", "Curve: shadows", LookPage::grade, "",
      "The master curve a quarter of the way up: up opens the shadows, down deepens them. Drag the points of the curve above.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::curveShadows, nullptr, false },
    { "curve_mids", "Curve: midtones", LookPage::grade, "",
      "The master curve at the middle: up brightens the picture without moving black or white, down darkens it. Drag the points of the curve above.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::curveMids, nullptr, false },
    { "curve_highlights", "Curve: highlights", LookPage::grade, "",
      "The master curve three quarters of the way up: up brightens the highlights, down holds them back. Shadows down and highlights up is the classic S-curve. Drag the points of the curve above.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::curveHighlights, nullptr, false },
    { "curve_white", "Curve: white point", LookPage::grade, "",
      "The master curve at white: down dims the brightest tones. Drag the points of the curve above.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::curveWhite, nullptr, false },
    { "curve_red_shadows", "Red curve: shadows", LookPage::grade, "",
      "The red curve in the shadows: up adds red there, down takes it away (towards its opposite color). Drag the points of the curve above.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::curveRedShadows, nullptr, false },
    { "curve_red_mids", "Red curve: midtones", LookPage::grade, "",
      "The red curve in the midtones: up adds red there, down takes it away (towards its opposite color). Drag the points of the curve above.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::curveRedMids, nullptr, false },
    { "curve_red_highlights", "Red curve: highlights", LookPage::grade, "",
      "The red curve in the highlights: up adds red there, down takes it away (towards its opposite color). Drag the points of the curve above.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::curveRedHighlights, nullptr, false },
    { "curve_green_shadows", "Green curve: shadows", LookPage::grade, "",
      "The green curve in the shadows: up adds green there, down takes it away (towards its opposite color). Drag the points of the curve above.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::curveGreenShadows, nullptr, false },
    { "curve_green_mids", "Green curve: midtones", LookPage::grade, "",
      "The green curve in the midtones: up adds green there, down takes it away (towards its opposite color). Drag the points of the curve above.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::curveGreenMids, nullptr, false },
    { "curve_green_highlights", "Green curve: highlights", LookPage::grade, "",
      "The green curve in the highlights: up adds green there, down takes it away (towards its opposite color). Drag the points of the curve above.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::curveGreenHighlights, nullptr, false },
    { "curve_blue_shadows", "Blue curve: shadows", LookPage::grade, "",
      "The blue curve in the shadows: up adds blue there, down takes it away (towards its opposite color). Drag the points of the curve above.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::curveBlueShadows, nullptr, false },
    { "curve_blue_mids", "Blue curve: midtones", LookPage::grade, "",
      "The blue curve in the midtones: up adds blue there, down takes it away (towards its opposite color). Drag the points of the curve above.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::curveBlueMids, nullptr, false },
    { "curve_blue_highlights", "Blue curve: highlights", LookPage::grade, "",
      "The blue curve in the highlights: up adds blue there, down takes it away (towards its opposite color). Drag the points of the curve above.",
      -1.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::curveBlueHighlights, nullptr, false },
    { "grade_lut_amount", "LUT strength", LookPage::grade, "LUT",
      "How much of the loaded .cube LUT to apply, after the grade above. Load a LUT with the button above.",
      0.0f, 1.0f, 1.0f, ControlUnit::percent, nullptr, &CreativeEffects::gradeLutAmount, nullptr, false },
    // --- audio
    { "sensitivity", "Intensity", LookPage::audio, "RESPONSE",
      "How strongly the look reacts to the audio; 1x is normal",
      0.0f, 2.0f, 1.0f, ControlUnit::multiplier, &LookParams::sensitivity, nullptr, nullptr, false },
    { "bass_sens", "Bass", LookPage::audio, "",
      "Low-frequency response; 1x is normal sensitivity",
      0.0f, 2.0f, 1.0f, ControlUnit::multiplier, &LookParams::bassSens, nullptr, nullptr, false },
    { "mid_sens", "Mids", LookPage::audio, "",
      "Mid-frequency response; 1x is normal sensitivity",
      0.0f, 2.0f, 1.0f, ControlUnit::multiplier, &LookParams::midSens, nullptr, nullptr, false },
    { "treble_sens", "Treble", LookPage::audio, "",
      "High-frequency response; 1x is normal sensitivity",
      0.0f, 2.0f, 1.0f, ControlUnit::multiplier, &LookParams::trebleSens, nullptr, nullptr, false },
    // --- beat
    { "byp_beat", "Bypass Beat choreography", LookPage::beat, "",
      "Mute Beat choreography without changing its settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypBeat, nullptr, true },
    { "beat_amount", "Amount", LookPage::beat, "BEAT CHOREOGRAPHY",
      "Master strength of every pulse below. Pulses follow the DAW's tempo and bar position (120 BPM if the host provides none).",
      0.0f, 1.0f, 1.0f, ControlUnit::percent, nullptr, &CreativeEffects::beatAmount, nullptr, false },
    { "beat1_target", "Target", LookPage::beat, "PULSE 1",
      "The control this pulse moves. None switches the pulse off.",
      0.0f, 255.0f, 0.0f, ControlUnit::choice, nullptr, &CreativeEffects::beat1Target, "@targets", false },
    { "beat1_source", "Follows", LookPage::beat, "",
      "What drives this pulse: the song's beat grid, or the level of one audio band (the slot then follows the music continuously).",
      0.0f, 3.0f, 0.0f, ControlUnit::choice, nullptr, &CreativeEffects::beat1Source, "On the beat|Bass level|Mids level|Treble level", false },
    { "beat1_depth", "Depth", LookPage::beat, "",
      "How far each pulse pushes the target, as a share of its full range. Negative values pull it down instead.",
      -1.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::beat1Depth, nullptr, false },
    { "beat1_rate", "Rate", LookPage::beat, "",
      "How often it pulses: 1/4 is every beat, 1/2 every other beat, 1/8 twice per beat.",
      0.0f, 5.0f, 3.0f, ControlUnit::choice, nullptr, &CreativeEffects::beat1Rate, "2 bars|1 bar|1/2|1/4|1/8|1/16", false },
    { "beat1_triplet", "Triplet", LookPage::beat, "",
      "Three pulses in the time of two at the chosen rate.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::beat1Triplet, nullptr, false },
    { "beat1_attack", "Attack", LookPage::beat, "",
      "Rise time of each pulse, as a share of its length. Low values hit instantly; high values swell in.",
      0.0f, 1.0f, 0.08f, ControlUnit::percent, nullptr, &CreativeEffects::beat1Attack, nullptr, false },
    { "beat1_curve", "Curve", LookPage::beat, "",
      "Shape of the fall back: 0% is a sharp, punchy decay; 100% is a smooth, even glide.",
      0.0f, 1.0f, 0.6f, ControlUnit::percent, nullptr, &CreativeEffects::beat1Curve, nullptr, false },
    { "beat1_offset", "Offset", LookPage::beat, "",
      "Move the pulse later within its step: 50% at a 1/4 rate lands on the off-beats.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::beat1Offset, nullptr, false },
    { "beat2_target", "Target", LookPage::beat, "PULSE 2",
      "The control this pulse moves. None switches the pulse off.",
      0.0f, 255.0f, 0.0f, ControlUnit::choice, nullptr, &CreativeEffects::beat2Target, "@targets", false },
    { "beat2_source", "Follows", LookPage::beat, "",
      "What drives this pulse: the song's beat grid, or the level of one audio band (the slot then follows the music continuously).",
      0.0f, 3.0f, 0.0f, ControlUnit::choice, nullptr, &CreativeEffects::beat2Source, "On the beat|Bass level|Mids level|Treble level", false },
    { "beat2_depth", "Depth", LookPage::beat, "",
      "How far each pulse pushes the target, as a share of its full range. Negative values pull it down instead.",
      -1.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::beat2Depth, nullptr, false },
    { "beat2_rate", "Rate", LookPage::beat, "",
      "How often it pulses: 1/4 is every beat, 1/2 every other beat, 1/8 twice per beat.",
      0.0f, 5.0f, 3.0f, ControlUnit::choice, nullptr, &CreativeEffects::beat2Rate, "2 bars|1 bar|1/2|1/4|1/8|1/16", false },
    { "beat2_triplet", "Triplet", LookPage::beat, "",
      "Three pulses in the time of two at the chosen rate.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::beat2Triplet, nullptr, false },
    { "beat2_attack", "Attack", LookPage::beat, "",
      "Rise time of each pulse, as a share of its length. Low values hit instantly; high values swell in.",
      0.0f, 1.0f, 0.08f, ControlUnit::percent, nullptr, &CreativeEffects::beat2Attack, nullptr, false },
    { "beat2_curve", "Curve", LookPage::beat, "",
      "Shape of the fall back: 0% is a sharp, punchy decay; 100% is a smooth, even glide.",
      0.0f, 1.0f, 0.6f, ControlUnit::percent, nullptr, &CreativeEffects::beat2Curve, nullptr, false },
    { "beat2_offset", "Offset", LookPage::beat, "",
      "Move the pulse later within its step: 50% at a 1/4 rate lands on the off-beats.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::beat2Offset, nullptr, false },
    { "beat3_target", "Target", LookPage::beat, "PULSE 3",
      "The control this pulse moves. None switches the pulse off.",
      0.0f, 255.0f, 0.0f, ControlUnit::choice, nullptr, &CreativeEffects::beat3Target, "@targets", false },
    { "beat3_source", "Follows", LookPage::beat, "",
      "What drives this pulse: the song's beat grid, or the level of one audio band (the slot then follows the music continuously).",
      0.0f, 3.0f, 0.0f, ControlUnit::choice, nullptr, &CreativeEffects::beat3Source, "On the beat|Bass level|Mids level|Treble level", false },
    { "beat3_depth", "Depth", LookPage::beat, "",
      "How far each pulse pushes the target, as a share of its full range. Negative values pull it down instead.",
      -1.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::beat3Depth, nullptr, false },
    { "beat3_rate", "Rate", LookPage::beat, "",
      "How often it pulses: 1/4 is every beat, 1/2 every other beat, 1/8 twice per beat.",
      0.0f, 5.0f, 3.0f, ControlUnit::choice, nullptr, &CreativeEffects::beat3Rate, "2 bars|1 bar|1/2|1/4|1/8|1/16", false },
    { "beat3_triplet", "Triplet", LookPage::beat, "",
      "Three pulses in the time of two at the chosen rate.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::beat3Triplet, nullptr, false },
    { "beat3_attack", "Attack", LookPage::beat, "",
      "Rise time of each pulse, as a share of its length. Low values hit instantly; high values swell in.",
      0.0f, 1.0f, 0.08f, ControlUnit::percent, nullptr, &CreativeEffects::beat3Attack, nullptr, false },
    { "beat3_curve", "Curve", LookPage::beat, "",
      "Shape of the fall back: 0% is a sharp, punchy decay; 100% is a smooth, even glide.",
      0.0f, 1.0f, 0.6f, ControlUnit::percent, nullptr, &CreativeEffects::beat3Curve, nullptr, false },
    { "beat3_offset", "Offset", LookPage::beat, "",
      "Move the pulse later within its step: 50% at a 1/4 rate lands on the off-beats.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::beat3Offset, nullptr, false },
    { "beat4_target", "Target", LookPage::beat, "PULSE 4",
      "The control this pulse moves. None switches the pulse off.",
      0.0f, 255.0f, 0.0f, ControlUnit::choice, nullptr, &CreativeEffects::beat4Target, "@targets", false },
    { "beat4_source", "Follows", LookPage::beat, "",
      "What drives this pulse: the song's beat grid, or the level of one audio band (the slot then follows the music continuously).",
      0.0f, 3.0f, 0.0f, ControlUnit::choice, nullptr, &CreativeEffects::beat4Source, "On the beat|Bass level|Mids level|Treble level", false },
    { "beat4_depth", "Depth", LookPage::beat, "",
      "How far each pulse pushes the target, as a share of its full range. Negative values pull it down instead.",
      -1.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::beat4Depth, nullptr, false },
    { "beat4_rate", "Rate", LookPage::beat, "",
      "How often it pulses: 1/4 is every beat, 1/2 every other beat, 1/8 twice per beat.",
      0.0f, 5.0f, 3.0f, ControlUnit::choice, nullptr, &CreativeEffects::beat4Rate, "2 bars|1 bar|1/2|1/4|1/8|1/16", false },
    { "beat4_triplet", "Triplet", LookPage::beat, "",
      "Three pulses in the time of two at the chosen rate.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::beat4Triplet, nullptr, false },
    { "beat4_attack", "Attack", LookPage::beat, "",
      "Rise time of each pulse, as a share of its length. Low values hit instantly; high values swell in.",
      0.0f, 1.0f, 0.08f, ControlUnit::percent, nullptr, &CreativeEffects::beat4Attack, nullptr, false },
    { "beat4_curve", "Curve", LookPage::beat, "",
      "Shape of the fall back: 0% is a sharp, punchy decay; 100% is a smooth, even glide.",
      0.0f, 1.0f, 0.6f, ControlUnit::percent, nullptr, &CreativeEffects::beat4Curve, nullptr, false },
    { "beat4_offset", "Offset", LookPage::beat, "",
      "Move the pulse later within its step: 50% at a 1/4 rate lands on the off-beats.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::beat4Offset, nullptr, false },
    { "drop_amount", "Drop hits", LookPage::beat, "DROPS",
      "How strongly this look reacts to drop markers on the timeline (flash, zoom punch, glitch or glow burst).",
      0.0f, 1.0f, 1.0f, ControlUnit::percent, nullptr, &CreativeEffects::dropAmount, nullptr, false },
    // --- repetition
    { "byp_rep", "Bypass Repetition", LookPage::repetition, "",
      "Mute Repetition without changing its settings.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::bypRep, nullptr, true },
    { "rep_amount", "Repetition", LookPage::repetition, "RESPONSE",
      "How strongly a repeated line changes each time it returns. Repeats are counted from earlier lines of the script, whether or not they have played; the first time a line appears it is unchanged.",
      0.0f, 1.0f, 0.0f, ControlUnit::percent, nullptr, &CreativeEffects::repAmount, nullptr, false },
    { "rep_direction", "Direction", LookPage::repetition, "",
      "Positive: each repeat grows, glows and intensifies. Negative: each repeat looks like a photocopy of a photocopy.",
      -1.0f, 1.0f, 1.0f, ControlUnit::percent, nullptr, &CreativeEffects::repDirection, nullptr, false },
    { "rep_build", "Build over", LookPage::repetition, "",
      "Number of repeats it takes to reach the full effect. Later repeats stay at full strength.",
      1.0f, 8.0f, 4.0f, ControlUnit::count, nullptr, &CreativeEffects::repBuild, nullptr, false },
    { "rep_single", "Single words", LookPage::repetition, "",
      "Also treat repeated one-word lines (\"yeah\", \"oh\") as repeats. Off by default so ad-libs do not count.",
      0.0f, 1.0f, 0.0f, ControlUnit::toggle, nullptr, &CreativeEffects::repSingle, nullptr, false },
    { "rep_size", "Size", LookPage::repetition, "INTENSIFY",
      "How much bigger the line gets per repeat.",
      0.0f, 1.0f, 0.35f, ControlUnit::percent, nullptr, &CreativeEffects::repSize, nullptr, false },
    { "rep_glow", "Glow", LookPage::repetition, "",
      "How much brighter and more luminous the line gets per repeat.",
      0.0f, 1.0f, 0.5f, ControlUnit::percent, nullptr, &CreativeEffects::repGlow, nullptr, false },
    { "rep_tremor", "Tremor", LookPage::repetition, "",
      "Add bass-driven shake as the line keeps coming back.",
      0.0f, 1.0f, 0.2f, ControlUnit::percent, nullptr, &CreativeEffects::repTremor, nullptr, false },
    { "rep_echo", "Echo stack", LookPage::repetition, "EITHER WAY",
      "Stack offset copies behind the line: every repeat adds to the pile of earlier times it was sung.",
      0.0f, 1.0f, 0.4f, ControlUnit::percent, nullptr, &CreativeEffects::repEcho, nullptr, false },
    { "rep_hue", "Hue drift", LookPage::repetition, "",
      "Rotate the lyric color this many degrees per repeat (raise foreground Saturation to see it).",
      0.0f, 90.0f, 0.0f, ControlUnit::degrees, nullptr, &CreativeEffects::repHue, nullptr, false },
    { "rep_wear", "Wear", LookPage::repetition, "DEGRADE",
      "Generation loss when Direction is negative: grain, faded toner, lost contrast and a skewed copy.",
      0.0f, 1.0f, 0.6f, ControlUnit::percent, nullptr, &CreativeEffects::repWear, nullptr, false },
});

// --- The edition's controls ------------------------------------------------------

namespace EditionDetail
{
constexpr bool same(const char* a, const char* b)
{
    for (; *a != 0 || *b != 0; ++a, ++b)
        if (*a != *b) return false;
    return true;
}

// Audio Playground keeps the visualizers and the look around them; everything about
// words (and the timeline's drops) goes.
constexpr bool pageInAudioLab(LookPage page)
{
    switch (page)
    {
        case LookPage::quick: case LookPage::type: case LookPage::melisma: case LookPage::decode:
        case LookPage::ransom: case LookPage::fontSpam: case LookPage::living: case LookPage::watercolor:
        case LookPage::cutPaper:
        case LookPage::repetition:
            return false;
        default:
            return true;
    }
}

constexpr const char* audioLabDropped[] {
    "contrast_guard", "shadow_brightness", "shadow_offset_x", "shadow_offset_y", "shadow_blur",
    "echo_amount", "echo_spread", "drop_amount"
};

// Audio Playground's own wording where Lyric Video Maker talks about the lyric. nullptr keeps
// the original.
struct Wording { const char* id; const char* name; const char* section; const char* tooltip; };
constexpr Wording audioLabWording[] {
    { "text_hue", nullptr, nullptr, "Foreground color: the visualizers' base color (their color at 0% Color mix). Raise Saturation to see it." },
    { "text_saturation", nullptr, nullptr, "Foreground color intensity. Zero gives white, gray or black, depending on Lightness." },
    { "foreground_value", nullptr, nullptr, "How light the foreground color is, from black (0%) to the full color (100%; white when Saturation is zero). This sets the color, not the opacity." },
    { "text_brightness", nullptr, "LIGHT", "Brightness of the visualizers' light; 100% is the reference level" },
    { "opacity", nullptr, nullptr, "Overall opacity of the visualizers' light" },
    { "sc_colour", nullptr, nullptr, "0%: the trace uses the foreground color. 100%: fully in the color above." },
    { "wf_ring", nullptr, nullptr, "Morph from a band across the frame to a ring around the center." },
    { "wf_colour", nullptr, nullptr, "0%: foreground color only. 100%: full frequency colors." },
    { "lu_amount", nullptr, nullptr, "Visualize loudness (LUFS, ITU-R BS.1770) as a sun or a moon in the middle of the frame." },
    { "lu_colour", nullptr, nullptr, "0%: foreground color. 100%: fully in the color above." },
    { "sp_colour", nullptr, nullptr, "0%: foreground color. 100%: fully in the color above." },
    { "st_colour", nullptr, nullptr, "0%: foreground color. 100%: fully in the color above." },
    { "glow", nullptr, nullptr, "Soft light around the visualizers. Values above 100% intensify it." },
    { "blur", nullptr, nullptr, "A Gaussian blur of the whole picture, visualizers and background alike" },
    { "sharpen", nullptr, nullptr, "Crisper edges and fine detail across the whole picture, visualizers and background alike (an unsharp mask)" },
    { "gradient_amount", nullptr, nullptr, "Add a colored gradient behind the visualizers. Zero leaves the existing background unchanged." },
    { "bg_rotation", nullptr, nullptr, "Rotates the light leak around the frame center" },
    { "bg_scale", nullptr, nullptr, "Magnifies the light leak; 1x is the original scale" },
    { "bg_blur", nullptr, nullptr, "Softens the backdrop: spreads the light leak" },
    { "vignette_amount", nullptr, nullptr, "Add soft shading around the edges to draw attention to the center. Zero adds no extra shading." },
};

constexpr bool inEdition(const LookControl& control)
{
    if (!Edition::audioLab) return true;
    if (!pageInAudioLab(control.page)) return false;
    for (const auto* id : audioLabDropped)
        if (same(id, control.id)) return false;
    return true;
}

consteval std::size_t editionCount()
{
    std::size_t count = 0;
    for (const auto& control : allLookControls)
        if (inEdition(control)) ++count;
    return count;
}

consteval auto editionControls()
{
    std::array<LookControl, editionCount()> result {};
    std::size_t next = 0;
    const char* pendingSection = nullptr; // A dropped control's heading passes to the next kept one.
    LookPage pendingPage {};
    for (const auto& control : allLookControls)
    {
        if (!inEdition(control))
        {
            if (control.section[0] != 0) { pendingSection = control.section; pendingPage = control.page; }
            continue;
        }
        auto kept = control;
        if (pendingSection != nullptr && pendingPage == control.page && kept.section[0] == 0) kept.section = pendingSection;
        pendingSection = nullptr;
        if (Edition::audioLab)
            for (const auto& wording : audioLabWording)
                if (same(wording.id, control.id))
                {
                    if (wording.name != nullptr) kept.name = wording.name;
                    if (wording.section != nullptr) kept.section = wording.section;
                    if (wording.tooltip != nullptr) kept.tooltip = wording.tooltip;
                }
        result[next++] = kept;
    }
    return result;
}
}

// The controls of this edition, in stack order.
inline constexpr auto lookControls = EditionDetail::editionControls();

inline const LookControl* findControl(const juce::String& id)
{
    for (const auto& control : lookControls)
        if (id == control.id) return &control;
    return nullptr;
}

// A control's value as the Design panel shows it ("40%", "1.2x", "1/4").
inline juce::String formatControlValue(const LookControl& control, double value)
{
    switch (control.unit)
    {
        case ControlUnit::count: return juce::String(juce::roundToInt(value));
        case ControlUnit::toggle: return value >= 0.5 ? "On" : "Off";
        case ControlUnit::choice:
        {
            if (juce::String(control.choices) == "@targets") return juce::String(juce::roundToInt(value));
            const auto labels = juce::StringArray::fromTokens(control.choices != nullptr ? control.choices : "", "|", "");
            return labels[juce::jlimit(0, juce::jmax(0, labels.size() - 1), juce::roundToInt(value))];
        }
        case ControlUnit::hertz: return juce::String(value, 1).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + " Hz";
        case ControlUnit::lufs: return juce::String(juce::roundToInt(value)) + " LUFS";
        case ControlUnit::decibels: return juce::String(juce::roundToInt(value)) + " dB";
        case ControlUnit::decibelsPerOctave: return juce::String(value, 1) + " dB/oct";
        case ControlUnit::percent: return juce::String(juce::roundToInt(value * 100.0)) + "%";
        case ControlUnit::degrees: return juce::String(juce::roundToInt(value)) + juce::String::charToString(0x00b0);
        case ControlUnit::pixels: return juce::String(juce::roundToInt(value)) + " px";
        default: break;
    }
    if (std::abs(value) < 0.005) value = 0.0;
    const auto number = juce::String(value, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
    if (control.unit == ControlUnit::multiplier) return number + "x";
    if (control.unit == ControlUnit::stops) return number + " EV";
    if (control.unit == ControlUnit::seconds) return number + " s";
    return number;
}

// A stage of the look stack: its name and what it is for.
struct LookStageInfo
{
    LookStage stage;
    const char* name;
    const char* purpose;
};

inline constexpr LookStageInfo allLookStages[] {
    { LookStage::quick, "Quick", "Three knobs that each move several controls at once." },
    { LookStage::words, "Words", "How the words are laid out and shaped. Everything below draws these letters." },
    { LookStage::colour, "Color", "The lyric and background colors every medium and effect uses." },
    { LookStage::medium, "Medium", "What the words are made of: light on glass (off), paint or paper." },
    { LookStage::artwork, "Visualizers", "Pictures of the music, laid in the chosen medium behind the words." },
    { LookStage::light, "Light", "Glow, bloom and shadow around the letters." },
    { LookStage::lens, "Lens", "The screen and lens the whole picture is filmed through." },
    { LookStage::scene, "Scene & frame", "Backdrop, camera, framing and the final grade." },
    { LookStage::movement, "Movement", "What moves with the music and the song. Acts on the controls above." },
};

// One page of the look stack. Effect pages have a bypass dot.
struct LookPageInfo
{
    LookPage page;
    LookStage stage;
    const char* name;
    const char* blurb;     // One line under the name.
    const char* bypassId;  // nullptr for the fixed pages.
    const char* activeIds; // Comma-separated: any above zero lights the dot.
};

inline constexpr LookPageInfo allLookPages[] {
    { LookPage::quick, LookStage::quick, "Macros", "Input gain, energy, grit and chaos", nullptr, "" },
    { LookPage::type, LookStage::words, "Type & layout", "Typeface, size, wrapping and emphasis", nullptr, "" },
    { LookPage::melisma, LookStage::words, "Melisma", "Held notes stretch the sung word", "byp_mel", "mel_amount" },
    { LookPage::decode, LookStage::words, "Decode", "Letters resolve like a split-flap or a terminal", "byp_dec", "dec_amount" },
    { LookPage::ransom, LookStage::words, "Ransom & Chaos", "Letters break out into cutout collage type", "byp_ran", "ran_chaos" },
    { LookPage::fontSpam, LookStage::words, "Font spam", "The typeface changes many times a second, on one row", "byp_fsp", "fsp_amount" },
    { LookPage::living, LookStage::words, "Living Letters", "Tendrils grow from the letters as they hold", "byp_liv", "liv_amount" },
    { LookPage::colour, LookStage::colour, "Color", "Lyric and background colors", nullptr, "" },
    { LookPage::watercolor, LookStage::medium, "Watercolor", "Wet paint that soaks into paper", "byp_ink", "ink_amount" },
    { LookPage::cutPaper, LookStage::medium, "Cut-Paper Stage", "Posed paper cutouts with stop-motion", "byp_cut", "cut_amount" },
    { LookPage::audioViz, LookStage::artwork, "Scope & waveform", "Oscilloscope and scrolling waveform", "byp_viz", "sc_amount,wf_amount" },
    { LookPage::levelMeters, LookStage::artwork, "Level meters", "Stereo peak meters at the sides", "byp_meter", "vm_amount" },
    { LookPage::loudness, LookStage::artwork, "Loudness art", "Sun, skyline and aurora", "byp_loud", "lu_amount,sk_amount,au_amount" },
    { LookPage::spectrum, LookStage::artwork, "Spectrum", "Frequency spectrum across the frame", "byp_spec", "sp_amount" },
    { LookPage::stereometer, LookStage::artwork, "Stereometer", "How wide the sound is, and its phase", "byp_stereo", "st_amount" },
    { LookPage::light, LookStage::light, "Light & focus", "Glow, bloom, blur, sharpen and the letters' shadow", nullptr, "" },
    { LookPage::crt, LookStage::lens, "CRT texture", "Scanlines, curvature, noise and static", "byp_crt",
      "scanlines,warp,noise,crt_static,chromatic,film_grain" },
    { LookPage::prism, LookStage::lens, "Prism & echo", "Color split and offset echoes", "byp_prism", "prism_amount,echo_amount" },
    { LookPage::backdrop, LookStage::scene, "Backdrop & light leak", "Gradient backdrop, light leak and tint", nullptr, "" },
    { LookPage::camera, LookStage::scene, "Camera", "Zoom and rotation", nullptr, "" },
    { LookPage::frame, LookStage::scene, "Frame", "Vignette and letterbox", nullptr, "" },
    { LookPage::grade, LookStage::scene, "Color grade", "Exposure, tone, split toning, curves and .cube LUTs", nullptr, "" },
    { LookPage::audio, LookStage::movement, "Audio response", "How strongly the music moves the look", nullptr, "" },
    { LookPage::beat, LookStage::movement, "Beat choreography", "Pulse or follow the music with any control", "byp_beat",
      "beat1_target,beat2_target,beat3_target,beat4_target" },
    { LookPage::repetition, LookStage::movement, "Repetition", "Repeated lines evolve each time they return", "byp_rep", "rep_amount" },
};

// --- The edition's pages and stages --------------------------------------------

namespace EditionDetail
{
constexpr bool pageInEdition(LookPage page) { return !Edition::audioLab || pageInAudioLab(page); }

struct PageWording { LookPage page; const char* name; const char* blurb; };
constexpr PageWording audioLabPages[] {
    { LookPage::colour, nullptr, "Foreground and background colors" },
    { LookPage::light, "Light & focus", "Glow, bloom, blur and sharpen" },
    { LookPage::prism, "Prism", "Color split" },
};

consteval std::size_t editionPageCount()
{
    std::size_t count = 0;
    for (const auto& info : allLookPages)
        if (pageInEdition(info.page)) ++count;
    return count;
}

consteval auto editionPages()
{
    std::array<LookPageInfo, editionPageCount()> result {};
    std::size_t next = 0;
    for (const auto& info : allLookPages)
    {
        if (!pageInEdition(info.page)) continue;
        auto kept = info;
        if (Edition::audioLab)
            for (const auto& wording : audioLabPages)
                if (wording.page == info.page)
                {
                    if (wording.name != nullptr) kept.name = wording.name;
                    if (wording.blurb != nullptr) kept.blurb = wording.blurb;
                }
        result[next++] = kept;
    }
    return result;
}

constexpr bool stageInEdition(LookStage stage)
{
    for (const auto& info : allLookPages)
        if (info.stage == stage && pageInEdition(info.page)) return true;
    return false;
}

consteval std::size_t editionStageCount()
{
    std::size_t count = 0;
    for (const auto& info : allLookStages)
        if (stageInEdition(info.stage)) ++count;
    return count;
}

struct StageWording { LookStage stage; const char* purpose; };
constexpr StageWording audioLabStages[] {
    { LookStage::colour, "The foreground and background colors every visualizer uses." },
    { LookStage::artwork, "Pictures of the music." },
    { LookStage::light, "Glow and bloom around the visualizers." },
    { LookStage::movement, "What moves with the music. Acts on the controls above." },
};

consteval auto editionStages()
{
    std::array<LookStageInfo, editionStageCount()> result {};
    std::size_t next = 0;
    for (const auto& info : allLookStages)
    {
        if (!stageInEdition(info.stage)) continue;
        auto kept = info;
        if (Edition::audioLab)
            for (const auto& wording : audioLabStages)
                if (wording.stage == info.stage) kept.purpose = wording.purpose;
        result[next++] = kept;
    }
    return result;
}
}

// The pages and stages of this edition, in stack order.
inline constexpr auto lookPages = EditionDetail::editionPages();
inline constexpr auto lookStages = EditionDetail::editionStages();

inline const LookPageInfo& pageInfo(LookPage page)
{
    for (const auto& info : lookPages)
        if (info.page == page) return info;
    return lookPages[0];
}

inline const LookStageInfo& stageInfo(LookStage stage)
{
    for (const auto& info : lookStages)
        if (info.stage == stage) return info;
    return lookStages[0];
}
