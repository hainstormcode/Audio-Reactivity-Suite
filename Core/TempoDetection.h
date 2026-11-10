#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <functional>

// A song's tempo and where its beats fall, found from the song itself: how
// the sound starts (onsets: a spectral flux), the period that repeats best
// (autocorrelation, with a preference for tempos near 120 BPM, as people
// tap them), refined against the whole song together with the beats'
// phase, then which beat of four starts the bar (the low end's onsets, where
// kicks land, are strongest on the downbeat). Seconds of the song.
namespace TempoDetection
{
struct Result
{
    bool found = false;
    double bpm = 0.0;
    // The first bar's downbeat: the earliest one at the song's start or
    // after it (or a hair before it); beats are firstBeat + k * 60 / bpm.
    double firstBeat = 0.0;
    float confidence = 0.0f; // 0..1: how much better the tempo found fits than others.
};

// Reads the song (at most its first `maximumSeconds`). `keepGoing` is asked
// now and then (false stops it: nothing found).
Result analyse(juce::AudioFormatReader& reader, const std::function<bool()>& keepGoing = {}, double maximumSeconds = 360.0);

// The envelopes a song is analysed from, a value a frame: the onsets (the
// spectral flux of the log magnitudes) and those of the low end alone
// (kicks: the steadiest timekeeper), and the rises of the loudness itself
// in the low end, the highs and the whole (empty: the onsets' stand in).
// `colour`: each frame's spectrum from about 60 Hz to 2 kHz in
// `colourBands` bands (log loudness), for where the chords change.
struct Envelopes
{
    static constexpr int colourBands = 32;
    std::vector<float> onsets, lowOnsets, low, high, loud, colour;
};
Result fromEnvelopes(const Envelopes& envelopes, double framesPerSecond);
}
