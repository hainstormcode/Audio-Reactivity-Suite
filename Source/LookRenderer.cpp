#include "LookRenderer.h"
#include "AudioVisual.h"
#include "CutPaperStage.h"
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
juce::Image render(int width, int height,
                                         double timeSeconds, const juce::String& cueText,
                                         const LookParams& lookParams,
                                         float bass, float mid, float treble,
                                         float previewQuality,
                                         int maxThreads,
                                         bool useTextCache,
                                         const LyricRenderContext& context)
{
    // Look modifiers (repetition, beat choreography) adjust this look's
    // numbers for this frame only; host parameters are never touched.
    LookParams params = lookParams;
    // Bypassed Creative Effects are muted first (their modifiers included).
    applyBypass(params);
    // Audio response > Spectrum is retired: every look uses the former
    // default, half steady and half audio-shaped (Intensity sets the depth).
    params.spectrumInfluence = 0.5f;
    // Rows and fit come from the look before per-frame modifiers, so beat or
    // repetition size pulses still pulse (and never reflow the rows).
    // The fitted size goes in first, so a pulse is not lost to the size
    // control's upper limit.
    const juce::String text = LyricText::wrapToFrame(cueText, params, width, height);
    LookModifiers::apply(params, context);
    // Effects combine automatically as soon as they are both on (the old
    // Style mix controls are retired): Cut-Paper poses the CRT lyric in step
    // with its paper, so partial blends line up; the CRT texture reaches the
    // materials, in the amounts its own controls set; and the lyric glow
    // stains Watercolor, in proportion to Glow.
    params.effects.layoutPose = juce::jlimit(0.0f, 1.0f, params.effects.cutAmount);
    params.effects.signalOverMaterials = 1.0f;
    params.effects.inkGlowStain = 1.0f;
    const bool materialOnly = params.effects.inkAmount >= 1.0f || params.effects.cutAmount >= 1.0f;
    float t = (float)((params.effects.inkAmount > 0.0f || params.effects.cutAmount > 0.0f) && context.timed
                       ? context.timelineTime : timeSeconds);

    // The preview's raster dimensions have already been reduced by this scale.
    // Quality changes the sampling budget, never the position or footprint of
    // an effect. Export uses 1.0 and retains the full-resolution appearance.
    const float quality = juce::jlimit(0.05f, 1.0f, previewQuality);
    bool preview = quality < 0.999f;
    int blurDown = 1;
    if (preview)
    {
        // Do not shrink an already-small preview into a handful of blur pixels.
        const int maxDownsample = juce::jmax(1, juce::jmin(width, height) / 64);
        blurDown = juce::jlimit(1, maxDownsample, juce::roundToInt(1.0f / quality));
    }

    // Apply per-band sensitivity and spectrum influence
    float adjBass = bass * params.bassSens;
    float adjMid = mid * params.midSens;
    float adjTreble = treble * params.trebleSens;
    float specBass = adjBass + (1.0f - adjBass) * (1.0f - params.spectrumInfluence);
    float specMid = adjMid + (1.0f - adjMid) * (1.0f - params.spectrumInfluence);
    float specTreble = adjTreble + (1.0f - adjTreble) * (1.0f - params.spectrumInfluence);

    const int numThreads = renderThreadCount(maxThreads);

    // Text layer cache (used by export): the shadow + text rasterization only
    // depends on text, params and size - not on time or audio. Reuse it while
    // nothing changed so consecutive frames skip font rendering + shadow blur.
    // Each exporter/preview worker gets an independent cache. Plugin instances
    // can render concurrently in one DAW process without racing over a single
    // global text buffer.
    static thread_local juce::String cacheText;
    static thread_local LookParams cacheParams;
    static thread_local int cacheW = 0, cacheH = 0;
    static thread_local float cacheQuality = 1.0f;
    static thread_local FloatRgb cacheShadowRgb;
    static thread_local FloatRgb cacheTextRgb;
    static thread_local bool cacheNeedShadow = false;
    static thread_local bool cacheValid = false;
    static thread_local juce::String cacheFontKey;
    const auto& customFont = params.fontChoice >= 6 ? params.customFont : nullptr;
    const juce::String fontKey = customFont != nullptr ? customFont->key : juce::String();
    const auto& effects = params.effects;
    const juce::String materialFontKey = params.customFont != nullptr ? params.customFont->key : juce::String();

    // Shared Layout & Motion stage: staged once, drawn by Cut-Paper and, with
    // Posed layout, by the CRT text layer.
    const bool posedText = effects.layoutPose > 0.0f;
    std::optional<PosedLayout> posedLayout;
    if (posedText || effects.cutAmount > 0.0f)
        posedLayout = PosedLayout::stage(text, params, context, width, height, bass, treble, materialFontKey);
    // Posed words move with cue time, which the text cache does not key on.
    // Letter effects animate with cue time and beat, too.
    const bool styledLetters = LetterStyle::active(params);
    const LetterStyle::Frame letterFrame { params, context, bass, treble };
    // The previous cue, as its words leave a posed stage.
    auto leavingContext = context;
    leavingContext.cueIndex = context.previousCueIndex;
    leavingContext.elapsed = context.previousDuration + context.elapsed;
    leavingContext.duration = context.previousDuration;
    leavingContext.previousText = {};
    leavingContext.previousCueIndex = -1;
    const LetterStyle::Frame leavingFrame { params, leavingContext, bass, treble };
    const bool visualize = context.audio != nullptr && AudioVisual::active(params.effects);
    useTextCache = useTextCache && !posedText && !styledLetters && !visualize;

    // Materials lay their own glow and bloom (MaterialLight), so the CRT
    // text/glow passes only run when the CRT surface shows.
    // The shadow falls on the materials' paper too, so it is built even
    // when a material replaces the CRT surface.
    const bool needTextLayer = !materialOnly || params.shadowBrightness > 0.01f;
    // Thread-local caches never keep a typeface alive: compare the look
    // without its font pointer, plus the font's key.
    auto cacheKey = params;
    cacheKey.customFont.reset();

    bool cacheHit = useTextCache && cacheValid
                    && cacheFontKey == fontKey
                    && cacheW == width && cacheH == height
                    && cacheQuality == quality
                    && cacheText == text
                    && cacheParams == cacheKey;

    bool needShadow = params.shadowBrightness > 0.01f;
    FloatRgb shadowRgb;
    FloatRgb textRgb;
    FloatRgb growthRgb;
    FloatRgb vineRgb; // Living Letters vines alone: the source of their glow.
    FloatRgb vizRgb;

    if (!needTextLayer)
    {
        // Materials have their own cached coverage/distance fields. Avoid the legacy
        // text, shadow and light passes when the CRT contribution is zero.
    }
    else if (cacheHit)
    {
        textRgb = cacheTextRgb;
        needShadow = cacheNeedShadow;
        if (needShadow)
            shadowRgb = cacheShadowRgb;
    }
    else
    {
        // Render shadow text if needed
        if (needShadow)
        {
            juce::Image shadowImg(juce::Image::ARGB, width, height, true);
            {
                juce::Graphics sg(shadowImg);
                sg.fillAll(juce::Colours::black);
                // Offsets are full-quality output pixels. Leaving them as raw
                // reduced-raster pixels made the shadow drift away from the
                // lyric when the preview was enlarged back to its display size.
                sg.addTransform(juce::AffineTransform::translation(
                    params.shadowOffsetX * quality, params.shadowOffsetY * quality));
                if (posedText && posedLayout)
                    LyricText::drawPosed(sg, width, height, text, params, *posedLayout, params.shadowBrightness,
                                    letterFrame, nullptr, nullptr, &leavingFrame);
                else if (styledLetters)
                    LyricText::drawStyled(sg, width, height, text, params, params.shadowBrightness, letterFrame, nullptr);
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
            textImageToFloatRgb(shadowImg, shadowRgb);
            // A soft shadow must remain soft at lower quality; omitting this
            // pass made it look like a second, bent copy of the lyric.
            // Background Blur softens the shadow on top of its own Softness.
            // Softness 20 (the maximum) is a wide but still visible shadow.
            const float blurRad = params.shadowBlur * 0.0028f + params.bgBlur * 0.03f;
            if (blurRad > 0.005f)
            {
                FloatRgb blurred;
                if (blurDown > 1)
                {
                    FloatRgb smallShadow;
                    downsampleBox(shadowRgb, smallShadow, blurDown);
                    computeGlowFloat(smallShadow, blurred, blurRad, numThreads);
                }
                else
                {
                    computeGlowFloat(shadowRgb, blurred, blurRad, numThreads);
                }
                shadowRgb = blurred;
            }
        }

        juce::Image textImg;
        if ((posedText && posedLayout) || styledLetters || visualize)
        {
            textImg = juce::Image(juce::Image::ARGB, width, height, true);
            juce::Graphics tg(textImg);
            tg.fillAll(juce::Colours::black);
            const float textAlpha = juce::jmax(0.1f, params.textBrightness);
            // Audio visualizations are light behind the words, in their own
            // layer: their large shapes (the loudness sun) feed only a little
            // glow, so a glow push never swallows the lyric.
            if (visualize)
            {
                juce::Image vizImg(juce::Image::ARGB, width, height, true);
                juce::Graphics vg(vizImg);
                vg.fillAll(juce::Colours::black);
                AudioVisual::draw(vg, width, height, params.effects, *context.audio, textAlpha);
                textImageToFloatRgb(vizImg, vizRgb);
                keepArtworkHue(vizRgb, MaterialPalette(params.textHue, params.textSaturation, params.effects));
            }
            std::vector<LetterStyle::LetterShape> shapes, leavingShapes;
            auto* growth = params.effects.livAmount > 0.0f ? &shapes : nullptr;
            // Unlit layer: Living Letters vines and letter paper (Ransom
            // scraps, split-flap tiles). Warped with the tube but kept out of
            // glow/bloom/echo/chromatic, which smeared them into unreadable
            // blobs. Knockout letters are cut out of their scraps there.
            const bool paperLetters = params.effects.ranChaos > 0.0f
                                   || (params.effects.decAmount > 0.0f && params.effects.decFlap > 0.0f);
            std::optional<juce::Image> unlitImg;
            std::optional<juce::Graphics> unlit;
            if (growth != nullptr || paperLetters)
            {
                unlitImg = juce::Image(juce::Image::ARGB, width, height, true);
                unlit.emplace(*unlitImg);
                unlit->fillAll(juce::Colours::black);
            }
            auto* matte = paperLetters ? &*unlit : nullptr;
            if (posedText && posedLayout)
                LyricText::drawPosed(tg, width, height, text, params, *posedLayout, textAlpha, letterFrame, growth, matte,
                                &leavingFrame, growth != nullptr ? &leavingShapes : nullptr);
            else if (styledLetters)
                LyricText::drawStyled(tg, width, height, text, params, textAlpha, letterFrame, growth, matte);
            else
                LyricText::drawPlain(tg, text, width, height, params);
            if (unlit)
            {
                if (growth != nullptr)
                {
                    const float fontHeight = params.textSize * ((float)height / 700.0f);
                    const auto drawVines = [&](juce::Graphics& vg)
                    {
                        LetterStyle::drawGrowth(vg, shapes, fontHeight, textAlpha, letterFrame);
                        LetterStyle::drawGrowth(vg, leavingShapes, fontHeight,
                                                textAlpha * juce::jlimit(0.0f, 1.0f, params.effects.layoutPose), leavingFrame);
                    };
                    drawVines(*unlit);
                    if (params.glow > 0.01f)
                    {
                        juce::Image vineImg(juce::Image::ARGB, width, height, true);
                        {
                            juce::Graphics vg(vineImg);
                            vg.fillAll(juce::Colours::black);
                            drawVines(vg);
                        }
                        textImageToFloatRgb(vineImg, vineRgb);
                        keepArtworkHue(vineRgb, MaterialPalette(params.textHue, params.textSaturation, params.effects));
                    }
                }
                unlit.reset();
                textImageToFloatRgb(*unlitImg, growthRgb);
                keepArtworkHue(growthRgb, MaterialPalette(params.textHue, params.textSaturation, params.effects));
            }
        }
        else
            textImg = LyricText::renderToImage(text, width, height, params);
        textImageToFloatRgb(textImg, textRgb);

        if (useTextCache)
        {
            cacheValid = true;
            cacheFontKey = fontKey;
            cacheText = text;
            cacheParams = cacheKey;
            cacheW = width;
            cacheH = height;
            cacheQuality = quality;
            cacheTextRgb = textRgb;
            cacheNeedShadow = needShadow;
            if (needShadow)
                cacheShadowRgb = shadowRgb;
        }
    }

    float glowRadius = params.glow * 0.015f * (1.0f + specBass * params.sensitivity);
    float bloomRadius = params.bloom * 0.03f;
    float glowMul = params.glow * 3.0f * (1.0f + specMid * params.sensitivity);
    float bloomMul = params.bloom * 3.0f * (1.0f + specTreble * params.sensitivity);
    bool needGlow = !materialOnly && params.glow > 0.01f;
    bool needBloom = !materialOnly && params.bloom > 0.01f;

    FloatRgb glowRgb, bloomRgb;
    if (needGlow || needBloom)
    {
        // Visualizations add a quarter of their light to the glow source.
        FloatRgb litWithViz;
        const FloatRgb* lightSource = &textRgb;
        if (vizRgb.w == textRgb.w && vizRgb.h == textRgb.h && vizRgb.w > 0)
        {
            litWithViz = textRgb;
            for (size_t i = 0; i < litWithViz.r.size(); ++i)
            {
                litWithViz.r[i] += vizRgb.r[i] * 0.25f;
                litWithViz.g[i] += vizRgb.g[i] * 0.25f;
                litWithViz.b[i] += vizRgb.b[i] * 0.25f;
            }
            lightSource = &litWithViz;
        }
        if (preview && blurDown > 1)
        {
            // Cheap preview: blur a downsampled copy, then bilinear-upsample when
            // sampled in the main loop. Radii are normalized UV distances, not
            // pixels, so downsampling must not divide them a second time.
            FloatRgb smallTextRgb;
            downsampleBox(*lightSource, smallTextRgb, blurDown);
            if (needGlow)   computeGlowFloat(smallTextRgb, glowRgb, glowRadius, numThreads);
            if (needBloom) computeBloomFloat(smallTextRgb, bloomRgb, bloomRadius, numThreads);
        }
        else
        {
            if (needGlow)   computeGlowFloat(*lightSource, glowRgb, glowRadius, numThreads);
            if (needBloom) computeBloomFloat(*lightSource, bloomRgb, bloomRadius, numThreads);
        }
    }

    // Living Letters glow: a round Gaussian halo of the vines alone, densely
    // sampled (sparse taps stamped star-shaped ghosts around vine tips) and
    // with a fixed reach (a bass-swollen reach made the tips pulse into
    // blobs). Mids brighten it, like the lyric glow.
    FloatRgb vineGlowRgb;
    float vineGlowMul = 0.0f;
    if (vineRgb.w > 0 && !materialOnly)
    {
        const float reach = 0.004f + 0.014f * (1.0f - std::exp(-params.glow));
        separableBlur(vineRgb, vineGlowRgb, reach, reach * (float)width / (float)height,
                      [](float x) { return std::exp(-0.5f * (x * 2.5f) * (x * 2.5f)); }, numThreads);
        vineGlowMul = juce::jmin(4.0f, params.glow * 5.0f) * (0.75f + 0.5f * specMid * params.sensitivity);
    }

    // Visualizations part around the words: a soft margin of the lyric
    // keeps a scope trace from reading as a strikethrough.
    FloatRgb vizKeepOut;
    if (vizRgb.w > 0 && textRgb.w > 0)
    {
        FloatRgb small;
        downsampleBox(textRgb, small, juce::jmax(1, height / 180));
        computeGlowFloat(small, vizKeepOut, 0.0045f, numThreads);
    }

    // Camera transform precomputes
    float camAngle = params.cameraRotation * 3.14159265f / 180.0f;
    float camCos = std::cos(camAngle);
    float camSin = std::sin(camAngle);
    bool needCamRot = std::abs(params.cameraRotation) > 0.1f;
    bool needCamZoom = std::abs(params.cameraZoom - 1.0f) > 0.01f;

    const MaterialPalette palette(params.textHue, params.textSaturation, effects);
    const float prismAngle = juce::degreesToRadians(effects.prismAngle);
    const float prismX = std::cos(prismAngle) * effects.prismAmount * 0.045f;
    const float prismY = std::sin(prismAngle) * effects.prismAmount * 0.045f;
    const float echoOffset = effects.echoSpread * 0.12f;
    const float gradientAngle = juce::degreesToRadians(effects.gradientAngle);
    const float gradientX = std::cos(gradientAngle);
    const float gradientY = std::sin(gradientAngle);
    float backdropR1, backdropG1, backdropB1, backdropR2, backdropG2, backdropB2;
    hwHsv2rgb(effects.gradientHue / 360.0f, 0.72f, 0.16f,
              backdropR1, backdropG1, backdropB1);
    hwHsv2rgb(std::fmod(effects.gradientHue + 55.0f, 360.0f) / 360.0f, 0.65f, 0.55f,
              backdropR2, backdropG2, backdropB2);
    // Paper tints for the gradient on light materials: the two gradient hues
    // at the paper's own brightness.
    const MaterialPalette paperPalette(params.textHue, params.textSaturation, effects);
    const float paperValue = juce::jmax(paperPalette.background[0], paperPalette.background[1], paperPalette.background[2]);
    const bool lightPaper = paperValue > 0.5f;
    const auto paperTint1 = materialColour(juce::Colour::fromHSV(effects.gradientHue / 360.0f, 0.42f, paperValue, 1.0f));
    const auto paperTint2 = materialColour(juce::Colour::fromHSV(std::fmod(effects.gradientHue + 55.0f, 360.0f) / 360.0f,
                                                                 0.38f, paperValue, 1.0f));
    const float exposureGain = std::exp2(effects.gradeExposure);
    const bool needGrade = effects.gradeExposure != 0.0f || effects.gradeContrast != 1.0f
                       || effects.gradeSaturation != 1.0f || effects.gradeWarmth != 0.0f;
    const int letterboxPixels = juce::roundToInt(effects.letterboxAmount * height);

    std::unique_ptr<WatercolorFrame> ink;
    std::unique_ptr<CutPaperStageFrame> cutPaper;
    // Materials take part in the letter effects too: Watercolor soaks into
    // the drawn letters, Cut-Paper cuts them out, and both lay the audio
    // visualizations (beneath) and Living Letters vines (above) in their own
    // medium. Layers are coverage-RGB at output size, like the text layer.
    FloatRgb materialUnder, materialUnderSoft, inkOver, inkOverSoft, paperOver;
    if (effects.inkAmount > 0.0f || effects.cutAmount > 0.0f)
    {
        // With Cut-Paper on, Watercolor paints the staged words onto the
        // paper sheet, so each cutout sits on a wet stain of itself.
        auto inkLayout = params;
        if (effects.cutAmount > 0.0f) inkLayout.effects.layoutPose = 1.0f;
        const bool inkPosed = (posedText || effects.cutAmount > 0.0f) && posedLayout;
        if (effects.inkAmount > 0.0f)
        {
            // The paint follows the lyric as the CRT layer draws it: letter
            // effects and the posed layout.
            std::optional<juce::Image> styledMask;
            if (LetterStyle::reshapes(params) || inkPosed)
            {
                const int referenceWidth = WatercolorFrame::referenceWidth(width, height);
                styledMask = juce::Image(juce::Image::ARGB, referenceWidth, 700, true);
                juce::Graphics mg(*styledMask);
                mg.fillAll(juce::Colours::black);
                if (inkPosed)
                    LyricText::drawPosed(mg, referenceWidth, 700, text, inkLayout, *posedLayout, 1.0f, letterFrame,
                                    nullptr, nullptr, &leavingFrame);
                else
                    LyricText::drawStyled(mg, referenceWidth, 700, text, params, 1.0f, letterFrame, nullptr);
            }
            // Posed, the leaving words already carry the previous cue away;
            // a centred stain of it would sit in the wrong place.
            auto inkContext = context;
            if (inkPosed) inkContext.previousText = {};
            ink = std::make_unique<WatercolorFrame>(text, params, inkContext, width, height,
                                                 bass, treble, materialFontKey,
                                                 styledMask ? &*styledMask : nullptr, mid);
        }
        if (effects.cutAmount > 0.0f)
            cutPaper = std::make_unique<CutPaperStageFrame>(*posedLayout, params, width, height, &letterFrame, &leavingFrame,
                                                            bass, treble, mid);

        const auto soften = [&](const FloatRgb& sharp, FloatRgb& soft, float radius)
        {
            FloatRgb small;
            downsampleBox(sharp, small, juce::jmax(1, height / 240));
            computeGlowFloat(small, soft, radius, numThreads);
        };
        const auto layer = [&](const std::function<void(juce::Graphics&)>& draw, FloatRgb& out)
        {
            juce::Image image(juce::Image::ARGB, width, height, true);
            juce::Graphics lg(image);
            lg.fillAll(juce::Colours::black);
            draw(lg);
            textImageToFloatRgb(image, out);
        };
        if (visualize)
        {
            layer([&](juce::Graphics& lg) { AudioVisual::draw(lg, width, height, effects, *context.audio, 1.0f); },
                  materialUnder);
            if (ink) soften(materialUnder, materialUnderSoft, 0.004f + 0.006f * effects.inkBleed);
        }
        if (effects.livAmount > 0.0f)
        {
            // Vines grow from wherever each material places the letters.
            const float fontHeight = params.textSize * ((float)height / 700.0f);
            juce::Image scratch(juce::Image::ARGB, 1, 1, true);
            juce::Graphics sg(scratch);
            if (ink)
            {
                std::vector<LetterStyle::LetterShape> shapes, leavingShapes;
                if (inkPosed)
                    LyricText::drawPosed(sg, width, height, text, inkLayout, *posedLayout, 1.0f, letterFrame, &shapes,
                                    nullptr, &leavingFrame, &leavingShapes);
                else
                    LyricText::drawStyled(sg, width, height, text, params, 1.0f, letterFrame, &shapes);
                layer([&](juce::Graphics& lg)
                {
                    LetterStyle::drawGrowth(lg, shapes, fontHeight, 1.0f, letterFrame);
                    LetterStyle::drawGrowth(lg, leavingShapes, fontHeight,
                                            juce::jlimit(0.0f, 1.0f, inkLayout.effects.layoutPose), leavingFrame);
                }, inkOver);
                soften(inkOver, inkOverSoft, 0.003f + 0.004f * effects.inkBleed);
            }
            if (cutPaper)
            {
                auto posed = params;
                posed.effects.layoutPose = 1.0f;
                std::vector<LetterStyle::LetterShape> shapes, leavingShapes;
                LyricText::drawPosed(sg, width, height, text, posed, *posedLayout, 1.0f, letterFrame, &shapes,
                                nullptr, &leavingFrame, &leavingShapes);
                layer([&](juce::Graphics& lg)
                {
                    LetterStyle::drawGrowth(lg, shapes, fontHeight, 1.0f, letterFrame);
                    LetterStyle::drawGrowth(lg, leavingShapes, fontHeight, 1.0f, leavingFrame);
                }, paperOver);
            }
        }
    }

    juce::Image outputImg(juce::Image::ARGB, width, height, true);
    {
        juce::Image::BitmapData outBitmap(outputImg, juce::Image::BitmapData::writeOnly);

        float shakeAmt = params.shake * specBass * params.sensitivity * 0.006f;
        float sinShake = std::sin(t * 47.0f) * shakeAmt;
        float cosShake = std::cos(t * 31.0f) * shakeAmt;
        float chromaticOffset = params.chromatic * 0.008f * (1.0f + specBass * params.sensitivity * 0.5f);
        float scanPow = 1.8f - params.scanlines * 1.5f;
        float noiseMix = params.noise * 0.5f;
        float noiseCell = preview ? juce::jmax(1.0f, 1.0f / quality) : 1.0f;
        float bassMul = 1.0f + specBass * params.sensitivity * 0.2f;
        float finalMul = params.opacity * params.textBrightness * 1.25f;
        bool needChromatic = params.chromatic > 0.005f || effects.prismAmount > 0.001f;
        bool needScanlines = params.scanlines > 0.005f;
        bool needNoise = params.noise > 0.005f;
        bool needStatic = params.crtStatic > 0.01f;

        // Noise, static and grain are a fresh random field every 1/30 s:
        // the lattice jumps to a hashed offset per frame instead of sliding
        // in one direction. Seeded by time, so seeking/export repeat exactly.
        const int noiseFrame = (int)std::floor(juce::jmax(0.0f, t) * 30.0f);
        const auto jump = [noiseFrame](int salt) { return MaterialMath::hash(noiseFrame, salt) * 997.0f; };
        const float noiseJump[] = { jump(1), jump(2), jump(3), jump(4) };
        const float staticJump[] = { jump(5), jump(6), jump(7), jump(8) };
        const float grainJump[] = { jump(9), jump(10) };
        const float signal = (ink || cutPaper) ? effects.signalOverMaterials : 0.0f;

        const auto letterboxPixel = palette.backgroundColour().getPixelARGB();
        // Per-frame constants (formerly recomputed for every pixel).
        const float warmR = 1.0f, warmG = 0.87f, warmB = 0.68f;
        const float coolR = 0.68f, coolG = 0.85f, coolB = 1.0f;
        const float tR = warmR + (coolR - warmR) * params.colorTint;
        const float tG = warmG + (coolG - warmG) * params.colorTint;
        const float tB = warmB + (coolB - warmB) * params.colorTint;
        float leakR = 0.0f, leakG = 0.0f, leakB = 0.0f;
        if (params.lightLeak > 0.001f)
            hwHsv2rgb(params.lightLeakHue / 360.0f, 0.8f, 1.0f, leakR, leakG, leakB);
        // Background Rotation/Scale transform the backdrop layers (shadow and
        // light leak) about the frame centre, in square (aspect-true) space.
        const float bgAngle = juce::degreesToRadians(params.bgRotation);
        const float bgCos = std::cos(bgAngle), bgSin = std::sin(bgAngle);
        const float bgInvScale = 1.0f / juce::jmax(0.05f, params.bgScale);
        const float frameAspect = (float)width / (float)height;
        const bool bgTransform = (std::abs(params.bgRotation) > 0.01f && std::abs(params.bgRotation - 360.0f) > 0.01f)
                              || std::abs(params.bgScale - 1.0f) > 0.001f;
        const auto backgroundSpace = [&](float inU, float inV, float& outU, float& outV)
        {
            if (!bgTransform) { outU = inU; outV = inV; return; }
            const float x = (inU - 0.5f) * frameAspect, y = inV - 0.5f;
            outU = 0.5f + (x * bgCos + y * bgSin) * bgInvScale / frameAspect;
            outV = 0.5f + (-x * bgSin + y * bgCos) * bgInvScale;
        };
        const float leakSpread = 1.0f + params.bgBlur * 0.8f;
        const float leakPeak = 1.0f / std::sqrt(leakSpread);
        auto processRow = [&](int py)
        {
            auto* outRow = reinterpret_cast<juce::PixelARGB*>(outBitmap.getLinePointer(py));
            if (py < letterboxPixels || py >= height - letterboxPixels)
            {
                for (int px = 0; px < width; ++px)
                    outRow[px] = letterboxPixel;
                return;
            }
            const float baseV = (float)py / (float)height + cosShake;
            for (int px = 0; px < width; ++px)
            {
                float u = (float)px / (float)width + sinShake;
                float v = baseV;

                // Camera zoom
                if (needCamZoom)
                {
                    u = 0.5f + (u - 0.5f) / params.cameraZoom;
                    v = 0.5f + (v - 0.5f) / params.cameraZoom;
                }

                // Camera rotation
                if (needCamRot)
                {
                    float cu = u - 0.5f;
                    float cv = v - 0.5f;
                    u = 0.5f + cu * camCos - cv * camSin;
                    v = 0.5f + cu * camSin + cv * camCos;
                }

                float colorR = 0.0f, colorG = 0.0f, colorB = 0.0f;
                if (!materialOnly)
                {
                    float warpedU, warpedV;
                    hwCrtWarp(u, v, params.warp, warpedU, warpedV);
                    // Pixels beyond the curved tube run the same path as the
                    // rest (clamped sampling finds no text there), so the
                    // background stays one consistent colour around the warp.

                    // Sample shadow first (behind text)
                    if (needShadow)
                    {
                        float sr, sg, sb, su, sv;
                        backgroundSpace(warpedU, warpedV, su, sv);
                        shadowRgb.sampleBilinear(su, sv, sr, sg, sb);
                        colorR = sr;
                        colorG = sg;
                        colorB = sb;
                    }
                    else
                    {
                        colorR = colorG = colorB = 0.0f;
                    }

                    // Add main text on top
                    float tr, tg, tb;
                    if (needChromatic)
                    {
                        textRgb.sampleBilinearR(warpedU + chromaticOffset + prismX, warpedV + prismY, tr);
                        textRgb.sampleBilinearG(warpedU, warpedV, tg);
                        textRgb.sampleBilinearB(warpedU - chromaticOffset - prismX, warpedV - prismY, tb);
                    }
                    else
                    {
                        textRgb.sampleBilinear(warpedU, warpedV, tr, tg, tb);
                    }
                    // Additive blend text on top of shadow
                    colorR += tr;
                    colorG += tg;
                    colorB += tb;
                    if (vizRgb.w > 0)
                    {
                        float vr, vg, vb;
                        vizRgb.sampleBilinear(warpedU, warpedV, vr, vg, vb);
                        float keep = 1.0f;
                        if (vizKeepOut.w > 0)
                        {
                            float kr, kg, kb;
                            vizKeepOut.sampleBilinear(warpedU, warpedV, kr, kg, kb);
                            const float near = juce::jmax(kr, kg, kb) / juce::jmax(0.1f, params.textBrightness);
                            keep = 1.0f - 0.9f * juce::jlimit(0.0f, 1.0f, near * 3.0f);
                        }
                        colorR += vr * keep;
                        colorG += vg * keep;
                        colorB += vb * keep;
                    }

                    // Spatial echoes need no previous-frame state, so seeking and
                    // offline rendering always produce the same layered result.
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

                    if (needScanlines)
                    {
                        float scanline = std::sin(warpedV * (float)height * 1.5f) * 0.5f + 0.5f;
                        scanline = std::pow(scanline, scanPow);
                        float scanMix = 1.0f - params.scanlines + params.scanlines * scanline;
                        colorR *= scanMix;
                        colorG *= scanMix;
                        colorB *= scanMix;
                        float fl = std::sin(t * 120.0f + warpedV * 200.0f) * 0.004f * params.scanlines;
                        colorR += fl;
                        colorG += fl;
                        colorB += fl;
                    }

                    if (needGlow)
                    {
                        float gr, gg, gb;
                        glowRgb.sampleBilinear(warpedU, warpedV, gr, gg, gb);
                        colorR += gr * glowMul;
                        colorG += gg * glowMul;
                        colorB += gb * glowMul;
                    }

                    if (needBloom)
                    {
                        float br, bg, bb;
                        bloomRgb.sampleBilinear(warpedU, warpedV, br, bg, bb);
                        colorR += br * bloomMul;
                        colorG += bg * bloomMul;
                        colorB += bb * bloomMul;
                    }

                    if (vineGlowRgb.w > 0)
                    {
                        float gr, gg, gb;
                        vineGlowRgb.sampleBilinear(warpedU, warpedV, gr, gg, gb);
                        colorR += gr * vineGlowMul;
                        colorG += gg * vineGlowMul;
                        colorB += gb * vineGlowMul;
                    }

                    if (growthRgb.w > 0)
                    {
                        // Unlit artwork (vines, paper scraps) sits on top of
                        // the lyric light, so a strong glow never hides it.
                        float vr, vg, vb;
                        growthRgb.sampleBilinear(warpedU, warpedV, vr, vg, vb);
                        const float cover = juce::jlimit(0.0f, 1.0f, juce::jmax(vr, vg, vb) * 1.4f);
                        colorR = colorR * (1.0f - cover) + vr;
                        colorG = colorG * (1.0f - cover) + vg;
                        colorB = colorB * (1.0f - cover) + vb;
                    }

                    if (needNoise)
                    {
                        float n1 = hwNoise2dQ(warpedU * (float)width * 0.5f + noiseJump[0],
                                              warpedV * (float)height * 0.5f + noiseJump[1], noiseCell);
                        float n2 = hwNoise2dQ(warpedU * (float)width + noiseJump[2],
                                              warpedV * (float)height + noiseJump[3], noiseCell);
                        float noiseVal = (n1 + n2 * 0.5f) * 0.33f;
                        colorR = colorR * (1.0f - noiseMix) + noiseVal * noiseMix;
                        colorG = colorG * (1.0f - noiseMix) + noiseVal * noiseMix;
                        colorB = colorB * (1.0f - noiseMix) + noiseVal * noiseMix;
                    }

                    // Static is applied after the look's brightness (below), so
                    // its amount and level are absolute. Text still keeps it off
                    // the letters: measure the text here, at full strength.
                    const float staticTextMask = colorR > colorG ? (colorR > colorB ? colorR : colorB)
                                                                 : (colorG > colorB ? colorG : colorB);

                    float vigU = warpedU - 0.5f;
                    float vigV = warpedV - 0.5f;
                    float vignette = 1.0f - std::sqrt(vigU * vigU + vigV * vigV) * 1.3f;
                    vignette = std::clamp(vignette, 0.0f, 1.0f);
                    vignette *= vignette;
                    colorR *= vignette;
                    colorG *= vignette;
                    colorB *= vignette;

                    colorR *= bassMul;
                    colorG *= bassMul;
                    colorB *= bassMul;

                    colorR *= finalMul;
                    colorG *= finalMul;
                    colorB *= finalMul;

                    colorR += echoR;
                    colorG += echoG;
                    colorB += echoB;

                    if (needStatic)
                    {
                        float csn1 = hwNoise2dQ(warpedU * (float)width * 0.3f + staticJump[0],
                                                warpedV * (float)height * 0.3f + staticJump[1], noiseCell);
                        float csn2 = hwNoise2dQ(warpedU * (float)width * 0.7f + staticJump[2],
                                                warpedV * (float)height * 0.7f + staticJump[3], noiseCell);
                        float staticColor = (csn1 + csn2 * 0.5f) * 0.5f * params.staticBrightness;
                        // Text is rasterised at Text Brightness; count full-strength
                        // letters as 1 so static stays off them at any brightness.
                        const float textCoverage = juce::jlimit(0.0f, 1.0f,
                            staticTextMask / juce::jmax(0.1f, params.textBrightness));
                        float staticMix = params.crtStatic * (1.0f - textCoverage * 0.8f);
                        colorR = colorR * (1.0f - staticMix) + staticColor * staticMix;
                        colorG = colorG * (1.0f - staticMix) + staticColor * staticMix;
                        colorB = colorB * (1.0f - staticMix) + staticColor * staticMix;
                    }

                    if (effects.gradientAmount > 0.001f)
                    {
                        const float blend = juce::jlimit(0.0f, 1.0f,
                            (warpedU - 0.5f) * gradientX + (warpedV - 0.5f) * gradientY + 0.5f);
                        const float coverage = (1.0f - juce::jlimit(0.0f, 1.0f,
                            juce::jmax(colorR, juce::jmax(colorG, colorB)))) * effects.gradientAmount;
                        colorR += (backdropR1 + (backdropR2 - backdropR1) * blend) * coverage;
                        colorG += (backdropG1 + (backdropG2 - backdropG1) * blend) * coverage;
                        colorB += (backdropB1 + (backdropB2 - backdropB1) * blend) * coverage;
                    }

                    // Color tint: blend toward sepia/cool tint
                    if (params.colorTint > 0.001f)
                    {
                        float luma = colorR * 0.299f + colorG * 0.587f + colorB * 0.114f;
                        float tintAmt = params.colorTint * 0.3f;
                        colorR = colorR * (1.0f - tintAmt) + luma * tR * tintAmt;
                        colorG = colorG * (1.0f - tintAmt) + luma * tG * tintAmt;
                        colorB = colorB * (1.0f - tintAmt) + luma * tB * tintAmt;
                    }

                    // Light leak
                    if (params.lightLeak > 0.001f)
                    {
                        // The Background controls move the leak with the backdrop:
                        // rotate/scale about the centre, blur widens and softens it.
                        float lu, lv;
                        backgroundSpace(warpedU, warpedV, lu, lv);
                        // Radial gradient from top-right corner
                        float dx = lu - 1.0f;
                        float dy = lv - 0.0f;
                        float dist = std::sqrt(dx * dx + dy * dy) / leakSpread;
                        float leakMask = 1.0f - std::clamp(dist * 1.5f, 0.0f, 1.0f);
                        leakMask *= leakMask;
                        // Also add a smaller leak from bottom-left
                        float dx2 = lu - 0.0f;
                        float dy2 = lv - 1.0f;
                        float dist2 = std::sqrt(dx2 * dx2 + dy2 * dy2) / leakSpread;
                        float leakMask2 = 1.0f - std::clamp(dist2 * 2.0f, 0.0f, 1.0f);
                        leakMask2 *= leakMask2 * 0.5f;
                        float totalLeak = (leakMask + leakMask2) * params.lightLeak * leakPeak;
                        colorR += leakR * totalLeak;
                        colorG += leakG * totalLeak;
                        colorB += leakB * totalLeak;
                    }

                    // Film grain
                    if (params.filmGrain > 0.001f)
                    {
                        float grain = (hwNoise2dQ((float)px * 0.5f + grainJump[0], (float)py * 0.5f + grainJump[1], noiseCell) - 0.5f) * params.filmGrain * 0.4f;
                        colorR += grain;
                        colorG += grain;
                        colorB += grain;
                    }

                }

                const auto baseColour = palette.mapCoverage(colorR, colorG, colorB);
                colorR = baseColour[0]; colorG = baseColour[1]; colorB = baseColour[2];

                // Ink is pigment on the shared background, not another light
                // added to the CRT. Keep camera framing, then grade/frame the
                // blended material through the same path as every other look.
                // CRT texture over materials: sample the materials through
                // the tube's curvature (and signal below), in proportion.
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

                // The materials at a point, blended over `crt` (the CRT colour
                // here). Sampled again at offsets for RGB split.
                const float materialWeight = juce::jmax(ink ? effects.inkAmount : 0.0f,
                                                        cutPaper ? effects.cutAmount : 0.0f);
                MaterialColour paperBase = palette.background;
                const auto materialAt = [&](float mu, float mv, float pu, float pv, MaterialColour crt)
                {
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

                    // The bare paper: Atmosphere > Gradient colours it (a
                    // tinted sheet on light paper, a glowing backdrop on dark
                    // paper) and the lyric shadow falls on it.
                    MaterialColour paper = palette.background;
                    bool tinted = false;
                    if (effects.gradientAmount > 0.001f)
                    {
                        const float blend = juce::jlimit(0.0f, 1.0f,
                            (mu - 0.5f) * gradientX + (mv - 0.5f) * gradientY + 0.5f);
                        if (lightPaper)
                            paper = mixMaterial(palette.background, mixMaterial(paperTint1, paperTint2, blend),
                                                effects.gradientAmount);
                        else
                            paper = { palette.background[0] + (backdropR1 + (backdropR2 - backdropR1) * blend) * effects.gradientAmount,
                                      palette.background[1] + (backdropG1 + (backdropG2 - backdropG1) * blend) * effects.gradientAmount,
                                      palette.background[2] + (backdropB1 + (backdropB2 - backdropB1) * blend) * effects.gradientAmount };
                        tinted = true;
                    }
                    if (needShadow && shadowRgb.w > 0)
                    {
                        float sr, sg, sb, su, sv;
                        backgroundSpace(mu, mv, su, sv);
                        shadowRgb.sampleBilinear(su, sv, sr, sg, sb);
                        const float shade = juce::jlimit(0.0f, 1.0f, juce::jmax(sr, sg, sb) * 1.3f);
                        if (shade > 0.002f)
                        {
                            paper = mixMaterial(paper, palette.foreground, shade * 0.55f);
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
                };
                if (ink || cutPaper)
                {
                    const MaterialColour crt { colorR, colorG, colorB };
                    auto mixed = materialAt(materialU, materialV, paperU, paperV, crt);
                    if (params.chromatic > 0.005f)
                    {
                        // CRT texture > RGB split reaches the materials too.
                        const float split = chromaticOffset;
                        mixed[0] = materialAt(materialU + split, materialV, paperU + split, paperV, crt)[0];
                        mixed[2] = materialAt(materialU - split, materialV, paperU - split, paperV, crt)[2];
                    }
                    colorR = mixed[0]; colorG = mixed[1]; colorB = mixed[2];
                }

                if (signal > 0.0f)
                {
                    // The tube's signal over the material colours, in palette
                    // terms: dark lines and noise pull toward the background.
                    const auto towards = [&](const MaterialColour& target, float amount)
                    {
                        colorR += (target[0] - colorR) * amount;
                        colorG += (target[1] - colorG) * amount;
                        colorB += (target[2] - colorB) * amount;
                    };
                    if (tubeU < 0.0f || tubeU > 1.0f || tubeV < 0.0f || tubeV > 1.0f)
                        towards(palette.background, signal);
                    if (needScanlines)
                    {
                        float scanline = std::sin(tubeV * (float)height * 1.5f) * 0.5f + 0.5f;
                        scanline = std::pow(scanline, scanPow);
                        const float scanMix = 1.0f - params.scanlines + params.scanlines * scanline;
                        towards(palette.background, (1.0f - scanMix) * signal);
                    }
                    if (needNoise)
                    {
                        const float n1 = hwNoise2dQ(tubeU * (float)width * 0.5f + noiseJump[0],
                                                    tubeV * (float)height * 0.5f + noiseJump[1], noiseCell);
                        const float n2 = hwNoise2dQ(tubeU * (float)width + noiseJump[2],
                                                    tubeV * (float)height + noiseJump[3], noiseCell);
                        const float noiseVal = (n1 + n2 * 0.5f) * 0.33f;
                        towards(palette.mapCoverage(noiseVal, noiseVal, noiseVal), noiseMix * signal);
                    }
                    if (needStatic)
                    {
                        const float csn1 = hwNoise2dQ(tubeU * (float)width * 0.3f + staticJump[0],
                                                      tubeV * (float)height * 0.3f + staticJump[1], noiseCell);
                        const float csn2 = hwNoise2dQ(tubeU * (float)width * 0.7f + staticJump[2],
                                                      tubeV * (float)height * 0.7f + staticJump[3], noiseCell);
                        const float staticColor = (csn1 + csn2 * 0.5f) * 0.5f * params.staticBrightness;
                        // Like the CRT's static, it stays off the letters.
                        const auto luma = [](float r, float g, float b) { return r * 0.2126f + g * 0.7152f + b * 0.0722f; };
                        const float span = juce::jmax(0.1f, std::abs(luma(palette.foreground[0], palette.foreground[1], palette.foreground[2])
                                                                     - luma(paperBase[0], paperBase[1], paperBase[2])));
                        const float letter = juce::jlimit(0.0f, 1.0f, std::abs(luma(colorR, colorG, colorB)
                                                                             - luma(paperBase[0], paperBase[1], paperBase[2])) / span);
                        towards(palette.mapCoverage(staticColor, staticColor, staticColor),
                                params.crtStatic * signal * (1.0f - letter * 0.8f));
                    }
                }

                if (materialWeight > 0.0f)
                {
                    // Scene & light over the materials, in palette terms like
                    // the CRT layer: light leak and film grain push toward the
                    // foreground; scene tint shifts the colours.
                    const float spanR = palette.foreground[0] - palette.background[0];
                    const float spanG = palette.foreground[1] - palette.background[1];
                    const float spanB = palette.foreground[2] - palette.background[2];
                    if (params.lightLeak > 0.001f)
                    {
                        float lu, lv;
                        backgroundSpace(tubeU, tubeV, lu, lv);
                        const float d1 = std::sqrt((lu - 1.0f) * (lu - 1.0f) + lv * lv) / leakSpread;
                        float mask1 = 1.0f - std::clamp(d1 * 1.5f, 0.0f, 1.0f);
                        mask1 *= mask1;
                        const float d2 = std::sqrt(lu * lu + (lv - 1.0f) * (lv - 1.0f)) / leakSpread;
                        float mask2 = 1.0f - std::clamp(d2 * 2.0f, 0.0f, 1.0f);
                        mask2 *= mask2 * 0.5f;
                        const float leak = (mask1 + mask2) * params.lightLeak * leakPeak * materialWeight;
                        colorR += spanR * leakR * leak; colorG += spanG * leakG * leak; colorB += spanB * leakB * leak;
                    }
                    if (params.filmGrain > 0.001f)
                    {
                        const float grain = (hwNoise2dQ((float)px * 0.5f + grainJump[0], (float)py * 0.5f + grainJump[1], noiseCell) - 0.5f)
                                          * params.filmGrain * 0.4f * materialWeight;
                        colorR += spanR * grain; colorG += spanG * grain; colorB += spanB * grain;
                    }
                    if (params.colorTint > 0.001f)
                    {
                        const float luma = colorR * 0.299f + colorG * 0.587f + colorB * 0.114f;
                        const float tintAmt = params.colorTint * 0.3f * materialWeight;
                        colorR = colorR * (1.0f - tintAmt) + luma * tR * tintAmt;
                        colorG = colorG * (1.0f - tintAmt) + luma * tG * tintAmt;
                        colorB = colorB * (1.0f - tintAmt) + luma * tB * tintAmt;
                    }
                }

                if (effects.vignetteAmount > 0.001f)
                {
                    const float x = (float)px / width - 0.5f;
                    const float y = (float)py / height - 0.5f;
                    const float edge = juce::jlimit(0.0f, 1.0f, (x * x + y * y) * 2.0f);
                    const float shading = 1.0f - effects.vignetteAmount * edge * edge;
                    colorR = palette.background[0] + (colorR - palette.background[0]) * shading;
                    colorG = palette.background[1] + (colorG - palette.background[1]) * shading;
                    colorB = palette.background[2] + (colorB - palette.background[2]) * shading;
                }

                if (needGrade)
                {
                    colorR *= exposureGain * (1.0f + effects.gradeWarmth * 0.25f);
                    colorG *= exposureGain;
                    colorB *= exposureGain * (1.0f - effects.gradeWarmth * 0.25f);
                    const float luma = colorR * 0.2126f + colorG * 0.7152f + colorB * 0.0722f;
                    const auto grade = [&](float channel)
                    {
                        const float saturated = luma + (channel - luma) * effects.gradeSaturation;
                        return (saturated - 0.18f) * effects.gradeContrast + 0.18f;
                    };
                    colorR = grade(colorR);
                    colorG = grade(colorG);
                    colorB = grade(colorB);
                }

                uint8_t or_ = (uint8_t)(std::clamp(colorR, 0.0f, 1.0f) * 255.0f);
                uint8_t og   = (uint8_t)(std::clamp(colorG, 0.0f, 1.0f) * 255.0f);
                uint8_t ob   = (uint8_t)(std::clamp(colorB, 0.0f, 1.0f) * 255.0f);
                outRow[px].setARGB(255, or_, og, ob);
            }
        };

        runRowsParallel(processRow, height, numThreads);
    }

    return outputImg;
}
}
