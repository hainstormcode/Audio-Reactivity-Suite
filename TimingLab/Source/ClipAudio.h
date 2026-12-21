#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <map>
#include <set>
#include <memory>
#include <vector>

// The sound of video files, for audio tracks (a clip's "Use its audio"). A
// video file's first audio track is extracted once, in the background, to a
// WAV in the app's cache (by the system: AVFoundation on the Mac, Media
// Foundation on Windows), kept for the next time while the file is the same.
// The mixer reads those WAVs (mapped into memory, nothing read from disk on
// the audio thread) and adds the audio clips into the song's blocks, for
// playback and the export alike.
namespace ClipAudio
{
// Extracts `video`'s first audio track to a 32-bit float WAV at `wav`. On
// failure the result says why (a file without sound, a format the system
// cannot read), and `wav` is removed.
juce::Result extractToWav(const juce::File& video, const juce::File& wav);

// Where a video file's sound is kept: named for its path, size and date, so
// a changed file is extracted again.
juce::File cachedWavFor(const juce::File& video);
// A video file's sound in the cache (at cachedWavFor), extracted there when
// it is not there yet: written beside it, then put in place, so a
// half-written one is never read (by the mixer, or the subtitles), nor kept
// by a crash. One file is extracted once at a time: the second to want it
// finds it done. Background threads only.
juce::Result extractToCache(const juce::File& video, const juce::File& wav);
// The checks keep their extractions in a folder of their own.
void setCacheFolderForTesting(const juce::File& folder);
// Only after the editor, mixer and export workers have closed on quit.
// Returns the number of generated files removed.
int clearCachedAudio();

// A sound at another speed with its pitch kept (as Ableton warps a clip):
// `source` (a WAV) stretched in time by 1 / `speed` into `target`, by WSOLA
// (overlapping windows of it, each placed where its waveform best continues
// the one before, so nothing is resampled). Background threads only.
juce::Result stretchToWav(const juce::File& source, const juce::File& target, double speed, const std::function<bool()>& keepGoing = {});
// Where a sound stretched to a speed is kept (beside its extraction).
juce::File cachedStretchFor(const juce::File& wav, double speed);
// Speeds are kept to a thousandth.
inline int speedKey(double speed) { return juce::roundToInt(speed * 1000.0); }

class Mixer final : private juce::ChangeListener, private juce::Timer
{
public:
    Mixer();
    ~Mixer() override;

    // A clip of a file's sound on the timeline: from `start` to `end`
    // seconds, from `in` seconds into the file at `speed` (looping between
    // `in` and `out` when `loop`; out < 0: the file's end), at `gain`.
    struct Clip
    {
        juce::File media;
        double start = 0.0, end = 0.0, in = 0.0, out = -1.0, speed = 1.0;
        float gain = 1.0f;
        bool loop = false;
        bool operator==(const Clip&) const = default;
        double fadeIn = 0.0, fadeOut = 0.0; // Seconds it fades in from its start, and out before its end.
    };
    // The clips to play (message thread). Files not yet extracted are
    // extracted, and join in when ready.
    void setClips(std::vector<Clip> clips);

    // Adds the clips sounding from `fromSeconds` into the first `numSamples`
    // of `block` (stereo) at `rate` (the audio thread or the export's).
    // `scratch` is the caller's own (each thread has one).
    void mix(juce::AudioBuffer<float>& block, int numSamples, double fromSeconds, double rate, juce::AudioBuffer<float>& scratch) const;

    // The clips as they sound now, and their sounds, kept: mixed as they
    // were, whatever setClips is given after (an export's sound is the
    // project's when it started). Any thread.
    struct Playing
    {
        Clip clip;
        std::shared_ptr<juce::AudioFormatReader> reader;
    };
    struct Plan
    {
        std::vector<Playing> clips;
        // A preview can omit pending readers or resample while stretching.
        // Export must never freeze either fallback into the soundtrack.
        juce::String exportProblem;
    };
    std::shared_ptr<const Plan> hold() const;
    static void mix(const std::shared_ptr<const Plan>& held, juce::AudioBuffer<float>& block, int numSamples, double fromSeconds, double rate,
                    juce::AudioBuffer<float>& scratch);
    // A scratch buffer big enough for any block `mix` takes.
    static void prepareScratch(juce::AudioBuffer<float>& scratch) { scratch.setSize(2, scratchSize, false, false, true); }

    // A file's waveform, once its sound is extracted (null before, or
    // without sound). Message thread.
    juce::AudioThumbnail* thumbnailFor(const juce::File& media);
    // What became of a file's sound: "" ready, else why not (or "Extracting...").
    juce::String problemFor(const juce::File& media) const;
    bool isExtracting() const;
    bool isStretching() const;
    // A sound became ready or a waveform has more detail (message thread).
    std::function<void()> onChanged;
    // Only changes to the playing mix, never thumbnail notifications.
    std::function<void()> onPlanChanged;

    // Waits for the extractions under way (tests).
    void waitForExtractions();

private:
    static constexpr int scratchSize = 1 << 16;
    struct Source
    {
        juce::File wav;
        std::shared_ptr<juce::AudioFormatReader> reader; // Mapped into memory.
        std::unique_ptr<juce::AudioThumbnail> thumbnail;
        bool extracting = false;
        juce::String problem;
        // Its sound stretched to the speeds clips play it at (pitch kept), by speedKey.
        std::map<int, std::shared_ptr<juce::AudioFormatReader>> stretched;
        std::map<int, std::shared_ptr<std::atomic<bool>>> stretching; // Cancellation per source and speed.
    };
    using StretchKey = std::pair<juce::String, int>;
    std::set<StretchKey> pending;
    void timerCallback() override;
    void stretch(const juce::String& path, int key);
    void stretchReady(const juce::String& path, int key, const juce::File& wav);
    std::map<juce::String, Source> sources; // By the video file's path (message thread).
    std::shared_ptr<const Plan> plan;
    mutable juce::SpinLock planLock;
    std::vector<Clip> wanted;
    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache thumbnailCache { 16 };
    juce::ThreadPool extractor { 1 };
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);

    void extract(const juce::File& media);
    void requestStretches();
    void sourceReady(const juce::String& path, const juce::File& wav, const juce::String& problem);
    void publish();
    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Mixer)
};
}
