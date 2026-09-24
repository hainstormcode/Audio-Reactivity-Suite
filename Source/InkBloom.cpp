#include "InkBloom.h"
#include <cmath>
#include <cstdint>

namespace
{
float smooth(float a, float b, float x)
{
    const float t = juce::jlimit(0.0f, 1.0f, (x - a) / (b - a));
    return t * t * (3.0f - 2.0f * t);
}

float hash(int x, int y)
{
    uint32_t n = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return (float)((n ^ (n >> 16)) & 0xffffu) / 65535.0f;
}

float noise(float x, float y)
{
    const int ix = (int)std::floor(x), iy = (int)std::floor(y);
    const float fx = smooth(0.0f, 1.0f, x - (float)ix);
    const float fy = smooth(0.0f, 1.0f, y - (float)iy);
    const float a = hash(ix, iy), b = hash(ix + 1, iy);
    const float c = hash(ix, iy + 1), d = hash(ix + 1, iy + 1);
    return (a + (b - a) * fx) * (1.0f - fy) + (c + (d - c) * fx) * fy;
}

std::array<float, 3> pigmentColour(float hue, float value)
{
    const auto colour = juce::Colour::fromHSV(hue / 360.0f, 0.76f, value, 1.0f);
    return { colour.getFloatRed(), colour.getFloatGreen(), colour.getFloatBlue() };
}

// Two-pass chamfer distance transform. All distances use reference-paper
// pixels, never preview pixels, so lowering quality cannot shift the pigment.
void distanceTransform(std::vector<float>& field, int w, int h)
{
    constexpr float diagonal = 1.41421356f;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const auto i = (size_t)y * w + x;
            auto& d = field[i];
            if (x > 0) d = std::min(d, field[i - 1] + 1.0f);
            if (y > 0)
            {
                d = std::min(d, field[i - w] + 1.0f);
                if (x > 0) d = std::min(d, field[i - w - 1] + diagonal);
                if (x + 1 < w) d = std::min(d, field[i - w + 1] + diagonal);
            }
        }
    for (int y = h - 1; y >= 0; --y)
        for (int x = w - 1; x >= 0; --x)
        {
            const auto i = (size_t)y * w + x;
            auto& d = field[i];
            if (x + 1 < w) d = std::min(d, field[i + 1] + 1.0f);
            if (y + 1 < h)
            {
                d = std::min(d, field[i + w] + 1.0f);
                if (x > 0) d = std::min(d, field[i + w - 1] + diagonal);
                if (x + 1 < w) d = std::min(d, field[i + w + 1] + diagonal);
            }
        }
}
}

struct InkBloomFrame::GlyphField
{
    int width = 0, height = 700;
    juce::String text, fontKey;
    float textSize = 0.0f, tracking = 0.0f, lineSpacing = 0.0f;
    int fontChoice = 0;
    float left = 0.0f, right = 1.0f, top = 0.0f, bottom = 1.0f;
    std::vector<float> distance;

    bool matches(const juce::String& value, const CrtParams& p, int w,
                 const juce::String& key) const
    {
        return text == value && width == w && textSize == p.textSize
            && tracking == p.tracking && lineSpacing == p.lineSpacing
            && fontChoice == p.fontChoice && fontKey == key;
    }

    GlyphField(const juce::String& value, const CrtParams& p, int w, const juce::String& key)
        : width(w), text(value), fontKey(key), textSize(p.textSize),
          tracking(p.tracking), lineSpacing(p.lineSpacing), fontChoice(p.fontChoice)
    {
        auto maskParams = p;
        maskParams.textBrightness = 1.0f;
        const auto image = CrtRenderer::renderTextToImage(value, width, height, maskParams);
        distance.resize((size_t)width * height, 10000.0f);
        std::vector<float> outside(distance.size(), 10000.0f);
        int minX = width, maxX = -1, minY = height, maxY = -1;
        juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                const float coverage = pixels.getPixelColour(x, y).getFloatRed();
                const auto i = (size_t)y * width + x;
                if (coverage > 0.0f) distance[i] = 1.0f - coverage;
                if (coverage < 1.0f) outside[i] = coverage;
                if (coverage > 0.1f)
                {
                    minX = std::min(minX, x); maxX = std::max(maxX, x);
                    minY = std::min(minY, y); maxY = std::max(maxY, y);
                }
            }
        distanceTransform(distance, width, height);
        distanceTransform(outside, width, height);
        for (size_t i = 0; i < distance.size(); ++i)
            distance[i] -= outside[i];
        if (maxX >= minX)
        {
            left = (float)minX / width; right = (float)(maxX + 1) / width;
            top = (float)minY / height; bottom = (float)(maxY + 1) / height;
        }
    }

    float sample(float u, float v) const
    {
        if (u < 0.0f || u >= 1.0f || v < 0.0f || v >= 1.0f) return 10000.0f;
        const float x = u * width, y = v * height;
        const int x0 = (int)x, y0 = (int)y;
        const int x1 = std::min(x0 + 1, width - 1), y1 = std::min(y0 + 1, height - 1);
        const float fx = x - x0, fy = y - y0;
        const auto row0 = (size_t)y0 * width, row1 = (size_t)y1 * width;
        return (distance[row0 + x0] * (1.0f - fx) + distance[row0 + x1] * fx) * (1.0f - fy)
             + (distance[row1 + x0] * (1.0f - fx) + distance[row1 + x1] * fx) * fy;
    }
};

InkBloomFrame::InkBloomFrame(const juce::String& text, const CrtParams& params,
                             const LyricRenderContext& context, int width, int height,
                             float bass, float treble, const juce::String& fontKey)
    : effects(params.effects), pigment(pigmentColour(effects.inkHue, 0.30f)),
      accent(pigmentColour(effects.inkAccentHue, 0.65f))
{
    aspect = (float)width / (float)height;
    pixelWidth = juce::jmax(0.65f, 700.0f / (float)height);
    opacity = params.opacity * juce::jlimit(0.0f, 1.0f, params.textBrightness);
    typeScale = juce::jlimit(0.35f, 2.5f, params.textSize / 100.0f);
    // A stable reference raster makes quality changes affect only sampling.
    const int fieldWidth = juce::jlimit(1, 4096, juce::roundToInt(aspect * 700.0f));
    static thread_local std::array<std::shared_ptr<GlyphField>, 2> cache;
    auto getField = [&](const juce::String& value)
    {
        for (auto& entry : cache)
            if (entry && entry->matches(value, params, fieldWidth, fontKey)) return entry;
        auto field = std::make_shared<GlyphField>(value, params, fieldWidth, fontKey);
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
    const float grain = (fibre * 0.55f + tooth * 0.45f - 0.5f) * effects.inkPaper;
    const float cloud = (noise(x * 0.009f, y * 0.009f) - 0.5f) * effects.inkPaper;
    std::array<float, 3> colour { 0.962f + grain * 0.065f + cloud * 0.035f,
                                  0.942f + grain * 0.070f + cloud * 0.035f,
                                  0.899f + grain * 0.080f + cloud * 0.040f };
    auto deposit = [&](const std::array<float, 3>& dye, float density)
    {
        density = juce::jlimit(0.0f, 1.0f, density * opacity);
        for (size_t c = 0; c < 3; ++c) colour[c] *= 1.0f - density * (1.0f - dye[c]);
    };
    if (previous)
        deposit(pigment, (1.0f - smooth(-1.0f, 4.0f * typeScale, previous->sample(u, v))) * stain);

    const float rawDistance = current->sample(u, v);
    if (rawDistance > 60.0f * typeScale) return colour;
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
    const float wet = timed ? 1.0f - smooth(0.0f, absorb * 1.5f,
                                          elapsed - projection * absorb * 0.65f) : 0.0f;
    const float roughness = effects.inkBleed * typeScale;
    const float distance = rawDistance + ((flow - 0.5f) * 3.8f
                         + (fine - 0.5f) * (1.2f + trebleRoughness * 5.0f)) * roughness;
    const float radius = typeScale * (0.6f + effects.inkBleed * (4.5f + wet * 6.0f)
                                   + bassSpread * 5.0f);
    const float halo = 1.0f - smooth(-radius * 0.25f, radius, distance);
    const float core = 1.0f - smooth(-pixelWidth, pixelWidth,
                                     distance - roughness * (0.2f + wet * 1.4f));
    const float absorption = 1.0f - effects.inkPaper * (0.12f + tooth * 0.16f);
    // The second pigment travels farther and pools outside the darker core.
    const float splitHalo = 1.0f - smooth(-radius * 0.15f, radius * 1.7f,
                                          distance + (flow - 0.5f) * radius * 0.65f);
    deposit(accent, effects.inkSeparation * reveal
                    * (splitHalo * 0.58f + core * (0.2f + flow * 0.28f)));
    deposit(pigment, reveal * (halo * (0.22f + wet * 0.10f)
                            + core * (0.79f - effects.inkSeparation * flow * 0.18f)) * absorption);
    return colour;
}
