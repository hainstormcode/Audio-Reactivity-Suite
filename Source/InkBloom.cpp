#include "InkBloom.h"
#include <cmath>
#include <cstdint>

#include "MaterialGlyphField.h"

using namespace MaterialMath;

InkBloomFrame::InkBloomFrame(const juce::String& text, const CrtParams& params,
                             const LyricRenderContext& context, int width, int height,
                             float bass, float treble, const juce::String& fontKey)
    : effects(params.effects), palette(params.textHue, params.textSaturation, effects),
      pigment(palette.shiftedPigment(effects.inkHue - 218.0f)),
      accent(palette.shiftedPigment(effects.inkAccentHue - 218.0f))
{
    aspect = (float)width / (float)height;
    pixelWidth = juce::jmax(0.65f, 700.0f / (float)height);
    opacity = params.opacity * juce::jlimit(0.0f, 1.0f, params.textBrightness);
    typeScale = juce::jlimit(0.35f, 2.5f, params.textSize / 100.0f);
    // A stable reference raster makes quality changes affect only sampling.
    const int fieldWidth = juce::jlimit(1, 4096, juce::roundToInt(aspect * 700.0f));
    static thread_local std::array<std::shared_ptr<MaterialGlyphField>, 2> cache;
    auto getField = [&](const juce::String& value)
    {
        for (auto& entry : cache)
            if (entry && entry->matches(value, params, fieldWidth, fontKey, 512)) return entry;
        auto field = std::make_shared<MaterialGlyphField>(value, params, fieldWidth, fontKey, 512);
        cache[1] = cache[0];
        cache[0] = field;
        return field;
    };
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
    trebleRoughness = juce::jlimit(0.0f, 1.0f, treble * params.trebleSens * params.sensitivity)
                    * effects.inkAudio;
}

std::array<float, 3> InkBloomFrame::sample(float u, float v, float paperU, float paperV) const
{
    // Stationary, smoothly filtered fibres on a fixed paper coordinate system.
    const float x = paperU * aspect * 700.0f, y = paperV * 700.0f;
    const float fibre = noise(x * 0.40f, y * 0.085f);
    const float tooth = noise(x * 0.32f + 17.0f, y * 0.32f);
    const float grain = (fibre * 0.55f + tooth * 0.45f) * effects.inkPaper;
    const float cloud = noise(x * 0.009f, y * 0.009f) * effects.inkPaper;
    auto colour = mixMaterial(palette.background, palette.foreground, grain * 0.035f + cloud * 0.012f);
    auto deposit = [&](const std::array<float, 3>& dye, float density)
    {
        density = juce::jlimit(0.0f, 1.0f, density * opacity);
        colour = mixMaterial(colour, dye, density);
    };
    if (previous)
        deposit(pigment, (1.0f - smooth(-1.0f, 4.0f * typeScale, previous->sample(u, v))) * stain);

    const float rawDistance = current->sample(u, v);
    if (rawDistance > 190.0f * typeScale) return colour;
    const float gx = u * aspect * 700.0f, gy = v * 700.0f;
    const float flow = noise(gx * 0.075f + seed, gy * 0.075f + 29.0f);
    const float fine = noise(gx * 0.37f + seed, gy * 0.37f);
    const float halfX = (current->right - current->left) * 0.5f * aspect;
    const float halfY = (current->bottom - current->top) * 0.5f;
    const float projectionRange = juce::jmax(0.001f,
        std::abs(directionX) * halfX + std::abs(directionY) * halfY);
    const float projection = ((u - (current->left + current->right) * 0.5f) * aspect * directionX
                            + (v - (current->top + current->bottom) * 0.5f) * directionY)
                            / (2.0f * projectionRange) + 0.5f;
    const float front = progress * 1.5f - 0.25f;
    const float reveal = progress >= 1.0f ? 1.0f : progress <= 0.0f ? 0.0f
        : smooth(-0.14f, 0.14f, front - projection + (flow - 0.5f) * 0.12f);
    // Capillary spread grows after the pigment lands, rather than shrinking
    // back into a crisp letter as it dries. The expanding wash gets thinner.
    const float soaked = timed ? smooth(0.0f, absorb * 1.8f,
                                         elapsed - projection * absorb * 0.65f) : 1.0f;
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
    deposit(accent, reveal * effects.inkSeparation
                    * (wash * effects.inkBleed * (0.12f + pools * 0.12f)
                       + halo * 0.14f + tideLine * 0.055f));
    deposit(pigment, reveal * (wash * effects.inkBleed * (0.075f + pools * 0.06f)
                            + halo * (0.16f + wet * 0.07f)
                            + core * (0.68f + pools * 0.12f)
                            + pooledEdge * effects.inkBleed * 0.12f) * absorption);
    return colour;
}
