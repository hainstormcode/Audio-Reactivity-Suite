#pragma once
#include <juce_core/juce_core.h>
#include <cmath>
#include <algorithm>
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

// Exact Euclidean distance transform (Felzenszwalb & Huttenlocher) of seed
// distances: each output is the distance to the nearest seed plus that
// seed's own value, so fractional coverage seeds keep sub-pixel edges. Exact
// distances keep soft halos free of the rays a chamfer metric leaves. All
// distances use reference-paper pixels, never preview pixels, so lowering
// quality cannot shift the pigment.
inline void distanceTransform(std::vector<float>& field, int w, int h)
{
    constexpr double none = 1.0e20; // No seed: parabolas this high never win.
    const auto pass = [](const double* f, double* d, int n, std::vector<int>& v, std::vector<double>& z)
    {
        // Lower envelope of the parabolas (q - r)^2 + f(r).
        int k = 0;
        v[0] = 0; z[0] = -none; z[1] = none;
        for (int q = 1; q < n; ++q)
        {
            double s = ((f[q] + (double)q * q) - (f[v[(size_t)k]] + (double)v[(size_t)k] * v[(size_t)k]))
                     / (2.0 * (q - v[(size_t)k]));
            while (s <= z[(size_t)k])
            {
                --k;
                s = ((f[q] + (double)q * q) - (f[v[(size_t)k]] + (double)v[(size_t)k] * v[(size_t)k]))
                  / (2.0 * (q - v[(size_t)k]));
            }
            ++k;
            v[(size_t)k] = q; z[(size_t)k] = s; z[(size_t)k + 1] = none;
        }
        k = 0;
        for (int q = 0; q < n; ++q)
        {
            while (z[(size_t)k + 1] < (double)q) ++k;
            const int r = v[(size_t)k];
            d[q] = (double)(q - r) * (q - r) + f[r];
        }
    };
    const int longest = std::max(w, h);
    std::vector<int> v((size_t)longest + 1);
    std::vector<double> z((size_t)longest + 2), f((size_t)longest), d((size_t)longest);
    std::vector<double> squared(field.size());
    for (size_t i = 0; i < field.size(); ++i)
        squared[i] = field[i] >= 9999.0f ? none : (double)field[i] * field[i];
    for (int x = 0; x < w; ++x)
    {
        for (int y = 0; y < h; ++y) f[(size_t)y] = squared[(size_t)y * w + x];
        pass(f.data(), d.data(), h, v, z);
        for (int y = 0; y < h; ++y) squared[(size_t)y * w + x] = d[(size_t)y];
    }
    for (int y = 0; y < h; ++y)
    {
        const double* row = squared.data() + (size_t)y * w;
        std::copy(row, row + w, f.begin());
        pass(f.data(), d.data(), w, v, z);
        for (int x = 0; x < w; ++x)
            field[(size_t)y * w + x] = d[(size_t)x] >= none * 0.5 ? 10000.0f : (float)std::sqrt(d[(size_t)x]);
    }
}
}
