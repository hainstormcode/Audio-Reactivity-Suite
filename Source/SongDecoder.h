#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

// Songs in formats JUCE's readers cannot open, decoded by the system into a
// temporary WAV that the app plays, draws and exports from (AppEngine). On
// Windows: AAC and ALAC (.m4a, .aac, .mp4) through Media Foundation. The Mac
// reads those itself (Core Audio), so there is nothing to decode there.
namespace SongDecoder
{
// The extensions the system decodes (".m4a" style); empty where none.
juce::StringArray extensions();

// The file's extension is one the system decodes.
bool canDecode(const juce::File& file);

// Decodes the file's first audio stream to a 32-bit float WAV at
// `destination`. On failure the result says why, in a sentence for the
// person, and `destination` may hold part of the song (delete it).
juce::Result decodeToWav(const juce::File& source, const juce::File& destination);

// A new temporary file to decode a song into.
juce::File newTemporaryFile();

// Deletes decoded songs left in the temporary folder by an app that did not
// close normally (older than a day; one still open cannot be deleted).
void removeStaleFiles();

// Writes interleaved float audio (as decoders give it) to a 32-bit float WAV.
class FloatWavWriter
{
public:
    // Starts the file (replacing one there), or says why it cannot.
    juce::Result open(const juce::File& destination, double sampleRate, int numChannels);
    bool isOpen() const { return writer != nullptr; }
    int getNumChannels() const { return channels; }
    // Appends `frames` frames of `getNumChannels()` interleaved samples.
    bool write(const float* interleaved, int frames);
    juce::int64 getFramesWritten() const { return written; }
    // Finishes the WAV's header (also on destruction).
    void close() { writer.reset(); }

private:
    std::unique_ptr<juce::AudioFormatWriter> writer;
    juce::AudioBuffer<float> block;
    int channels = 0;
    juce::int64 written = 0;
};
}
