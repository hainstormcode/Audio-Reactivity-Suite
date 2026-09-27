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
    // Melisma
    float melAmount = 0.0f, melOnset = 0.4f, melStretch = 2.5f, melTarget = 0.0f, melWord = 0.0f;
    float melVibrato = 0.35f, melRibbon = 0.0f, melRelease = 0.5f;
    // Decode
    float decAmount = 0.0f, decTime = 0.8f, decStagger = 0.6f, decRate = 16.0f, decOrder = 0.0f;
    float decSymbols = 0.3f, decFlap = 0.0f, decReel = 0.0f;
    // Ransom & Chaos
    float ranChaos = 0.0f, ranFonts = 0.8f, ranSize = 0.5f, ranBaseline = 0.4f, ranTilt = 0.4f;
    float ranCase = 0.3f, ranScraps = 0.6f, ranKnockout = 0.35f, ranShuffle = 0.0f;
    // Living Letters
    float livAmount = 0.0f, livTime = 2.0f, livTendrils = 0.5f, livReach = 0.5f, livCurl = 0.6f;
    float livBranch = 0.35f, livLeaves = 0.5f, livBloom = 0.4f, livHue = 120.0f, livColour = 0.7f, livWilt = 0.5f;
    // Audio visualization
    float scAmount = 0.0f, scXY = 0.0f, scCircle = 0.0f, scSize = 0.6f, scY = 0.0f, scWidth = 0.3f;
    float scTrails = 0.4f, scGain = 1.0f, scHue = 160.0f, scColour = 0.0f;
    float wfAmount = 0.0f, wfRing = 0.0f, wfHeight = 0.4f, wfY = 0.7f, wfSeconds = 4.0f, wfMirror = 1.0f, wfColour = 0.8f;
    float luAmount = 0.0f, luStyle = 0.0f, luSize = 0.6f, luTarget = -14.0f, luReadout = 1.0f, luHue = 40.0f, luColour = 0.6f;
    // Beat choreography: four pulse slots bound to any continuous control.
    float beatAmount = 1.0f;
    float beat1Target = 0.0f, beat1Depth = 0.5f, beat1Rate = 3.0f, beat1Triplet = 0.0f;
    float beat1Attack = 0.08f, beat1Curve = 0.6f, beat1Offset = 0.0f;
    float beat2Target = 0.0f, beat2Depth = 0.5f, beat2Rate = 3.0f, beat2Triplet = 0.0f;
    float beat2Attack = 0.08f, beat2Curve = 0.6f, beat2Offset = 0.0f;
    float beat3Target = 0.0f, beat3Depth = 0.5f, beat3Rate = 3.0f, beat3Triplet = 0.0f;
    float beat3Attack = 0.08f, beat3Curve = 0.6f, beat3Offset = 0.0f;
    float beat4Target = 0.0f, beat4Depth = 0.5f, beat4Rate = 3.0f, beat4Triplet = 0.0f;
    float beat4Attack = 0.08f, beat4Curve = 0.6f, beat4Offset = 0.0f;
    // Typography: wrap long lines to fit the frame (as Cut-Paper does).
    float autoWrap = 1.0f;
    // Bypass switches (the dots on the Creative Effects list): 1 mutes an
    // effect without touching its settings. Continuous, so snapshots fade.
    float bypCrt = 0.0f, bypInk = 0.0f, bypCut = 0.0f, bypPrism = 0.0f, bypRep = 0.0f, bypMel = 0.0f;
    float bypBeat = 0.0f, bypDec = 0.0f, bypRan = 0.0f, bypLiv = 0.0f, bypViz = 0.0f;

    bool operator==(const CreativeEffects&) const = default;
};

enum class CreativeEffectPage
{
    grade,
    prism,
    atmosphere,
    watercolor,
    palette,
    cutPaper,
    combine,
    repetition,
    melisma,
    beat,
    decode,
    ransom,
    living,
    audioViz,
    typography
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
    { "ink_amount", "Watercolor blend", "ink_amount", CreativeEffectPage::watercolor, "WET PAINT",
      "Blend into watercolor using your Background / Foreground colours. At 100% it replaces the CRT surface; CRT texture, camera framing and final grading still apply.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::inkAmount },
    { "ink_absorb", "Absorb time", "ink_absorb", CreativeEffectPage::watercolor, "",
      "Seconds for each timed lyric to soak into the page. Short cues finish their arrival sooner. Untimed words show the settled paint.",
      0.05f, 3.0f, 0.8f, CreativeEffectUnit::seconds, &CreativeEffects::inkAbsorb },
    { "ink_bleed", "Edge bleed", "ink_bleed", CreativeEffectPage::watercolor, "",
      "Let pigment soak outward in a broad, faded watercolor wash with uneven edges and pooling. Lower values keep small type crisp.",
      0.0f, 1.0f, 0.45f, CreativeEffectUnit::percent, &CreativeEffects::inkBleed },
    { "ink_direction", "Arrival angle", "ink_direction", CreativeEffectPage::watercolor, "",
      "Direction in which a timed word soaks in: 0 degrees is left to right, 90 is top to bottom. Record cue timing to see the arrival.",
      0.0f, 360.0f, 0.0f, CreativeEffectUnit::degrees, &CreativeEffects::inkDirection },
    { "ink_hue", "Paint hue", "ink_hue", CreativeEffectPage::watercolor, "PIGMENT",
      "Tint the main pigment relative to the foreground hue; 218 degrees keeps its original hue. Neutral black, grey and white foregrounds remain neutral.",
      0.0f, 360.0f, 218.0f, CreativeEffectUnit::degrees, &CreativeEffects::inkHue },
    { "ink_accent_hue", "Bloom hue", "ink_accent_hue", CreativeEffectPage::watercolor, "",
      "Tint carried into the wet edge, relative to the foreground hue. Raise foreground Saturation and Separation for two-tone blooms. Neutral paint remains neutral.",
      0.0f, 360.0f, 325.0f, CreativeEffectUnit::degrees, &CreativeEffects::inkAccentHue },
    { "ink_separation", "Separation", "ink_separation", CreativeEffectPage::watercolor, "",
      "Let the second pigment travel beyond the main paint and pool along the letter edges.",
      0.0f, 1.0f, 0.5f, CreativeEffectUnit::percent, &CreativeEffects::inkSeparation },
    { "ink_paper", "Paper tooth", "ink_paper", CreativeEffectPage::watercolor, "PAPER & SOUND",
      "Add stationary paper fibres and uneven pigment absorption. The paper does not shimmer between frames.",
      0.0f, 1.0f, 0.45f, CreativeEffectUnit::percent, &CreativeEffects::inkPaper },
    { "ink_stain", "Stain hold", "ink_stain", CreativeEffectPage::watercolor, "",
      "Seconds for the previous timed lyric's faint stain to fade beneath the next word. Zero leaves a clean page at every cue.",
      0.0f, 5.0f, 1.2f, CreativeEffectUnit::seconds, &CreativeEffects::inkStain },
    { "ink_audio", "Audio bloom", "ink_audio", CreativeEffectPage::watercolor, "",
      "Bass expands the wet pigment; treble roughens its edge. Zero keeps the paint independent of audio. Band sensitivity and Intensity also apply.",
      0.0f, 1.0f, 0.35f, CreativeEffectUnit::percent, &CreativeEffects::inkAudio },
    { "foreground_value", "Value", "foreground_value", CreativeEffectPage::palette, "",
      "Foreground colour value: 0% is black, 100% is white when Saturation is zero. This sets the colour, not the effect opacity.",
      0.0f, 1.0f, 1.0f, CreativeEffectUnit::percent, &CreativeEffects::foregroundValue },
    { "background_hue", "Hue", "background_hue", CreativeEffectPage::palette, "BACKGROUND",
      "Background hue, shared by CRT, Watercolor and Cut-Paper Stage. Raise Saturation and Value to see colour.",
      0.0f, 360.0f, 0.0f, CreativeEffectUnit::degrees, &CreativeEffects::backgroundHue },
    { "background_saturation", "Saturation", "background_saturation", CreativeEffectPage::palette, "",
      "Background colour intensity. Zero gives neutral black, grey or white, depending on Value.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::backgroundSaturation },
    { "background_value", "Value", "background_value", CreativeEffectPage::palette, "",
      "Background colour value: 0% is black; 100% with zero Saturation is white. Material blends never replace this colour.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::backgroundValue },
    { "cut_amount", "Paper blend", "cut_amount", CreativeEffectPage::cutPaper, "CUTOUTS",
      "Turn the lyrics into individually cut and posed words, using your Background / Foreground palette. With Watercolor on, the cutouts are glued onto a watercolor painting of the same words. CRT texture, camera framing and grading still apply.",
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
      "Retired: effects now combine automatically. Kept for saved projects and automation.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::layoutPose },
    { "signal_over_materials", "CRT over materials", "signal_over_materials", CreativeEffectPage::combine, "SIGNAL",
      "Retired: effects now combine automatically. Kept for saved projects and automation.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::signalOverMaterials },
    { "ink_glow_stain", "Glow stains ink", "ink_glow_stain", CreativeEffectPage::combine, "MATERIAL",
      "Retired: effects now combine automatically. Kept for saved projects and automation.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::inkGlowStain },
    // --- Repetition awareness ---------------------------------------------
    { "rep_amount", "Repetition", "rep_amount", CreativeEffectPage::repetition, "RESPONSE",
      "How strongly a repeated line changes each time it returns. Repeats are counted from earlier lines of the script, whether or not they have played; the first time a line appears it is unchanged.",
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
    // --- Beat choreography ---------------------------------------------------
    { "beat_amount", "Amount", "beat_amount", CreativeEffectPage::beat, "BEAT CHOREOGRAPHY",
      "Master strength of every pulse below. Pulses follow the DAW's tempo and bar position (120 BPM if the host provides none).",
      0.0f, 1.0f, 1.0f, CreativeEffectUnit::percent, &CreativeEffects::beatAmount },
    { "beat1_target", "Target", "beat1_target", CreativeEffectPage::beat, "PULSE 1",
      "The control this pulse moves. None switches the pulse off.",
      0.0f, 255.0f, 0.0f, CreativeEffectUnit::choice, &CreativeEffects::beat1Target, "@targets" },
    { "beat1_depth", "Depth", "beat1_depth", CreativeEffectPage::beat, "",
      "How far each pulse pushes the target, as a share of its full range. Negative values pull it down instead.",
      -1.0f, 1.0f, 0.5f, CreativeEffectUnit::percent, &CreativeEffects::beat1Depth },
    { "beat1_rate", "Rate", "beat1_rate", CreativeEffectPage::beat, "",
      "How often it pulses: 1/4 is every beat, 1/2 every other beat, 1/8 twice per beat.",
      0.0f, 5.0f, 3.0f, CreativeEffectUnit::choice, &CreativeEffects::beat1Rate, "2 bars|1 bar|1/2|1/4|1/8|1/16" },
    { "beat1_triplet", "Triplet", "beat1_triplet", CreativeEffectPage::beat, "",
      "Three pulses in the time of two at the chosen rate.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::beat1Triplet },
    { "beat1_attack", "Attack", "beat1_attack", CreativeEffectPage::beat, "",
      "Rise time of each pulse, as a share of its length. Low values hit instantly; high values swell in.",
      0.0f, 1.0f, 0.08f, CreativeEffectUnit::percent, &CreativeEffects::beat1Attack },
    { "beat1_curve", "Curve", "beat1_curve", CreativeEffectPage::beat, "",
      "Shape of the fall back: 0% is a sharp, punchy decay; 100% is a smooth, even glide.",
      0.0f, 1.0f, 0.6f, CreativeEffectUnit::percent, &CreativeEffects::beat1Curve },
    { "beat1_offset", "Offset", "beat1_offset", CreativeEffectPage::beat, "",
      "Move the pulse later within its step: 50% at a 1/4 rate lands on the off-beats.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::beat1Offset },
    { "beat2_target", "Target", "beat2_target", CreativeEffectPage::beat, "PULSE 2",
      "The control this pulse moves. None switches the pulse off.",
      0.0f, 255.0f, 0.0f, CreativeEffectUnit::choice, &CreativeEffects::beat2Target, "@targets" },
    { "beat2_depth", "Depth", "beat2_depth", CreativeEffectPage::beat, "",
      "How far each pulse pushes the target, as a share of its full range. Negative values pull it down instead.",
      -1.0f, 1.0f, 0.5f, CreativeEffectUnit::percent, &CreativeEffects::beat2Depth },
    { "beat2_rate", "Rate", "beat2_rate", CreativeEffectPage::beat, "",
      "How often it pulses: 1/4 is every beat, 1/2 every other beat, 1/8 twice per beat.",
      0.0f, 5.0f, 3.0f, CreativeEffectUnit::choice, &CreativeEffects::beat2Rate, "2 bars|1 bar|1/2|1/4|1/8|1/16" },
    { "beat2_triplet", "Triplet", "beat2_triplet", CreativeEffectPage::beat, "",
      "Three pulses in the time of two at the chosen rate.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::beat2Triplet },
    { "beat2_attack", "Attack", "beat2_attack", CreativeEffectPage::beat, "",
      "Rise time of each pulse, as a share of its length. Low values hit instantly; high values swell in.",
      0.0f, 1.0f, 0.08f, CreativeEffectUnit::percent, &CreativeEffects::beat2Attack },
    { "beat2_curve", "Curve", "beat2_curve", CreativeEffectPage::beat, "",
      "Shape of the fall back: 0% is a sharp, punchy decay; 100% is a smooth, even glide.",
      0.0f, 1.0f, 0.6f, CreativeEffectUnit::percent, &CreativeEffects::beat2Curve },
    { "beat2_offset", "Offset", "beat2_offset", CreativeEffectPage::beat, "",
      "Move the pulse later within its step: 50% at a 1/4 rate lands on the off-beats.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::beat2Offset },
    { "beat3_target", "Target", "beat3_target", CreativeEffectPage::beat, "PULSE 3",
      "The control this pulse moves. None switches the pulse off.",
      0.0f, 255.0f, 0.0f, CreativeEffectUnit::choice, &CreativeEffects::beat3Target, "@targets" },
    { "beat3_depth", "Depth", "beat3_depth", CreativeEffectPage::beat, "",
      "How far each pulse pushes the target, as a share of its full range. Negative values pull it down instead.",
      -1.0f, 1.0f, 0.5f, CreativeEffectUnit::percent, &CreativeEffects::beat3Depth },
    { "beat3_rate", "Rate", "beat3_rate", CreativeEffectPage::beat, "",
      "How often it pulses: 1/4 is every beat, 1/2 every other beat, 1/8 twice per beat.",
      0.0f, 5.0f, 3.0f, CreativeEffectUnit::choice, &CreativeEffects::beat3Rate, "2 bars|1 bar|1/2|1/4|1/8|1/16" },
    { "beat3_triplet", "Triplet", "beat3_triplet", CreativeEffectPage::beat, "",
      "Three pulses in the time of two at the chosen rate.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::beat3Triplet },
    { "beat3_attack", "Attack", "beat3_attack", CreativeEffectPage::beat, "",
      "Rise time of each pulse, as a share of its length. Low values hit instantly; high values swell in.",
      0.0f, 1.0f, 0.08f, CreativeEffectUnit::percent, &CreativeEffects::beat3Attack },
    { "beat3_curve", "Curve", "beat3_curve", CreativeEffectPage::beat, "",
      "Shape of the fall back: 0% is a sharp, punchy decay; 100% is a smooth, even glide.",
      0.0f, 1.0f, 0.6f, CreativeEffectUnit::percent, &CreativeEffects::beat3Curve },
    { "beat3_offset", "Offset", "beat3_offset", CreativeEffectPage::beat, "",
      "Move the pulse later within its step: 50% at a 1/4 rate lands on the off-beats.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::beat3Offset },
    { "beat4_target", "Target", "beat4_target", CreativeEffectPage::beat, "PULSE 4",
      "The control this pulse moves. None switches the pulse off.",
      0.0f, 255.0f, 0.0f, CreativeEffectUnit::choice, &CreativeEffects::beat4Target, "@targets" },
    { "beat4_depth", "Depth", "beat4_depth", CreativeEffectPage::beat, "",
      "How far each pulse pushes the target, as a share of its full range. Negative values pull it down instead.",
      -1.0f, 1.0f, 0.5f, CreativeEffectUnit::percent, &CreativeEffects::beat4Depth },
    { "beat4_rate", "Rate", "beat4_rate", CreativeEffectPage::beat, "",
      "How often it pulses: 1/4 is every beat, 1/2 every other beat, 1/8 twice per beat.",
      0.0f, 5.0f, 3.0f, CreativeEffectUnit::choice, &CreativeEffects::beat4Rate, "2 bars|1 bar|1/2|1/4|1/8|1/16" },
    { "beat4_triplet", "Triplet", "beat4_triplet", CreativeEffectPage::beat, "",
      "Three pulses in the time of two at the chosen rate.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::beat4Triplet },
    { "beat4_attack", "Attack", "beat4_attack", CreativeEffectPage::beat, "",
      "Rise time of each pulse, as a share of its length. Low values hit instantly; high values swell in.",
      0.0f, 1.0f, 0.08f, CreativeEffectUnit::percent, &CreativeEffects::beat4Attack },
    { "beat4_curve", "Curve", "beat4_curve", CreativeEffectPage::beat, "",
      "Shape of the fall back: 0% is a sharp, punchy decay; 100% is a smooth, even glide.",
      0.0f, 1.0f, 0.6f, CreativeEffectUnit::percent, &CreativeEffects::beat4Curve },
    { "beat4_offset", "Offset", "beat4_offset", CreativeEffectPage::beat, "",
      "Move the pulse later within its step: 50% at a 1/4 rate lands on the off-beats.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::beat4Offset },
    // --- Melisma --------------------------------------------------------------
    { "mel_amount", "Melisma", "mel_amount", CreativeEffectPage::melisma, "HELD NOTES",
      "Stretch the held part of a word while the line is held. Timed cues only: a long cue on a short line is a held note.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::melAmount },
    { "mel_onset", "Hold after", "mel_onset", CreativeEffectPage::melisma, "",
      "Seconds after the held word is reached before it starts to stretch. The held word is taken to be reached 55% of the way through the line; earlier words arrive evenly before it.",
      0.05f, 2.0f, 0.4f, CreativeEffectUnit::seconds, &CreativeEffects::melOnset },
    { "mel_stretch", "Stretch", "mel_stretch", CreativeEffectPage::melisma, "",
      "How wide the held letters grow by the end of the line.",
      1.0f, 6.0f, 2.5f, CreativeEffectUnit::multiplier, &CreativeEffects::melStretch },
    { "mel_target", "Stretch", "mel_target", CreativeEffectPage::melisma, "WHAT STRETCHES",
      "Which letters hold the note.",
      0.0f, 3.0f, 0.0f, CreativeEffectUnit::choice, &CreativeEffects::melTarget, "Last vowel|All vowels|Whole word|Last letter" },
    { "mel_word", "Held word", "mel_word", CreativeEffectPage::melisma, "",
      "Stretch only the last word of the line (where singers usually hold), or every word.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::choice, &CreativeEffects::melWord, "Last word|Every word" },
    { "mel_vibrato", "Vibrato", "mel_vibrato", CreativeEffectPage::melisma, "VOICE",
      "Wobble the held letters like a singer's vibrato; treble makes it shimmer.",
      0.0f, 1.0f, 0.35f, CreativeEffectUnit::percent, &CreativeEffects::melVibrato },
    { "mel_ribbon", "Ribbon", "mel_ribbon", CreativeEffectPage::melisma, "",
      "Smear the held letter across its whole stretch, a translucent trail joining its copies.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::melRibbon },
    { "mel_release", "Release", "mel_release", CreativeEffectPage::melisma, "",
      "Snap the letters back with a little overshoot as the line ends. 0% holds the stretch until the next line.",
      0.0f, 1.0f, 0.5f, CreativeEffectUnit::percent, &CreativeEffects::melRelease },
    // --- Decode ---------------------------------------------------------------
    { "dec_amount", "Decode", "dec_amount", CreativeEffectPage::decode, "RESOLVE",
      "Share of letters that cycle through other characters before landing. Timed cues only.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::decAmount },
    { "dec_time", "Resolve time", "dec_time", CreativeEffectPage::decode, "",
      "Seconds until the last letter lands.",
      0.1f, 3.0f, 0.8f, CreativeEffectUnit::seconds, &CreativeEffects::decTime },
    { "dec_stagger", "Stagger", "dec_stagger", CreativeEffectPage::decode, "",
      "0%: every letter lands together. 100%: letters land one after another across the resolve time.",
      0.0f, 1.0f, 0.6f, CreativeEffectUnit::percent, &CreativeEffects::decStagger },
    { "dec_order", "Order", "dec_order", CreativeEffectPage::decode, "",
      "Which letters land first.",
      0.0f, 3.0f, 0.0f, CreativeEffectUnit::choice, &CreativeEffects::decOrder, "Left to right|Right to left|Centre out|Random" },
    { "dec_rate", "Flip rate", "dec_rate", CreativeEffectPage::decode, "",
      "How many times per second a decoding letter changes character.",
      2.0f, 40.0f, 16.0f, CreativeEffectUnit::hertz, &CreativeEffects::decRate },
    { "dec_symbols", "Symbols", "dec_symbols", CreativeEffectPage::decode, "",
      "Mix digits and symbols into the cycling characters.",
      0.0f, 1.0f, 0.3f, CreativeEffectUnit::percent, &CreativeEffects::decSymbols },
    { "dec_flap", "Split-flap", "dec_flap", CreativeEffectPage::decode, "MECHANISM",
      "Departure-board tiles: letters sit on split cards that fold as they flip.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::decFlap },
    { "dec_reel", "Reel", "dec_reel", CreativeEffectPage::decode, "",
      "Slot-machine reels: characters roll vertically before landing.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::decReel },
    // --- Ransom & Chaos --------------------------------------------------------
    { "ran_chaos", "Chaos", "ran_chaos", CreativeEffectPage::ransom, "RANSOM",
      "Share of letters that break out into mismatched cutout type. Raise it slowly: letters rebel one by one.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::ranChaos },
    { "ran_fonts", "Font mix", "ran_fonts", CreativeEffectPage::ransom, "",
      "How many different typefaces the rebel letters borrow from (built-ins, plus your custom font).",
      0.0f, 1.0f, 0.8f, CreativeEffectUnit::percent, &CreativeEffects::ranFonts },
    { "ran_size", "Size jitter", "ran_size", CreativeEffectPage::ransom, "",
      "Random size differences between letters.",
      0.0f, 1.0f, 0.5f, CreativeEffectUnit::percent, &CreativeEffects::ranSize },
    { "ran_baseline", "Baseline", "ran_baseline", CreativeEffectPage::ransom, "",
      "Letters hop above and below the line.",
      0.0f, 1.0f, 0.4f, CreativeEffectUnit::percent, &CreativeEffects::ranBaseline },
    { "ran_tilt", "Tilt", "ran_tilt", CreativeEffectPage::ransom, "",
      "Letters lean at different angles.",
      0.0f, 1.0f, 0.4f, CreativeEffectUnit::percent, &CreativeEffects::ranTilt },
    { "ran_case", "Case flip", "ran_case", CreativeEffectPage::ransom, "",
      "Share of rebel letters that swap upper and lower case.",
      0.0f, 1.0f, 0.3f, CreativeEffectUnit::percent, &CreativeEffects::ranCase },
    { "ran_scraps", "Paper scraps", "ran_scraps", CreativeEffectPage::ransom, "SCRAPS",
      "Rough paper scraps behind rebel letters, as if cut from magazines.",
      0.0f, 1.0f, 0.6f, CreativeEffectUnit::percent, &CreativeEffects::ranScraps },
    { "ran_knockout", "Knockout", "ran_knockout", CreativeEffectPage::ransom, "",
      "Share of scraps printed the other way round: a dark letter on a light scrap.",
      0.0f, 1.0f, 0.35f, CreativeEffectUnit::percent, &CreativeEffects::ranKnockout },
    { "ran_shuffle", "Reshuffle", "ran_shuffle", CreativeEffectPage::ransom, "",
      "When the letters are cut again: once per line, or on the song's bars and beats.",
      0.0f, 3.0f, 0.0f, CreativeEffectUnit::choice, &CreativeEffects::ranShuffle, "Per line|Every bar|Every beat|Every half beat" },
    // --- Living Letters --------------------------------------------------------
    { "liv_amount", "Growth", "liv_amount", CreativeEffectPage::living, "GROWTH",
      "Tendrils grow out of the letters while the line holds. Untimed text shows the fully grown line.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::livAmount },
    { "liv_time", "Grow time", "liv_time", CreativeEffectPage::living, "",
      "Seconds for the tendrils to reach full length.",
      0.2f, 6.0f, 2.0f, CreativeEffectUnit::seconds, &CreativeEffects::livTime },
    { "liv_tendrils", "Tendrils", "liv_tendrils", CreativeEffectPage::living, "",
      "How many tendrils sprout from each letter.",
      0.0f, 1.0f, 0.5f, CreativeEffectUnit::percent, &CreativeEffects::livTendrils },
    { "liv_reach", "Reach", "liv_reach", CreativeEffectPage::living, "",
      "How far the tendrils travel from the letters.",
      0.0f, 1.0f, 0.5f, CreativeEffectUnit::percent, &CreativeEffects::livReach },
    { "liv_curl", "Curl", "liv_curl", CreativeEffectPage::living, "SHAPE",
      "Straight shoots at 0%, spiralling vines at 100%.",
      0.0f, 1.0f, 0.6f, CreativeEffectUnit::percent, &CreativeEffects::livCurl },
    { "liv_branch", "Branching", "liv_branch", CreativeEffectPage::living, "",
      "How often tendrils fork into side shoots.",
      0.0f, 1.0f, 0.35f, CreativeEffectUnit::percent, &CreativeEffects::livBranch },
    { "liv_leaves", "Leaves", "liv_leaves", CreativeEffectPage::living, "",
      "Leaves along the tendrils.",
      0.0f, 1.0f, 0.5f, CreativeEffectUnit::percent, &CreativeEffects::livLeaves },
    { "liv_bloom", "Bloom", "liv_bloom", CreativeEffectPage::living, "",
      "Retired: tendril-tip flowers were removed. Kept for saved projects and automation.",
      0.0f, 1.0f, 0.4f, CreativeEffectUnit::percent, &CreativeEffects::livBloom },
    { "liv_hue", "Vine hue", "liv_hue", CreativeEffectPage::living, "COLOUR & TIME",
      "Colour of the tendrils (raise Vine colour to see it).",
      0.0f, 360.0f, 120.0f, CreativeEffectUnit::degrees, &CreativeEffects::livHue },
    { "liv_colour", "Vine colour", "liv_colour", CreativeEffectPage::living, "",
      "0%: tendrils share the lyric colour. 100%: fully in the vine hue.",
      0.0f, 1.0f, 0.7f, CreativeEffectUnit::percent, &CreativeEffects::livColour },
    { "liv_wilt", "Wilt", "liv_wilt", CreativeEffectPage::living, "",
      "Tendrils droop and shrink back as the line ends.",
      0.0f, 1.0f, 0.5f, CreativeEffectUnit::percent, &CreativeEffects::livWilt },
    // --- Audio visualization ----------------------------------------------------
    { "sc_amount", "Oscilloscope", "sc_amount", CreativeEffectPage::audioViz, "OSCILLOSCOPE",
      "Draw the live waveform as a glowing scope trace. The CRT look (glow, scanlines, curvature) applies to it.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::scAmount },
    { "sc_xy", "XY (Lissajous)", "sc_xy", CreativeEffectPage::audioViz, "",
      "Morph from a time trace to a stereo Lissajous figure (left against right).",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::scXY },
    { "sc_circle", "Circle", "sc_circle", CreativeEffectPage::audioViz, "",
      "Wrap the trace into a circle around the centre.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::scCircle },
    { "sc_size", "Size", "sc_size", CreativeEffectPage::audioViz, "",
      "Width of the scope on screen.",
      0.1f, 1.0f, 0.6f, CreativeEffectUnit::percent, &CreativeEffects::scSize },
    { "sc_y", "Position", "sc_y", CreativeEffectPage::audioViz, "",
      "Vertical position: -100% top, 0% centre, +100% bottom.",
      -1.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::scY },
    { "sc_gain", "Gain", "sc_gain", CreativeEffectPage::audioViz, "",
      "Amplify quiet audio so the trace moves more.",
      0.25f, 4.0f, 1.0f, CreativeEffectUnit::multiplier, &CreativeEffects::scGain },
    { "sc_width", "Thickness", "sc_width", CreativeEffectPage::audioViz, "",
      "Line thickness of the trace.",
      0.0f, 1.0f, 0.3f, CreativeEffectUnit::percent, &CreativeEffects::scWidth },
    { "sc_trails", "Trails", "sc_trails", CreativeEffectPage::audioViz, "",
      "Phosphor persistence: fading copies of the last moments of sound.",
      0.0f, 1.0f, 0.4f, CreativeEffectUnit::percent, &CreativeEffects::scTrails },
    { "sc_hue", "Hue", "sc_hue", CreativeEffectPage::audioViz, "",
      "Trace colour (raise Colour to see it).",
      0.0f, 360.0f, 160.0f, CreativeEffectUnit::degrees, &CreativeEffects::scHue },
    { "sc_colour", "Colour", "sc_colour", CreativeEffectPage::audioViz, "",
      "0%: the trace uses the lyric colour. 100%: fully in the hue above.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::scColour },
    { "wf_amount", "Waveform", "wf_amount", CreativeEffectPage::audioViz, "WAVEFORM",
      "A scrolling waveform of the last seconds, colour-coded by frequency: lows red, mids green, highs blue.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::wfAmount },
    { "wf_ring", "Ring", "wf_ring", CreativeEffectPage::audioViz, "",
      "Morph from a band across the frame to a ring around the lyrics.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::wfRing },
    { "wf_height", "Height", "wf_height", CreativeEffectPage::audioViz, "",
      "How tall the waveform reaches.",
      0.0f, 1.0f, 0.4f, CreativeEffectUnit::percent, &CreativeEffects::wfHeight },
    { "wf_y", "Position", "wf_y", CreativeEffectPage::audioViz, "",
      "Band position: -100% top, 0% centre, +100% bottom. Also sizes the ring.",
      -1.0f, 1.0f, 0.7f, CreativeEffectUnit::percent, &CreativeEffects::wfY },
    { "wf_seconds", "History", "wf_seconds", CreativeEffectPage::audioViz, "",
      "Seconds of sound shown across the band or around the ring.",
      1.0f, 10.0f, 4.0f, CreativeEffectUnit::seconds, &CreativeEffects::wfSeconds },
    { "wf_mirror", "Mirror", "wf_mirror", CreativeEffectPage::audioViz, "",
      "Draw the waveform above and below its centre line.",
      0.0f, 1.0f, 1.0f, CreativeEffectUnit::toggle, &CreativeEffects::wfMirror },
    { "wf_colour", "Colour coding", "wf_colour", CreativeEffectPage::audioViz, "",
      "0%: lyric colour only. 100%: full frequency colours.",
      0.0f, 1.0f, 0.8f, CreativeEffectUnit::percent, &CreativeEffects::wfColour },
    { "lu_amount", "Loudness art", "lu_amount", CreativeEffectPage::audioViz, "LOUDNESS",
      "Visualise integrated-standard loudness (LUFS, ITU-R BS.1770) as a sun behind the lyrics or a horizon meter.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::luAmount },
    { "lu_style", "Sun / Horizon", "lu_style", CreativeEffectPage::audioViz, "",
      "0%: a sun whose size follows momentary loudness, flaring past the target. 100%: horizon bars along the bottom.",
      0.0f, 1.0f, 0.0f, CreativeEffectUnit::percent, &CreativeEffects::luStyle },
    { "lu_size", "Size", "lu_size", CreativeEffectPage::audioViz, "",
      "Size of the sun or height of the horizon.",
      0.0f, 1.0f, 0.6f, CreativeEffectUnit::percent, &CreativeEffects::luSize },
    { "lu_target", "Target", "lu_target", CreativeEffectPage::audioViz, "",
      "Reference loudness. Louder passages flare past this ring or mark.",
      -30.0f, -6.0f, -14.0f, CreativeEffectUnit::lufs, &CreativeEffects::luTarget },
    { "lu_readout", "Readout", "lu_readout", CreativeEffectPage::audioViz, "",
      "Show momentary, short-term and integrated LUFS as numbers.",
      0.0f, 1.0f, 1.0f, CreativeEffectUnit::toggle, &CreativeEffects::luReadout },
    { "lu_hue", "Hue", "lu_hue", CreativeEffectPage::audioViz, "",
      "Colour of the loudness art (raise Colour to see it).",
      0.0f, 360.0f, 40.0f, CreativeEffectUnit::degrees, &CreativeEffects::luHue },
    { "lu_colour", "Colour", "lu_colour", CreativeEffectPage::audioViz, "",
      "0%: lyric colour. 100%: fully in the hue above.",
      0.0f, 1.0f, 0.6f, CreativeEffectUnit::percent, &CreativeEffects::luColour },
    // --- Typography ---------------------------------------------------------
    { "auto_wrap", "Auto wrap", "auto_wrap", CreativeEffectPage::typography, "LAYOUT",
      "Break long lines onto several rows that fit the frame, and shrink the type if they still do not, like Cut-Paper Stage. Off keeps each script line on one row.",
      0.0f, 1.0f, 1.0f, CreativeEffectUnit::toggle, &CreativeEffects::autoWrap },
    // --- Bypass (the dots on the Creative Effects list) -----------------------
    { "byp_crt", "Bypass CRT texture", "byp_crt", CreativeEffectPage::typography, "",
      "Mute CRT texture without changing its settings.", 0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::bypCrt },
    { "byp_ink", "Bypass Watercolor", "byp_ink", CreativeEffectPage::watercolor, "",
      "Mute Watercolor without changing its settings.", 0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::bypInk },
    { "byp_cut", "Bypass Cut-Paper Stage", "byp_cut", CreativeEffectPage::cutPaper, "",
      "Mute Cut-Paper Stage without changing its settings.", 0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::bypCut },
    { "byp_prism", "Bypass Prism & echo", "byp_prism", CreativeEffectPage::prism, "",
      "Mute Prism & echo without changing its settings.", 0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::bypPrism },
    { "byp_rep", "Bypass Repetition", "byp_rep", CreativeEffectPage::repetition, "",
      "Mute Repetition without changing its settings.", 0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::bypRep },
    { "byp_mel", "Bypass Melisma", "byp_mel", CreativeEffectPage::melisma, "",
      "Mute Melisma without changing its settings.", 0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::bypMel },
    { "byp_beat", "Bypass Beat choreography", "byp_beat", CreativeEffectPage::beat, "",
      "Mute Beat choreography without changing its settings.", 0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::bypBeat },
    { "byp_dec", "Bypass Decode", "byp_dec", CreativeEffectPage::decode, "",
      "Mute Decode without changing its settings.", 0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::bypDec },
    { "byp_ran", "Bypass Ransom & Chaos", "byp_ran", CreativeEffectPage::ransom, "",
      "Mute Ransom & Chaos without changing its settings.", 0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::bypRan },
    { "byp_liv", "Bypass Living Letters", "byp_liv", CreativeEffectPage::living, "",
      "Mute Living Letters without changing its settings.", 0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::bypLiv },
    { "byp_viz", "Bypass Audio visualization", "byp_viz", CreativeEffectPage::audioViz, "",
      "Mute the audio visualizations without changing their settings.", 0.0f, 1.0f, 0.0f, CreativeEffectUnit::toggle, &CreativeEffects::bypViz },
});

// Applies the bypass switches: each muted effect's strength is scaled toward
// zero (continuously, so a snapshot blend fades it). Settings stay as set.
template <typename Params>
inline void applyBypass(Params& p)
{
    auto& e = p.effects;
    const auto keep = [](float bypass) { return 1.0f - (bypass < 0.0f ? 0.0f : bypass > 1.0f ? 1.0f : bypass); };
    const float crt = keep(e.bypCrt);
    p.scanlines *= crt; p.warp *= crt; p.noise *= crt; p.crtStatic *= crt; p.chromatic *= crt;
    e.inkAmount *= keep(e.bypInk);
    e.cutAmount *= keep(e.bypCut);
    e.prismAmount *= keep(e.bypPrism); e.echoAmount *= keep(e.bypPrism);
    e.repAmount *= keep(e.bypRep);
    e.melAmount *= keep(e.bypMel);
    e.beatAmount *= keep(e.bypBeat);
    e.decAmount *= keep(e.bypDec);
    e.ranChaos *= keep(e.bypRan);
    e.livAmount *= keep(e.bypLiv);
    const float viz = keep(e.bypViz);
    e.scAmount *= viz; e.wfAmount *= viz; e.luAmount *= viz;
}
