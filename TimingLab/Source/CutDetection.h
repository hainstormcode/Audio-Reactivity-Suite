#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <functional>
#include <vector>

// Subdivide Clips > Auto: where a video's shots change (its hard cuts), found
// from how alike each frame is to the one after it. Frames are compared small
// (a 16 x 9 grid of brightness, allowed to shift a cell either way, and a
// colour histogram), so a camera move within a shot stays alike while a cut
// to another shot does not.
namespace CutDetection
{
struct Options
{
    double from = 0.0, to = -1.0; // Seconds into the file (to < 0: its end).
    // A cut is where a frame is less alike than this to the one before it,
    // 0..1, and suddenly so: well below how alike the shot's frames usually
    // are (a shot that is always busy is not cut wherever it dips).
    float similarity = 0.7f;
    // A new shot is at least this long: a flash or a whip pan is not cut twice.
    double minimumShot = 0.3;
};

struct Result
{
    std::vector<double> cuts;       // Where each new shot starts, in seconds into the file, in order.
    std::vector<double> frameTimes; // Every frame read (for checks).
    std::vector<float> likeness;    // Each frame's likeness to the one before it (the first: 1).
    juce::String error;             // Why the file could not be read.
    bool cancelled = false;
};

// What a frame is compared by.
struct Signature
{
    static constexpr int gridWidth = 16, gridHeight = 9, bins = 64;
    std::array<float, gridWidth * gridHeight> brightness {};
    std::array<float, bins> histogram {};
};

// A frame's signature, from BGRA pixels.
Signature signatureOf(const uint8_t* bgra, int width, int height, size_t stride);
// How alike two frames are, 0 (nothing alike) to 1 (the same).
float likeness(const Signature& a, const Signature& b);

// Reads the video's frames from `from` to `to`. `progress` (any thread: the
// caller's) hears 0..1 now and then and may return false to stop.
Result findCuts(const juce::File& file, const Options& options, const std::function<bool(float)>& progress = {});
}
