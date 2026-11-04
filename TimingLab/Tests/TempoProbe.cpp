// Tempo detection on audio files, for tuning it (not a test).
//
//   TimingLabTempoProbe song.mp3 [more files...]
//
// A file named "<bpm>_..." is checked against that tempo. Each is analysed
// again from a quarter and from halfway in: the same tempo, and a bar 1 on
// the same grid (the same bars, a whole number of them apart), or it says.
#include "../Source/TempoDetection.h"
#include <juce_events/juce_events.h>
#include <iostream>

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    int wrong = 0;
    for (int i = 1; i < argc; ++i)
    {
        const juce::File file(juce::String::fromUTF8(argv[i]));
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        if (reader == nullptr)
        {
            std::cout << file.getFileName() << ": cannot read\n";
            ++wrong;
            continue;
        }
        const auto started = juce::Time::getMillisecondCounterHiRes();
        const auto result = TempoDetection::analyse(*reader);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - started;
        const double expected = file.getFileName().upToFirstOccurrenceOf("_", false, false).getDoubleValue();
        const bool right = expected <= 0.0 || (result.found && std::abs(result.bpm - expected) < 0.5);
        if (!right) ++wrong;
        std::cout << file.getFileName() << " (" << juce::String(reader->lengthInSamples / reader->sampleRate, 1) << " s): "
                  << (result.found ? juce::String(result.bpm, 2) + " BPM, bar 1 at " + juce::String(result.firstBeat, 3)
                                         + " s, confidence " + juce::String(result.confidence, 2)
                                   : juce::String("no tempo"))
                  << (expected > 0.0 ? (right ? "  [right]" : "  [WRONG: " + juce::String(expected) + "]") : juce::String())
                  << "  " << juce::String(ms, 0) << " ms\n";
        if (!result.found) continue;
        for (const double from : { 0.25, 0.5 })
        {
            const auto start = (juce::int64)(reader->lengthInSamples * from);
            juce::AudioSubsectionReader part(reader.get(), start, reader->lengthInSamples - start, false);
            const auto again = TempoDetection::analyse(part);
            const double bar = 240.0 / result.bpm;
            // Where this part's bar 1 is in the whole song, against the whole's bars.
            double apart = std::fmod(again.firstBeat + (double)start / reader->sampleRate - result.firstBeat, bar);
            if (apart > bar * 0.5) apart -= bar;
            if (apart < -bar * 0.5) apart += bar;
            const bool same = again.found && std::abs(again.bpm - result.bpm) < 0.05 && std::abs(apart) < 0.03;
            if (!same) ++wrong;
            std::cout << "    from " << juce::roundToInt(from * 100) << "%: " << juce::String(again.bpm, 2) << " BPM, its bar 1 "
                      << juce::String(apart * 1000.0, 0) << " ms off the whole's bars" << (same ? "" : "  [DIFFERENT]") << "\n";
        }
    }
    return wrong == 0 ? 0 : 1;
}
