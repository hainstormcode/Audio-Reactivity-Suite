#include "CutPaperStage.h"
#include "MaterialGlyphField.h"
#include "MaterialMath.h"
#include <optional>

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
    const int fieldWidth = juce::jlimit(1, 4096, juce::roundToInt(aspect * 700.0f));
    // Keyed by the inputs the measurement and raster depend on, so a hit
    // skips text shaping entirely; the font is only built on a miss.
    struct CachedWord
    {
        juce::String word, fontKey;
        float textSize, tracking, lineSpacing;
        int fontChoice, fieldWidth;
        std::shared_ptr<MaterialGlyphField> field;
    };
    static thread_local std::vector<CachedWord> cache;
    std::optional<juce::Font> textFont;
    auto getField = [&](const juce::String& word)
    {
        for (size_t i = 0; i < cache.size(); ++i)
        {
            const auto& entry = cache[i];
            if (entry.word == word && entry.textSize == params.textSize && entry.tracking == params.tracking
                && entry.lineSpacing == params.lineSpacing && entry.fontChoice == params.fontChoice
                && entry.fontKey == fontKey && entry.fieldWidth == fieldWidth)
            {
                auto match = cache[i];
                cache.erase(cache.begin() + (int)i);
                cache.insert(cache.begin(), match);
                return match.field;
            }
        }
        if (!textFont) textFont = CrtRenderer::createTextFont(params, params.textSize);
        auto glyphParams = params;
        const float measuredWidth = juce::GlyphArrangement::getStringWidth(*textFont, word);
        // Rasterise the entire word before fitting it to the stage. A long
        // word must not be clipped to the viewport before layout can shrink it.
        glyphParams.textSize *= juce::jmin(1.0f, 3900.0f / juce::jmax(1.0f, measuredWidth));
        const int glyphWidth = juce::jmax(fieldWidth,
            (int)std::ceil(juce::jmin(3900.0f, measuredWidth)) + 128);
        auto field = std::make_shared<MaterialGlyphField>(word, glyphParams, glyphWidth, fontKey);
        cache.insert(cache.begin(), { word, fontKey, params.textSize, params.tracking, params.lineSpacing,
                                      params.fontChoice, fieldWidth, field });
        if (cache.size() > 32) cache.pop_back();
        return field;
    };

    const float dx = std::cos(juce::degreesToRadians(effects.cutDirection));
    const float dy = std::sin(juce::degreesToRadians(effects.cutDirection));
    const float bassPose = std::round(juce::jlimit(0.0f, 1.0f,
        bass * params.bassSens * params.sensitivity) * 4.0f) * 0.25f * effects.cutAudio;
    const float highPose = std::round(juce::jlimit(0.0f, 1.0f,
        treble * params.trebleSens * params.sensitivity) * 4.0f) * 0.25f * effects.cutAudio;
    const auto arrivalFor = [&](double duration)
    {
        float arrival = effects.cutArrival;
        if (duration > 0.0) arrival = juce::jmin(arrival, (float)duration * 0.65f);
        return juce::jmax(0.005f, arrival);
    };

    // Stage one cue. An exiting cue keeps its settled layout and stop-motion
    // poses, then carries on in the arrival direction until it leaves frame.
    const auto stageCue = [&](const juce::String& cueText, int cueIndex, bool timed,
                              double elapsed, double duration, float exitProgress)
    {
        auto tokens = juce::StringArray::fromTokens(cueText, " \t\r\n", "");
        tokens.removeEmptyStrings();
        if (tokens.isEmpty()) return;
        // Bound per-pixel work for huge pasted cues without dropping any words:
        // beyond 32 pieces, adjacent words share a paper fragment.
        const int groupSize = juce::jmax(1, (tokens.size() + 31) / 32);
        juce::StringArray pieces;
        for (int i = 0; i < tokens.size(); i += groupSize)
            pieces.add(tokens.joinIntoString(" ", i, juce::jmin(groupSize, tokens.size() - i)));

        const float availableWidth = aspect * 700.0f * 0.80f;
        const float gap = params.textSize * 0.32f;
        const float lineHeight = params.textSize * juce::jmax(1.25f, params.lineSpacing);
        std::vector<float> rowWidths { 0.0f };
        std::vector<Word> staged;
        for (const auto& piece : pieces)
        {
            Word word;
            word.glyph = getField(piece);
            word.width = (word.glyph->right - word.glyph->left) * word.glyph->width;
            if (rowWidths.back() > 0.0f && rowWidths.back() + gap + word.width > availableWidth)
                rowWidths.push_back(0.0f);
            word.row = (int)rowWidths.size() - 1;
            word.x = rowWidths.back() + (rowWidths.back() > 0.0f ? gap : 0.0f) + word.width * 0.5f;
            rowWidths.back() = word.x + word.width * 0.5f;
            staged.push_back(word);
        }
        const float widest = *std::max_element(rowWidths.begin(), rowWidths.end());
        const float layoutScale = juce::jmin(1.0f, availableWidth / juce::jmax(1.0f, widest),
                                             440.0f / juce::jmax(1.0f, lineHeight * rowWidths.size()));
        const float arrival = arrivalFor(duration);
        const float hold = juce::jmin(effects.cutPose, arrival / 3.0f);
        const float poseTime = timed ? std::floor((float)elapsed / hold) * hold : 0.0f;
        const int poseIndex = timed ? (int)std::floor(elapsed / hold) : 0;
        const float progress = !timed || elapsed >= arrival ? 1.0f : poseTime / arrival;
        for (size_t i = 0; i < staged.size(); ++i)
        {
            auto& word = staged[i];
            const int seed = cueIndex * 73 + (int)i * 31;
            word.seed = (float)seed;
            const float stagger = staged.size() > 1 ? (float)i / (staged.size() - 1) * 0.25f : 0.0f;
            const float phase = smooth(stagger, 1.0f, progress);
            const float remaining = (1.0f - phase) * (1.0f - phase);
            // Leaving accelerates away, mirroring the arrival's settle.
            const float leave = exitProgress > 0.0f ? smooth(stagger, 1.0f, exitProgress) : 0.0f;
            const float departed = leave * leave;
            if (departed >= 1.0f) continue;
            word.alpha = smooth(0.0f, 0.16f, phase);
            word.x = (word.x - rowWidths[(size_t)word.row] * 0.5f) * layoutScale;
            word.y = (word.row - ((float)rowWidths.size() - 1.0f) * 0.5f) * lineHeight * layoutScale;
            word.x += (hash(seed, 4) - 0.5f) * effects.cutScatter * params.textSize * 0.20f * layoutScale;
            word.y += (hash(seed, 9) - 0.5f) * effects.cutScatter * params.textSize * 0.32f * layoutScale;
            word.x += (hash(seed, poseIndex + 101) - 0.5f) * (effects.cutScatter * 3.0f + bassPose * 16.0f);
            word.y += (hash(seed, poseIndex + 217) - 0.5f) * (effects.cutScatter * 3.0f + bassPose * 16.0f);
            word.x += dx * (departed - remaining) * (aspect * 700.0f + word.width);
            word.y += dy * (departed - remaining) * (700.0f + params.textSize);
            const float angle = juce::degreesToRadians(
                (hash(seed, 17) - 0.5f) * (effects.cutScatter * 16.0f
                                           + effects.cutTumble * 140.0f * (remaining + departed))
                + (hash(seed, poseIndex + 311) - 0.5f) * highPose * 10.0f);
            word.cosine = std::cos(angle); word.sine = std::sin(angle);
            word.scale = layoutScale;
            const float glyphHeight = (word.glyph->bottom - word.glyph->top) * 700.0f;
            word.radius = std::hypot(word.width, glyphHeight) * 0.5f * layoutScale + 45.0f;
            words.push_back(word);
        }
    };

    if (context.timed && context.previousCueIndex >= 0 && context.previousText.isNotEmpty())
    {
        // The outgoing cue leaves on the incoming cue's stop-motion clock and
        // is gone by the time the new words settle. Drawn underneath them.
        const float exitTime = arrivalFor(context.duration);
        const float hold = juce::jmin(effects.cutPose, exitTime / 3.0f);
        const float exitProgress = juce::jmax(0.001f,
            std::floor((float)context.elapsed / hold) * hold / exitTime);
        if (exitProgress < 1.0f)
            stageCue(context.previousText, context.previousCueIndex, true,
                     context.previousDuration + context.elapsed, context.previousDuration, exitProgress);
    }
    stageCue(text, context.cueIndex, context.timed, context.elapsed, context.duration, 0.0f);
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
