#pragma once
#include <juce_core/juce_core.h>
#include <cmath>
#include <cstdint>
#include <vector>

namespace MaterialMath
{
inline float smooth(float a, float b, float x)
{
    const float t = juce::jlimit(0.0f, 1.0f, (x - a) / (b - a));
    return t * t * (3.0f - 2.0f * t);
}

inline float hash(int x, int y)
{
    uint32_t n = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return (float)((n ^ (n >> 16)) & 0xffffu) / 65535.0f;
}

inline float noise(float x, float y)
{
    const int ix = (int)std::floor(x), iy = (int)std::floor(y);
    const float fx = smooth(0.0f, 1.0f, x - (float)ix);
    const float fy = smooth(0.0f, 1.0f, y - (float)iy);
    const float a = hash(ix, iy), b = hash(ix + 1, iy);
    const float c = hash(ix, iy + 1), d = hash(ix + 1, iy + 1);
    return (a + (b - a) * fx) * (1.0f - fy) + (c + (d - c) * fx) * fy;
}

// Two-pass chamfer distance transform. All distances use reference-paper
// pixels, never preview pixels, so lowering quality cannot shift the pigment.
inline void distanceTransform(std::vector<float>& field, int w, int h)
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
