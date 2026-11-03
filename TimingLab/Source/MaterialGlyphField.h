#pragma once
#include "LyricText.h"
#include "MaterialMath.h"
#include <memory>
#include <mutex>
#include <queue>

struct MaterialGlyphField
{
    int width = 0, height = 700;
    int cropX = 0, cropY = 0, cropWidth = 1, cropHeight = 1;
    int padding = 48;
    juce::String text, fontKey;
    float textSize = 0.0f, tracking = 0.0f, lineSpacing = 0.0f;
    int fontChoice = 0;
    float left = 0.0f, right = 1.0f, top = 0.0f, bottom = 1.0f;
    std::vector<float> distance;
    // Solid pieces (paper scraps): every drawn pixel is inside, and its
    // original coverage is kept as a shade (see shadeAt).
    bool solid = false;
    std::vector<float> shade;
    // Watercolor's seep (see seep() below).
    struct Seep
    {
        std::vector<float> fill;
        std::vector<int> label;
        std::vector<juce::Point<float>> seeds; // Per letter, in field UV.
    };

    bool matches(const juce::String& value, const LookParams& p, int w,
                 const juce::String& key, int margin = 48) const
    {
        return text == value && width == w && textSize == p.textSize
            && tracking == p.tracking && lineSpacing == p.lineSpacing
            && fontChoice == p.fontChoice && fontKey == key && padding == margin;
    }

    MaterialGlyphField(const juce::String& value, const LookParams& p, int w, const juce::String& key, int margin = 48)
        : width(w), padding(margin), text(value), fontKey(key), textSize(p.textSize),
          tracking(p.tracking), lineSpacing(p.lineSpacing), fontChoice(p.fontChoice)
    {
        auto maskParams = p;
        maskParams.textBrightness = 1.0f;
        build(LyricText::renderToImage(value, width, height, maskParams));
    }

    // A field of already drawn coverage (letter effects draw their own
    // letters). The image is the reference raster: `w` by 700, white on black.
    MaterialGlyphField(const juce::Image& coverage, float size, int margin = 48, bool solidPieces = false)
        : width(coverage.getWidth()), padding(margin), textSize(size), solid(solidPieces)
    {
        build(coverage);
    }

    // The drawn coverage of a solid piece at this point (0 outside).
    float shadeAt(float u, float v) const
    {
        const float x = u * width - cropX, y = v * height - cropY;
        if (shade.empty() || x < 0.0f || y < 0.0f || x >= cropWidth || y >= cropHeight) return 0.0f;
        return shade[(size_t)(int)y * cropWidth + (size_t)(int)x];
    }

    // Content key of a coverage raster, so identical frames share a field.
    static uint64_t fingerprint(const juce::Image& image)
    {
        juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
        uint64_t hash = 1469598103934665603ull ^ (uint64_t)image.getWidth() * 31u ^ (uint64_t)image.getHeight();
        for (int y = 0; y < image.getHeight(); ++y)
        {
            const auto* row = pixels.getLinePointer(y);
            for (int x = 0; x < image.getWidth() * pixels.pixelStride; x += pixels.pixelStride)
                hash = (hash ^ row[x]) * 1099511628211ull;
        }
        return hash;
    }

private:
    mutable std::once_flag seepBuilt;
    mutable Seep seepData;

    void buildSeep() const
    {
        const int w = cropWidth, h = cropHeight;
        const size_t n = (size_t)w * h;
        auto& data = seepData;
        data.fill.assign(n, 1.4f);
        data.label.assign(n, -1);
        if (distance.size() != n) return;
        const auto inside = [&](size_t i) { return distance[i] <= 0.0f; };
        // Letters: 4-connected pieces of ink. Each seeds at a random but
        // stable deep point: the lowest hash among its well-inside pixels.
        std::vector<int> piece(n, -1);
        std::vector<size_t> stack, seedIndex;
        for (size_t start = 0; start < n; ++start)
        {
            if (!inside(start) || piece[start] >= 0) continue;
            const int id = (int)seedIndex.size();
            size_t best = start, bestDeep = n;
            float bestHash = 2.0f, bestDeepHash = 2.0f;
            piece[start] = id;
            stack.assign(1, start);
            while (!stack.empty())
            {
                const size_t i = stack.back();
                stack.pop_back();
                const int x = (int)(i % (size_t)w), y = (int)(i / (size_t)w);
                const float key = MaterialMath::hash((x + cropX) / 3, (y + cropY) / 3);
                if (key < bestHash) { bestHash = key; best = i; }
                if (distance[i] < -1.5f && key < bestDeepHash) { bestDeepHash = key; bestDeep = i; }
                const int nx[] { x - 1, x + 1, x, x }, ny[] { y, y, y - 1, y + 1 };
                for (int k = 0; k < 4; ++k)
                {
                    if (nx[k] < 0 || ny[k] < 0 || nx[k] >= w || ny[k] >= h) continue;
                    const size_t j = (size_t)ny[k] * w + nx[k];
                    if (inside(j) && piece[j] < 0) { piece[j] = id; stack.push_back(j); }
                }
            }
            seedIndex.push_back(bestDeep < n ? bestDeep : best);
        }
        // Travel from each seed: through its own letter at full speed, then
        // out into the paper (a narrow ring) at under half the speed.
        std::vector<float> travel(n, 1.0e9f);
        using Entry = std::pair<float, size_t>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> queue;
        for (size_t k = 0; k < seedIndex.size(); ++k)
        {
            travel[seedIndex[k]] = 0.0f;
            data.label[seedIndex[k]] = (int)k;
            queue.push({ 0.0f, seedIndex[k] });
            const auto i = seedIndex[k];
            data.seeds.push_back({ ((float)(i % (size_t)w) + cropX + 0.5f) / (float)width,
                                   ((float)(i / (size_t)w) + cropY + 0.5f) / (float)height });
        }
        constexpr float ring = 28.0f;
        while (!queue.empty())
        {
            const auto [d, i] = queue.top();
            queue.pop();
            if (d > travel[i]) continue;
            const int x = (int)(i % (size_t)w), y = (int)(i / (size_t)w), label = data.label[i];
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                {
                    if ((dx == 0 && dy == 0) || x + dx < 0 || y + dy < 0 || x + dx >= w || y + dy >= h) continue;
                    const size_t j = (size_t)(y + dy) * w + (x + dx);
                    if (distance[j] > ring) continue;
                    // Ink never jumps into another letter through the paper.
                    if (inside(j) && piece[j] != label) continue;
                    const float step = (dx != 0 && dy != 0 ? 1.4142f : 1.0f) * (inside(j) ? 1.0f : 2.4f);
                    if (d + step < travel[j])
                    {
                        travel[j] = d + step;
                        data.label[j] = label;
                        queue.push({ d + step, j });
                    }
                }
        }
        std::vector<float> farthest(seedIndex.size(), 1.0f);
        for (size_t i = 0; i < n; ++i)
            if (inside(i) && data.label[i] >= 0)
                farthest[(size_t)data.label[i]] = std::max(farthest[(size_t)data.label[i]], travel[i]);
        for (size_t i = 0; i < n; ++i)
            if (data.label[i] >= 0)
                data.fill[i] = std::min(1.4f, travel[i] / farthest[(size_t)data.label[i]]);
    }

    void build(const juce::Image& image)
    {
        int minX = width, maxX = -1, minY = height, maxY = -1;
        juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
        // Coverage as Colour::getFloatRed reports it, read straight from rows.
        const auto coverageAt = [&pixels](int x, int y)
        {
            const auto* row = reinterpret_cast<const juce::PixelARGB*>(pixels.getLinePointer(y));
            return (float)row[x].getUnpremultiplied().getRed() / 255.0f;
        };
        const float threshold = solid ? 0.02f : 0.1f;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                const float coverage = coverageAt(x, y);
                if (coverage > threshold)
                {
                    minX = std::min(minX, x); maxX = std::max(maxX, x);
                    minY = std::min(minY, y); maxY = std::max(maxY, y);
                }
            }
        if (maxX >= minX)
        {
            left = (float)minX / width; right = (float)(maxX + 1) / width;
            top = (float)minY / height; bottom = (float)(maxY + 1) / height;
            cropX = juce::jmax(0, minX - padding);
            cropY = juce::jmax(0, minY - padding);
            cropWidth = juce::jmin(width, maxX + padding + 1) - cropX;
            cropHeight = juce::jmin(height, maxY + padding + 1) - cropY;
        }
        // Cache only the occupied region plus the largest material fringe.
        // A stage of short words must not retain a full-frame mask per word.
        distance.resize((size_t)cropWidth * cropHeight, 10000.0f);
        std::vector<float> outside(distance.size(), 10000.0f);
        if (solid) shade.resize(distance.size(), 0.0f);
        for (int y = 0; y < cropHeight; ++y)
            for (int x = 0; x < cropWidth; ++x)
            {
                float coverage = coverageAt(x + cropX, y + cropY);
                if (solid)
                {
                    shade[(size_t)y * cropWidth + x] = coverage;
                    coverage = juce::jlimit(0.0f, 1.0f, (coverage - 0.02f) * 12.0f);
                }
                const auto i = (size_t)y * cropWidth + x;
                if (coverage > 0.0f) distance[i] = 1.0f - coverage;
                if (coverage < 1.0f) outside[i] = coverage;
            }
        MaterialMath::distanceTransform(distance, cropWidth, cropHeight);
        MaterialMath::distanceTransform(outside, cropWidth, cropHeight);
        for (size_t i = 0; i < distance.size(); ++i)
            distance[i] -= outside[i];
    }

public:
    // Watercolor's seep: ink enters every letter at a random point inside it
    // and spreads through the letter, then more slowly into the paper around.
    // `fill` is how far it has to travel to a pixel, as a share of its
    // letter's farthest inside point (0 at the seed, 1 at the far edge, above
    // 1 in the paper around; 1.4 beyond reach). `label` is the letter
    // (connected piece of ink; an i's dot is its own). Built on first use.
    const Seep& seep() const
    {
        std::call_once(seepBuilt, [this] { buildSeep(); });
        return seepData;
    }
    float seepAt(float u, float v) const
    {
        const auto& data = seep();
        const float x = u * width - cropX - 0.5f, y = v * height - cropY - 0.5f;
        if (x < 0.0f || y < 0.0f || x >= cropWidth - 1 || y >= cropHeight - 1) return 1.4f;
        const int x0 = (int)x, y0 = (int)y;
        const float fx = x - x0, fy = y - y0;
        const auto at = [&](int xx, int yy) { return data.fill[(size_t)yy * cropWidth + xx]; };
        return (at(x0, y0) * (1.0f - fx) + at(x0 + 1, y0) * fx) * (1.0f - fy)
             + (at(x0, y0 + 1) * (1.0f - fx) + at(x0 + 1, y0 + 1) * fx) * fy;
    }
    int seepLabel(float u, float v) const
    {
        const auto& data = seep();
        const int x = (int)(u * width) - cropX, y = (int)(v * height) - cropY;
        if (x < 0 || y < 0 || x >= cropWidth || y >= cropHeight) return -1;
        return data.label[(size_t)y * cropWidth + x];
    }

    float sample(float u, float v) const
    {
        if (u < 0.0f || u >= 1.0f || v < 0.0f || v >= 1.0f) return 10000.0f;
        const float x = u * width - cropX, y = v * height - cropY;
        if (x < 0.0f || y < 0.0f || x >= cropWidth || y >= cropHeight) return 10000.0f;
        const int x0 = (int)x, y0 = (int)y;
        const int x1 = std::min(x0 + 1, cropWidth - 1), y1 = std::min(y0 + 1, cropHeight - 1);
        const float fx = x - x0, fy = y - y0;
        const auto row0 = (size_t)y0 * cropWidth, row1 = (size_t)y1 * cropWidth;
        return (distance[row0 + x0] * (1.0f - fx) + distance[row0 + x1] * fx) * (1.0f - fy)
             + (distance[row1 + x0] * (1.0f - fx) + distance[row1 + x1] * fx) * fy;
    }
};
