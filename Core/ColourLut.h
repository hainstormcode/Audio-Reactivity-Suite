#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <memory>
#include <vector>

// A colour lookup table from a .cube file (3D, or 1D per channel), applied
// at the end of the colour grade. Immutable once loaded; shared by every
// look of the project.
struct ColourLut
{
    juce::String name;          // File name, for the Colour grade page.
    juce::String path;
    int size = 0;               // Points per axis (3D) or entries (1D).
    bool is3D = true;
    std::array<float, 3> domainMin { 0.0f, 0.0f, 0.0f }, domainMax { 1.0f, 1.0f, 1.0f };
    std::vector<float> data;    // RGB triples; 3D: red changes fastest.
    static constexpr juce::int64 maximumFileBytes = 256 * 1024 * 1024;

    // Parses Adobe/Resolve .cube text. Returns nullptr (and a reason) on failure.
    static std::shared_ptr<const ColourLut> parse(const juce::String& text, juce::String& error)
    {
        auto lut = std::make_shared<ColourLut>();
        int expected = 0;
        for (auto line : juce::StringArray::fromLines(text))
        {
            line = line.upToFirstOccurrenceOf("#", false, false).trim();
            if (line.isEmpty()) continue;
            auto tokens = juce::StringArray::fromTokens(line, " \t", "\"");
            tokens.removeEmptyStrings();
            const auto key = tokens[0].toUpperCase();
            if (key == "TITLE") continue;
            if (key == "LUT_3D_SIZE" || key == "LUT_1D_SIZE")
            {
                lut->is3D = key == "LUT_3D_SIZE";
                lut->size = tokens[1].getIntValue();
                if (lut->size < 2 || lut->size > (lut->is3D ? 256 : 65536)) { error = "unsupported LUT size"; return nullptr; }
                expected = lut->is3D ? lut->size * lut->size * lut->size : lut->size;
                // (No more than the text can hold: a size line alone reserves nothing.)
                lut->data.reserve(juce::jmin((size_t)expected * 3, (size_t)text.length() / 2));
                continue;
            }
            if (key == "DOMAIN_MIN" || key == "DOMAIN_MAX")
            {
                auto& target = key == "DOMAIN_MIN" ? lut->domainMin : lut->domainMax;
                for (int c = 0; c < 3; ++c) target[(size_t)c] = tokens[c + 1].getFloatValue();
                continue;
            }
            if (key == "LUT_1D_INPUT_RANGE" || key == "LUT_3D_INPUT_RANGE")
            {
                for (int c = 0; c < 3; ++c)
                {
                    lut->domainMin[(size_t)c] = tokens[1].getFloatValue();
                    lut->domainMax[(size_t)c] = tokens[2].getFloatValue();
                }
                continue;
            }
            const auto first = tokens[0][0];
            if (juce::CharacterFunctions::isDigit(first) || first == '-' || first == '+' || first == '.')
            {
                if (tokens.size() < 3) { error = "a data line needs three numbers"; return nullptr; }
                for (int c = 0; c < 3; ++c)
                {
                    const float value = tokens[c].getFloatValue();
                    if (!std::isfinite(value)) { error = "the table has a value that is not a number"; return nullptr; }
                    lut->data.push_back(value);
                }
                continue;
            }
            // Other keywords (e.g. LUT_IN_VIDEO_RANGE) are ignored.
        }
        if (lut->size == 0) { error = "no LUT_3D_SIZE or LUT_1D_SIZE line"; return nullptr; }
        if ((int)lut->data.size() != expected * 3) { error = "the table has the wrong number of entries"; return nullptr; }
        // (Written so that NaN, which compares false with everything, fails too.)
        for (int c = 0; c < 3; ++c)
            if (!std::isfinite(lut->domainMin[(size_t)c]) || !std::isfinite(lut->domainMax[(size_t)c])
                || !(lut->domainMax[(size_t)c] > lut->domainMin[(size_t)c])) { error = "invalid domain"; return nullptr; }
        return lut;
    }

    static std::shared_ptr<const ColourLut> load(const juce::File& file, juce::String& error)
    {
        if (!file.existsAsFile()) { error = "file not found"; return nullptr; }
        // A project names its LUT by path: whatever is at that path is not
        // read into memory whole unless it has the size of a LUT (the largest
        // in use, 129 points a side, is about 60 MB of text).
        if (file.getSize() > maximumFileBytes) { error = "the file is too large to be a LUT"; return nullptr; }
        auto parsed = parse(file.loadFileAsString(), error);
        if (parsed == nullptr) return nullptr;
        auto lut = std::make_shared<ColourLut>(*parsed);
        lut->name = file.getFileNameWithoutExtension();
        lut->path = file.getFullPathName();
        return lut;
    }

    // The table's colour for an input colour (0-1 per channel).
    std::array<float, 3> apply(float r, float g, float b) const
    {
        const float in[3] { r, g, b };
        float t[3];
        for (int c = 0; c < 3; ++c)
        {
            const float position = (in[c] - domainMin[(size_t)c]) / (domainMax[(size_t)c] - domainMin[(size_t)c]);
            // (A colour that is not a number reads the table's first entry,
            // never outside the table.)
            t[c] = (position > 0.0f ? juce::jmin(1.0f, position) : 0.0f) * (float)(size - 1);
        }
        if (!is3D)
        {
            std::array<float, 3> out {};
            for (int c = 0; c < 3; ++c)
            {
                const int i0 = juce::jmin((int)t[c], size - 2);
                const float f = t[c] - (float)i0;
                out[(size_t)c] = data[(size_t)(i0 * 3 + c)] * (1.0f - f) + data[(size_t)((i0 + 1) * 3 + c)] * f;
            }
            return out;
        }
        const int x0 = juce::jmin((int)t[0], size - 2), y0 = juce::jmin((int)t[1], size - 2), z0 = juce::jmin((int)t[2], size - 2);
        const float fx = t[0] - (float)x0, fy = t[1] - (float)y0, fz = t[2] - (float)z0;
        const auto at = [&](int x, int y, int z, int c) { return data[(size_t)(((z * size + y) * size + x) * 3 + c)]; };
        std::array<float, 3> out {};
        for (int c = 0; c < 3; ++c)
        {
            const float c00 = at(x0, y0, z0, c) + (at(x0 + 1, y0, z0, c) - at(x0, y0, z0, c)) * fx;
            const float c10 = at(x0, y0 + 1, z0, c) + (at(x0 + 1, y0 + 1, z0, c) - at(x0, y0 + 1, z0, c)) * fx;
            const float c01 = at(x0, y0, z0 + 1, c) + (at(x0 + 1, y0, z0 + 1, c) - at(x0, y0, z0 + 1, c)) * fx;
            const float c11 = at(x0, y0 + 1, z0 + 1, c) + (at(x0 + 1, y0 + 1, z0 + 1, c) - at(x0, y0 + 1, z0 + 1, c)) * fx;
            const float c0 = c00 + (c10 - c00) * fy, c1 = c01 + (c11 - c01) * fy;
            out[(size_t)c] = c0 + (c1 - c0) * fz;
        }
        return out;
    }
};
