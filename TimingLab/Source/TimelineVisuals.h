#pragma once

#include "AudioVisual.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

// The audio visualizers' view of the timeline at a moment of it: what
// AudioVisualFeed would hold had the timeline's sound (the song and the audio
// tracks) played from its start to that moment, with nothing else heard. So
// they show the frame they are on: the same picture for the same frame
// however the playhead got there (playing, stepping back, scrubbing), and
// nothing moves while the playhead does not (resizing the window).
//
// The timeline is analysed once, in the background, as the feed would hear it
// (its 10 ms columns and 100 ms loudness blocks, from the start); a frame then
// takes the columns and blocks up to its moment and the samples just before
// it, and works out the rest as the feed's snapshot does.
class TimelineVisuals final : private juce::Thread
{
public:
    // The timeline's sound, read by one thread (each reader is its own).
    struct Sound
    {
        virtual ~Sound() = default;
        // `numSamples` (stereo) from `fromSeconds` on, at `rate`, into `block` (cleared first).
        virtual void read(juce::AudioBuffer<float>& block, int numSamples, double fromSeconds, double rate) = 0;
    };
    using MakeSound = std::function<std::unique_ptr<Sound>()>;

    explicit TimelineVisuals(MakeSound make);
    ~TimelineVisuals() override;

    // Compare revisions and exact duration/rate without walking the clips.
    struct AnalysisKey
    {
        int song = -1, mix = -1;
        double length = 0.0, rate = 0.0;
        bool operator==(const AnalysisKey&) const = default;
    };
    void analyse(AnalysisKey);
    // The visualizers' view at `seconds` into the timeline (null before the
    // first analysis is done). Message thread.
    std::shared_ptr<const AudioVisualFrame> frameAt(double seconds);
    // Changes when an analysis finishes.
    int getVersion() const { return version.load(); }
    bool isAnalysing() const { return isThreadRunning(); }
    // Waits for the analysis (the checks).
    void waitUntilDone(int timeoutMs = 30000);

private:
    struct Tables
    {
        double rate = 48000.0;
        int columnLength = 480, blockLength = 4800;
        std::vector<AudioVisualFrame::Column> columns; // Every 10 ms from the start.
        std::vector<double> energies;                  // Every 100 ms: K-weighted mean square.
    };
    MakeSound makeSound;
    std::unique_ptr<Sound> reading; // The message thread's.
    AnalysisKey key;
    double pendingLength = 0.0, pendingRate = 48000.0;
    std::shared_ptr<const Tables> tables;
    std::mutex tablesLock;
    std::atomic<int> version { 0 };
    // The last frame asked for (the same moment again: the same frame).
    std::shared_ptr<const AudioVisualFrame> lastFrame;
    double lastSeconds = -1.0;
    const Tables* lastTables = nullptr;

    void run() override;
};
