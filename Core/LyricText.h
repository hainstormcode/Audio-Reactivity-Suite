#pragma once

#include "LookParams.h"
#include "LetterStyle.h"
#include "PosedLayout.h"

// Fonts and lyric layout. Every renderer and material uses these, so a line
// is laid out the same way whether it becomes CRT light, paint or paper.
namespace LyricText
{
juce::Font createFont(const LookParams& params, float fontSize);
// Reads the file and builds its typeface (nullptr typeface if unreadable).
std::shared_ptr<const CustomFontState> loadCustomFont(const juce::File& file);

// The centred lyric lines, white on black at Text Brightness.
juce::Image renderToImage(const juce::String& text, int width, int height, const LookParams& params);
void drawPlain(juce::Graphics& g, const juce::String& text, int width, int height, const LookParams& params);

// The centred lines drawn letter by letter with the letter effects.
void drawStyled(juce::Graphics& g, int width, int height, const juce::String& text,
                const LookParams& params, float alpha, const LetterStyle::Frame& frame,
                std::vector<LetterStyle::LetterShape>* shapes, juce::Graphics* matte = nullptr);

// Words moved from the centred line (layoutPose 0) to their Cut-Paper stage
// poses (1). Leaving words use `leaving` (the previous cue's frame).
void drawPosed(juce::Graphics& g, int width, int height, const juce::String& text,
               const LookParams& params, const PosedLayout& layout, float alpha,
               const LetterStyle::Frame& frame, std::vector<LetterStyle::LetterShape>* shapes,
               juce::Graphics* matte = nullptr, const LetterStyle::Frame* leaving = nullptr,
               std::vector<LetterStyle::LetterShape>* leavingShapes = nullptr);

// Typography > Auto wrap: breaks long lines to fit the frame and shrinks the
// size in `params` if they still do not fit. Returns the text to draw.
juce::String wrapToFrame(const juce::String& text, LookParams& params, int width, int height);
}
