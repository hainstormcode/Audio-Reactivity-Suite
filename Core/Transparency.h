#pragma once

#include <juce_graphics/juce_graphics.h>

// Transparent background (Colour > Background) on screen: a checkerboard
// where the video will be see-through, as video editors show it. Mid greys,
// so light and dark words, glow and shadow all read against it.
namespace Transparency
{
inline void drawCheckerboard(juce::Graphics& g, juce::Rectangle<float> area)
{
    if (area.isEmpty()) return;
    // About 27 squares down the frame, whatever its size, so a small still
    // and the full preview show the same pattern.
    const float cell = juce::jmax(3.0f, std::round(area.getHeight() / 27.0f));
    g.fillCheckerBoard(area, cell, cell, juce::Colour(0xff5c5c5c), juce::Colour(0xff7e7e7e));
}
}
