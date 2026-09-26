#include "CutPaperStage.h"
#include "MaterialGlyphField.h"
#include "StyleLayout.h"
#include "MaterialMath.h"

using namespace MaterialMath;

CutPaperStageFrame::CutPaperStageFrame(const juce::String& text, const CrtParams& params,
                                     const LyricRenderContext& context, int width, int height,
                                     float bass, float treble, const juce::String& fontKey)
    : effects(params.effects), palette(params.textHue, params.textSaturation, effects),
      accent(palette.shiftedPigment(48.0f))
{
    aspect = (float)width / height;
    pixelWidth = juce::jmax(0.65f, 700.0f / height);
    opacity = params.opacity * juce::jlimit(0.0f, 1.0f, params.textBrightness);
    typeScale = juce::jlimit(0.35f, 2.5f, params.textSize / 100.0f);
    words = PosedLayout::stage(text, params, context, width, height, bass, treble, fontKey).words;
}

CutPaperStageFrame::CutPaperStageFrame(const PosedLayout& layout, const CrtParams& params, int width, int height)
    : effects(params.effects), palette(params.textHue, params.textSaturation, effects),
      accent(palette.shiftedPigment(48.0f)), words(layout.words)
{
    aspect = (float)width / height;
    pixelWidth = juce::jmax(0.65f, 700.0f / height);
    opacity = params.opacity * juce::jlimit(0.0f, 1.0f, params.textBrightness);
    typeScale = juce::jlimit(0.35f, 2.5f, params.textSize / 100.0f);
}

MaterialColour CutPaperStageFrame::sample(float u, float v, float paperU, float paperV) const
{
    const float paperX = paperU * aspect * 700.0f, paperY = paperV * 700.0f;
    const float fibre = noise(paperX * 0.32f, paperY * 0.075f);
    auto colour = mixMaterial(palette.background, palette.foreground, fibre * effects.cutGrain * 0.04f);
    const float x = (u - 0.5f) * aspect * 700.0f, y = (v - 0.5f) * 700.0f;
    for (const auto& word : words)
    {
        const float dx = x - word.x, dy = y - word.y;
        if (word.alpha == 0.0f || std::abs(dx) > word.radius || std::abs(dy) > word.radius) continue;
        const float localX = (dx * word.cosine + dy * word.sine) / word.scale;
        const float localY = (-dx * word.sine + dy * word.cosine) / word.scale;
        const float centreU = (word.glyph->left + word.glyph->right) * 0.5f;
        const float centreV = (word.glyph->top + word.glyph->bottom) * 0.5f;
        const float rough = (noise(localX * 0.23f + word.seed, localY * 0.23f) - 0.5f)
                           * effects.cutRoughness * typeScale * 4.0f;
        const auto distance = [&](float offsetX, float offsetY)
        {
            return word.glyph->sample(centreU + (localX - offsetX) / word.glyph->width,
                                     centreV + (localY - offsetY) / 700.0f) + rough;
        };
        const float aa = pixelWidth / word.scale;
        const auto deposit = [&](const MaterialColour& dye, float coverage)
        {
            colour = mixMaterial(colour, dye, juce::jlimit(0.0f, 1.0f, coverage * word.alpha * opacity));
        };
        const float lift = effects.cutLayers * typeScale;
        if (lift > 0.0f)
        {
            deposit(palette.foreground, (1.0f - smooth(-aa, 5.0f + aa, distance(lift * 10, lift * 13)))
                                         * effects.cutLayers * 0.22f);
            for (int layer = 2; layer >= 1; --layer)
                deposit(mixMaterial(palette.background, palette.foreground, 0.3f + layer * 0.17f),
                    1.0f - smooth(-aa, aa, distance(lift * layer * 3, lift * layer * 3.5f)));
        }
        if (effects.cutPrint > 0.0f)
            deposit(accent, (1.0f - smooth(-aa, aa,
                distance(effects.cutPrint * 8.0f * typeScale, -effects.cutPrint * 3.0f * typeScale))) * 0.55f);
        const float coverage = 1.0f - smooth(-aa, aa, distance(0, 0));
        const float grain = noise(localX * 0.36f + word.seed, localY * 0.13f);
        deposit(mixMaterial(palette.foreground, palette.background, grain * effects.cutGrain * 0.13f), coverage);
    }
    return colour;
}
