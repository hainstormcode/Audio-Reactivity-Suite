#pragma once

#include <juce_graphics/juce_graphics.h>

// The video's shape. The preview, safe-area guides and the export sizes
// follow the project's format.
enum class FrameFormat { landscape, portrait, square, fourFive };

namespace FrameFormats
{
inline constexpr int count = 4;

inline FrameFormat fromIndex(int index) { return (FrameFormat)juce::jlimit(0, count - 1, index); }

inline const char* shortName(FrameFormat format)
{
    switch (format)
    {
        case FrameFormat::portrait: return "9:16";
        case FrameFormat::square: return "1:1";
        case FrameFormat::fourFive: return "4:5";
        default: return "16:9";
    }
}

inline const char* description(FrameFormat format)
{
    switch (format)
    {
        case FrameFormat::portrait: return "9:16 vertical (Reels, TikTok, Shorts)";
        case FrameFormat::square: return "1:1 square (feed posts)";
        case FrameFormat::fourFive: return "4:5 portrait (feed posts)";
        default: return "16:9 widescreen (YouTube, TV)";
    }
}

// Width divided by height.
inline double aspect(FrameFormat format)
{
    switch (format)
    {
        case FrameFormat::portrait: return 9.0 / 16.0;
        case FrameFormat::square: return 1.0;
        case FrameFormat::fourFive: return 4.0 / 5.0;
        default: return 16.0 / 9.0;
    }
}

struct Size { const char* label; int width, height; };

// Export sizes for a format, smallest first; the second is the usual choice.
inline std::vector<Size> exportSizes(FrameFormat format)
{
    switch (format)
    {
        case FrameFormat::portrait: return { { "720 x 1280", 720, 1280 }, { "1080 x 1920", 1080, 1920 }, { "1440 x 2560", 1440, 2560 }, { "2160 x 3840", 2160, 3840 } };
        case FrameFormat::square: return { { "720 x 720", 720, 720 }, { "1080 x 1080", 1080, 1080 }, { "1440 x 1440", 1440, 1440 }, { "2160 x 2160", 2160, 2160 } };
        case FrameFormat::fourFive: return { { "864 x 1080", 864, 1080 }, { "1080 x 1350", 1080, 1350 }, { "1440 x 1800", 1440, 1800 }, { "2160 x 2700", 2160, 2700 } };
        default: return { { "HD 720p  -  1280 x 720", 1280, 720 }, { "Full HD  -  1920 x 1080", 1920, 1080 },
                          { "QHD  -  2560 x 1440", 2560, 1440 }, { "4K UHD  -  3840 x 2160", 3840, 2160 } };
    }
}

// The part of the frame that platforms leave clear of their own buttons and
// captions, as fractions of the frame.
inline juce::Rectangle<float> safeArea(FrameFormat format)
{
    switch (format)
    {
        case FrameFormat::portrait: return { 0.05f, 0.13f, 0.80f, 0.62f };  // Top bar, side icons, captions below.
        case FrameFormat::square:
        case FrameFormat::fourFive: return { 0.06f, 0.06f, 0.88f, 0.84f };
        default: return { 0.05f, 0.05f, 0.90f, 0.90f };                      // Title safe.
    }
}

inline juce::String safeAreaName(FrameFormat format)
{
    switch (format)
    {
        case FrameFormat::portrait: return "Reels / TikTok / Shorts safe";
        case FrameFormat::square:
        case FrameFormat::fourFive: return "Feed safe";
        default: return "Title safe";
    }
}

// The largest rectangle of the format's shape inside `area`, centred, with even sides.
inline juce::Rectangle<int> fit(juce::Rectangle<int> area, FrameFormat format)
{
    if (area.isEmpty()) return {};
    const double ratio = aspect(format);
    int width = area.getWidth();
    int height = (int)std::floor((double)width / ratio);
    if (height > area.getHeight())
    {
        height = area.getHeight();
        width = (int)std::floor((double)height * ratio);
    }
    width = juce::jmax(2, width & ~1);
    height = juce::jmax(2, height & ~1);
    return juce::Rectangle<int>(width, height).withCentre(area.getCentre());
}
}
