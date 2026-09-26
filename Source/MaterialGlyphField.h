#pragma once
#include "CrtRenderer.h"
#include "MaterialMath.h"
#include <memory>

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

    bool matches(const juce::String& value, const CrtParams& p, int w,
                 const juce::String& key, int margin = 48) const
    {
        return text == value && width == w && textSize == p.textSize
            && tracking == p.tracking && lineSpacing == p.lineSpacing
            && fontChoice == p.fontChoice && fontKey == key && padding == margin;
    }

    MaterialGlyphField(const juce::String& value, const CrtParams& p, int w, const juce::String& key, int margin = 48)
        : width(w), padding(margin), text(value), fontKey(key), textSize(p.textSize),
          tracking(p.tracking), lineSpacing(p.lineSpacing), fontChoice(p.fontChoice)
    {
        auto maskParams = p;
        maskParams.textBrightness = 1.0f;
        build(CrtRenderer::renderTextToImage(value, width, height, maskParams));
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
