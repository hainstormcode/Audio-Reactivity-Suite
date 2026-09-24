#pragma once

#include <array>

// Shared by rendering, automation, presets, and the inspector. Every effect
// defaults to a neutral result, so older projects retain their existing look.
struct CreativeEffects
{
    float gradeExposure = 0.0f;
    float gradeContrast = 1.0f;
    float gradeSaturation = 1.0f;
    float gradeWarmth = 0.0f;
    float prismAmount = 0.0f;
    float prismAngle = 0.0f;
    float echoAmount = 0.0f;
    float echoSpread = 0.35f;
    float gradientAmount = 0.0f;
    float gradientHue = 240.0f;
    float gradientAngle = 45.0f;
    float vignetteAmount = 0.0f;
    float letterboxAmount = 0.0f;
    float inkAmount = 0.0f;
    float inkAbsorb = 0.8f;
    float inkBleed = 0.45f;
    float inkSeparation = 0.5f;
    float inkHue = 218.0f;
    float inkAccentHue = 325.0f;
    float inkPaper = 0.45f;
    float inkStain = 1.2f;
    float inkDirection = 0.0f;
    float inkAudio = 0.35f;

    bool operator==(const CreativeEffects&) const = default;
};

enum class CreativeEffectPage
{
    grade,
    prism,
    atmosphere,
    ink
};

enum class CreativeEffectUnit
{
    percent,
    multiplier,
    degrees,
    stops,
    seconds
};

struct CreativeEffectDefinition
{
    const char* id;
    const char* name;
    const char* xmlAttribute;
    CreativeEffectPage page;
    const char* section;
    const char* tooltip;
    float minimum;
    float maximum;
    float defaultValue;
    CreativeEffectUnit unit;
    float CreativeEffects::* member;
};

// The first 13 shipped before the two content undo parameters. New definitions
// are appended AFTER those undo parameters by createParameterLayout().
inline constexpr size_t originalCreativeEffectCount = 13;
inline constexpr std::array<CreativeEffectDefinition, 23> creativeEffectDefinitions {{
    { "grade_exposure", "Exposure", "grade_exposure", CreativeEffectPage::grade, "GRADE",
      "Brighten or darken the finished image in stops. Zero keeps the original exposure.",
      -2.0f, 2.0f, 0.0f, CreativeEffectUnit::stops, &CreativeEffects::gradeExposure },
    { "grade_contrast", "Contrast", "grade_contrast", CreativeEffectPage::grade, "",
      "Adjust the separation between dark and light tones. 1x keeps the original contrast.",
      0.5f, 2.0f, 1.0f, CreativeEffectUnit::multiplier, &CreativeEffects::gradeContrast },
    { "grade_saturation", "Saturation", "grade_saturation", CreativeEffectPage::grade, "",
      "Control colour intensity: 0% is monochrome, 100% keeps the original colour.",
      0.0f, 2.0f, 1.0f, CreativeEffectUnit::percent, &CreativeEffects::gradeSaturation },
    { "grade_warmth", "Warmth", "grade_warmth", CreativeEffectPage::grade, "",
      "Shift the image toward cool blue or warm amber. Zero leaves the colour balance unchanged.",
      -1.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::gradeWarmth },
    { "prism_amount", "Split", "prism_amount", CreativeEffectPage::prism, "COLOUR SPLIT",
      "Separate colour channels along the chosen direction for a prismatic edge. Zero disables the split.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::prismAmount },
    { "prism_angle", "Direction", "prism_angle", CreativeEffectPage::prism, "",
      "Rotate the direction of the colour-channel split. Increase Split to reveal the effect.",
      0.0f, 360.0f, 0.0f, CreativeEffectUnit::degrees, &CreativeEffects::prismAngle },
    { "echo_amount", "Echo", "echo_amount", CreativeEffectPage::prism, "OFFSET ECHO",
      "Blend in spatially offset, coloured copies of the lyrics. This is a static offset, not a time delay or motion trail.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::echoAmount },
    { "echo_spread", "Spread", "echo_spread", CreativeEffectPage::prism, "",
      "Set the distance between the lyrics and their coloured copies. Increase Echo to reveal the effect.",
      0.0f, 1.0f, 0.35f, CreativeEffectUnit::percent, &CreativeEffects::echoSpread },
    { "gradient_amount", "Gradient", "gradient_amount", CreativeEffectPage::atmosphere, "BACKDROP",
      "Add a coloured gradient behind the lyrics. Zero leaves the existing background unchanged.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::gradientAmount },
    { "gradient_hue", "Hue", "gradient_hue", CreativeEffectPage::atmosphere, "",
      "Choose the backdrop gradient colour. Increase Gradient to reveal the effect.",
      0.0f, 360.0f, 240.0f, CreativeEffectUnit::degrees, &CreativeEffects::gradientHue },
    { "gradient_angle", "Angle", "gradient_angle", CreativeEffectPage::atmosphere, "",
      "Rotate the backdrop gradient direction. Increase Gradient to reveal the effect.",
      0.0f, 360.0f, 45.0f, CreativeEffectUnit::degrees, &CreativeEffects::gradientAngle },
    { "vignette_amount", "Vignette", "vignette_amount", CreativeEffectPage::atmosphere, "FRAME",
      "Add soft shading around the edges to draw attention to the lyrics. Zero adds no extra shading.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::vignetteAmount },
    { "letterbox_amount", "Letterbox", "letterbox_amount", CreativeEffectPage::atmosphere, "",
      "Add black bars at the top and bottom. The percentage is the height of each bar, measured against the full frame.",
      0.0f, 0.22f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::letterboxAmount },
    { "ink_amount", "Ink blend", "ink_amount", CreativeEffectPage::ink, "WET INK",
      "Blend the existing look into pigment on warm paper. At 100%, Ink Bloom replaces the CRT surface; camera framing and final colour grading still apply. Zero switches it off.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::inkAmount },
    { "ink_absorb", "Absorb time", "ink_absorb", CreativeEffectPage::ink, "",
      "Seconds for each timed lyric to soak into the page. Short cues finish their arrival sooner. Untimed words show the settled ink.",
      0.05f, 3.0f, 0.8f, CreativeEffectUnit::seconds, &CreativeEffects::inkAbsorb },
    { "ink_bleed", "Edge bleed", "ink_bleed", CreativeEffectPage::ink, "",
      "Spread pigment into feathery, irregular edges. Lower values keep small type crisp.",
      0.0f, 1.0f, 0.45f, CreativeEffectUnit::percent, &CreativeEffects::inkBleed },
    { "ink_direction", "Arrival angle", "ink_direction", CreativeEffectPage::ink, "",
      "Direction in which a timed word soaks in: 0 degrees is left to right, 90 is top to bottom. Record cue timing to see the arrival.",
      0.0f, 360.0f, 0.0f, CreativeEffectUnit::degrees, &CreativeEffects::inkDirection },
    { "ink_hue", "Ink hue", "ink_hue", CreativeEffectPage::ink, "PIGMENT",
      "Colour of the deep main pigment. Try indigo, bottle green or a warm sepia.",
      0.0f, 360.0f, 218.0f, CreativeEffectUnit::degrees, &CreativeEffects::inkHue },
    { "ink_accent_hue", "Bloom hue", "ink_accent_hue", CreativeEffectPage::ink, "",
      "Colour carried into the wet edge. Raise Separation for two-tone pigment blooms.",
      0.0f, 360.0f, 325.0f, CreativeEffectUnit::degrees, &CreativeEffects::inkAccentHue },
    { "ink_separation", "Separation", "ink_separation", CreativeEffectPage::ink, "",
      "Let the second pigment travel beyond the main ink and pool along the letter edges.",
      0.0f, 1.0f, 0.5f, CreativeEffectUnit::percent, &CreativeEffects::inkSeparation },
    { "ink_paper", "Paper tooth", "ink_paper", CreativeEffectPage::ink, "PAPER & SOUND",
      "Add stationary paper fibres and uneven pigment absorption. The paper does not shimmer between frames.",
      0.0f, 1.0f, 0.45f, CreativeEffectUnit::percent, &CreativeEffects::inkPaper },
    { "ink_stain", "Stain hold", "ink_stain", CreativeEffectPage::ink, "",
      "Seconds for the previous timed lyric's faint stain to fade beneath the next word. Zero leaves a clean page at every cue.",
      0.0f, 5.0f, 1.2f, CreativeEffectUnit::seconds, &CreativeEffects::inkStain },
    { "ink_audio", "Audio bloom", "ink_audio", CreativeEffectPage::ink, "",
      "Bass expands the wet pigment; treble roughens its edge. Zero keeps the ink independent of audio. Band sensitivity and Intensity also apply.",
      0.0f, 1.0f, 0.35f, CreativeEffectUnit::percent, &CreativeEffects::inkAudio }
}};
