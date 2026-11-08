#include "LookRenderer.h"
#include "RenderCost.h"
#include "AudioVisual.h"
#include "CutPaperStage.h"
#include "FontLibrary.h"
#include "LetterStyle.h"
#include "LookModifiers.h"
#include "LyricText.h"
#include "MaterialGlyphField.h"
#include "MaterialMath.h"
#include "PosedLayout.h"
#include "RenderKit.h"
#include "Watercolor.h"
#include <optional>

using namespace RenderKit;

namespace LookRenderer
{
namespace
{
// A colour while it is being shaded (CRT coverage, then palette colour).
struct Rgb
{
    float r = 0.0f, g = 0.0f, b = 0.0f;
};

// The previous cue, as its words leave a posed stage.
LyricRenderContext leavingContextFor(const LyricRenderContext& context)
{
    auto leaving = context;
    leaving.cueIndex = context.previousCueIndex;
    leaving.elapsed = context.previousDuration + context.elapsed;
    leaving.duration = context.previousDuration;
    leaving.previousText = {};
    leaving.previousCueIndex = -1;
    leaving.marks = context.previousMarks;
    leaving.previousMarks = {};
    return leaving;
}

// One look rendered for one frame. The stages run in order from render():
//   resolveLook        the look's numbers for this frame (bypass, wrap, modifiers)
//   buildLyricLayers   the CRT light layers: shadow, lyric, visualizations, vines
//   buildLightLayers   glow, bloom, the vines' own glow
//   buildMaterials     Watercolor and Cut-Paper frames and their artwork layers
//   prepareShading     per-frame constants (camera, shake, noise seeds, grade)
//   shade              every pixel: CRT surface, materials, tube over the
//                      materials, scene light on the materials, framing, grade
struct LookFrame
{
    LookFrame(int w, int h, float lowBand, float midBand, float highBand, float previewQuality,
              int maxThreads, bool textCacheAllowed, const LyricRenderContext& cue)
        : width(w), height(h), bass(lowBand), mid(midBand), treble(highBand),
          context(cue), leavingContext(leavingContextFor(cue)),
          numThreads(renderThreadCount(maxThreads)), useTextCache(textCacheAllowed)
    {
        // The preview's raster dimensions have already been reduced by this
        // scale. Quality changes the sampling budget, never the position or
        // footprint of an effect. Export uses 1.0: the full-resolution look.
        quality = juce::jlimit(0.05f, 1.0f, previewQuality);
        preview = quality < 0.999f;
        if (preview)
        {
            // Do not shrink an already-small preview into a handful of blur pixels.
            const int maxDownsample = juce::jmax(1, juce::jmin(width, height) / 64);
            blurDown = juce::jlimit(1, maxDownsample, juce::roundToInt(1.0f / quality));
        }
    }

    // --- Inputs
    const int width, height;
    const float bass, mid, treble;
    const LyricRenderContext& context;
    const LyricRenderContext leavingContext;
    const int numThreads;
    bool useTextCache;
    // Extra columns on each side of the CRT's light layers, and extra rows
    // above and below them, for the tube's curvature to look into (see
    // resolveLook).
    int overscan = 0, overscanRows = 0;
    float quality = 1.0f;
    bool preview = false;
    int blurDown = 1;

    // --- The look for this frame (stage 1)
    LookParams params;
    juce::String text;
    float t = 0.0f;               // Clock for shake, flicker and noise.
    float specBass = 0.0f, specMid = 0.0f, specTreble = 0.0f; // Band levels, half steady.
    bool materialOnly = false;    // A material fully replaces the CRT surface.
    bool posedText = false, styledLetters = false, visualize = false;
    juce::String materialFontKey;
    std::optional<PosedLayout> posedLayout;
    std::optional<LetterStyle::Frame> letterFrame, leavingFrame;

    // --- CRT light layers (stages 2-3), coverage RGB at output size
    bool needShadow = false;
    FloatRgb shadowRgb, textRgb, vizRgb;
    FloatRgb overlayRgb;           // Meters, dials, spectrum, stereometer: fixed to the frame.
    FloatRgb growthRgb;            // Unlit artwork: vines, paper scraps.
    FloatRgb vineRgb;              // Vines alone: the source of their glow.
    FloatRgb glowRgb, bloomRgb, vineGlowRgb, vizKeepOut;
    bool needGlow = false, needBloom = false;
    float glowMul = 0.0f, bloomMul = 0.0f, vineGlowMul = 0.0f;

    // --- Materials (stage 4)
    std::unique_ptr<WatercolorFrame> ink;
    std::unique_ptr<CutPaperStageFrame> cutPaper;
    FloatRgb materialUnder, materialUnderSoft, inkOver, inkOverSoft, paperOver;

    // --- Per-frame shading constants (stage 5)
    std::optional<MaterialPalette> palette;
    float camCos = 1.0f, camSin = 0.0f;
    bool needCamRot = false, needCamZoom = false;
    float prismX = 0.0f, prismY = 0.0f, echoOffset = 0.0f;
    float gradientX = 1.0f, gradientY = 0.0f;
    float backdropR1 = 0, backdropG1 = 0, backdropB1 = 0, backdropR2 = 0, backdropG2 = 0, backdropB2 = 0;
    bool lightPaper = false;
    MaterialColour paperTint1 {}, paperTint2 {};
    float exposureGain = 1.0f;
    bool needGrade = false, needToneGrade = false;
    float midtoneGamma = 1.0f;
    std::array<float, 3> shadowChroma {}, highlightChroma {}; // Split-tone colour minus its luma.
    int letterboxPixels = 0;
    float sinShake = 0.0f, cosShake = 0.0f, chromaticOffset = 0.0f, scanPow = 1.0f, noiseMix = 0.0f;
    float noiseCell = 1.0f, bassMul = 1.0f, finalMul = 1.0f;
    // +1 when the lyric is lighter than the background, -1 when darker (see
    // the RGB split in shadeCrt), fading through 0 where the two are close.
    float splitSign = 1.0f;
    bool needChromatic = false, needScanlines = false, needNoise = false, needStatic = false;
    float noiseJump[4] {}, staticJump[4] {}, grainJump[2] {};
    float signal = 0.0f;       // The tube's curvature over the materials.
    float signalTexture = 0.0f; // Its scanlines, noise and static over them (see prepareShading).
    float tR = 1.0f, tG = 1.0f, tB = 1.0f;
    float leakR = 0.0f, leakG = 0.0f, leakB = 0.0f;
    float bgCos = 1.0f, bgSin = 0.0f, bgInvScale = 1.0f, frameAspect = 1.0f;
    bool bgTransform = false;
    float leakSpread = 1.0f, leakPeak = 1.0f;
    // Transparent background (0 opaque .. 1 fully keyed) and the finished
    // (graded) background colour that becomes transparent.
    float transparency = 0.0f;
    Rgb keyColour;
    // The finished foreground minus the key (the palette's axis), and 1 /
    // its squared length (0 when the two colours are the same).
    Rgb inkAxis;
    float inkAxisScale = 0.0f;

    void resolveLook(const LookParams& lookParams, const juce::String& cueText, double timeSeconds);
    void buildLyricLayers();
    void buildLightLayers();
    void buildMaterials();
    void prepareShading();
    juce::Image shade() const;

private:
    void drawCrtLyric(FloatRgb& shadow, FloatRgb& lyric);
    Rgb shadeCrt(float u, float v, int px, int py) const;
    // A light layer sampled with the RGB split (and prism), as the lyric is.
    void sampleSplit(const FloatRgb& layer, float u, float v, float& r, float& g, float& b) const;
    MaterialColour materialAt(float mu, float mv, float pu, float pv, MaterialColour crt,
                              MaterialColour& paperBase) const;
    void applyTubeSignal(Rgb& c, float tubeU, float tubeV, const MaterialColour& paperBase) const;
    void applySceneToMaterials(Rgb& c, float tubeU, float tubeV, int px, int py, float weight) const;
    void finish(Rgb& c, int px, int py) const;
    juce::PixelARGB keyed(const Rgb& c) const;
    void backgroundSpace(float inU, float inV, float& outU, float& outV) const;
    float lightLeakMask(float lu, float lv) const;
};

// --- Stage 1: the look's numbers for this frame --------------------------------

void LookFrame::resolveLook(const LookParams& lookParams, const juce::String& cueText, double timeSeconds)
{
    // Look modifiers (macros, repetition, beat choreography, drops) adjust
    // this look's numbers for this frame only; host parameters are never
    // touched. Macros first, then bypass (so a bypassed effect stays off).
    params = lookParams;
    LookModifiers::applyMacros(params);
    applyBypass(params);
    // Font spam picks this frame's typeface before the rows are wrapped, so
    // the line fits the frame in every font.
    params.fontChoice = frameFontChoice(params, context, timeSeconds);
    // And keeps the words on one row (Auto wrap set aside): rows that broke
    // differently in each font would jump about.
    if (params.effects.fspAmount >= 0.5f && params.effects.bypFsp < 0.5f) params.effects.autoWrap = 0.0f;
    // Type is sized to the frame's shorter side: a vertical frame keeps the
    // type size of a widescreen frame of the same width.
    if (width < height) params.textSize *= (float)width / (float)height;
    // Rows and fit come from the look before per-frame modifiers, so beat or
    // repetition size pulses still pulse (and never reflow the rows). The
    // fitted size goes in first, so a pulse is not lost to the size
    // control's upper limit.
    text = LyricText::wrapToFrame(cueText, params, width, height);
    LookModifiers::apply(params, context, { bass, mid, treble });
    applyBypass(params, true); // Beat pulses, repetition and drops never revive a bypassed effect.
    if (context.sceneApart)
    {
        // Timing Lab lays Scene & frame over all its layers at once (see
        // LyricRenderContext::sceneApart).
        params.cameraZoom = 1.0f;
        params.cameraRotation = 0.0f;
        params.bgRotation = 0.0f;
        params.bgScale = 1.0f;
        params.lightLeak = 0.0f;
        params.colorTint = 0.0f;
        auto& scene = params.effects;
        scene.gradientAmount = scene.vignetteAmount = scene.letterboxAmount = 0.0f;
        scene.gradeExposure = scene.gradeWarmth = scene.gradeTint = scene.gradeVibrance = 0.0f;
        scene.gradeShadows = scene.gradeMidtones = scene.gradeHighlights = scene.gradeFade = 0.0f;
        scene.gradeShadowAmount = scene.gradeHighlightAmount = 0.0f;
        scene.gradeContrast = scene.gradeSaturation = 1.0f;
        params.lut.reset();
    }
    // Effects combine automatically as soon as they are both on: Cut-Paper
    // poses the CRT lyric in step with its paper, so partial blends line up,
    // and the CRT texture reaches the materials in the amounts its own
    // controls set.
    auto& effects = params.effects;
    effects.layoutPose = juce::jlimit(0.0f, 1.0f, effects.cutAmount);
    effects.signalOverMaterials = 1.0f;
    materialOnly = effects.inkAmount >= 1.0f || effects.cutAmount >= 1.0f;
    t = (float)((effects.inkAmount > 0.0f || effects.cutAmount > 0.0f) && context.timed
                ? context.timelineTime : timeSeconds);

    // Per-band sensitivity, half steady and half audio-shaped.
    constexpr float audioShaped = 0.5f;
    const float adjBass = bass * params.bassSens;
    const float adjMid = mid * params.midSens;
    const float adjTreble = treble * params.trebleSens;
    specBass = adjBass + (1.0f - adjBass) * (1.0f - audioShaped);
    specMid = adjMid + (1.0f - adjMid) * (1.0f - audioShaped);
    specTreble = adjTreble + (1.0f - adjTreble) * (1.0f - audioShaped);

    materialFontKey = params.customFont != nullptr ? params.customFont->key : juce::String();
    // Shared Layout & Motion stage: staged once, drawn by Cut-Paper and, when
    // Cut-Paper is on, by the CRT lyric too.
    posedText = effects.layoutPose > 0.0f;
    if (posedText || effects.cutAmount > 0.0f)
        posedLayout = PosedLayout::stage(text, params, context, width, height, bass, treble, materialFontKey);
    styledLetters = LetterStyle::active(params, context);
    letterFrame.emplace(LetterStyle::Frame { params, context, bass, treble });
    leavingFrame.emplace(LetterStyle::Frame { params, leavingContext, bass, treble });
    visualize = context.audio != nullptr && AudioVisual::active(params.effects);
    // Posed words move with cue time, which the text cache does not key on.
    // Letter effects animate with cue time and beat, too.
    useTextCache = useTextCache && !posedText && !styledLetters && !visualize;
    // Curvature shows what lies beyond the frame's left and right edges: half
    // a frame further at full curvature in the middle rows, more towards the
    // corners. Visualizations reach the edges, so with them the light layers
    // are that much wider and the visualizations continue there
    // (AudioVisual::draw); without the extra columns the edge column would be
    // drawn out sideways into streaks. A lyric alone ends inside the frame
    // and needs none.
    overscan = visualize && params.warp > 0.02f
        ? juce::roundToInt(0.5f * juce::jlimit(0.0f, 1.0f, params.warp) * (float)width) : 0;
    // The same above and below: the skyline's towers go on under the frame,
    // windows and all, a waveform or meter that reaches its top or bottom
    // edge ends there, and so on (repeating the edge row gave stripes, and a
    // bar flashing under any tower with a window on that row).
    overscanRows = overscan > 0 ? juce::roundToInt(0.5f * juce::jlimit(0.0f, 1.0f, params.warp) * (float)height) : 0;
}

// --- Stage 2: the CRT light layers --------------------------------------------

void LookFrame::buildLyricLayers()
{
    // Materials lay their own glow and bloom (MaterialLight), so the CRT
    // lyric only renders when the CRT surface shows. The shadow falls on the
    // materials' paper too, so it is built even when a material replaces
    // the CRT surface.
    const bool needTextLayer = !materialOnly || params.shadowBrightness > 0.01f;
    needShadow = params.shadowBrightness > 0.01f;
    if (!needTextLayer) return;

    // Text layer cache (used by export): the shadow and lyric rasterization
    // depend only on text, look and size, not on time or audio. Each worker
    // thread keeps its own, so plugin instances rendering at once never share
    // one. It never keeps a typeface alive: it compares the look without its
    // font pointer, plus the font's key.
    struct TextCache
    {
        juce::String text, fontKey;
        LookParams params;
        int width = 0, height = 0;
        float quality = 1.0f;
        FloatRgb shadow, lyric;
        bool shadowUsed = false, valid = false;
    };
    static thread_local TextCache cache;
    const auto& customFont = params.fontChoice == FontLibrary::customChoice ? params.customFont : nullptr;
    const juce::String fontKey = customFont != nullptr ? customFont->key : juce::String();
    auto cacheKey = params;
    cacheKey.customFont.reset();
    if (!context.wordsTransform.isIdentity()) useTextCache = false; // (Placed words: not cached.)
    const bool cacheHit = useTextCache && cache.valid && cache.fontKey == fontKey
                       && cache.width == width && cache.height == height && cache.quality == quality
                       && cache.text == text && cache.params == cacheKey;
    if (cacheHit)
    {
        textRgb = cache.lyric;
        needShadow = cache.shadowUsed;
        if (needShadow)
            shadowRgb = cache.shadow;
        return;
    }

    drawCrtLyric(shadowRgb, textRgb);

    if (useTextCache)
    {
        cache.valid = true;
        cache.fontKey = fontKey;
        cache.text = text;
        cache.params = cacheKey;
        cache.width = width;
        cache.height = height;
        cache.quality = quality;
        cache.lyric = textRgb;
        cache.shadowUsed = needShadow;
        if (needShadow)
            cache.shadow = shadowRgb;
    }
}

void LookFrame::drawCrtLyric(FloatRgb& shadow, FloatRgb& lyric)
{
    // Every layer here is `overscan` columns wider than the frame on each
    // side and `overscanRows` rows taller each way. The visualizations are drawn that
    // large; the lyric ends inside the frame, so its images are the frame's
    // size and get empty columns and rows.
    const auto toLayer = [this](const juce::Image& image, FloatRgb& layer)
    {
        textImageToFloatRgb(image, layer, (width + 2 * overscan - image.getWidth()) / 2,
                            (height + 2 * overscanRows - image.getHeight()) / 2, numThreads);
        layer.setOverscan(overscan, overscanRows);
    };
    if (needShadow)
    {
        juce::Image shadowImg(juce::Image::ARGB, width, height, true, RenderKit::LayerImageType());
        {
            juce::Graphics sg(shadowImg);
            sg.fillAll(juce::Colours::black);
            // Offsets are full-quality output pixels. Leaving them as raw
            // reduced-raster pixels made the shadow drift away from the
            // lyric when the preview was enlarged back to its display size.
            sg.addTransform(juce::AffineTransform::translation(
                params.shadowOffsetX * quality, params.shadowOffsetY * quality));
            sg.addTransform(context.wordsTransform);
            if (posedText && posedLayout)
                LyricText::drawPosed(sg, width, height, text, params, *posedLayout, params.shadowBrightness,
                                     *letterFrame, nullptr, nullptr, &*leavingFrame);
            else if (styledLetters)
                LyricText::drawStyled(sg, width, height, text, params, params.shadowBrightness, *letterFrame, nullptr);
            else if (text.isNotEmpty())
            {
                float fontSize = params.textSize * ((float)height / 700.0f);
                sg.setFont(LyricText::createFont(params, fontSize));
                sg.setColour(juce::Colours::white.withAlpha(params.shadowBrightness));
                auto lines = juce::StringArray::fromLines(text);
                if (lines.size() > 1)
                {
                    float totalHeight = fontSize * params.lineSpacing * (float)lines.size();
                    float startY = (float)height * 0.5f - totalHeight * 0.5f;
                    float lineH = fontSize * params.lineSpacing;
                    for (int i = 0; i < lines.size(); ++i)
                    {
                        float ly = startY + (float)i * lineH;
                        sg.drawText(lines[i], 0, (int)ly, width, (int)lineH,
                                    juce::Justification::centred, false);
                    }
                }
                else
                {
                    sg.drawText(text, juce::Rectangle<int>(0, 0, width, height),
                                juce::Justification::centred, false);
                }
            }
        }
        toLayer(shadowImg, shadow);
        // A soft shadow must remain soft at lower quality; omitting this pass
        // made it look like a second, bent copy of the lyric. Background Blur
        // softens the shadow on top of its own Softness. Softness 20 (the
        // maximum) is a wide but still visible shadow.
        const float blurRad = params.shadowBlur * 0.0028f + params.bgBlur * 0.03f;
        if (blurRad > 0.005f)
        {
            FloatRgb blurred;
            if (blurDown > 1)
            {
                FloatRgb smallShadow;
                downsampleBox(shadow, smallShadow, blurDown, numThreads);
                computeGlowFloat(smallShadow, blurred, blurRad, numThreads);
            }
            else
            {
                computeGlowFloat(shadow, blurred, blurRad, numThreads);
            }
            shadow = blurred;
        }
    }

    const auto keepHue = [this](FloatRgb& layer)
    {
        const MaterialPalette palette(params.textHue, params.textSaturation, params.effects);
        runRowsParallel([&](int y) { keepArtworkHue(layer, palette, (size_t)y * (size_t)layer.w, (size_t)(y + 1) * (size_t)layer.w); },
                        layer.h, numThreads);
    };
    juce::Image textImg;
    const bool placedWords = !context.wordsTransform.isIdentity();
    if ((posedText && posedLayout) || styledLetters || visualize || placedWords)
    {
        textImg = juce::Image(juce::Image::ARGB, width, height, true, RenderKit::LayerImageType());
        juce::Graphics tg(textImg);
        tg.fillAll(juce::Colours::black);
        tg.addTransform(context.wordsTransform);
        const float textAlpha = juce::jmax(0.1f, params.textBrightness);
        // Audio visualizations are light behind the words, in their own
        // layer: their large shapes (the loudness sun) feed only a little
        // glow, so a glow push never swallows the lyric.
        if (visualize && AudioVisual::active(params.effects, AudioVisual::Layer::tube))
        {
            juce::Image vizImg(juce::Image::ARGB, width + 2 * overscan, height + 2 * overscanRows, true, RenderKit::LayerImageType());
            drawInBands(vizImg, [&](juce::Graphics& vg)
            {
                vg.fillAll(juce::Colours::black);
                vg.setOrigin(overscan, overscanRows);
                vg.addTransform(context.wordsTransform);
                AudioVisual::draw(vg, width, height, params.effects, *context.audio, textAlpha, t, AudioVisual::Layer::tube,
                                  (float)overscan, (float)overscanRows);
            }, numThreads);
            toLayer(vizImg, vizRgb);
            keepHue(vizRgb);
        }
        if (visualize && AudioVisual::active(params.effects, AudioVisual::Layer::overlay))
        {
            juce::Image overlayImg(juce::Image::ARGB, width + 2 * overscan, height + 2 * overscanRows, true, RenderKit::LayerImageType());
            drawInBands(overlayImg, [&](juce::Graphics& og)
            {
                og.fillAll(juce::Colours::black);
                og.setOrigin(overscan, overscanRows);
                og.addTransform(context.wordsTransform);
                AudioVisual::draw(og, width, height, params.effects, *context.audio, 1.0f, t, AudioVisual::Layer::overlay,
                                  (float)overscan, (float)overscanRows);
            }, numThreads);
            toLayer(overlayImg, overlayRgb);
            keepHue(overlayRgb);
        }
        std::vector<LetterStyle::LetterShape> shapes, leavingShapes;
        auto* growth = params.effects.livAmount > 0.0f ? &shapes : nullptr;
        // Unlit layer: Living Letters vines and letter paper (Ransom scraps,
        // split-flap tiles). Warped with the tube but kept out of glow, bloom,
        // echo and chromatic, which smeared them into unreadable blobs.
        // Knockout letters are cut out of their scraps there.
        const bool paperLetters = params.effects.ranChaos > 0.0f
                               || (params.effects.decAmount > 0.0f && params.effects.decFlap > 0.0f);
        std::optional<juce::Image> unlitImg;
        std::optional<juce::Graphics> unlit;
        if (growth != nullptr || paperLetters)
        {
            unlitImg = juce::Image(juce::Image::ARGB, width, height, true, RenderKit::LayerImageType());
            unlit.emplace(*unlitImg);
            unlit->fillAll(juce::Colours::black);
            unlit->addTransform(context.wordsTransform);
        }
        auto* matte = paperLetters ? &*unlit : nullptr;
        if (posedText && posedLayout)
            LyricText::drawPosed(tg, width, height, text, params, *posedLayout, textAlpha, *letterFrame, growth, matte,
                                 &*leavingFrame, growth != nullptr ? &leavingShapes : nullptr);
        else if (styledLetters)
            LyricText::drawStyled(tg, width, height, text, params, textAlpha, *letterFrame, growth, matte);
        else
            LyricText::drawPlain(tg, text, width, height, params);
        if (unlit)
        {
            if (growth != nullptr)
            {
                const float fontHeight = params.textSize * ((float)height / 700.0f);
                const auto drawVines = [&](juce::Graphics& vg)
                {
                    LetterStyle::drawGrowth(vg, shapes, fontHeight, textAlpha, *letterFrame);
                    LetterStyle::drawGrowth(vg, leavingShapes, fontHeight,
                                            textAlpha * juce::jlimit(0.0f, 1.0f, params.effects.layoutPose), *leavingFrame);
                };
                drawVines(*unlit);
                if (params.glow > 0.01f)
                {
                    juce::Image vineImg(juce::Image::ARGB, width, height, true, RenderKit::LayerImageType());
                    {
                        juce::Graphics vg(vineImg);
                        vg.fillAll(juce::Colours::black);
                        vg.addTransform(context.wordsTransform);
                        drawVines(vg);
                    }
                    toLayer(vineImg, vineRgb);
                    keepHue(vineRgb);
                }
            }
            unlit.reset();
            toLayer(*unlitImg, growthRgb);
            keepHue(growthRgb);
        }
    }
    else
        textImg = LyricText::renderToImage(text, width, height, params);
    toLayer(textImg, lyric);
}

// --- Stage 3: glow, bloom and the vines' glow ----------------------------------

void LookFrame::buildLightLayers()
{
    const float glowRadius = params.glow * 0.015f * (1.0f + specBass * params.sensitivity);
    const float bloomRadius = params.bloom * 0.03f;
    glowMul = params.glow * 3.0f * (1.0f + specMid * params.sensitivity);
    bloomMul = params.bloom * 3.0f * (1.0f + specTreble * params.sensitivity);
    needGlow = !materialOnly && params.glow > 0.01f;
    needBloom = !materialOnly && params.bloom > 0.01f;

    if (needGlow || needBloom)
    {
        // Visualizations add a quarter of their light to the glow source.
        FloatRgb litWithViz;
        const FloatRgb* lightSource = &textRgb;
        if (vizRgb.w == textRgb.w && vizRgb.h == textRgb.h && vizRgb.w > 0)
        {
            litWithViz.resizeForOverwrite(textRgb.w, textRgb.h);
            litWithViz.setOverscanOf(textRgb);
            runRowsParallel([&](int y)
            {
                const size_t end = (size_t)(y + 1) * (size_t)textRgb.w;
                for (size_t i = (size_t)y * (size_t)textRgb.w; i < end; ++i)
                {
                    litWithViz.r[i] = textRgb.r[i] + vizRgb.r[i] * 0.25f;
                    litWithViz.g[i] = textRgb.g[i] + vizRgb.g[i] * 0.25f;
                    litWithViz.b[i] = textRgb.b[i] + vizRgb.b[i] * 0.25f;
                }
            }, textRgb.h, numThreads);
            lightSource = &litWithViz;
        }
        // Overscanned layers are up to three times the frame: their glow and
        // bloom are blurred at half size when the blur is wide enough (12
        // pixels) to lose nothing by it.
        const float narrowest = juce::jmin(needGlow ? glowRadius : 1.0f, needBloom ? bloomRadius * 0.7f : 1.0f);
        const int overscanDown = overscan > 0 && narrowest * 3.0f * (float)width >= 12.0f ? 2 : 1;
        if ((preview && blurDown > 1) || overscanDown > 1)
        {
            // Cheap preview: blur a downsampled copy, then bilinear-upsample
            // when sampled. Radii are normalized UV distances, not pixels, so
            // downsampling must not divide them a second time.
            FloatRgb smallTextRgb;
            downsampleBox(*lightSource, smallTextRgb, juce::jmax(preview ? blurDown : 1, overscanDown), numThreads);
            if (needGlow)  computeGlowFloat(smallTextRgb, glowRgb, glowRadius, numThreads);
            if (needBloom) computeBloomFloat(smallTextRgb, bloomRgb, bloomRadius, numThreads);
        }
        else
        {
            if (needGlow)  computeGlowFloat(*lightSource, glowRgb, glowRadius, numThreads);
            if (needBloom) computeBloomFloat(*lightSource, bloomRgb, bloomRadius, numThreads);
        }
    }

    // Living Letters glow: a round Gaussian halo of the vines alone, densely
    // sampled (sparse taps stamped star-shaped ghosts around vine tips) and
    // with a fixed reach (a bass-swollen reach made the tips pulse into
    // blobs). Mids brighten it, like the lyric glow.
    if (vineRgb.w > 0 && !materialOnly)
    {
        const float reach = 0.004f + 0.014f * (1.0f - std::exp(-params.glow));
        separableBlur(vineRgb, vineGlowRgb, reach, reach * (float)width / (float)height,
                      [](float x) { return std::exp(-0.5f * (x * 2.5f) * (x * 2.5f)); }, numThreads);
        vineGlowMul = juce::jmin(4.0f, params.glow * 5.0f) * (0.75f + 0.5f * specMid * params.sensitivity);
    }

    // Visualizations part around the words: a soft margin of the lyric keeps
    // a scope trace from reading as a strikethrough.
    if ((vizRgb.w > 0 || overlayRgb.w > 0) && textRgb.w > 0)
    {
        FloatRgb small;
        downsampleBox(textRgb, small, juce::jmax(1, height / 180), numThreads);
        computeGlowFloat(small, vizKeepOut, 0.0045f, numThreads);
    }
}

// --- Stage 4: Watercolor and Cut-Paper -----------------------------------------

void LookFrame::buildMaterials()
{
    // Materials take part in the letter effects too: Watercolor soaks into
    // the drawn letters, Cut-Paper cuts them out, and both lay the audio
    // visualizations (beneath) and Living Letters vines (above) in their own
    // medium. Layers are coverage-RGB at output size, like the text layer.
    const auto& effects = params.effects;
    if (effects.inkAmount <= 0.0f && effects.cutAmount <= 0.0f) return;

    // With Cut-Paper on, Watercolor paints the staged words onto the paper
    // sheet, so each cutout sits on a wet stain of itself.
    auto inkLayout = params;
    if (effects.cutAmount > 0.0f) inkLayout.effects.layoutPose = 1.0f;
    const bool inkPosed = (posedText || effects.cutAmount > 0.0f) && posedLayout;
    if (effects.inkAmount > 0.0f)
    {
        // The paint follows the lyric as the CRT layer draws it: letter
        // effects and the posed layout.
        std::optional<juce::Image> styledMask;
        if (LetterStyle::reshapes(params, context) || inkPosed)
        {
            const int referenceWidth = WatercolorFrame::referenceWidth(width, height);
            styledMask = juce::Image(juce::Image::ARGB, referenceWidth, 700, true, RenderKit::LayerImageType());
            juce::Graphics mg(*styledMask);
            mg.fillAll(juce::Colours::black);
            if (inkPosed)
                LyricText::drawPosed(mg, referenceWidth, 700, text, inkLayout, *posedLayout, 1.0f, *letterFrame,
                                     nullptr, nullptr, &*leavingFrame);
            else
                LyricText::drawStyled(mg, referenceWidth, 700, text, params, 1.0f, *letterFrame, nullptr);
        }
        // Posed, the leaving words already carry the previous cue away; a
        // centred stain of it would sit in the wrong place.
        auto inkContext = context;
        if (inkPosed) inkContext.previousText = {};
        ink = std::make_unique<WatercolorFrame>(text, params, inkContext, width, height,
                                                bass, treble, materialFontKey,
                                                styledMask ? &*styledMask : nullptr, mid);
    }
    if (effects.cutAmount > 0.0f)
        cutPaper = std::make_unique<CutPaperStageFrame>(*posedLayout, params, width, height, &*letterFrame,
                                                        &*leavingFrame, bass, treble, mid);

    const auto soften = [&](const FloatRgb& sharp, FloatRgb& soft, float radius)
    {
        FloatRgb small;
        downsampleBox(sharp, small, juce::jmax(1, height / 240), numThreads);
        computeGlowFloat(small, soft, radius, numThreads);
    };
    // The materials are seen through the tube's curvature too, which looks
    // past the frame's edges: their layers carry on there as the CRT's do
    // (see `overscan`), so a visualization that reaches an edge is not drawn
    // out sideways into flat lines.
    const bool curved = params.warp > 0.02f && effects.signalOverMaterials > 0.0f;
    const int pad = curved ? juce::roundToInt(0.5f * juce::jlimit(0.0f, 1.0f, params.warp) * (float)width) : 0;
    const int rows = curved ? juce::roundToInt(0.5f * juce::jlimit(0.0f, 1.0f, params.warp) * (float)height) : 0;
    // (`banded`: drawn in bands at once, for a `draw` that draws the same each time: see drawInBands.)
    const auto layer = [&](const std::function<void(juce::Graphics&)>& draw, FloatRgb& out, bool banded = false)
    {
        juce::Image image(juce::Image::ARGB, width + 2 * pad, height + 2 * rows, true, RenderKit::LayerImageType());
        const auto drawLayer = [&](juce::Graphics& lg)
        {
            lg.fillAll(juce::Colours::black);
            lg.setOrigin(pad, rows);
            draw(lg);
        };
        if (banded)
            drawInBands(image, drawLayer, numThreads);
        else
        {
            juce::Graphics lg(image);
            drawLayer(lg);
        }
        textImageToFloatRgb(image, out, 0, 0, numThreads);
        out.setOverscan(pad, rows);
    };
    if (visualize)
    {
        layer([&](juce::Graphics& lg)
        {
            AudioVisual::draw(lg, width, height, effects, *context.audio, 1.0f, t, AudioVisual::Layer::all,
                              (float)pad, (float)rows);
        }, materialUnder, true);
        if (ink) soften(materialUnder, materialUnderSoft, 0.004f + 0.006f * effects.inkBleed);
    }
    if (effects.livAmount > 0.0f)
    {
        // Vines grow from wherever each material places the letters.
        const float fontHeight = params.textSize * ((float)height / 700.0f);
        juce::Image scratch(juce::Image::ARGB, 1, 1, true, RenderKit::LayerImageType());
        juce::Graphics sg(scratch);
        if (ink)
        {
            std::vector<LetterStyle::LetterShape> shapes, leavingShapes;
            if (inkPosed)
                LyricText::drawPosed(sg, width, height, text, inkLayout, *posedLayout, 1.0f, *letterFrame, &shapes,
                                     nullptr, &*leavingFrame, &leavingShapes);
            else
                LyricText::drawStyled(sg, width, height, text, params, 1.0f, *letterFrame, &shapes);
            layer([&](juce::Graphics& lg)
            {
                LetterStyle::drawGrowth(lg, shapes, fontHeight, 1.0f, *letterFrame);
                LetterStyle::drawGrowth(lg, leavingShapes, fontHeight,
                                        juce::jlimit(0.0f, 1.0f, inkLayout.effects.layoutPose), *leavingFrame);
            }, inkOver);
            soften(inkOver, inkOverSoft, 0.003f + 0.004f * effects.inkBleed);
        }
        if (cutPaper)
        {
            auto posed = params;
            posed.effects.layoutPose = 1.0f;
            std::vector<LetterStyle::LetterShape> shapes, leavingShapes;
            LyricText::drawPosed(sg, width, height, text, posed, *posedLayout, 1.0f, *letterFrame, &shapes,
                                 nullptr, &*leavingFrame, &leavingShapes);
            layer([&](juce::Graphics& lg)
            {
                LetterStyle::drawGrowth(lg, shapes, fontHeight, 1.0f, *letterFrame);
                LetterStyle::drawGrowth(lg, leavingShapes, fontHeight, 1.0f, *leavingFrame);
            }, paperOver);
        }
    }
}

// --- Stage 5: per-frame shading constants --------------------------------------

void LookFrame::prepareShading()
{
    const auto& effects = params.effects;
    const float camAngle = params.cameraRotation * 3.14159265f / 180.0f;
    camCos = std::cos(camAngle);
    camSin = std::sin(camAngle);
    needCamRot = std::abs(params.cameraRotation) > 0.1f;
    needCamZoom = std::abs(params.cameraZoom - 1.0f) > 0.01f;

    palette.emplace(params.textHue, params.textSaturation, effects);
    {
        float span = 0.0f;
        for (size_t k = 0; k < 3; ++k) span += palette->foreground[k] - palette->background[k];
        splitSign = juce::jlimit(-1.0f, 1.0f, span / 0.3f);
    }
    const float prismAngle = juce::degreesToRadians(effects.prismAngle);
    prismX = std::cos(prismAngle) * effects.prismAmount * 0.045f;
    prismY = std::sin(prismAngle) * effects.prismAmount * 0.045f;
    echoOffset = effects.echoSpread * 0.12f;
    const float gradientAngle = juce::degreesToRadians(effects.gradientAngle);
    gradientX = std::cos(gradientAngle);
    gradientY = std::sin(gradientAngle);
    hwHsv2rgb(effects.gradientHue / 360.0f, 0.72f, 0.16f, backdropR1, backdropG1, backdropB1);
    hwHsv2rgb(std::fmod(effects.gradientHue + 55.0f, 360.0f) / 360.0f, 0.65f, 0.55f,
              backdropR2, backdropG2, backdropB2);
    // Paper tints for the gradient on light materials: the two gradient hues
    // at the paper's own brightness.
    const float paperValue = juce::jmax(palette->background[0], palette->background[1], palette->background[2]);
    lightPaper = paperValue > 0.5f;
    paperTint1 = materialColour(juce::Colour::fromHSV(effects.gradientHue / 360.0f, 0.42f, paperValue, 1.0f));
    paperTint2 = materialColour(juce::Colour::fromHSV(std::fmod(effects.gradientHue + 55.0f, 360.0f) / 360.0f,
                                                      0.38f, paperValue, 1.0f));
    exposureGain = std::exp2(effects.gradeExposure);
    needToneGrade = effects.gradeTint != 0.0f || effects.gradeVibrance != 0.0f || effects.gradeShadows != 0.0f
                 || effects.gradeMidtones != 0.0f || effects.gradeHighlights != 0.0f || effects.gradeFade > 0.0f
                 || effects.gradeShadowAmount > 0.0f || effects.gradeHighlightAmount > 0.0f
                 || (params.lut != nullptr && effects.gradeLutAmount > 0.0f);
    needGrade = effects.gradeExposure != 0.0f || effects.gradeContrast != 1.0f
             || effects.gradeSaturation != 1.0f || effects.gradeWarmth != 0.0f || needToneGrade;
    midtoneGamma = std::exp2(-effects.gradeMidtones);
    const auto chroma = [](float hue)
    {
        const auto colour = juce::Colour::fromHSV(hue / 360.0f, 1.0f, 1.0f, 1.0f);
        const float r = colour.getFloatRed(), g = colour.getFloatGreen(), b = colour.getFloatBlue();
        const float luma = r * 0.2126f + g * 0.7152f + b * 0.0722f;
        return std::array<float, 3> { r - luma, g - luma, b - luma };
    };
    shadowChroma = chroma(effects.gradeShadowHue);
    highlightChroma = chroma(effects.gradeHighlightHue);
    letterboxPixels = juce::roundToInt(effects.letterboxAmount * height);

    const float shakeAmt = params.shake * specBass * params.sensitivity * 0.006f;
    sinShake = std::sin(t * 47.0f) * shakeAmt;
    cosShake = std::cos(t * 31.0f) * shakeAmt;
    chromaticOffset = params.chromatic * 0.008f * (1.0f + specBass * params.sensitivity * 0.5f);
    scanPow = 1.8f - params.scanlines * 1.5f;
    noiseMix = params.noise * 0.5f;
    noiseCell = preview ? juce::jmax(1.0f, 1.0f / quality) : 1.0f;
    bassMul = 1.0f + specBass * params.sensitivity * 0.2f;
    finalMul = params.opacity * params.textBrightness * 1.25f;
    needChromatic = params.chromatic > 0.005f || effects.prismAmount > 0.001f;
    needScanlines = params.scanlines > 0.005f;
    needNoise = params.noise > 0.005f;
    needStatic = params.crtStatic > 0.01f;

    // Noise, static and grain are a fresh random field every 1/30 s: the
    // lattice jumps to a hashed offset per frame instead of sliding in one
    // direction. Seeded by time, so seeking and export repeat exactly.
    const int noiseFrame = (int)std::floor(juce::jmax(0.0f, t) * 30.0f);
    const auto jump = [noiseFrame](int salt) { return MaterialMath::hash(noiseFrame, salt) * 997.0f; };
    for (int i = 0; i < 4; ++i) noiseJump[i] = jump(1 + i);
    for (int i = 0; i < 4; ++i) staticJump[i] = jump(5 + i);
    grainJump[0] = jump(9); grainJump[1] = jump(10);
    signal = (ink || cutPaper) ? effects.signalOverMaterials : 0.0f;
    // The texture is added to the materials' share of the frame only: the
    // CRT share already carries its own. At full strength over a barely
    // present material (Blend at 98% out of a paper look) it doubled the
    // CRT's scanlines and noise, then vanished at 100%.
    signalTexture = signal * (1.0f - (ink ? 1.0f - effects.inkAmount : 1.0f) * (cutPaper ? 1.0f - effects.cutAmount : 1.0f));

    const float warmR = 1.0f, warmG = 0.87f, warmB = 0.68f;
    const float coolR = 0.68f, coolG = 0.85f, coolB = 1.0f;
    tR = warmR + (coolR - warmR) * params.colorTint;
    tG = warmG + (coolG - warmG) * params.colorTint;
    tB = warmB + (coolB - warmB) * params.colorTint;
    if (params.lightLeak > 0.001f)
        hwHsv2rgb(params.lightLeakHue / 360.0f, 0.8f, 1.0f, leakR, leakG, leakB);
    // Background Rotation/Scale transform the backdrop layers (shadow and
    // light leak) about the frame centre, in square (aspect-true) space.
    const float bgAngle = juce::degreesToRadians(params.bgRotation);
    bgCos = std::cos(bgAngle); bgSin = std::sin(bgAngle);
    bgInvScale = 1.0f / juce::jmax(0.05f, params.bgScale);
    frameAspect = (float)width / (float)height;
    bgTransform = (std::abs(params.bgRotation) > 0.01f && std::abs(params.bgRotation - 360.0f) > 0.01f)
               || std::abs(params.bgScale - 1.0f) > 0.001f;
    leakSpread = 1.0f + params.bgBlur * 0.8f;
    leakPeak = 1.0f / std::sqrt(leakSpread);

    // Transparent background keys out the background as it finally appears:
    // the palette background through the grade (the vignette leaves it as
    // it is). Everything else is measured against it in shade().
    transparency = context.opaque ? 0.0f : juce::jlimit(0.0f, 1.0f, effects.bgTransparent);
    if (transparency > 0.0f)
    {
        keyColour = { palette->background[0], palette->background[1], palette->background[2] };
        finish(keyColour, width / 2, height / 2);
        keyColour.r = juce::jlimit(0.0f, 1.0f, keyColour.r);
        keyColour.g = juce::jlimit(0.0f, 1.0f, keyColour.g);
        keyColour.b = juce::jlimit(0.0f, 1.0f, keyColour.b);
        Rgb ink { palette->foreground[0], palette->foreground[1], palette->foreground[2] };
        finish(ink, width / 2, height / 2);
        inkAxis = { juce::jlimit(0.0f, 1.0f, ink.r) - keyColour.r, juce::jlimit(0.0f, 1.0f, ink.g) - keyColour.g,
                    juce::jlimit(0.0f, 1.0f, ink.b) - keyColour.b };
        const float length = inkAxis.r * inkAxis.r + inkAxis.g * inkAxis.g + inkAxis.b * inkAxis.b;
        inkAxisScale = length > 1.0e-4f ? 1.0f / length : 0.0f;
    }
}

void LookFrame::backgroundSpace(float inU, float inV, float& outU, float& outV) const
{
    if (!bgTransform) { outU = inU; outV = inV; return; }
    const float x = (inU - 0.5f) * frameAspect, y = inV - 0.5f;
    outU = 0.5f + (x * bgCos + y * bgSin) * bgInvScale / frameAspect;
    outV = 0.5f + (-x * bgSin + y * bgCos) * bgInvScale;
}

// Light leak brightness at a backdrop point: a large glow from the top-right
// corner and a smaller one from the bottom-left. Background Blur widens and
// softens both.
float LookFrame::lightLeakMask(float lu, float lv) const
{
    const float dx = lu - 1.0f, dy = lv - 0.0f;
    const float dist = std::sqrt(dx * dx + dy * dy) / leakSpread;
    float mask = 1.0f - std::clamp(dist * 1.5f, 0.0f, 1.0f);
    mask *= mask;
    const float dx2 = lu - 0.0f, dy2 = lv - 1.0f;
    const float dist2 = std::sqrt(dx2 * dx2 + dy2 * dy2) / leakSpread;
    float mask2 = 1.0f - std::clamp(dist2 * 2.0f, 0.0f, 1.0f);
    mask2 *= mask2 * 0.5f;
    return mask + mask2;
}

// --- Stage 6: shading ----------------------------------------------------------

// The CRT surface at a camera-space point, as light coverage (0 background,
// 1 foreground): shadow, lyric, visualizations, echoes, scanlines, glow,
// bloom, vines, noise, static, backdrop, tint, light leak and grain.
void LookFrame::sampleSplit(const FloatRgb& layer, float u, float v, float& r, float& g, float& b) const
{
    if (!needChromatic)
    {
        layer.sampleBilinear(u, v, r, g, b);
        return;
    }
    layer.sampleBilinearR(u + chromaticOffset + prismX, v + prismY, r);
    layer.sampleBilinearG(u, v, g);
    layer.sampleBilinearB(u - chromaticOffset - prismX, v - prismY, b);
    if (splitSign < 0.999f)
    {
        // Coverage maps channel by channel onto the palette, so on a
        // background lighter than the lyric a red fringe would come out
        // cyan and a blue one yellow. Mirror the split's colour around
        // its brightness so the fringes keep the hues they have on dark.
        float cr, cb;
        layer.sampleBilinearR(u, v, cr);
        layer.sampleBilinearB(u, v, cb);
        const float dr = r - cr, db = b - cb, mean = (dr + db) / 3.0f;
        r = cr + mean + (dr - mean) * splitSign;
        g += mean + (0.0f - mean) * splitSign;
        b = cb + mean + (db - mean) * splitSign;
    }
}

Rgb LookFrame::shadeCrt(float u, float v, int px, int py) const
{
    const auto& effects = params.effects;
    Rgb c;
    float warpedU, warpedV;
    hwCrtWarp(u, v, params.warp, warpedU, warpedV);
    // Pixels beyond the curved tube run the same path as the rest (clamped
    // sampling finds no text there), so the background stays one consistent
    // colour around the warp.

    // Shadow first (behind the lyric).
    if (needShadow)
    {
        float su, sv;
        backgroundSpace(warpedU, warpedV, su, sv);
        shadowRgb.sampleBilinear(su, sv, c.r, c.g, c.b);
    }

    // The lyric, added on top of the shadow.
    float tr, tg, tb;
    sampleSplit(textRgb, warpedU, warpedV, tr, tg, tb);
    c.r += tr;
    c.g += tg;
    c.b += tb;
    if (vizRgb.w > 0)
    {
        float vr, vg, vb;
        sampleSplit(vizRgb, warpedU, warpedV, vr, vg, vb);
        float keep = 1.0f;
        if (vizKeepOut.w > 0)
        {
            float kr, kg, kb;
            vizKeepOut.sampleBilinear(warpedU, warpedV, kr, kg, kb);
            const float near = juce::jmax(kr, kg, kb) / juce::jmax(0.1f, params.textBrightness);
            keep = 1.0f - 0.9f * juce::jlimit(0.0f, 1.0f, near * 3.0f);
        }
        c.r += vr * keep;
        c.g += vg * keep;
        c.b += vb * keep;
    }

    // Spatial echoes need no previous-frame state, so seeking and offline
    // rendering always produce the same layered result.
    float echoR = 0.0f, echoG = 0.0f, echoB = 0.0f;
    if (effects.echoAmount > 0.001f)
    {
        float first, second;
        textRgb.sampleBilinearG(warpedU - echoOffset, warpedV - echoOffset * 0.22f, first);
        textRgb.sampleBilinearG(warpedU + echoOffset * 0.72f, warpedV + echoOffset * 0.16f, second);
        const float amount = effects.echoAmount * params.opacity * params.textBrightness;
        echoR = (first * 0.30f + second * 0.85f) * amount;
        echoG = (first * 0.65f + second * 0.25f) * amount;
        echoB = (first * 0.95f + second * 0.70f) * amount;
    }

    float scanMix = 1.0f;
    if (needScanlines)
    {
        float scanline = std::sin(warpedV * (float)height * 1.5f) * 0.5f + 0.5f;
        scanline = std::pow(scanline, scanPow);
        scanMix = 1.0f - params.scanlines + params.scanlines * scanline;
        c.r *= scanMix;
        c.g *= scanMix;
        c.b *= scanMix;
        const float flicker = std::sin(t * 120.0f + warpedV * 200.0f) * 0.004f * params.scanlines;
        c.r += flicker;
        c.g += flicker;
        c.b += flicker;
    }

    if (needGlow)
    {
        float gr, gg, gb;
        glowRgb.sampleBilinear(warpedU, warpedV, gr, gg, gb);
        c.r += gr * glowMul;
        c.g += gg * glowMul;
        c.b += gb * glowMul;
    }

    if (needBloom)
    {
        float br, bg, bb;
        bloomRgb.sampleBilinear(warpedU, warpedV, br, bg, bb);
        c.r += br * bloomMul;
        c.g += bg * bloomMul;
        c.b += bb * bloomMul;
    }

    if (vineGlowRgb.w > 0)
    {
        float gr, gg, gb;
        vineGlowRgb.sampleBilinear(warpedU, warpedV, gr, gg, gb);
        c.r += gr * vineGlowMul;
        c.g += gg * vineGlowMul;
        c.b += gb * vineGlowMul;
    }

    if (growthRgb.w > 0)
    {
        // Unlit artwork (vines, paper scraps) sits on top of the lyric light,
        // so a strong glow never hides it.
        float vr, vg, vb;
        growthRgb.sampleBilinear(warpedU, warpedV, vr, vg, vb);
        const float cover = juce::jlimit(0.0f, 1.0f, juce::jmax(vr, vg, vb) * 1.4f);
        c.r = c.r * (1.0f - cover) + vr;
        c.g = c.g * (1.0f - cover) + vg;
        c.b = c.b * (1.0f - cover) + vb;
    }

    if (needNoise)
    {
        const float n1 = hwNoise2dQ(warpedU * (float)width * 0.5f + noiseJump[0],
                                    warpedV * (float)height * 0.5f + noiseJump[1], noiseCell);
        const float n2 = hwNoise2dQ(warpedU * (float)width + noiseJump[2],
                                    warpedV * (float)height + noiseJump[3], noiseCell);
        const float noiseVal = (n1 + n2 * 0.5f) * 0.33f;
        c.r = c.r * (1.0f - noiseMix) + noiseVal * noiseMix;
        c.g = c.g * (1.0f - noiseMix) + noiseVal * noiseMix;
        c.b = c.b * (1.0f - noiseMix) + noiseVal * noiseMix;
    }

    // Static is applied after the look's brightness (below), so its amount
    // and level are absolute. Text still keeps it off the letters: measure
    // the text here, at full strength.
    const float staticTextMask = c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b);

    const float vigU = warpedU - 0.5f;
    const float vigV = warpedV - 0.5f;
    float vignette = 1.0f - std::sqrt(vigU * vigU + vigV * vigV) * 1.3f;
    vignette = std::clamp(vignette, 0.0f, 1.0f);
    vignette *= vignette;
    c.r *= vignette;
    c.g *= vignette;
    c.b *= vignette;

    c.r *= bassMul;
    c.g *= bassMul;
    c.b *= bassMul;

    c.r *= finalMul;
    c.g *= finalMul;
    c.b *= finalMul;

    // On-screen visualizations: fixed to the frame (no camera or tube
    // falloff, so meters at the edges stay bright), parting around the words
    // like the tube's traces. They are on the same screen, though: curved
    // with the tube, and under its scanlines and noise (static, below, covers
    // them as it does the rest).
    if (overlayRgb.w > 0)
    {
        const float fu = (float)px / (float)juce::jmax(1, width - 1), fv = (float)py / (float)juce::jmax(1, height - 1);
        float ou, ov;
        hwCrtWarp(fu, fv, params.warp, ou, ov);
        float orr, og, ob;
        sampleSplit(overlayRgb, ou, ov, orr, og, ob);
        float keep = scanMix * (needNoise ? 1.0f - noiseMix : 1.0f);
        if (vizKeepOut.w > 0)
        {
            float kr, kg, kb;
            vizKeepOut.sampleBilinear(warpedU, warpedV, kr, kg, kb);
            const float near = juce::jmax(kr, kg, kb) / juce::jmax(0.1f, params.textBrightness);
            keep *= 1.0f - 0.9f * juce::jlimit(0.0f, 1.0f, near * 3.0f);
        }
        c.r += orr * keep;
        c.g += og * keep;
        c.b += ob * keep;
    }

    c.r += echoR;
    c.g += echoG;
    c.b += echoB;

    if (needStatic)
    {
        const float csn1 = hwNoise2dQ(warpedU * (float)width * 0.3f + staticJump[0],
                                      warpedV * (float)height * 0.3f + staticJump[1], noiseCell);
        const float csn2 = hwNoise2dQ(warpedU * (float)width * 0.7f + staticJump[2],
                                      warpedV * (float)height * 0.7f + staticJump[3], noiseCell);
        const float staticColor = (csn1 + csn2 * 0.5f) * 0.5f * params.staticBrightness;
        // Text is rasterised at Text Brightness; count full-strength letters
        // as 1 so static stays off them at any brightness.
        const float textCoverage = juce::jlimit(0.0f, 1.0f,
            staticTextMask / juce::jmax(0.1f, params.textBrightness));
        const float staticMix = params.crtStatic * (1.0f - textCoverage * 0.8f);
        c.r = c.r * (1.0f - staticMix) + staticColor * staticMix;
        c.g = c.g * (1.0f - staticMix) + staticColor * staticMix;
        c.b = c.b * (1.0f - staticMix) + staticColor * staticMix;
    }

    if (effects.gradientAmount > 0.001f)
    {
        const float blend = juce::jlimit(0.0f, 1.0f,
            (warpedU - 0.5f) * gradientX + (warpedV - 0.5f) * gradientY + 0.5f);
        const float coverage = (1.0f - juce::jlimit(0.0f, 1.0f,
            juce::jmax(c.r, juce::jmax(c.g, c.b)))) * effects.gradientAmount;
        c.r += (backdropR1 + (backdropR2 - backdropR1) * blend) * coverage;
        c.g += (backdropG1 + (backdropG2 - backdropG1) * blend) * coverage;
        c.b += (backdropB1 + (backdropB2 - backdropB1) * blend) * coverage;
    }

    // Scene tint: blend toward a warm or cool tint.
    if (params.colorTint > 0.001f)
    {
        const float luma = c.r * 0.299f + c.g * 0.587f + c.b * 0.114f;
        const float tintAmt = params.colorTint * 0.3f;
        c.r = c.r * (1.0f - tintAmt) + luma * tR * tintAmt;
        c.g = c.g * (1.0f - tintAmt) + luma * tG * tintAmt;
        c.b = c.b * (1.0f - tintAmt) + luma * tB * tintAmt;
    }

    // Light leak: the Background controls move it with the backdrop.
    if (params.lightLeak > 0.001f)
    {
        float lu, lv;
        backgroundSpace(warpedU, warpedV, lu, lv);
        const float totalLeak = lightLeakMask(lu, lv) * params.lightLeak * leakPeak;
        c.r += leakR * totalLeak;
        c.g += leakG * totalLeak;
        c.b += leakB * totalLeak;
    }

    if (params.filmGrain > 0.001f)
    {
        const float grain = (hwNoise2dQ((float)px * 0.5f + grainJump[0], (float)py * 0.5f + grainJump[1], noiseCell) - 0.5f)
                          * params.filmGrain * 0.4f;
        c.r += grain;
        c.g += grain;
        c.b += grain;
    }
    return c;
}

// The materials at a point, blended over `crt` (the CRT colour there).
// `paperBase` receives the bare paper colour at that point.
MaterialColour LookFrame::materialAt(float mu, float mv, float pu, float pv, MaterialColour crt,
                                     MaterialColour& paperBase) const
{
    const auto& effects = params.effects;
    MaterialLayers inkLayers, paperLayers;
    const auto sampleInto = [](const FloatRgb& layer, float lu, float lv, std::array<float, 3>& out)
    {
        if (layer.w > 0) layer.sampleBilinear(lu, lv, out[0], out[1], out[2]);
    };
    if (ink)
    {
        inkLayers.hasUnder = materialUnder.w > 0;
        inkLayers.hasOver = inkOver.w > 0;
        sampleInto(materialUnder, mu, mv, inkLayers.under);
        sampleInto(materialUnderSoft, mu, mv, inkLayers.underSoft);
        sampleInto(inkOver, mu, mv, inkLayers.over);
        sampleInto(inkOverSoft, mu, mv, inkLayers.overSoft);
    }
    if (cutPaper)
    {
        const auto offset = cutPaper->shadowOffset();
        paperLayers.hasUnder = materialUnder.w > 0;
        paperLayers.hasOver = paperOver.w > 0;
        sampleInto(materialUnder, mu, mv, paperLayers.under);
        sampleInto(materialUnder, mu - offset.x, mv - offset.y, paperLayers.underShadow);
        sampleInto(paperOver, mu, mv, paperLayers.over);
        sampleInto(paperOver, mu - offset.x, mv - offset.y, paperLayers.overShadow);
    }

    // The bare paper: Atmosphere > Gradient colours it (a tinted sheet on
    // light paper, a glowing backdrop on dark paper) and the lyric shadow
    // falls on it.
    const auto& pal = *palette;
    MaterialColour paper = pal.background;
    bool tinted = false;
    if (effects.gradientAmount > 0.001f)
    {
        const float blend = juce::jlimit(0.0f, 1.0f, (mu - 0.5f) * gradientX + (mv - 0.5f) * gradientY + 0.5f);
        if (lightPaper)
            paper = mixMaterial(pal.background, mixMaterial(paperTint1, paperTint2, blend), effects.gradientAmount);
        else
            paper = { pal.background[0] + (backdropR1 + (backdropR2 - backdropR1) * blend) * effects.gradientAmount,
                      pal.background[1] + (backdropG1 + (backdropG2 - backdropG1) * blend) * effects.gradientAmount,
                      pal.background[2] + (backdropB1 + (backdropB2 - backdropB1) * blend) * effects.gradientAmount };
        tinted = true;
    }
    if (needShadow && shadowRgb.w > 0)
    {
        float sr, sg, sb, su, sv;
        backgroundSpace(mu, mv, su, sv);
        shadowRgb.sampleBilinear(su, sv, sr, sg, sb);
        const float shadeAmount = juce::jlimit(0.0f, 1.0f, juce::jmax(sr, sg, sb) * 1.3f);
        if (shadeAmount > 0.002f)
        {
            paper = mixMaterial(paper, pal.foreground, shadeAmount * 0.55f);
            tinted = true;
        }
    }
    if (tinted)
    {
        inkLayers.paper = paperLayers.paper = paper;
        inkLayers.hasPaper = paperLayers.hasPaper = true;
    }
    paperBase = paper;

    MaterialColour inkColour {};
    if (ink)
    {
        inkColour = ink->sample(mu, mv, pu, pv, inkLayers.any() ? &inkLayers : nullptr);
        crt = mixMaterial(crt, inkColour, effects.inkAmount);
    }
    if (cutPaper)
    {
        // Watercolor paints onto the paper sheet, under the cutouts.
        MaterialColour page {};
        if (ink)
            page = mixMaterial(cutPaper->sheet(pu, pv, &paperLayers), inkColour, effects.inkAmount);
        const auto paperColour = cutPaper->sample(mu, mv, pu, pv,
            paperLayers.any() ? &paperLayers : nullptr, ink ? &page : nullptr);
        crt = mixMaterial(crt, paperColour, effects.cutAmount);
    }
    return crt;
}

// The tube's signal over the material colours, in palette terms: scanlines
// and noise pull toward the background; static stays off the letters, as it
// does on the CRT. Beyond the curved tube the materials simply continue (as
// the CRT surface does), so there is no tube outline, also not while Blend
// moves from a paper look to a curved one.
void LookFrame::applyTubeSignal(Rgb& c, float tubeU, float tubeV, const MaterialColour& paperBase) const
{
    const auto& pal = *palette;
    const auto towards = [&](const MaterialColour& target, float amount)
    {
        c.r += (target[0] - c.r) * amount;
        c.g += (target[1] - c.g) * amount;
        c.b += (target[2] - c.b) * amount;
    };
    if (needScanlines)
    {
        float scanline = std::sin(tubeV * (float)height * 1.5f) * 0.5f + 0.5f;
        scanline = std::pow(scanline, scanPow);
        const float scanMix = 1.0f - params.scanlines + params.scanlines * scanline;
        towards(pal.background, (1.0f - scanMix) * signalTexture);
    }
    if (needNoise)
    {
        const float n1 = hwNoise2dQ(tubeU * (float)width * 0.5f + noiseJump[0],
                                    tubeV * (float)height * 0.5f + noiseJump[1], noiseCell);
        const float n2 = hwNoise2dQ(tubeU * (float)width + noiseJump[2],
                                    tubeV * (float)height + noiseJump[3], noiseCell);
        const float noiseVal = (n1 + n2 * 0.5f) * 0.33f;
        towards(pal.mapCoverage(noiseVal, noiseVal, noiseVal), noiseMix * signalTexture);
    }
    if (needStatic)
    {
        const float csn1 = hwNoise2dQ(tubeU * (float)width * 0.3f + staticJump[0],
                                      tubeV * (float)height * 0.3f + staticJump[1], noiseCell);
        const float csn2 = hwNoise2dQ(tubeU * (float)width * 0.7f + staticJump[2],
                                      tubeV * (float)height * 0.7f + staticJump[3], noiseCell);
        const float staticColor = (csn1 + csn2 * 0.5f) * 0.5f * params.staticBrightness;
        const auto luma = [](float r, float g, float b) { return r * 0.2126f + g * 0.7152f + b * 0.0722f; };
        const float span = juce::jmax(0.1f, std::abs(luma(pal.foreground[0], pal.foreground[1], pal.foreground[2])
                                                     - luma(paperBase[0], paperBase[1], paperBase[2])));
        const float letter = juce::jlimit(0.0f, 1.0f, std::abs(luma(c.r, c.g, c.b)
                                                             - luma(paperBase[0], paperBase[1], paperBase[2])) / span);
        towards(pal.mapCoverage(staticColor, staticColor, staticColor),
                params.crtStatic * signalTexture * (1.0f - letter * 0.8f));
    }
}

// Scene & light over the materials, in palette terms like the CRT layer:
// light leak and film grain push toward the foreground; scene tint shifts
// the colours. `weight` is how much of the frame the materials make up.
void LookFrame::applySceneToMaterials(Rgb& c, float tubeU, float tubeV, int px, int py, float weight) const
{
    const auto& pal = *palette;
    const float spanR = pal.foreground[0] - pal.background[0];
    const float spanG = pal.foreground[1] - pal.background[1];
    const float spanB = pal.foreground[2] - pal.background[2];
    if (params.lightLeak > 0.001f)
    {
        float lu, lv;
        backgroundSpace(tubeU, tubeV, lu, lv);
        const float leak = lightLeakMask(lu, lv) * params.lightLeak * leakPeak * weight;
        c.r += spanR * leakR * leak; c.g += spanG * leakG * leak; c.b += spanB * leakB * leak;
    }
    if (params.filmGrain > 0.001f)
    {
        const float grain = (hwNoise2dQ((float)px * 0.5f + grainJump[0], (float)py * 0.5f + grainJump[1], noiseCell) - 0.5f)
                          * params.filmGrain * 0.4f * weight;
        c.r += spanR * grain; c.g += spanG * grain; c.b += spanB * grain;
    }
    if (params.colorTint > 0.001f)
    {
        const float luma = c.r * 0.299f + c.g * 0.587f + c.b * 0.114f;
        const float tintAmt = params.colorTint * 0.3f * weight;
        c.r = c.r * (1.0f - tintAmt) + luma * tR * tintAmt;
        c.g = c.g * (1.0f - tintAmt) + luma * tG * tintAmt;
        c.b = c.b * (1.0f - tintAmt) + luma * tB * tintAmt;
    }
}

// Framing and grade, for every look: Atmosphere > Vignette, then Colour grade.
void LookFrame::finish(Rgb& c, int px, int py) const
{
    const auto& effects = params.effects;
    const auto& pal = *palette;
    if (effects.vignetteAmount > 0.001f)
    {
        const float x = (float)px / width - 0.5f;
        const float y = (float)py / height - 0.5f;
        const float edge = juce::jlimit(0.0f, 1.0f, (x * x + y * y) * 2.0f);
        const float shading = 1.0f - effects.vignetteAmount * edge * edge;
        c.r = pal.background[0] + (c.r - pal.background[0]) * shading;
        c.g = pal.background[1] + (c.g - pal.background[1]) * shading;
        c.b = pal.background[2] + (c.b - pal.background[2]) * shading;
    }

    if (needGrade)
    {
        c.r *= exposureGain * (1.0f + effects.gradeWarmth * 0.25f);
        c.g *= exposureGain;
        c.b *= exposureGain * (1.0f - effects.gradeWarmth * 0.25f);
        const float luma = c.r * 0.2126f + c.g * 0.7152f + c.b * 0.0722f;
        const auto grade = [&](float channel)
        {
            const float saturated = luma + (channel - luma) * effects.gradeSaturation;
            return (saturated - 0.18f) * effects.gradeContrast + 0.18f;
        };
        c.r = grade(c.r);
        c.g = grade(c.g);
        c.b = grade(c.b);
    }
    if (needToneGrade)
    {
        // White balance tint: green (negative) to magenta (positive).
        c.r *= 1.0f + effects.gradeTint * 0.1f;
        c.g *= 1.0f - effects.gradeTint * 0.2f;
        c.b *= 1.0f + effects.gradeTint * 0.1f;
        // Tone: shadows lift or crush, midtones bend, highlights scale.
        const auto tone = [&](float v)
        {
            v = juce::jmax(0.0f, v);
            const float dark = 1.0f - juce::jmin(1.0f, v);
            v = juce::jmax(0.0f, v + effects.gradeShadows * 0.25f * dark * dark);
            v = std::pow(v, midtoneGamma);
            v *= 1.0f + effects.gradeHighlights * 0.35f * juce::jmin(1.0f, v);
            return v;
        };
        c.r = tone(c.r);
        c.g = tone(c.g);
        c.b = tone(c.b);
        // Vibrance: more colour where there is little.
        if (effects.gradeVibrance != 0.0f)
        {
            const float luma = c.r * 0.2126f + c.g * 0.7152f + c.b * 0.0722f;
            const float saturation = juce::jmax(c.r, c.g, c.b) - juce::jmin(c.r, c.g, c.b);
            const float boost = 1.0f + effects.gradeVibrance * (1.0f - juce::jlimit(0.0f, 1.0f, saturation * 1.5f));
            c.r = luma + (c.r - luma) * boost;
            c.g = luma + (c.g - luma) * boost;
            c.b = luma + (c.b - luma) * boost;
        }
        // Split toning: colour without brightness, weighted by tone.
        if (effects.gradeShadowAmount > 0.0f || effects.gradeHighlightAmount > 0.0f)
        {
            const float luma = juce::jlimit(0.0f, 1.0f, c.r * 0.2126f + c.g * 0.7152f + c.b * 0.0722f);
            const float pivot = juce::jlimit(0.1f, 0.9f, 0.5f + effects.gradeBalance * 0.35f);
            const float shadowWeight = (1.0f - juce::jlimit(0.0f, 1.0f, luma / pivot)) * effects.gradeShadowAmount * 0.45f;
            const float highlightWeight = juce::jlimit(0.0f, 1.0f, (luma - pivot) / (1.0f - pivot)) * effects.gradeHighlightAmount * 0.45f;
            c.r += shadowChroma[0] * shadowWeight + highlightChroma[0] * highlightWeight;
            c.g += shadowChroma[1] * shadowWeight + highlightChroma[1] * highlightWeight;
            c.b += shadowChroma[2] * shadowWeight + highlightChroma[2] * highlightWeight;
        }
        // Fade: raised blacks, softer whites.
        if (effects.gradeFade > 0.0f)
        {
            const float keep = 1.0f - effects.gradeFade * 0.22f, lift = effects.gradeFade * 0.12f;
            c.r = c.r * keep + lift;
            c.g = c.g * keep + lift;
            c.b = c.b * keep + lift;
        }
        // The project's .cube LUT, last.
        if (params.lut != nullptr && effects.gradeLutAmount > 0.0f)
        {
            const auto mapped = params.lut->apply(juce::jlimit(0.0f, 1.0f, c.r), juce::jlimit(0.0f, 1.0f, c.g),
                                                  juce::jlimit(0.0f, 1.0f, c.b));
            const float amount = juce::jlimit(0.0f, 1.0f, effects.gradeLutAmount);
            c.r += (mapped[0] - c.r) * amount;
            c.g += (mapped[1] - c.g) * amount;
            c.b += (mapped[2] - c.b) * amount;
        }
    }
}

// Transparent background: the finished colour, un-composited from the key
// (background) colour, premultiplied as JUCE images are: c - key * (1 - alpha).
// Any alpha at least the least one that reproduces the colour over the key
// (a pixel's distance from the key, per channel, relative to how far that
// channel could go: towards 1 above the key, 0 below) keeps the frame exactly
// as designed when laid back over the background colour. So the bare
// background vanishes, and glow, bloom, shadow, noise, grain, backdrop, light
// leak, paper and visualizations keep their share. Alpha is also at least how
// far the pixel has come along the palette, from background to foreground:
// the lyric at full strength is solid in its own colour (a grey lyric stays
// solid grey, not see-through white), and its glow and shadow are the
// foreground colour at their strength.
juce::PixelARGB LookFrame::keyed(const Rgb& colour) const
{
    const float c[3] { juce::jlimit(0.0f, 1.0f, colour.r), juce::jlimit(0.0f, 1.0f, colour.g),
                       juce::jlimit(0.0f, 1.0f, colour.b) };
    const float key[3] { keyColour.r, keyColour.g, keyColour.b };
    float alpha = 0.0f;
    for (int k = 0; k < 3; ++k)
    {
        const float d = c[k] - key[k];
        const float room = d > 0.0f ? 1.0f - key[k] : key[k];
        if (room > 1.0e-4f) alpha = juce::jmax(alpha, std::abs(d) / room);
        else if (std::abs(d) > 1.0e-4f) alpha = 1.0f;
    }
    const float along = ((c[0] - key[0]) * inkAxis.r + (c[1] - key[1]) * inkAxis.g + (c[2] - key[2]) * inkAxis.b)
                      * inkAxisScale;
    alpha = juce::jmax(alpha, juce::jlimit(0.0f, 1.0f, along));
    // Rounding in the grade leaves the plain background a hair off the key:
    // that must not become a faint veil over the whole frame.
    constexpr float floor = 0.5f / 255.0f;
    alpha = juce::jlimit(0.0f, 1.0f, (alpha - floor) / (1.0f - floor));
    // Partly transparent (Blend between an opaque and a transparent snapshot).
    alpha = 1.0f - transparency * (1.0f - alpha);
    juce::PixelARGB pixel;
    const auto channel = [&](int k)
    {
        const float premultiplied = juce::jlimit(0.0f, alpha, c[k] - key[k] * (1.0f - alpha));
        return (uint8_t)juce::roundToInt(premultiplied * 255.0f);
    };
    const auto a = (uint8_t)juce::roundToInt(alpha * 255.0f);
    pixel.setARGB(a, juce::jmin(a, channel(0)), juce::jmin(a, channel(1)), juce::jmin(a, channel(2)));
    return pixel;
}

juce::Image LookFrame::shade() const
{
    const auto& effects = params.effects;
    const auto& pal = *palette;
    juce::Image outputImg(juce::Image::ARGB, width, height, false, RenderKit::LayerImageType()); // (Every pixel is written below.)
    juce::Image::BitmapData outBitmap(outputImg, juce::Image::BitmapData::writeOnly);
    const auto letterboxPixel = pal.backgroundColour().getPixelARGB();
    const float materialWeight = juce::jmax(ink ? effects.inkAmount : 0.0f, cutPaper ? effects.cutAmount : 0.0f);
    // CRT texture > RGB split reaches the materials too. It is applied after
    // them, as a sideways shift of the material colours along the row (the
    // red channel from one side, blue from the other), so the materials are
    // sampled once per pixel rather than three times. The CRT surface keeps
    // its own split, which it applies to the lyric light.
    const bool materials = ink != nullptr || cutPaper != nullptr;
    const bool materialSplit = materials && params.chromatic > 0.005f;
    // The share of the CRT colour left after the materials are laid over it
    // (each material mixes linearly over what is below).
    const float crtShare = (ink ? 1.0f - effects.inkAmount : 1.0f) * (cutPaper ? 1.0f - effects.cutAmount : 1.0f);
    const float splitPixels = chromaticOffset * (float)width * (needCamZoom ? params.cameraZoom : 1.0f);

    struct Sample
    {
        Rgb crt;                  // CRT colour share left under the materials.
        Rgb material;             // The materials' contribution.
        MaterialColour paperBase {};
        float tubeU = 0.0f, tubeV = 0.0f;
    };

    const auto processRow = [&](int py)
    {
        auto* outRow = reinterpret_cast<juce::PixelARGB*>(outBitmap.getLinePointer(py));
        if (py < letterboxPixels || py >= height - letterboxPixels)
        {
            for (int px = 0; px < width; ++px)
                outRow[px] = letterboxPixel;
            return;
        }
        const float baseV = (float)py / (float)height + cosShake;
        // Pass 1: the CRT surface and the materials, for the whole row.
        static thread_local std::vector<Sample> row;
        row.resize((size_t)width);
        for (int px = 0; px < width; ++px)
        {
            // Camera: shake, zoom and rotation.
            float u = (float)px / (float)width + sinShake;
            float v = baseV;
            if (needCamZoom)
            {
                u = 0.5f + (u - 0.5f) / params.cameraZoom;
                v = 0.5f + (v - 0.5f) / params.cameraZoom;
            }
            if (needCamRot)
            {
                const float cu = u - 0.5f;
                const float cv = v - 0.5f;
                u = 0.5f + cu * camCos - cv * camSin;
                v = 0.5f + cu * camSin + cv * camCos;
            }

            // The CRT surface, from light coverage to palette colour.
            const Rgb light = materialOnly ? Rgb {} : shadeCrt(u, v, px, py);
            const auto base = pal.mapCoverage(light.r, light.g, light.b);
            auto& sample = row[(size_t)px];
            sample.crt = { base[0], base[1], base[2] };
            sample.material = {};
            sample.paperBase = pal.background;

            // Materials are pigment and paper on the shared background, not
            // more light added to the CRT. They keep the camera framing and
            // are seen through the tube's curvature (and signal below).
            float materialU = u, materialV = v;
            float paperU = (float)px / width, paperV = (float)py / height;
            float tubeU = u, tubeV = v;
            if (signal > 0.0f)
            {
                hwCrtWarp(u, v, params.warp, tubeU, tubeV);
                materialU += (tubeU - u) * signal;
                materialV += (tubeV - v) * signal;
                paperU += (tubeU - u) * signal;
                paperV += (tubeV - v) * signal;
            }
            sample.tubeU = tubeU;
            sample.tubeV = tubeV;
            if (materials)
            {
                const MaterialColour crt { sample.crt.r, sample.crt.g, sample.crt.b };
                const auto mixed = materialAt(materialU, materialV, paperU, paperV, crt, sample.paperBase);
                sample.crt = { crt[0] * crtShare, crt[1] * crtShare, crt[2] * crtShare };
                sample.material = { mixed[0] - sample.crt.r, mixed[1] - sample.crt.g, mixed[2] - sample.crt.b };
            }
        }

        // Pass 2: RGB split on the materials, then the tube, the scene,
        // framing and grade.
        const auto materialAtX = [&](float x, int channel)
        {
            const float clamped = juce::jlimit(0.0f, (float)(width - 1), x);
            const int x0 = (int)clamped, x1 = juce::jmin(x0 + 1, width - 1);
            const float f = clamped - (float)x0;
            const auto pick = [channel](const Rgb& c) { return channel == 0 ? c.r : c.b; };
            return pick(row[(size_t)x0].material) * (1.0f - f) + pick(row[(size_t)x1].material) * f;
        };
        for (int px = 0; px < width; ++px)
        {
            const auto& sample = row[(size_t)px];
            Rgb c { sample.crt.r + sample.material.r, sample.crt.g + sample.material.g,
                    sample.crt.b + sample.material.b };
            if (materialSplit)
            {
                c.r = sample.crt.r + materialAtX((float)px + splitPixels, 0);
                c.b = sample.crt.b + materialAtX((float)px - splitPixels, 2);
            }
            if (signal > 0.0f)
                applyTubeSignal(c, sample.tubeU, sample.tubeV, sample.paperBase);
            if (materialWeight > 0.0f)
                applySceneToMaterials(c, sample.tubeU, sample.tubeV, px, py, materialWeight);

            finish(c, px, py);
            if (transparency > 0.0f)
            {
                outRow[px] = keyed(c);
                continue;
            }
            outRow[px].setARGB(255, (uint8_t)(std::clamp(c.r, 0.0f, 1.0f) * 255.0f),
                               (uint8_t)(std::clamp(c.g, 0.0f, 1.0f) * 255.0f),
                               (uint8_t)(std::clamp(c.b, 0.0f, 1.0f) * 255.0f));
        }
    };
    runRowsParallel(processRow, height, numThreads);
    return outputImg;
}
}

int frameFontChoice(const LookParams& params, const LyricRenderContext& context, double timeSeconds)
{
    const auto& e = params.effects;
    if (e.fspAmount < 0.5f || e.bypFsp >= 0.5f) return params.fontChoice;
    // The song's time when the lyric is timed (as every effect that follows
    // the song), so a frame shows the same font in the preview and the export.
    const double time = context.timed ? context.timelineTime : timeSeconds;
    const double rate = context.frameRate > 0.0 ? context.frameRate : 30.0;
    const auto frame = (std::int64_t)std::floor(time * rate + 1.0e-4);
    // Fonts a second, counted in whole frames (so each frame has one font,
    // and a rate at or above the frame rate changes it on every frame: never
    // the same font on two frames in a row).
    const double perSecond = juce::jlimit(1.0, 60.0, (double)std::round(e.fspRate));
    const auto step = perSecond >= rate ? frame : (std::int64_t)std::floor((double)frame * perSecond / rate + 1.0e-9);
    const auto fonts = FontLibrary::spamFonts(FontLibrary::spamMask(e.fspSkipA, e.fspSkipB, e.fspSkipC), params.customFont != nullptr);
    return fonts.empty() ? params.fontChoice : FontLibrary::spamChoice(step, fonts);
}

juce::Image render(int width, int height, double timeSeconds, const juce::String& text,
                   const LookParams& params, float bass, float mid, float treble,
                   float previewQuality, int maxThreads, bool useTextCache,
                   const LyricRenderContext& context)
{
    LookFrame frame(width, height, bass, mid, treble, previewQuality, maxThreads, useTextCache, context);
    if (auto* cost = RenderCost::sink()) ++cost->looks;
    {
        const RenderCost::Scope timing(RenderCost::words);
        frame.resolveLook(params, text, timeSeconds);
        frame.buildLyricLayers();
    }
    {
        const RenderCost::Scope timing(RenderCost::light);
        frame.buildLightLayers();
    }
    {
        const RenderCost::Scope timing(RenderCost::medium);
        frame.buildMaterials();
    }
    const RenderCost::Scope timing(RenderCost::finish);
    frame.prepareShading();
    return frame.shade();
}
}
