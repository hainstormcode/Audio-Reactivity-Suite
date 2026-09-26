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
    float foregroundValue = 1.0f;
    float backgroundHue = 0.0f;
    float backgroundSaturation = 0.0f;
    float backgroundValue = 0.0f;
    float cutAmount = 0.0f;
    float cutRoughness = 0.4f;
    float cutLayers = 0.45f;
    float cutPrint = 0.25f;
    float cutPose = 0.16f;
    float cutScatter = 0.35f;
    float cutArrival = 0.45f;
    float cutDirection = 90.0f;
    float cutTumble = 0.35f;
    float cutGrain = 0.35f;
    float cutAudio = 0.3f;
    // Style combiner (RENDER_STYLES.md): modules acting on each other.
    float layoutPose = 0.0f;
    float signalOverMaterials = 0.0f;
    float inkGlowStain = 0.0f;
    // Repetition awareness
    float repAmount = 0.0f, repDirection = 1.0f, repBuild = 4.0f, repSingle = 0.0f;
    float repSize = 0.35f, repGlow = 0.5f, repTremor = 0.2f, repEcho = 0.4f, repHue = 0.0f, repWear = 0.6f;

    bool operator==(const CreativeEffects&) const = default;
};

enum class CreativeEffectPage
{
    grade,
    prism,
    atmosphere,
    ink,
    palette,
    cutPaper,
    combine,
    repetition,
    melisma,
    beat,
    decode,
    ransom,
    living,
    audioViz
};

enum class CreativeEffectUnit
{
    percent,
    multiplier,
    degrees,
    stops,
    seconds,
    count,   // Whole numbers (stepped).
    toggle,  // Checkbox: 0 off, 1 on (stepped).
    choice,  // Menu: 0..n-1 (stepped); labels in `choices`.
    hertz,
    lufs
};

// Stepped units are published with an interval of 1.
constexpr bool isSteppedUnit(CreativeEffectUnit unit)
{
    return unit == CreativeEffectUnit::count || unit == CreativeEffectUnit::toggle
        || unit == CreativeEffectUnit::choice;
}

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
    // Menu labels for choice units, separated by '|'. "@targets" lists the
    // modulation targets (LookModifiers.h).
    const char* choices = nullptr;
};

// The first 13 shipped before the two content undo parameters. New definitions
// are appended AFTER those undo parameters by createParameterLayout().
inline constexpr size_t originalCreativeEffectCount = 13;
// Definitions from this index on are appended after the preset_blend
// parameter (index 77), which must keep its published index.
inline constexpr size_t preBlendCreativeEffectCount = 38;
inline constexpr auto creativeEffectDefinitions = std::to_array<CreativeEffectDefinition>({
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
      "Frame with background-coloured bars at the top and bottom. The percentage is the height of each bar.",
      0.0f, 0.22f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::letterboxAmount },
    { "ink_amount", "Ink blend", "ink_amount", CreativeEffectPage::ink, "WET INK",
      "Blend into ink using your Background / Foreground colours. At 100% it replaces the CRT surface; camera framing and final grading still apply.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::inkAmount },
    { "ink_absorb", "Absorb time", "ink_absorb", CreativeEffectPage::ink, "",
      "Seconds for each timed lyric to soak into the page. Short cues finish their arrival sooner. Untimed words show the settled ink.",
      0.05f, 3.0f, 0.8f, CreativeEffectUnit::seconds, &CreativeEffects::inkAbsorb },
    { "ink_bleed", "Edge bleed", "ink_bleed", CreativeEffectPage::ink, "",
      "Let pigment soak outward in a broad, faded watercolor wash with uneven edges and pooling. Lower values keep small type crisp.",
      0.0f, 1.0f, 0.45f, CreativeEffectUnit::percent, &CreativeEffects::inkBleed },
    { "ink_direction", "Arrival angle", "ink_direction", CreativeEffectPage::ink, "",
      "Direction in which a timed word soaks in: 0 degrees is left to right, 90 is top to bottom. Record cue timing to see the arrival.",
      0.0f, 360.0f, 0.0f, CreativeEffectUnit::degrees, &CreativeEffects::inkDirection },
    { "ink_hue", "Ink hue", "ink_hue", CreativeEffectPage::ink, "PIGMENT",
      "Tint the main pigment relative to the foreground hue; 218 degrees keeps its original hue. Neutral black, grey and white foregrounds remain neutral.",
      0.0f, 360.0f, 218.0f, CreativeEffectUnit::degrees, &CreativeEffects::inkHue },
    { "ink_accent_hue", "Bloom hue", "ink_accent_hue", CreativeEffectPage::ink, "",
      "Tint carried into the wet edge, relative to the foreground hue. Raise foreground Saturation and Separation for two-tone blooms. Neutral ink remains neutral.",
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
      0.0f, 1.0f, 0.35f, CreativeEffectUnit::percent, &CreativeEffects::inkAudio },
    { "foreground_value", "Value", "foreground_value", CreativeEffectPage::palette, "",
      "Foreground colour value: 0% is black, 100% is white when Saturation is zero. This sets the colour, not the effect opacity.",
      0.0f, 1.0f, 1.0f, CreativeEffectUnit::percent, &CreativeEffects::foregroundValue },
    { "background_hue", "Hue", "background_hue", CreativeEffectPage::palette, "BACKGROUND",
      "Background hue, shared by CRT, Ink Bloom and Cut-Paper Stage. Raise Saturation and Value to see colour.",
      0.0f, 360.0f, 0.0f, CreativeEffectUnit::degrees, &CreativeEffects::backgroundHue },
    { "background_saturation", "Saturation", "background_saturation", CreativeEffectPage::palette, "",
      "Background colour intensity. Zero gives neutral black, grey or white, depending on Value.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::backgroundSaturation },
    { "background_value", "Value", "background_value", CreativeEffectPage::palette, "",
      "Background colour value: 0% is black; 100% with zero Saturation is white. Material blends never replace this colour.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::backgroundValue },
    { "cut_amount", "Paper blend", "cut_amount", CreativeEffectPage::cutPaper, "CUTOUTS",
      "Turn the lyrics into individually cut and posed words, using your Background / Foreground palette. Layers over Ink Bloom when both are enabled.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::cutAmount },
    { "cut_roughness", "Cut roughness", "cut_roughness", CreativeEffectPage::cutPaper, "",
      "Roughen the cut letter edges while keeping the word readable. The cut is fixed to the paper, not shimmering noise.",
      0.0f, 1.0f, 0.4f, CreativeEffectUnit::percent, &CreativeEffects::cutRoughness },
    { "cut_layers", "Paper layers", "cut_layers", CreativeEffectPage::cutPaper, "",
      "Separate layered cut edges and a soft contact shadow. Shadows adapt to light and dark backgrounds.",
      0.0f, 1.0f, 0.45f, CreativeEffectUnit::percent, &CreativeEffects::cutLayers },
    { "cut_print", "Print offset", "cut_print", CreativeEffectPage::cutPaper, "",
      "Misregister a second impression of each word. It uses a related foreground colour, or a neutral tint for black and white.",
      0.0f, 1.0f, 0.25f, CreativeEffectUnit::percent, &CreativeEffects::cutPrint },
    { "cut_scatter", "Layout scatter", "cut_scatter", CreativeEffectPage::cutPaper, "STAGING",
      "Shift and angle individual words into a handmade editorial layout. Zero keeps the words aligned; long lines wrap to fit.",
      0.0f, 1.0f, 0.35f, CreativeEffectUnit::percent, &CreativeEffects::cutScatter },
    { "cut_arrival", "Arrival time", "cut_arrival", CreativeEffectPage::cutPaper, "",
      "Seconds for the cutouts to slide and settle into place. Short cues arrive sooner. Untimed preview text shows the settled stage.",
      0.05f, 2.0f, 0.45f, CreativeEffectUnit::seconds, &CreativeEffects::cutArrival },
    { "cut_direction", "Arrival angle", "cut_direction", CreativeEffectPage::cutPaper, "",
      "Direction of travel: 0 degrees moves right, 90 moves down. The words enter from the opposite edge.",
      0.0f, 360.0f, 90.0f, CreativeEffectUnit::degrees, &CreativeEffects::cutDirection },
    { "cut_tumble", "Tumble", "cut_tumble", CreativeEffectPage::cutPaper, "",
      "Rotate each word as it arrives, then pin it into its final pose. Zero gives a clean slide.",
      0.0f, 1.0f, 0.35f, CreativeEffectUnit::percent, &CreativeEffects::cutTumble },
    { "cut_pose", "Pose hold", "cut_pose", CreativeEffectPage::cutPaper, "TEXTURE & SOUND",
      "Hold each stop-motion pose for this many seconds. Lower values make the arrival smoother. Cue timing and seeking stay deterministic.",
      0.03f, 0.4f, 0.16f, CreativeEffectUnit::seconds, &CreativeEffects::cutPose },
    { "cut_grain", "Paper grain", "cut_grain", CreativeEffectPage::cutPaper, "",
      "Stationary paper fibres on the background and cutouts, using the shared palette rather than a fixed paper colour.",
      0.0f, 1.0f, 0.35f, CreativeEffectUnit::percent, &CreativeEffects::cutGrain },
    { "cut_audio", "Audio nudge", "cut_audio", CreativeEffectPage::cutPaper, "",
      "Bass nudges the word poses; treble adds a small angular flutter. Zero keeps the stage independent of audio. Intensity and band sensitivities apply.",
      0.0f, 1.0f, 0.3f, CreativeEffectUnit::percent, &CreativeEffects::cutAudio },
    { "layout_pose", "Posed layout", "layout_pose", CreativeEffectPage::combine, "LAYOUT",
      "Move the CRT lyrics into the Cut-Paper staging: scatter, tilt, stop-motion arrival and fly-off exits (set on the Cut-Paper page). In between, words travel from the centred line toward their poses. With CRT over materials at 100% (or Curvature at 0), CRT glow lines up exactly with paper cutouts.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::layoutPose },
    { "signal_over_materials", "CRT over materials", "signal_over_materials", CreativeEffectPage::combine, "SIGNAL",
      "Show Ink Bloom and Cut-Paper through the CRT tube: curvature, scanlines, noise and static from the CRT texture page apply to the paper as well.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::signalOverMaterials },
    { "ink_glow_stain", "Glow stains ink", "ink_glow_stain", CreativeEffectPage::combine, "MATERIAL",
      "Let the CRT glow soak into Ink Bloom as a soft pigment halo. Needs Ink blend and Glow; works even when ink fully replaces the CRT.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::inkGlowStain },
    // --- Repetition awareness ---------------------------------------------
    { "rep_amount", "Repetition", "rep_amount", CreativeEffectPage::repetition, "RESPONSE",
      "How strongly a repeated line changes each time it returns. The first time a line is sung it is unchanged.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::repAmount },
    { "rep_direction", "Direction", "rep_direction", CreativeEffectPage::repetition, "",
      "Positive: each repeat grows, glows and intensifies. Negative: each repeat looks like a photocopy of a photocopy.",
      -1.0f, 1.0f, 1.0f, CreativeEffectUnit::percent, &CreativeEffects::repDirection },
    { "rep_build", "Build over", "rep_build", CreativeEffectPage::repetition, "",
      "Number of repeats it takes to reach the full effect. Later repeats stay at full strength.",
      1.0f, 8.0f, 4.0f, CreativeEffectUnit::count, &CreativeEffects::repBuild },
    { "rep_single", "Single words", "rep_single", CreativeEffectPage::repetition, "",
      "Also treat repeated one-word lines (\"yeah\", \"oh\") as repeats. Off by default so ad-libs do not count.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::repSingle },
    { "rep_size", "Size", "rep_size", CreativeEffectPage::repetition, "INTENSIFY",
      "How much bigger the line gets per repeat.",
      0.0f, 1.0f, 0.35f, CreativeEffectUnit::percent, &CreativeEffects::repSize },
    { "rep_glow", "Glow", "rep_glow", CreativeEffectPage::repetition, "",
      "How much brighter and more luminous the line gets per repeat.",
      0.0f, 1.0f, 0.5f, CreativeEffectUnit::percent, &CreativeEffects::repGlow },
    { "rep_tremor", "Tremor", "rep_tremor", CreativeEffectPage::repetition, "",
      "Add bass-driven shake as the line keeps coming back.",
      0.0f, 1.0f, 0.2f, CreativeEffectUnit::percent, &CreativeEffects::repTremor },
    { "rep_echo", "Echo stack", "rep_echo", CreativeEffectPage::repetition, "EITHER WAY",
      "Stack offset copies behind the line: every repeat adds to the pile of earlier times it was sung.",
      0.0f, 1.0f, 0.4f, CreativeEffectUnit::percent, &CreativeEffects::repEcho },
    { "rep_hue", "Hue drift", "rep_hue", CreativeEffectPage::repetition, "",
      "Rotate the lyric colour this many degrees per repeat (raise foreground Saturation to see it).",
      0.0f, 90.0f, 0.0f, CreativeEffectUnit::degrees, &CreativeEffects::repHue },
    { "rep_wear", "Wear", "rep_wear", CreativeEffectPage::repetition, "DEGRADE",
      "Generation loss when Direction is negative: grain, faded toner, lost contrast and a skewed copy.",
      0.0f, 1.0f, 0.6f, CreativeEffectUnit::percent, &CreativeEffects::repWear },
});
