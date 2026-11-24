#pragma once

#include <array>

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
    // Per 10 ms: mono peak and band RMS (waveform), and each channel's peak
    // and RMS (meters).
    struct Column { float peak = 0, low = 0, mid = 0, high = 0, peakL = 0, peakR = 0, rmsL = 0, rmsR = 0; };
    std::vector<Column> columns;    // 100 per second, oldest first.
    double sampleRate = 44100.0;
    float momentary = -70.0f, shortTerm = -70.0f, integrated = -70.0f; // LUFS (BS.1770)
    // Loudness history: LUFS of the 1 s window ending at each 100 ms block,
    // oldest first (up to the last minute). `historyEnd` is the absolute
    // block count (so history entries keep stable identities as they scroll)
    // and `historyPhase` how far (0-1) the next block has filled.
    std::vector<float> history;
    int historyEnd = 0;
    float historyPhase = 0.0f;
};

class AudioVisualFeed
{
public:
    // Recent samples kept for the scope, spectrum (up to 4096-point FFTs,
    // several windows back for smoothing) and stereometer.
    static constexpr int scopeSamples = 16384;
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
// Which visualizations to draw: the whole set (materials paint them all),
// the tube's own traces (scope, waveform: curved, vignetted, glowing with
// the CRT, and the loudness art), or the on-screen overlay (meters,
// spectrum, stereometer, skyline, aurora: fixed to the frame, so the camera
// never moves them and the tube's edge falloff never dims them; they still
// take the tube's curvature, scanlines, noise, static and RGB split).
enum class Layer { all, tube, overlay };
// True when any visualization is visible in this look (in that layer).
bool active(const CreativeEffects& e, Layer layer = Layer::all);
// A fixed frame of music (kick, chord and hats, about -14 LUFS, a little
// stereo width) for stills such as the Looks library's previews, so
// visualizers show there without the DAW playing. Built once.
std::shared_ptr<const AudioVisualFrame> demoFrame();
// Draws the visualizations into the lyric light layer (behind the text).
// `time` animates the hologram shimmer (seconds, deterministic). With
// `overscan`, the art that spans the frame's width (waveform band, skyline,
// aurora, spectrum) carries on that many pixels past its left and right edges,
// and with `below` what stands on its bottom edge (skyline, spectrum) carries
// on that many pixels under it, for the tube's curvature to look into.
// What the drawing works out from a frame's audio (the spectrum's FFTs, the
// band levels), for drawing that is done in bands (RenderKit::drawInBands
// calls `draw` once per band): worked out once by `analyse` and passed to each
// call. Without it, `draw` works it out itself, the same.
struct Analysis
{
    std::vector<float> spectrum; // (Empty: the spectrum is not shown.)
    std::array<float, 3> bands {};
};
Analysis analyse(int width, const CreativeEffects& e, const AudioVisualFrame& frame, Layer layer = Layer::all);

void draw(juce::Graphics& g, int width, int height, const CreativeEffects& e,
          const AudioVisualFrame& frame, float alpha, double time = 0.0, Layer layer = Layer::all,
          float overscan = 0.0f, float below = 0.0f, const Analysis* analysis = nullptr);

// Spectrum in dB (0 dB = a full-scale sine) at `points` log-spaced
// frequencies from 20 Hz to 20 kHz, averaged over recent windows by
// `smoothing` (0-1) and tilted by `tilt` dB per octave around 1 kHz.
std::vector<float> spectrum(const AudioVisualFrame& frame, int fftOrder, float smoothing, float tilt, int points);
// Channel level in dBFS from the columns: peak meter with a 24 dB/s fall,
// and the highest peak of the last 1.5 s.
struct ChannelLevels { float peak = -120.0f, hold = -120.0f; };
ChannelLevels levels(const AudioVisualFrame& frame, bool right);
}

// Renders frames of a project's snapshot. It keeps its own video readers,
// so each user of it (the preview, the export) has a renderer of its own,
// used by one thread. Readers are pooled by file, as video editors pool
// their decoders: however many clips use a file (copies pasted along the
// timeline), a reader of it is shared by the clips that take turns, and a
// second one opens only for two clips of it in one frame (a transition
// between them). A clip keeps the reader it last read with (it reads on
// from where it was), else takes the idle one of its file nearest in time.
// A lyric chunk's Input gain (Macros): the sound its effects hear, that
// many decibels louder or quieter. The band levels are scaled (and held to
// 0-1, as levels are); the visualizers' sound is a scaled copy (its LUFS
// moved by the gain). 0 dB: the same sound, not copied.
struct HeardSound
{
    float bass = 0.0f, mid = 0.0f, treble = 0.0f;
    std::shared_ptr<const AudioVisualFrame> audio;
};
HeardSound withInputGain(float decibels, float bass, float mid, float treble, std::shared_ptr<const AudioVisualFrame> audio);
