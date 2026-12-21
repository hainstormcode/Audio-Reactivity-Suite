#include "Watercolor.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "MaterialGlyphField.h"

using namespace MaterialMath;

WatercolorFrame::WatercolorFrame(const juce::String& text, const LookParams& params,
                             const LyricRenderContext& context, int width, int height,
                             float bass, float treble, const juce::String& fontKey,
                             const juce::Image* styledMask, float mid)
    : effects(params.effects), palette(params.textHue, params.textSaturation, effects),
      light(params, bass, mid, treble),
      pigment(palette.shiftedPigment(effects.inkHue - 218.0f)),
      accent(palette.shiftedPigment(effects.inkAccentHue - 218.0f))
{
    aspect = (float)width / (float)height;
    pixelWidth = juce::jmax(0.65f, 700.0f / (float)height);
    opacity = params.opacity * juce::jlimit(0.0f, 1.0f, params.textBrightness);
    typeScale = juce::jlimit(0.35f, 2.5f, params.textSize / 100.0f);
    // A stable reference raster makes quality changes affect only sampling.
    const int fieldWidth = referenceWidth(width, height);
    // Four: a dissolve between two Watercolor looks uses each look's line and
    // the stain of the line before (with two, every frame of it missed).
    static thread_local std::array<std::shared_ptr<MaterialGlyphField>, 4> cache;
    auto getField = [&](const juce::String& value)
    {
        for (auto& entry : cache)
            if (entry && entry->matches(value, params, fieldWidth, fontKey, 512)) return entry;
        auto field = std::make_shared<MaterialGlyphField>(value, params, fieldWidth, fontKey, 512);
        std::rotate(cache.rbegin(), cache.rbegin() + 1, cache.rend());
        cache[0] = field;
        return field;
    };
    if (styledMask != nullptr && styledMask->getWidth() == fieldWidth && styledMask->getHeight() == 700)
    {
        // Letter effects animate, so their fields are keyed by what was drawn.
        struct Styled { uint64_t key; std::shared_ptr<const MaterialGlyphField> field; };
        static thread_local std::array<Styled, 4> styled {};
        const auto key = MaterialGlyphField::fingerprint(*styledMask);
        for (const auto& entry : styled)
            if (entry.field && entry.key == key) current = entry.field;
        if (!current)
        {
            current = std::make_shared<MaterialGlyphField>(*styledMask, params.textSize, 512);
            std::rotate(styled.rbegin(), styled.rbegin() + 1, styled.rend());
            styled[0] = { key, current };
        }
    }
    else
        current = getField(text);
    timed = context.timed;
    elapsed = (float)context.elapsed;
    absorb = juce::jmax(0.01f, effects.inkAbsorb);
    if (context.duration > 0.0)
        absorb = juce::jmin(absorb, (float)context.duration * 0.65f);
    progress = timed ? juce::jlimit(0.0f, 1.0f, elapsed / absorb) : 1.0f;
    if (timed && effects.inkStain > 0.0f && context.previousText.isNotEmpty()
        && elapsed < effects.inkStain)
    {
        previous = getField(context.previousText);
        stain = 0.16f * std::pow(1.0f - elapsed / effects.inkStain, 2.0f);
    }
    seed = (float)((uint32_t)context.cueIndex * 73u % 997u);
    directionX = std::cos(juce::degreesToRadians(effects.inkDirection));
    directionY = std::sin(juce::degreesToRadians(effects.inkDirection));
    bassSpread = juce::jlimit(0.0f, 1.0f, bass * params.bassSens * params.sensitivity)
               * effects.inkAudio;
    const float prismAngle = juce::degreesToRadians(effects.prismAngle);
    prismX = std::cos(prismAngle) * effects.prismAmount * 0.045f;
    prismY = std::sin(prismAngle) * effects.prismAmount * 0.045f;
    echoOffset = effects.echoSpread * 0.12f;
    trebleRoughness = juce::jlimit(0.0f, 1.0f, treble * params.trebleSens * params.sensitivity)
                    * effects.inkAudio;
    // While the ink is still arriving or soaking, each letter starts at its
    // seed: in the ink direction across the line, with a little randomness.
    seeping = timed && elapsed < absorb * 2.6f;
    if (seeping)
    {
        const auto& seeds = current->seep().seeds;
        const float halfX = (current->right - current->left) * 0.5f * aspect;
        const float halfY = (current->bottom - current->top) * 0.5f;
        const float range = juce::jmax(0.001f, std::abs(directionX) * halfX + std::abs(directionY) * halfY);
        letterDelay.resize(seeds.size());
        for (size_t k = 0; k < seeds.size(); ++k)
        {
            const float along = ((seeds[k].x - (current->left + current->right) * 0.5f) * aspect * directionX
                               + (seeds[k].y - (current->top + current->bottom) * 0.5f) * directionY) / (2.0f * range) + 0.5f;
            letterDelay[k] = juce::jlimit(0.0f, 0.45f, juce::jlimit(0.0f, 1.0f, along) * 0.3f
                                                      + MaterialMath::hash((int)k * 7 + 3, (int)seed) * 0.12f);
            meanDelay += letterDelay[k] / (float)seeds.size();
        }
    }
}

std::array<float, 3> WatercolorFrame::sample(float u, float v, float paperU, float paperV,
                                           const MaterialLayers* layers) const
{
    // Stationary, smoothly filtered fibres on a fixed paper coordinate system.
    const float x = paperU * aspect * 700.0f, y = paperV * 700.0f;
    const float fibre = noise(x * 0.40f, y * 0.085f);
    const float tooth = noise(x * 0.32f + 17.0f, y * 0.32f);
    const float grain = (fibre * 0.55f + tooth * 0.45f) * effects.inkPaper;
    const float cloud = noise(x * 0.009f, y * 0.009f) * effects.inkPaper;
    const auto& paper = layers != nullptr && layers->hasPaper ? layers->paper : palette.background;
    auto colour = mixMaterial(paper, palette.foreground, grain * 0.07f + cloud * 0.025f);
    auto deposit = [&](const std::array<float, 3>& dye, float density)
    {
        density = juce::jlimit(0.0f, 1.0f, density * opacity);
        colour = mixMaterial(colour, dye, density);
    };
    if (previous)
        deposit(pigment, (1.0f - smooth(-1.0f, 4.0f * typeScale, previous->sample(u, v))) * stain);

    const float rawDistance = current->sample(u, v);
    // Visualizations are painted first, so the lyric soaks in over them, and
    // the brush lifts a little way from the letters (no strikethrough).
    if (layers != nullptr && layers->hasUnder)
    {
        const float clear = smooth(3.0f * typeScale, 12.0f * typeScale, rawDistance);
        palette.paint(colour, layers->underSoft, (0.18f + 0.3f * effects.inkBleed) * opacity * clear);
        palette.paint(colour, layers->under, 0.85f * opacity * clear);
    }
    // Where the arrival front has reached (0 before, 1 after), anywhere on
    // the page: the letters soak in behind it, and so does what grows on them.
    const float gx = u * aspect * 700.0f, gy = v * 700.0f;
    const float flow = noise(gx * 0.075f + seed, gy * 0.075f + 29.0f);
    const float halfX = (current->right - current->left) * 0.5f * aspect;
    const float halfY = (current->bottom - current->top) * 0.5f;
    const float projectionRange = juce::jmax(0.001f,
        std::abs(directionX) * halfX + std::abs(directionY) * halfY);
    const float projection = ((u - (current->left + current->right) * 0.5f) * aspect * directionX
                            + (v - (current->top + current->bottom) * 0.5f) * directionY)
                            / (2.0f * projectionRange) + 0.5f;
    // Seeping: ink enters each letter at its own point and runs through it
    // along the paper's fibres (an uneven, fibrous front), then out into the
    // paper. `arrival` is when it reaches here, as a share of the absorb time.
    float fill = 1.0f, delay = 0.0f;
    bool labelled = false;
    if (seeping)
    {
        fill = current->seepAt(u, v);
        const int label = current->seepLabel(u, v);
        labelled = label >= 0 && label < (int)letterDelay.size();
        delay = labelled ? letterDelay[(size_t)label] : 0.45f;
    }
    const float letterTime = timed ? juce::jlimit(0.0f, 1.0f, (progress - delay) / (1.0f - delay)) : 1.0f;
    // Capillary flow: quick at first, slowing as the letter fills.
    const float spread = std::sqrt(letterTime);
    const float feather = (fibre - 0.5f) * 0.18f + (flow - 0.5f) * 0.1f
                        + (noise(gx * 0.28f + seed, gy * 0.28f + 5.0f) - 0.5f) * 0.12f;
    const float seepFront = spread * 1.7f - fill + feather;
    // Water runs a little ahead of the pigment: a pale wet edge, then colour.
    const float reveal = progress >= 1.0f ? 1.0f : progress <= 0.0f ? 0.0f : smooth(-0.08f, 0.1f, seepFront);
    const float water = progress >= 1.0f ? 1.0f : progress <= 0.0f ? 0.0f : smooth(-0.08f, 0.1f, seepFront + 0.2f);
    // Pigment crowds just behind the moving edge (a darker rim), then evens out.
    const float rim = (seepFront - 0.08f) / 0.1f;
    const float wetRim = progress >= 1.0f ? 0.0f : std::exp(-rim * rim) * (1.0f - letterTime * 0.8f) * water;
    juce::ignoreUnused(projection);
    // Around the letters, the water and colour come once the ink has reached
    // the letter's edge, and then all round it, softly: the seep's front is
    // only followed inside the letters. (Followed out into the paper, it
    // stopped where the seep's narrow ring ends: a hard-edged bubble round
    // each letter, and everything past it at once a moment later.) Time here
    // is in the letter's own absorb time (`delay` on): the ink starts to
    // reach its edge almost at once, it is full at 1, and the halo is out at
    // full reach by about 2. Each letter's delay holds next to it and gives
    // way to the average further out (the seep only knows which letter is
    // nearest within its ring), so nothing changes at the ring's edge.
    float around = delay;
    if (seeping && rawDistance > 0.0f)
        around = labelled ? delay + (meanDelay - delay) * smooth(6.0f, 26.0f, rawDistance) : meanDelay;
    const float letterClock = timed ? (elapsed / absorb - around) / juce::jmax(0.05f, 1.0f - around) : 10.0f;
    // When the wash starts to spread from here (as a share of the absorb time):
    // out in the paper, the same for every point, as the seep's ring gives way.
    const float reached = juce::jmin(fill, 1.4f);
    const float paperFill = rawDistance > 0.0f ? reached + (1.4f - reached) * smooth(0.0f, 26.0f, rawDistance) : reached;
    const float arrival = around + (1.0f - around) * paperFill / 1.7f;
    const float outside = smooth(0.08f, 0.95f, letterClock);
    const float outReveal = rawDistance > 0.0f ? outside : reveal;
    const float outWater = rawDistance > 0.0f ? outside : water;
    // Vines are the last, finer strokes, with a small wet halo.
    const auto finish = [&]
    {
        if (layers != nullptr && layers->hasOver && outReveal > 0.0f)
        {
            palette.paint(colour, layers->overSoft, (0.6f + 0.8f * effects.inkBleed) * opacity * outReveal);
            palette.paint(colour, layers->over, 0.9f * opacity * outReveal);
        }
        return colour;
    };

    // Prism & echo: the plate slips. A second pigment prints off-register
    // and faint washes repeat the word, like a lifted or doubled print.
    // Ghosts follow the arrival front, like the letters they copy.
    const float settled = outReveal;
    const auto ghost = [&](float du, float dv, float softness)
    {
        return 1.0f - smooth(-softness, softness * 2.0f, current->sample(u + du, v + dv));
    };
    if (effects.echoAmount > 0.001f)
    {
        const float soft = 2.5f * typeScale * (1.0f + effects.inkBleed);
        deposit(accent, ghost(-echoOffset, -echoOffset * 0.22f, soft) * effects.echoAmount * 0.3f * settled);
        deposit(pigment, ghost(echoOffset * 0.72f, echoOffset * 0.16f, soft) * effects.echoAmount * 0.22f * settled);
    }
    if (effects.prismAmount > 0.001f)
        deposit(accent, ghost(-prismX, -prismY, pixelWidth * 1.5f) * juce::jmin(1.0f, effects.prismAmount * 1.4f)
                            * 0.5f * settled);

    // Typography Glow and Bloom: pigment halos hugging the letters, soaking
    // in with them. Glow in the main pigment, bloom wider in the accent.
    // Outside the letters the halo grows outward with the water, quickly at
    // first and then slowing (as the wash spreads), with a soft front.
    if (light.any() && outReveal > 0.0f)
    {
        float lit = outReveal;
        if (rawDistance > 0.0f)
        {
            const float front = light.reach() * std::sqrt(juce::jlimit(0.0f, 1.0f, (letterClock - 0.08f) / 1.8f));
            lit *= 1.0f - smooth(front * 0.3f, front + 0.001f, rawDistance);
        }
        deposit(accent, light.bloom(rawDistance) * lit * 0.8f);
        deposit(pigment, light.glow(rawDistance) * lit);
    }
    if (rawDistance > 190.0f * typeScale) return finish();
    const float fine = noise(gx * 0.37f + seed, gy * 0.37f);
    // Capillary spread grows after the pigment lands, rather than shrinking
    // back into a crisp letter as it dries. The expanding wash gets thinner.
    const float soaked = timed ? smooth(0.0f, absorb * 1.8f, elapsed - arrival * absorb) : 1.0f;
    const float wet = 1.0f - soaked;
    const float roughness = effects.inkBleed * typeScale;
    const float distance = rawDistance + ((flow - 0.5f) * 3.8f
                         + (fine - 0.5f) * (1.2f + trebleRoughness * 5.0f)) * roughness;
    const float pools = noise(gx * 0.022f + seed + 13.0f, gy * 0.022f + 41.0f);
    const float capillary = noise(gx * 0.11f + seed, gy * 0.045f + 11.0f);
    const float radius = typeScale * (0.6f + effects.inkBleed * (5.0f + 24.0f * std::sqrt(soaked))
                                   + bassSpread * 10.0f) * (0.45f + pools * 1.15f);
    const float warpedDistance = current->sample(u + (pools - 0.5f) * radius * 0.35f / current->width,
                                                 v + (capillary - 0.5f) * radius * 0.45f / 700.0f);
    const float washDistance = warpedDistance + (flow - 0.5f) * radius * 0.38f
                                          + (capillary - 0.5f) * radius * 0.24f;
    const float halo = 1.0f - smooth(-radius * 0.25f, radius, washDistance);
    const float wash = 1.0f - smooth(0.0f, radius * 2.7f, washDistance);
    const float core = 1.0f - smooth(-pixelWidth, pixelWidth,
                                     distance - roughness * (0.2f + wet * 1.4f));
    const float absorption = (0.7f + pools * 0.3f)
                           * (1.0f - effects.inkPaper * tooth * 0.25f);
    // Broad translucent water, irregular pigment pooling, then a readable core.
    // No opaque expanded silhouette: the far fringe gently disappears into
    // the selected background in either palette polarity.
    const float tide = (washDistance - radius * (0.55f + pools * 0.18f)) / (radius * 0.22f);
    const float tideLine = std::exp(-tide * tide) * soaked * effects.inkBleed;
    const float pooledEdge = 1.0f - smooth(0.0f, 1.8f * typeScale, std::abs(distance));
    deposit(accent, outWater * effects.inkSeparation
                    * (wash * effects.inkBleed * (0.12f + pools * 0.12f)
                       + halo * 0.14f + tideLine * 0.055f));
    deposit(pigment, (outWater * (wash * effects.inkBleed * (0.075f + pools * 0.06f) + halo * (0.16f + wet * 0.07f))
                      + outReveal * (core * (0.68f + pools * 0.12f) + pooledEdge * effects.inkBleed * 0.12f)
                      + wetRim * core * 0.22f) * absorption);
    return finish();
}
