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

    bool operator==(const CreativeEffects&) const = default;
};

enum class CreativeEffectPage
{
    grade,
    prism,
    atmosphere
};

enum class CreativeEffectUnit
{
    percent,
    multiplier,
    degrees,
    stops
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

inline constexpr std::array<CreativeEffectDefinition, 13> creativeEffectDefinitions {{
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
      0.0f, 0.22f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::letterboxAmount }
}};
