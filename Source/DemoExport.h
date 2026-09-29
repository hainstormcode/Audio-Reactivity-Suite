#pragma once

#include "VideoExporter.h"
#include "Licence.h"
#include "Edition.h"

// Until a copy is activated (Licence.h) it is a demo: everything works, but
// exports carry a watermark and use the default export settings (the frame's
// Full HD size, 30 fps, 20 Mbps, MP4, CPU encoding). Activating unlocks
// watermark-free exports and every setting. Enforced where every export
// starts (LyricVSTAudioProcessor::armDawExport), whatever the export page shows.
namespace DemoExport
{
inline juce::String watermarkText() { return juce::String(Edition::productName) + " by hainstorm"; }

inline constexpr int fps = 30;
inline constexpr int bitrate = 20000000;
inline constexpr int shortSide = 1080; // Full HD in every frame format.

inline bool isDemo() { return !Licence::isUnlocked(); }

// The settings an export really uses: unchanged once activated.
inline VideoExporter::ExportSettings limit(VideoExporter::ExportSettings settings)
{
    if (!isDemo()) return settings;
    const double aspect = (double)juce::jmax(1, settings.width) / (double)juce::jmax(1, settings.height);
    const auto even = [](double value) { const int rounded = (int)std::lround(value); return rounded + (rounded & 1); };
    settings.width = aspect >= 1.0 ? even(shortSide * aspect) : shortSide;
    settings.height = aspect >= 1.0 ? shortSide : even(shortSide / aspect);
    settings.fps = fps;
    settings.bitrate = bitrate;
    settings.hardwareEncoding = false;
    if (settings.outputPath.isNotEmpty() && juce::File::isAbsolutePath(settings.outputPath))
        settings.outputPath = juce::File(settings.outputPath).withFileExtension(".mp4").getFullPathName();
    settings.watermark = watermarkText();
    return settings;
}

// The watermark over a whole frame: the text in rows, tilted, across all of it.
inline void drawWatermark(juce::Graphics& g, int width, int height, const juce::String& text)
{
    const float size = juce::jmax(14.0f, (float)juce::jmin(width, height) * 0.045f);
    const juce::Font font(juce::FontOptions(size, juce::Font::bold));
    const auto line = text + "      ";
    const float step = juce::jmax(1.0f, juce::GlyphArrangement::getStringWidth(font, line));
    const float rowGap = size * 3.2f;
    const float diagonal = std::hypot((float)width, (float)height);
    juce::Graphics::ScopedSaveState state(g);
    g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::pi / 6.0f,
                                                   (float)width * 0.5f, (float)height * 0.5f));
    g.setFont(font);
    int row = 0;
    for (float y = (float)height * 0.5f - diagonal; y < (float)height * 0.5f + diagonal; y += rowGap, ++row)
    {
        // Every other row shifted, so the words form a staggered pattern.
        const float offset = (row % 2 == 0) ? 0.0f : step * 0.5f;
        for (float x = (float)width * 0.5f - diagonal - offset; x < (float)width * 0.5f + diagonal; x += step)
        {
            // A dark edge under light text: readable on bright and dark frames.
            g.setColour(juce::Colours::black.withAlpha(0.28f));
            g.drawSingleLineText(text, juce::roundToInt(x + 2.0f), juce::roundToInt(y + 2.0f));
            g.setColour(juce::Colours::white.withAlpha(0.34f));
            g.drawSingleLineText(text, juce::roundToInt(x), juce::roundToInt(y));
        }
    }
}
}
