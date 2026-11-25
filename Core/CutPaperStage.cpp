#include "CutPaperStage.h"
#include "LyricText.h"
#include "MaterialGlyphField.h"
#include "PosedLayout.h"
#include "MaterialMath.h"
#include "RenderKit.h"
#include <algorithm>
#include <optional>

using namespace MaterialMath;

CutPaperStageFrame::CutPaperStageFrame(const juce::String& text, const LookParams& params,
                                     const LyricRenderContext& context, int width, int height,
                                     float bass, float treble, const juce::String& fontKey)
    : effects(params.effects), palette(params.textHue, params.textSaturation, effects),
      light(params, bass, 0.0f, treble), accent(palette.shiftedPigment(48.0f))
{
    words = PosedLayout::stage(text, params, context, width, height, bass, treble, fontKey).words;
    prepare(params, width, height);
}

CutPaperStageFrame::CutPaperStageFrame(const PosedLayout& layout, const LookParams& params, int width, int height,
                                       const LetterStyle::Frame* letters, const LetterStyle::Frame* leaving,
                                       float bass, float treble, float mid)
    : effects(params.effects), palette(params.textHue, params.textSaturation, effects),
      light(params, bass, mid, treble), accent(palette.shiftedPigment(48.0f)), words(layout.words)
{
    prepare(params, width, height);
    if (letters == nullptr || !LetterStyle::reshapes(params, letters->context)) return;
    // Each word is drawn on its own glyph raster, centred like its plain
    // field, so the staged pose places the styled letters exactly.
    int lastPiece = -1, lastLeavingPiece = -1;
    for (const auto& word : words)
        (word.outgoing ? lastLeavingPiece : lastPiece) = juce::jmax(word.outgoing ? lastLeavingPiece : lastPiece, word.piece);
    struct Cached { uint64_t key; std::shared_ptr<const MaterialGlyphField> field; };
    static thread_local std::vector<Cached> cache;
    // Ransom scraps are cut as their own paper pieces (a solid shape with
    // its shade), with knockout letters cut out of them.
    const bool withScraps = params.effects.ranChaos > 0.0f;
    styled.resize(words.size());
    scraps.resize(words.size());
    // Each word's mask (and its scraps') is drawn here, on this thread; the
    // fields of those not cached are then built at once on the render
    // threads (two exact distance transforms each: with letters that change
    // every frame, Decode or Melisma, all of a line's words were built one
    // after another on every frame). The masks use the renderer's reused
    // memory, not a fresh image each word and frame.
    struct Mask { juce::Image image; uint64_t key = 0; bool solid = false; float size = 0.0f;
                  std::shared_ptr<const MaterialGlyphField> field; };
    std::vector<Mask> masks;
    masks.reserve(words.size() * (withScraps ? 2 : 1));
    for (size_t i = 0; i < words.size(); ++i)
    {
        const auto& word = words[i];
        const auto& glyph = *word.glyph;
        juce::Image mask = RenderKit::layerImage(juce::Image::ARGB, glyph.width, 700, true), scrapMask;
        std::optional<juce::Graphics> scrapGraphics;
        if (withScraps)
        {
            scrapMask = RenderKit::layerImage(juce::Image::ARGB, glyph.width, 700, true);
            scrapGraphics.emplace(scrapMask);
            scrapGraphics->fillAll(juce::Colours::black);
        }
        {
            juce::Graphics g(mask);
            g.fillAll(juce::Colours::black);
            auto wordFrame = word.outgoing && leaving != nullptr ? *leaving : *letters;
            wordFrame.wordOffset = word.piece;
            wordFrame.cueWords = (word.outgoing ? lastLeavingPiece : lastPiece) + 1;
            LetterStyle::drawLine(g, word.text, LyricText::createFont(params, glyph.textSize),
                                  { 0.0f, 0.0f, (float)glyph.width, 700.0f }, {}, juce::Colours::white,
                                  wordFrame,
                                  word.outgoing && leaving == nullptr ? word.piece + 1000 : word.piece,
                                  !word.outgoing && word.piece == lastPiece, nullptr,
                                  scrapGraphics ? &*scrapGraphics : nullptr);
        }
        scrapGraphics.reset();
        masks.push_back({ mask, MaterialGlyphField::fingerprint(mask), false, glyph.textSize, nullptr });
        if (withScraps)
            masks.push_back({ scrapMask, MaterialGlyphField::fingerprint(scrapMask) ^ 0x9e3779b97f4a7c15ull, true, glyph.textSize, nullptr });
    }
    std::vector<size_t> missing;
    for (size_t m = 0; m < masks.size(); ++m)
    {
        for (const auto& entry : cache)
            if (entry.key == masks[m].key) { masks[m].field = entry.field; break; }
        // (A mask twice in the line is built once: the later one takes the first's.)
        if (masks[m].field == nullptr
            && std::none_of(missing.begin(), missing.end(), [&](size_t k) { return masks[k].key == masks[m].key; }))
            missing.push_back(m);
    }
    if (!missing.empty())
        RenderKit::runRowsParallel([&](int k)
    {
        auto& mask = masks[missing[(size_t)k]];
        mask.field = std::make_shared<const MaterialGlyphField>(mask.image, mask.size, mask.solid ? 48 : 160, mask.solid);
        }, (int)missing.size(), RenderKit::renderThreadCount(RenderKit::threadCap()));
    for (const size_t m : missing)
    {
        cache.insert(cache.begin(), { masks[m].key, masks[m].field });
        if (cache.size() > 64) cache.pop_back();
    }
    for (auto& mask : masks)
        if (mask.field == nullptr)
            for (const size_t m : missing)
                if (masks[m].key == mask.key) { mask.field = masks[m].field; break; }
    const size_t perWord = withScraps ? 2 : 1;
    for (size_t i = 0; i < words.size(); ++i)
    {
        styled[i] = masks[i * perWord].field;
        if (withScraps)
        {
            const auto& scrapField = masks[i * perWord + 1].field;
            if (scrapField->right > scrapField->left && !scrapField->shade.empty()) scraps[i] = scrapField;
        }
    }
}

void CutPaperStageFrame::prepare(const LookParams& params, int width, int height)
{
    aspect = (float)width / height;
    pixelWidth = juce::jmax(0.65f, 700.0f / height);
    opacity = params.opacity * juce::jlimit(0.0f, 1.0f, params.textBrightness);
    typeScale = juce::jlimit(0.35f, 2.5f, params.textSize / 100.0f);
    // Prism & echo in stage units (700 per frame height), like the CRT's UV.
    const float prismAngle = juce::degreesToRadians(effects.prismAngle);
    prismX = std::cos(prismAngle) * effects.prismAmount * 0.045f * aspect * 700.0f;
    prismY = std::sin(prismAngle) * effects.prismAmount * 0.045f * 700.0f;
    echoX = effects.echoSpread * 0.12f * aspect * 700.0f;
    echoY = effects.echoSpread * 0.12f * 700.0f;
    const float lift = effects.cutLayers * typeScale;
    shadow = { (lift * 6.0f + 1.5f) / (aspect * 700.0f), (lift * 7.0f + 2.0f) / 700.0f };
}

void CutPaperStageFrame::layCard(MaterialColour& colour, const std::array<float, 3>& art,
                                 const std::array<float, 3>& shadowArt, float paperU, float paperV) const
{
    // Artwork as thin card: a darker backing sheet peeks out below it.
    const float lifted = juce::jmax(shadowArt[0], shadowArt[1], shadowArt[2]);
    if (lifted > 0.002f)
        colour = mixMaterial(colour, mixMaterial(palette.background, palette.foreground, 0.3f),
                             juce::jlimit(0.0f, 1.0f, lifted * (0.35f + effects.cutLayers * 0.5f) * opacity));
    const float grain = noise(paperU * aspect * 700.0f * 0.36f, paperV * 700.0f * 0.13f);
    palette.paint(colour, art, (1.0f - grain * effects.cutGrain * 0.13f) * opacity);
}

float CutPaperStageFrame::nearestEdge(float x, float y, float reach) const
{
    float nearest = 10000.0f;
    for (size_t index = 0; index < words.size(); ++index)
    {
        const auto& word = words[index];
        const float dx = x - word.x, dy = y - word.y;
        const float radius = word.radius + reach;
        if (word.alpha == 0.0f || std::abs(dx) > radius || std::abs(dy) > radius) continue;
        const auto* field = index < styled.size() && styled[index] ? styled[index].get() : word.glyph.get();
        const float localX = (dx * word.cosine + dy * word.sine) / word.scale;
        const float localY = (-dx * word.sine + dy * word.cosine) / word.scale;
        const float d = field->sample((word.glyph->left + word.glyph->right) * 0.5f + localX / word.glyph->width,
                                      (word.glyph->top + word.glyph->bottom) * 0.5f + localY / 700.0f);
        // Fields end a margin beyond the ink; farther out, the distance to
        // the ink box (never nearer than the margin).
        float outside = d * word.scale;
        if (d >= 9999.0f)
        {
            const float halfW = (word.glyph->right - word.glyph->left) * word.glyph->width * 0.5f;
            const float halfH = (word.glyph->bottom - word.glyph->top) * 350.0f;
            const float bx = juce::jmax(0.0f, std::abs(localX) - halfW), by = juce::jmax(0.0f, std::abs(localY) - halfH);
            outside = juce::jmax((float)field->padding, std::sqrt(bx * bx + by * by)) * word.scale;
        }
        nearest = juce::jmin(nearest, outside + (1.0f - word.alpha) * reach);
    }
    return nearest;
}

MaterialColour CutPaperStageFrame::sheet(float paperU, float paperV, const MaterialLayers* layers) const
{
    const float fibre = noise(paperU * aspect * 700.0f * 0.32f, paperV * 700.0f * 0.075f);
    const auto& paper = layers != nullptr && layers->hasPaper ? layers->paper : palette.background;
    return mixMaterial(paper, palette.foreground, fibre * effects.cutGrain * 0.04f);
}

MaterialColour CutPaperStageFrame::sample(float u, float v, float paperU, float paperV,
                                          const MaterialLayers* layers, const MaterialColour* page) const
{
    auto colour = page != nullptr ? *page : sheet(paperU, paperV, layers);
    const float x = (u - 0.5f) * aspect * 700.0f, y = (v - 0.5f) * 700.0f;
    const bool needEdge = light.any() || (layers != nullptr && layers->hasUnder);
    const float nearest = needEdge ? nearestEdge(x, y, juce::jmax(light.reach(), 12.0f * typeScale)) : 10000.0f;
    // Typography Glow and Bloom: an aura spilling from behind the cutouts,
    // in the foreground's colour (light on dark paper, a soft shadow on light
    // paper); bloom reaches wider with the accent tint.
    if (light.any())
    {
        const auto luma = [](const MaterialColour& c) { return c[0] * 0.2126f + c[1] * 0.7152f + c[2] * 0.0722f; };
        if (luma(palette.background) <= luma(palette.foreground))
        {
            // Dark paper: the cutouts are backlit.
            colour = mixMaterial(colour, mixMaterial(palette.foreground, accent, 0.5f),
                                 juce::jlimit(0.0f, 1.0f, light.bloom(nearest) * 0.8f * opacity));
            colour = mixMaterial(colour, palette.foreground, juce::jlimit(0.0f, 1.0f, light.glow(nearest) * opacity));
        }
        else
        {
            // Light paper cannot glow brighter: the cutouts lift off the page
            // instead, casting a softer, farther shadow as Glow rises; Bloom
            // adds a faint wide shade around them.
            const float lift = light.glowRadius;
            const float shadowEdge = nearestEdge(x - lift * 0.35f, y - lift * 0.5f, light.reach());
            colour = mixMaterial(colour, mixMaterial(palette.background, palette.foreground, 0.5f),
                                 juce::jlimit(0.0f, 1.0f, light.bloom(nearest) * 0.3f * opacity));
            colour = mixMaterial(colour, mixMaterial(palette.background, palette.foreground, 0.6f),
                                 juce::jlimit(0.0f, 1.0f, light.glow(shadowEdge) * 0.65f * opacity));
        }
    }
    if (layers != nullptr && layers->hasUnder)
    {
        // Visualization card is trimmed a little way back from the words.
        const float clear = smooth(3.0f * typeScale, 10.0f * typeScale, nearest);
        auto trimmed = layers->under, trimmedShadow = layers->underShadow;
        for (auto* channel : { &trimmed, &trimmedShadow })
            for (auto& value : *channel) value *= clear;
        layCard(colour, trimmed, trimmedShadow, paperU, paperV);
    }
    // Echoes and a slipped print reach beyond a word's own footprint.
    const float reach = juce::jmax(std::abs(prismX), std::abs(prismY))
                      + (effects.echoAmount > 0.001f ? juce::jmax(echoX, echoY) : 0.0f);
    for (size_t index = 0; index < words.size(); ++index)
    {
        const auto& word = words[index];
        const float dx = x - word.x, dy = y - word.y;
        const float radius = word.radius + reach;
        if (word.alpha == 0.0f || std::abs(dx) > radius || std::abs(dy) > radius) continue;
        const auto* field = index < styled.size() && styled[index] ? styled[index].get() : word.glyph.get();
        const float localX = (dx * word.cosine + dy * word.sine) / word.scale;
        const float localY = (-dx * word.sine + dy * word.cosine) / word.scale;
        const float centreU = (word.glyph->left + word.glyph->right) * 0.5f;
        const float centreV = (word.glyph->top + word.glyph->bottom) * 0.5f;
        const float rough = (noise(localX * 0.23f + word.seed, localY * 0.23f) - 0.5f)
                           * effects.cutRoughness * typeScale * 4.0f;
        const auto distance = [&](float offsetX, float offsetY)
        {
            return field->sample(centreU + (localX - offsetX) / word.glyph->width,
                                 centreV + (localY - offsetY) / 700.0f) + rough;
        };
        const float aa = pixelWidth / word.scale;
        const auto deposit = [&](const MaterialColour& dye, float coverage)
        {
            colour = mixMaterial(colour, dye, juce::jlimit(0.0f, 1.0f, coverage * word.alpha * opacity));
        };
        // Stage-space offsets (echo, prism) turned into this word's frame.
        const auto local = [&](float stageX, float stageY)
        {
            return std::pair<float, float> { (stageX * word.cosine + stageY * word.sine) / word.scale,
                                             (-stageX * word.sine + stageY * word.cosine) / word.scale };
        };
        if (effects.echoAmount > 0.001f)
        {
            // Offset echo: paler reprints of the word, cut from thinner paper.
            const auto [ax, ay] = local(-echoX, -echoY * 0.22f);
            const auto [bx, by] = local(echoX * 0.72f, echoY * 0.16f);
            const auto ghost = mixMaterial(palette.background, palette.foreground, 0.35f);
            deposit(ghost, (1.0f - smooth(-aa, aa, distance(-ax, -ay))) * effects.echoAmount * 0.55f);
            deposit(ghost, (1.0f - smooth(-aa, aa, distance(-bx, -by))) * effects.echoAmount * 0.35f);
        }
        const float lift = effects.cutLayers * typeScale;
        if (const auto* scrap = index < scraps.size() ? scraps[index].get() : nullptr)
        {
            // Ransom scraps: magazine paper glued under the letters, casting
            // a small shadow; knockout letters are holes in the darker ones.
            const auto scrapAt = [&](float offsetX, float offsetY)
            {
                const float su = centreU + (localX - offsetX) / word.glyph->width;
                const float sv = centreV + (localY - offsetY) / 700.0f;
                return std::pair<float, float> { 1.0f - smooth(-aa, aa, scrap->sample(su, sv) + rough * 0.5f),
                                                 scrap->shadeAt(su, sv) };
            };
            const auto [shadowCover, shadowShade] = scrapAt(lift * 6.0f + 1.5f, lift * 7.0f + 2.0f);
            deposit(mixMaterial(palette.background, palette.foreground, 0.45f), shadowCover * 0.35f);
            const auto [cover, shade] = scrapAt(0.0f, 0.0f);
            if (cover > 0.0f)
            {
                const float print = noise(localX * 0.9f + word.seed, localY * 0.9f);
                const float tone = juce::jlimit(0.08f, 0.92f, shade * 0.9f + (print - 0.5f) * 0.12f * (0.5f + effects.cutGrain));
                deposit(mixMaterial(palette.background, palette.foreground, tone), cover);
            }
        }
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
        if (effects.prismAmount > 0.001f)
        {
            // Colour split: an accent print slips off register.
            const auto [px, py] = local(prismX, prismY);
            deposit(accent, (1.0f - smooth(-aa, aa, distance(px, py)))
                                * juce::jmin(1.0f, effects.prismAmount * 1.4f) * 0.6f);
        }
        const float coverage = 1.0f - smooth(-aa, aa, distance(0, 0));
        const float grain = noise(localX * 0.36f + word.seed, localY * 0.13f);
        deposit(mixMaterial(palette.foreground, palette.background, grain * effects.cutGrain * 0.13f), coverage);
    }
    if (layers != nullptr && layers->hasOver)
        layCard(colour, layers->over, layers->overShadow, paperU, paperV);
    return colour;
}
