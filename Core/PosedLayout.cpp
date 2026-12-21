#include "PosedLayout.h"
#include "LyricText.h"
#include "MaterialGlyphField.h"
#include "MaterialMath.h"
#include "LetterStyle.h"
#include <optional>

using namespace MaterialMath;

juce::StringArray PosedLayout::pieces(const juce::String& text)
{
    auto tokens = juce::StringArray::fromTokens(text, " \t\r\n", "");
    tokens.removeEmptyStrings();
    // Bound per-pixel work for huge pasted cues without dropping any words:
    // beyond 32 pieces, adjacent words share a paper fragment.
    const int groupSize = juce::jmax(1, (tokens.size() + 31) / 32);
    juce::StringArray result;
    for (int i = 0; i < tokens.size(); i += groupSize)
        result.add(tokens.joinIntoString(" ", i, juce::jmin(groupSize, tokens.size() - i)));
    return result;
}

PosedLayout PosedLayout::stage(const juce::String& text, const LookParams& params,
                               const LyricRenderContext& context, int width, int height,
                               float bass, float treble, const juce::String& fontKey)
{
    PosedLayout result;
    const auto& effects = params.effects;
    const float aspect = (float)width / height;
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
        if (!textFont) textFont = LyricText::createFont(params, params.textSize);
        auto glyphParams = params;
        const float measuredWidth = juce::GlyphArrangement::getStringWidth(*textFont, word);
        // Rasterise the entire word before fitting it to the stage. A long
        // word must not be clipped to the viewport before layout can shrink it.
        glyphParams.textSize *= juce::jmin(1.0f, 3900.0f / juce::jmax(1.0f, measuredWidth));
        const int glyphWidth = juce::jmax(fieldWidth,
            (int)std::ceil(juce::jmin(3900.0f, measuredWidth)) + 128);
        // A wide margin: glow and bloom halos read distances well past the ink.
        auto field = std::make_shared<MaterialGlyphField>(word, glyphParams, glyphWidth, fontKey, 160);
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
        const auto pieces = PosedLayout::pieces(cueText);
        if (pieces.isEmpty()) return;

        const float availableWidth = aspect * 700.0f * 0.80f;
        const float gap = params.textSize * 0.32f;
        const float lineHeight = params.textSize * juce::jmax(1.25f, params.lineSpacing);
        // Pieces that begin a script line (or a row Auto wrap already broke)
        // start a new row; Typography > Auto wrap also breaks rows by width.
        std::vector<bool> startsLine((size_t)pieces.size(), false);
        {
            auto tokens = juce::StringArray::fromTokens(cueText, " \t\r\n", "");
            tokens.removeEmptyStrings();
            const int groupSize = juce::jmax(1, (tokens.size() + 31) / 32);
            int token = 0;
            for (const auto& line : juce::StringArray::fromLines(cueText))
            {
                auto words = juce::StringArray::fromTokens(line, " \t\r", "");
                words.removeEmptyStrings();
                if (words.isEmpty()) continue;
                if (token > 0 && token % groupSize == 0 && token / groupSize < pieces.size())
                    startsLine[(size_t)(token / groupSize)] = true;
                token += words.size();
            }
        }
        const bool wrapByWidth = effects.autoWrap >= 0.5f;
        std::vector<float> rowWidths { 0.0f };
        std::vector<PosedWord> staged;
        // Melisma widens a held word; its neighbours make room for it.
        const bool holding = exitProgress <= 0.0f && effects.melAmount > 0.0f;
        const LetterStyle::Frame letters { params, context, bass, treble };
        for (const auto& piece : pieces)
        {
            PosedWord word;
            word.text = piece;
            word.piece = (int)staged.size();
            word.outgoing = exitProgress > 0.0f;
            word.glyph = getField(piece);
            word.width = (word.glyph->right - word.glyph->left) * word.glyph->width;
            // Ransom's larger letters and scraps overhang a word's edges.
            word.width += params.textSize * 0.22f * effects.ranChaos * (0.5f + effects.ranSize * 0.5f + effects.ranScraps * 0.4f);
            if (holding)
            {
                if (!textFont) textFont = LyricText::createFont(params, params.textSize);
                auto wordFrame = letters;
                wordFrame.wordOffset = word.piece;
                wordFrame.cueWords = pieces.size();
                word.width += LetterStyle::heldExtraWidth(piece, *textFont, wordFrame,
                                                          word.piece == pieces.size() - 1);
            }
            if (rowWidths.back() > 0.0f
                && (startsLine[(size_t)word.piece] || (wrapByWidth && rowWidths.back() + gap + word.width > availableWidth)))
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
        const int poseIndex = timed ? (int)std::floor(elapsed / hold) : 0;
        // Half the visible stage, for finding where a word enters the frame.
        const float halfWidth = aspect * 350.0f, halfHeight = 350.0f;
        for (size_t i = 0; i < staged.size(); ++i)
        {
            auto& word = staged[i];
            const int seed = cueIndex * 73 + (int)i * 31;
            word.seed = (float)seed;
            const float stagger = staged.size() > 1 ? (float)i / (staged.size() - 1) * 0.25f : 0.0f;
            // Where the word lands (rest layout plus scatter), then how far it
            // travels: in from just beyond the frame edge it arrives from.
            float landX = (word.x - rowWidths[(size_t)word.row] * 0.5f) * layoutScale;
            float landY = (word.row - ((float)rowWidths.size() - 1.0f) * 0.5f) * lineHeight * layoutScale;
            landX += (hash(seed, 4) - 0.5f) * effects.cutScatter * params.textSize * 0.20f * layoutScale;
            landY += (hash(seed, 9) - 0.5f) * effects.cutScatter * params.textSize * 0.32f * layoutScale;
            const float glyphHalfHeight = (word.glyph->bottom - word.glyph->top) * 350.0f * layoutScale;
            const float reach = std::hypot(word.width * 0.5f * layoutScale, glyphHalfHeight) + 8.0f;
            float travel = 1.0e6f;
            if (std::abs(dx) > 0.001f)
                travel = juce::jmin(travel, ((dx > 0.0f ? landX + halfWidth : halfWidth - landX) + reach) / std::abs(dx));
            if (std::abs(dy) > 0.001f)
                travel = juce::jmin(travel, ((dy > 0.0f ? landY + halfHeight : halfHeight - landY) + reach) / std::abs(dy));
            if (travel > 1.0e5f) travel = 700.0f;
            // Stop-motion: a pose for about every 70 stage units travelled
            // (at least 3), so a long fall gets more frames than a short one.
            const int poses = juce::jlimit(3, 24, (int)std::round(travel / 70.0f) + 2);
            const float wordHold = juce::jmin(effects.cutPose, arrival / (float)poses);
            const float poseTime = timed ? std::floor((float)elapsed / wordHold) * wordHold : 0.0f;
            const float progress = !timed || elapsed >= arrival ? 1.0f : poseTime / arrival;
            const float phase = smooth(stagger, 1.0f, progress);
            const float remaining = (1.0f - phase) * (1.0f - phase);
            // Leaving moves off at once (eased out, barely staggered), so the
            // old words clear the frame before the new ones land.
            const float leave = exitProgress > 0.0f ? smooth(stagger * 0.3f, 1.0f, exitProgress) : 0.0f;
            const float departed = leave * (2.0f - leave);
            if (departed >= 1.0f) continue;
            // Starts beyond the frame, so it can be fully opaque throughout.
            word.alpha = 1.0f;
            word.x = landX;
            word.y = landY;
            word.x += (hash(seed, poseIndex + 101) - 0.5f) * (effects.cutScatter * 3.0f + bassPose * 16.0f);
            word.y += (hash(seed, poseIndex + 217) - 0.5f) * (effects.cutScatter * 3.0f + bassPose * 16.0f);
            word.x += dx * (departed * (aspect * 700.0f + word.width) - remaining * travel);
            word.y += dy * (departed * (700.0f + params.textSize) - remaining * travel);
            const float angle = juce::degreesToRadians(
                (hash(seed, 17) - 0.5f) * (effects.cutScatter * 16.0f
                                           + effects.cutTumble * 140.0f * (remaining + departed))
                + (hash(seed, poseIndex + 311) - 0.5f) * highPose * 10.0f);
            word.angle = angle;
            word.cosine = std::cos(angle); word.sine = std::sin(angle);
            word.scale = layoutScale;
            const float glyphHeight = (word.glyph->bottom - word.glyph->top) * 700.0f;
            word.radius = std::hypot(word.width, glyphHeight) * 0.5f * layoutScale + 45.0f;
            result.words.push_back(word);
        }
    };

    if (context.timed && context.previousCueIndex >= 0 && context.previousText.isNotEmpty())
    {
        // The outgoing cue leaves on the incoming cue's stop-motion clock and
        // is gone halfway through the new words' arrival. Drawn underneath them.
        const float exitTime = juce::jmax(0.005f, arrivalFor(context.duration) * 0.5f);
        const float hold = juce::jmin(effects.cutPose, exitTime / 3.0f);
        const float exitProgress = juce::jmax(0.001f,
            std::floor((float)context.elapsed / hold) * hold / exitTime);
        if (exitProgress < 1.0f)
            stageCue(context.previousText, context.previousCueIndex, true,
                     context.previousDuration + context.elapsed, context.previousDuration, exitProgress);
    }
    stageCue(text, context.cueIndex, context.timed, context.elapsed, context.duration, 0.0f);
    return result;
}
