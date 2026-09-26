#pragma once

#include <juce_graphics/juce_graphics.h>
#include "CreativeEffects.h"
#include <memory>
#include <vector>

// Audio visualization data (Creative Effects > Audio visualization).
// A feed consumes audio blocks; a frame is an immutable copy for rendering.
// Preview uses the processor's live feed; export feeds the bounced audio in
// order, so visualizations match the exported sound exactly.
struct AudioVisualFrame
{
    std::vector<float> left, right; // Most recent samples, oldest first.
    struct Column { float peak = 0, low = 0, mid = 0, high = 0; };
    std::vector<Column> columns;    // 100 per second, oldest first.
    float momentary = -70.0f, shortTerm = -70.0f, integrated = -70.0f; // LUFS (BS.1770)
};

class AudioVisualFeed
{
public:
    static constexpr int scopeSamples = 2048;
    static constexpr int maxColumns = 1000; // 10 s

    void prepare(double sampleRate);
    void reset();
    // Realtime-safe: no allocation; a short spin lock guards the rings.
    void process(const float* left, const float* right, int numSamples);
    std::shared_ptr<const AudioVisualFrame> snapshot() const;

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        float process(float x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return (float)y;
        }
    };

    mutable juce::SpinLock lock;
    double sampleRate = 44100.0;
    std::vector<float> scopeLeft = std::vector<float>(scopeSamples), scopeRight = std::vector<float>(scopeSamples);
    int scopeWrite = 0;
    std::vector<AudioVisualFrame::Column> columnRing = std::vector<AudioVisualFrame::Column>(maxColumns);
    int columnWrite = 0, columnCount = 0;
    int columnLength = 441, columnFill = 0;
    AudioVisualFrame::Column current;
    float lowState = 0, highState = 0, lowCoeff = 0, highCoeff = 0;
    // Loudness: K-weighting per channel, 100 ms energy blocks.
    Biquad shelf[2], highPass[2];
    int blockLength = 4410, blockFill = 0;
    double blockEnergy = 0.0;
    std::vector<double> blocks = std::vector<double>(36000); // Up to an hour.
    int blockCount = 0;
};

namespace AudioVisual
{
// True when any visualization is visible in this look.
bool active(const CreativeEffects& e);
// Draws the visualizations into the lyric light layer (behind the text).
void draw(juce::Graphics& g, int width, int height, const CreativeEffects& e,
          const AudioVisualFrame& frame, float alpha);
}
