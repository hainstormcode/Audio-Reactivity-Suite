#pragma once

#include <array>

// The Creative Effects settings of one look (plus the Colour, Quick and
// Movement settings that are not LookParams fields). Every control that edits
// them is listed, in stage order, in LookControls.h. Every effect defaults
// to a neutral result.
struct CreativeEffects
{
    // Light > Blur: a Gaussian blur of the whole picture (0..1: its sigma
    // up to 2% of the frame's height).
    float blur = 0.0f;
    // Light > Sharpen: an unsharp mask of the whole picture, after the blur
    // (0..1: up to twice the detail it finds, about a pixel in 1080 wide).
    float sharpen = 0.0f;
    float gradeExposure = 0.0f;
    float gradeContrast = 1.0f;
    float gradeSaturation = 1.0f;
    float gradeWarmth = 0.0f;
    float gradeTint = 0.0f, gradeVibrance = 0.0f;
    float gradeShadows = 0.0f, gradeMidtones = 0.0f, gradeHighlights = 0.0f, gradeFade = 0.0f;
    float gradeShadowHue = 215.0f, gradeShadowAmount = 0.0f, gradeHighlightHue = 40.0f, gradeHighlightAmount = 0.0f;
    float gradeBalance = 0.0f, gradeLutAmount = 1.0f;
    // Curves (ColourGrade.h): each moves its point of the curve up (+) or
    // down (-) from the straight line. The master curve has five points, the
    // red, green and blue curves three each.
    float curveBlack = 0.0f, curveShadows = 0.0f, curveMids = 0.0f, curveHighlights = 0.0f, curveWhite = 0.0f;
    float curveRedShadows = 0.0f, curveRedMids = 0.0f, curveRedHighlights = 0.0f;
    float curveGreenShadows = 0.0f, curveGreenMids = 0.0f, curveGreenHighlights = 0.0f;
    float curveBlueShadows = 0.0f, curveBlueMids = 0.0f, curveBlueHighlights = 0.0f;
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
    // Transparent background: the background becomes alpha (see
    // LookRenderer). A checkbox; between snapshots it fades continuously.
    float bgTransparent = 0.0f;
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
    // Set per frame by the renderer (not controls): how far the CRT lyric
    // follows the Cut-Paper poses, and how much CRT texture reaches the
    // materials.
    float layoutPose = 0.0f;
    float signalOverMaterials = 0.0f;
    // Repetition awareness
    float repAmount = 0.0f, repDirection = 1.0f, repBuild = 4.0f, repSingle = 0.0f;
    float repSize = 0.35f, repGlow = 0.5f, repTremor = 0.2f, repEcho = 0.4f, repHue = 0.0f, repWear = 0.6f;
    // Melisma
    float melAmount = 0.0f, melOnset = 0.4f, melStretch = 2.5f, melTarget = 0.0f, melWord = 0.0f;
    float melVibrato = 0.35f, melRelease = 0.5f;
    // Decode
    float decAmount = 0.0f, decTime = 0.8f, decStagger = 0.6f, decRate = 16.0f, decOrder = 0.0f;
    float decSymbols = 0.3f, decFlap = 0.0f, decReel = 0.0f;
    // Ransom & Chaos
    float ranChaos = 0.0f, ranFonts = 0.8f, ranSize = 0.5f, ranBaseline = 0.4f, ranTilt = 0.4f;
    float ranCase = 0.3f, ranScraps = 0.6f, ranKnockout = 0.35f, ranShuffle = 0.0f;
    // Font spam: the typeface changes this many times a second (at most once
    // a video frame). On at 50% and up, so a snapshot blend switches it at its middle.
    float fspAmount = 0.0f, fspRate = 15.0f;
    // The fonts it leaves out, 16 a part (FontLibrary::spamMask); 0: none.
    float fspSkipA = 0.0f, fspSkipB = 0.0f, fspSkipC = 0.0f;
    // Living Letters
    float livAmount = 0.0f, livTime = 2.0f, livTendrils = 0.5f, livReach = 0.5f, livCurl = 0.6f;
    float livBranch = 0.35f, livLeaves = 0.5f, livHue = 120.0f, livColour = 0.7f, livWilt = 0.5f;
    float livFlowers = 0.7f, livFlowerSize = 1.0f, livTremble = 0.5f;
    // Not a control: 1, or during a Blend towards a look without Living
    // Letters, how much of the vines' look is left (their petals fall off).
    float livFade = 1.0f;
    // Audio visualization
    float scAmount = 0.0f, scXY = 0.0f, scCircle = 0.0f, scSize = 0.6f, scY = 0.0f, scWidth = 0.3f;
    float scTrails = 0.4f, scGain = 1.0f, scHue = 160.0f, scColour = 0.0f;
    float wfAmount = 0.0f, wfRing = 0.0f, wfHeight = 0.4f, wfY = 0.7f, wfSeconds = 4.0f, wfMirror = 1.0f, wfColour = 0.8f;
    // Loudness art (LUFS): a sun (style 0) turning into a crescent moon (style 1).
    float luAmount = 0.0f, luStyle = 0.0f, luSize = 0.6f, luEdge = 0.5f, luGlow = 0.5f, luTarget = -14.0f, luHue = 40.0f, luColour = 0.6f;
    // Loudness skyline (a building per half second of loudness history).
    float skAmount = 0.0f, skHeight = 0.45f, skSeconds = 30.0f, skWindows = 1.0f, skShift = 1.0f, skQuietHue = 220.0f, skLoudHue = 330.0f;
    float skDiverse = 0.0f, skYellow = 0.85f; // Window colour diversity: yellow (bass) / orange (mids) buildings.
    // Aurora curtain (height: short-term loudness, shimmer: momentary).
    float auAmount = 0.0f, auHeight = 0.5f, auShimmer = 0.4f, auGlow = 0.5f, auShift = 1.0f, auQuietHue = 150.0f, auLoudHue = 290.0f;
    // Level meters: stereo peak meters at the frame's sides. Style: 0 colour
    // bars, 1 gradient, 2 background (lightens or darkens what is behind).
    float vmAmount = 0.0f, vmStyle = 0.0f, vmWidth = 0.35f, vmLength = 0.7f, vmFloor = -48.0f, vmHold = 1.0f;
    float vmHologram = 1.0f, vmTopHue = 300.0f, vmBottomHue = 190.0f;
    // Spectrum (log frequency). FFT: 0 1024, 1 2048, 2 4096 points.
    float spAmount = 0.0f, spFft = 1.0f, spSmooth = 0.5f, spTilt = 4.5f, spHeight = 0.5f, spWidth = 0.3f;
    float spHue = 200.0f, spColour = 0.6f;
    // Stereometer. Mode: 0 polar, 1 Lissajous.
    float stAmount = 0.0f, stMode = 0.0f, stSize = 0.16f, stX = 0.0f, stY = 0.0f, stLabels = 1.0f, stHue = 180.0f, stColour = 0.5f;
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
    // Typography: wrap long lines to fit the frame (as Cut-Paper does), and
    // how emphasised words (marked in the script) stand out.
    float autoWrap = 1.0f;
    float emphSize = 1.4f, emphBright = 0.5f;
    // Colour: keep the lyric readable against the background.
    float contrastGuard = 1.0f;
    // Quick macros (-1..1, 0 = as set): each moves several controls.
    float macroEnergy = 0.0f, macroGrit = 0.0f, macroChaos = 0.0f;
    // Input gain (Timing Lab's lyric chunks): decibels on the sound the
    // chunk's effects hear (its levels and visualizers), before the macros.
    float inputGain = 0.0f;
    // Beat choreography slot sources: 0 the beat grid, 1-3 a band's level.
    float beat1Source = 0.0f, beat2Source = 0.0f, beat3Source = 0.0f, beat4Source = 0.0f;
    // How strongly drop markers hit this look.
    float dropAmount = 1.0f;
    // Bypass switches (the dots on the Creative Effects list): 1 mutes an
    // effect without touching its settings. Continuous, so snapshots fade.
    float bypCrt = 0.0f, bypInk = 0.0f, bypCut = 0.0f, bypPrism = 0.0f, bypRep = 0.0f, bypMel = 0.0f;
    float bypBeat = 0.0f, bypDec = 0.0f, bypRan = 0.0f, bypLiv = 0.0f, bypViz = 0.0f;
    float bypMeter = 0.0f, bypLoud = 0.0f, bypSpec = 0.0f, bypStereo = 0.0f, bypFsp = 0.0f;

    bool operator==(const CreativeEffects&) const = default;
};

// Applies the bypass switches: each muted effect's strength is scaled toward
// zero (continuously, so a snapshot blend fades it). Settings stay as set.
// `fullyOnly` mutes only fully bypassed effects (used again after the
// per-frame modifiers, so a beat pulse or drop cannot bring one back).
template <typename Params>
inline void applyBypass(Params& p, bool fullyOnly = false)
{
    auto& e = p.effects;
    const auto keep = [fullyOnly](float bypass)
    {
        if (fullyOnly) return bypass >= 0.999f ? 0.0f : 1.0f;
        return 1.0f - (bypass < 0.0f ? 0.0f : bypass > 1.0f ? 1.0f : bypass);
    };
    const float crt = keep(e.bypCrt);
    p.scanlines *= crt; p.warp *= crt; p.noise *= crt; p.crtStatic *= crt; p.chromatic *= crt; p.filmGrain *= crt;
    e.inkAmount *= keep(e.bypInk);
    e.cutAmount *= keep(e.bypCut);
    e.prismAmount *= keep(e.bypPrism); e.echoAmount *= keep(e.bypPrism);
    e.repAmount *= keep(e.bypRep);
    e.melAmount *= keep(e.bypMel);
    e.beatAmount *= keep(e.bypBeat);
    e.decAmount *= keep(e.bypDec);
    e.ranChaos *= keep(e.bypRan);
    e.fspAmount *= keep(e.bypFsp);
    e.livAmount *= keep(e.bypLiv);
    const float viz = keep(e.bypViz);
    e.scAmount *= viz; e.wfAmount *= viz;
    const float loud = keep(e.bypLoud);
    e.luAmount *= loud; e.skAmount *= loud; e.auAmount *= loud;
    e.vmAmount *= keep(e.bypMeter);
    e.spAmount *= keep(e.bypSpec);
    e.stAmount *= keep(e.bypStereo);
}

// After applyBypass: the switches are spent (their effect is in the amounts).
inline void clearBypass(CreativeEffects& e)
{
    e.bypCrt = e.bypInk = e.bypCut = e.bypPrism = e.bypRep = e.bypMel = 0.0f;
    e.bypBeat = e.bypDec = e.bypRan = e.bypLiv = e.bypViz = 0.0f;
    e.bypMeter = e.bypLoud = e.bypSpec = e.bypStereo = e.bypFsp = 0.0f;
}
