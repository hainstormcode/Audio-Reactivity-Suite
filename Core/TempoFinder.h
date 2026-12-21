#pragma once

#include "TempoDetection.h"
#include <juce_events/juce_events.h>
#include <atomic>
#include <memory>
#include <thread>

// Finds a song's tempo in the background (TempoDetection) for an app's
// engine: a worker reads its own reader of the song, and the result comes
// back on the message thread, unless the finder was stopped (another song)
// or deleted since. Each finished run counts once, found or not.
class TempoFinder
{
public:
    ~TempoFinder() { stop(); }

    // Stops a run in progress and starts finding from `reader`.
    void start(std::unique_ptr<juce::AudioFormatReader> reader, std::function<void(const TempoDetection::Result&)> onFinished)
    {
        stop();
        if (reader == nullptr) return;
        finishing = std::move(onFinished);
        stopping.store(false);
        ready.store(false);
        running.store(true);
        const int run = ++runs;
        worker = std::thread([this, run, source = std::move(reader), token = std::weak_ptr<bool>(alive)]
        {
            result = TempoDetection::analyse(*source, [this] { return !stopping.load(); });
            if (stopping.load()) return;
            ready.store(true);
            juce::MessageManager::callAsync([this, run, token]
            {
                if (token.lock() != nullptr && run == runs) deliver(); // Not gone, nor started again since.
            });
        });
    }

    void stop()
    {
        stopping.store(true);
        if (worker.joinable()) worker.join();
        running.store(false);
        ready.store(false);
    }

    bool isRunning() const { return running.load(); }
    int getFinishedRuns() const { return finished.load(); }
    bool lastFound() const { return found.load(); }

    // Waits for the run to finish and applies its result now (tests).
    void waitUntilDone()
    {
        if (!running.load()) return;
        if (worker.joinable()) worker.join();
        deliver();
    }

    // A found tempo as a person would type it when it is that close: whole,
    // else to a hundredth.
    static double rounded(double bpm)
    {
        const double whole = std::round(bpm);
        return std::abs(bpm - whole) < 0.15 ? whole : std::round(bpm * 100.0) / 100.0;
    }

private:
    std::thread worker;
    TempoDetection::Result result;                                // The worker's, until ready.
    std::function<void(const TempoDetection::Result&)> finishing; // Message thread.
    std::atomic<bool> running { false }, stopping { false }, ready { false }, found { false };
    std::atomic<int> finished { 0 };
    int runs = 0; // Message thread: which run a result is from.
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);

    // Message thread: the finished run's result, once.
    void deliver()
    {
        if (!running.load() || !ready.load()) return;
        if (worker.joinable()) worker.join();
        running.store(false);
        ready.store(false);
        found.store(result.found);
        ++finished;
        if (finishing) finishing(result);
    }
};
