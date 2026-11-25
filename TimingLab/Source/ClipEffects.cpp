#include "ClipEffects.h"
#include "AudioVisual.h"
#include "MaterialMath.h"
#include "RenderKit.h"
#include <cmath>

using namespace RenderKit;

namespace ClipEffects
{
bool changesPicture(const LookParams& p, bool withAudio)
{
    const auto& e = p.effects;
    return p.glow > 0.01f || p.bloom > 0.01f || p.scanlines > 0.005f || p.warp > 0.005f || p.chromatic > 0.005f
        || p.noise > 0.005f || p.crtStatic > 0.01f || p.filmGrain > 0.001f || e.prismAmount > 0.001f
        || e.echoAmount > 0.001f || p.opacity < 0.999f || (withAudio && AudioVisual::active(e));
}

namespace
{
float smoothstep(float edge0, float edge1, float x)
{
    const float t = juce::jlimit(0.0f, 1.0f, (x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}
}

juce::Image apply(const juce::Image& picture, const LookParams& look, const Frame& frame, const LayerChannel* matte)
{
    if (!picture.isValid()) return picture;
    const int width = picture.getWidth(), height = picture.getHeight();
    if (matte != nullptr && matte->size() != (size_t)width * (size_t)height) matte = nullptr;
    if (!changesPicture(look, frame.audio != nullptr))
    {
        if (matte == nullptr) return picture;
        // Nothing to do but the cut-out's matte.
        auto masked = picture.createCopy();
        juce::Image::BitmapData pixels(masked, juce::Image::BitmapData::readWrite);
        runRowsParallel([&](int y)
        {
            auto* row = reinterpret_cast<juce::PixelARGB*>(pixels.getLinePointer(y));
            const float* keepRow = matte->data() + (size_t)y * (size_t)width;
            for (int x = 0; x < width; ++x)
            {
                const float keep = keepRow[x];
                if (keep >= 0.999f) continue;
                const auto scaled = [keep](juce::uint8 value) { return (juce::uint8)juce::roundToInt((float)value * keep); };
                row[x].setARGB(scaled(row[x].getAlpha()), scaled(row[x].getRed()), scaled(row[x].getGreen()), scaled(row[x].getBlue()));
            }
        }, height, renderThreadCount(frame.threads));
        return masked;
    }
    const int threads = renderThreadCount(frame.threads);
    const float quality = juce::jlimit(0.05f, 1.0f, frame.quality);
    const auto& e = look.effects;
    const float t = (float)frame.time;

    // Audio response (Movement), half steady and half audio-shaped, as the lyric's.
    const float sensitivity = look.sensitivity;
    const auto shaped = [](float level) { return level + (1.0f - level) * 0.5f; };
    const float specBass = shaped(frame.bass * look.bassSens), specMid = shaped(frame.mid * look.midSens);
    const float specTreble = shaped(frame.treble * look.trebleSens);

    // The picture as float channels (premultiplied), and its alpha (a layer
    // of one channel: only its first is made, as only that one is sampled).
    FloatRgb colour, cover;
    colour.resizeForOverwrite(width, height);
    cover.w = width;
    cover.h = height;
    cover.r.resize((size_t)width * (size_t)height); // (Written in full below.)
    {
        const juce::Image::BitmapData pixels(picture, juce::Image::BitmapData::readOnly);
        runRowsParallel([&](int y)
        {
            const auto* row = reinterpret_cast<const juce::PixelARGB*>(pixels.getLinePointer(y));
            const size_t offset = (size_t)y * (size_t)width;
            for (int x = 0; x < width; ++x)
            {
                const auto& p = row[x];
                colour.r[offset + (size_t)x] = p.getRed() / 255.0f;
                colour.g[offset + (size_t)x] = p.getGreen() / 255.0f;
                colour.b[offset + (size_t)x] = p.getBlue() / 255.0f;
                cover.r[offset + (size_t)x] = p.getAlpha() / 255.0f;
            }
        }, height, threads);
    }
    // A cut-out's matte, sampled where the effects look: as the alpha is
    // (the same size, so the same footprint), from the matte itself.
    const auto keepAt = [&](float u, float v)
    {
        if (matte == nullptr) return 1.0f;
        return FloatRgb::channel(*matte, cover.tapAt(u, v));
    };

    // Light: the picture's highlights, blurred into a glow and a bloom.
    const bool needGlow = look.glow > 0.01f, needBloom = look.bloom > 0.01f;
    FloatRgb glowRgb, bloomRgb;
    const float glowMul = look.glow * 1.2f * (1.0f + specMid * sensitivity);
    const float bloomMul = look.bloom * 1.1f * (1.0f + specTreble * sensitivity);
    if (needGlow || needBloom)
    {
        FloatRgb highlights;
        highlights.resizeForOverwrite(width, height);
        runRowsParallel([&](int y)
        {
            for (size_t i = (size_t)y * (size_t)width, end = i + (size_t)width; i < end; ++i)
            {
                const float luma = 0.2126f * colour.r[i] + 0.7152f * colour.g[i] + 0.0722f * colour.b[i];
                // (A cut-out: its subject's highlights alone.)
                const float keep = smoothstep(0.45f, 1.0f, luma) * (matte != nullptr ? (*matte)[i] : 1.0f);
                highlights.r[i] = colour.r[i] * keep;
                highlights.g[i] = colour.g[i] * keep;
                highlights.b[i] = colour.b[i] * keep;
            }
        }, height, threads);
        FloatRgb small;
        downsampleBox(highlights, small, juce::jmax(1, height / 270), frame.threads);
        if (needGlow) computeGlowFloat(small, glowRgb, look.glow * 0.015f * (1.0f + specBass * sensitivity), threads);
        if (needBloom) computeBloomFloat(small, bloomRgb, look.bloom * 0.03f, threads);
    }

    // Visualizers: light over the picture, in their own colours.
    FloatRgb vizRgb;
    if (frame.audio != nullptr && AudioVisual::active(e))
    {
        juce::Image visuals(juce::Image::ARGB, width, height, true, RenderKit::LayerImageType());
        drawInBands(visuals, [&](juce::Graphics& vg)
        {
            vg.fillAll(juce::Colours::black);
            AudioVisual::draw(vg, width, height, e, *frame.audio, 1.0f, frame.time, AudioVisual::Layer::all);
        }, renderThreadCount(frame.threads));
        textImageToFloatRgb(visuals, vizRgb, 0, 0, frame.threads);
    }

    // The CRT texture's constants, as the lyric's (LookRenderer::prepareShading).
    const float chromaticOffset = look.chromatic * 0.008f * (1.0f + specBass * sensitivity * 0.5f);
    const float prismAngle = juce::degreesToRadians(e.prismAngle);
    const float prismX = std::cos(prismAngle) * e.prismAmount * 0.045f, prismY = std::sin(prismAngle) * e.prismAmount * 0.045f;
    const bool needSplit = chromaticOffset > 1.0e-5f || e.prismAmount > 0.001f;
    const float echoOffset = e.echoSpread * 0.12f;
    const float echoAmount = e.echoAmount * 0.6f;
    const bool needScanlines = look.scanlines > 0.005f;
    const float scanPow = 1.8f - look.scanlines * 1.5f;
    const float noiseMix = look.noise * 0.5f;
    const float noiseCell = quality < 0.999f ? juce::jmax(1.0f, 1.0f / quality) : 1.0f;
    const bool needNoise = look.noise > 0.005f, needStatic = look.crtStatic > 0.01f, needGrain = look.filmGrain > 0.001f;
    const float bassMul = 1.0f + specBass * sensitivity * 0.05f;
    const int noiseFrame = (int)std::floor(juce::jmax(0.0f, t) * 30.0f);
    const auto jump = [noiseFrame](int salt) { return MaterialMath::hash(noiseFrame, salt) * 997.0f; };
    const float noiseJump[4] { jump(1), jump(2), jump(3), jump(4) };
    const float staticJump[4] { jump(5), jump(6), jump(7), jump(8) };
    const float grainJump[2] { jump(9), jump(10) };
    const float opacity = juce::jlimit(0.0f, 1.0f, look.opacity);

    juce::Image result(juce::Image::ARGB, width, height, true, RenderKit::LayerImageType());
    juce::Image::BitmapData out(result, juce::Image::BitmapData::writeOnly);
    runRowsParallel([&](int py)
    {
        auto* row = reinterpret_cast<juce::PixelARGB*>(out.getLinePointer(py));
        for (int px = 0; px < width; ++px)
        {
            const float u = ((float)px + 0.5f) / (float)width, v = ((float)py + 0.5f) / (float)height;
            float wu = u, wv = v;
            if (look.warp > 0.005f) hwCrtWarp(u, v, look.warp, wu, wv);
            // Beyond the curved tube: nothing.
            if (wu < 0.0f || wu > 1.0f || wv < 0.0f || wv > 1.0f)
            {
                row[px].setARGB(0, 0, 0, 0);
                continue;
            }
            float r, g, b, a;
            cover.sampleBilinearR(wu, wv, a);
            // A cut-out: how much of the subject is here.
            const float here = keepAt(wu, wv);
            if (needSplit)
            {
                const float ru = wu + chromaticOffset + prismX, rv = wv + prismY;
                const float bu = wu - chromaticOffset - prismX, bv = wv - prismY;
                colour.sampleBilinearR(ru, rv, r);
                colour.sampleBilinearG(wu, wv, g);
                colour.sampleBilinearB(bu, bv, b);
                if (matte != nullptr)
                {
                    // Each channel is there where the subject is, here or where
                    // the channel was moved from: inside the subject the clip's
                    // own split picture, outside it the subject's fringes.
                    const float keepR = juce::jmax(here, keepAt(ru, rv)), keepB = juce::jmax(here, keepAt(bu, bv));
                    r *= keepR;
                    g *= here;
                    b *= keepB;
                    a *= juce::jmax(here, keepR, keepB);
                }
            }
            else
            {
                colour.sampleBilinear(wu, wv, r, g, b);
                r *= here; g *= here; b *= here; a *= here;
            }

            // Echo: two ghosts of the picture, off to either side.
            if (echoAmount > 0.0f)
            {
                float r1, g1, b1, r2, g2, b2;
                colour.sampleBilinear(wu - echoOffset, wv - echoOffset * 0.22f, r1, g1, b1);
                colour.sampleBilinear(wu + echoOffset * 0.72f, wv + echoOffset * 0.16f, r2, g2, b2);
                // (A cut-out: ghosts of the subject, and inside it the clip's own.)
                const float keep1 = matte != nullptr ? juce::jmax(here, keepAt(wu - echoOffset, wv - echoOffset * 0.22f)) : 1.0f;
                const float keep2 = matte != nullptr ? juce::jmax(here, keepAt(wu + echoOffset * 0.72f, wv + echoOffset * 0.16f)) : 1.0f;
                const float first = (0.2126f * r1 + 0.7152f * g1 + 0.0722f * b1) * keep1;
                const float second = (0.2126f * r2 + 0.7152f * g2 + 0.0722f * b2) * keep2;
                r += (first * 0.30f + second * 0.85f) * echoAmount;
                g += (first * 0.65f + second * 0.25f) * echoAmount;
                b += (first * 0.95f + second * 0.70f) * echoAmount;
            }

            if (needScanlines)
            {
                float scanline = std::sin(wv * (float)height * 1.5f) * 0.5f + 0.5f;
                scanline = std::pow(scanline, scanPow);
                const float mix = 1.0f - look.scanlines + look.scanlines * scanline;
                const float flicker = std::sin(t * 120.0f + wv * 200.0f) * 0.004f * look.scanlines * a;
                r = r * mix + flicker;
                g = g * mix + flicker;
                b = b * mix + flicker;
            }
            if (needGlow)
            {
                float gr, gg, gb;
                glowRgb.sampleBilinear(wu, wv, gr, gg, gb);
                r += gr * glowMul; g += gg * glowMul; b += gb * glowMul;
            }
            if (needBloom)
            {
                float br, bg, bb;
                bloomRgb.sampleBilinear(wu, wv, br, bg, bb);
                r += br * bloomMul; g += bg * bloomMul; b += bb * bloomMul;
            }
            if (vizRgb.w > 0)
            {
                float vr, vg, vb;
                vizRgb.sampleBilinear(wu, wv, vr, vg, vb);
                r += vr; g += vg; b += vb;
            }
            r *= bassMul; g *= bassMul; b *= bassMul;
            // Light reaches past the picture's edge (a glow around a subject):
            // where it does, it is the cover there.
            a = juce::jlimit(0.0f, 1.0f, juce::jmax(a, r, g, b));
            if (needNoise)
            {
                const float n1 = hwNoise2dQ(wu * (float)width * 0.5f + noiseJump[0], wv * (float)height * 0.5f + noiseJump[1], noiseCell);
                const float n2 = hwNoise2dQ(wu * (float)width + noiseJump[2], wv * (float)height + noiseJump[3], noiseCell);
                const float n = (n1 + n2 * 0.5f) * 0.33f * a;
                r = r * (1.0f - noiseMix) + n * noiseMix;
                g = g * (1.0f - noiseMix) + n * noiseMix;
                b = b * (1.0f - noiseMix) + n * noiseMix;
            }
            if (needStatic)
            {
                const float s1 = hwNoise2dQ(wu * (float)width * 0.3f + staticJump[0], wv * (float)height * 0.3f + staticJump[1], noiseCell);
                const float s2 = hwNoise2dQ(wu * (float)width * 0.7f + staticJump[2], wv * (float)height * 0.7f + staticJump[3], noiseCell);
                const float level = (s1 + s2 * 0.5f) * 0.5f * look.staticBrightness * a;
                const float mix = look.crtStatic;
                r = r * (1.0f - mix) + level * mix;
                g = g * (1.0f - mix) + level * mix;
                b = b * (1.0f - mix) + level * mix;
            }
            if (needGrain)
            {
                const float grain = (hwNoise2dQ((float)px * 0.5f + grainJump[0], (float)py * 0.5f + grainJump[1], noiseCell) - 0.5f)
                                  * look.filmGrain * 0.4f * a;
                r += grain; g += grain; b += grain;
            }
            a *= opacity;
            r *= opacity; g *= opacity; b *= opacity;
            const auto channel = [a](float value) { return (juce::uint8)juce::roundToInt(juce::jlimit(0.0f, a, value) * 255.0f); };
            row[px].setARGB((juce::uint8)juce::roundToInt(a * 255.0f), channel(r), channel(g), channel(b));
        }
    }, height, threads);
    return result;
}
}
