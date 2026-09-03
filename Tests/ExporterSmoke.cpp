#include "../Source/PluginProcessor.h"
#include <cmath>
#include <iostream>

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    LyricVSTAudioProcessor processor;
    constexpr double sampleRate = 44100.0;
    constexpr int blockSize = 512;
    processor.prepareToPlay(sampleRate, blockSize);

    auto& lyrics = processor.getLyricManager();
    lyrics.addEvent(-1, "OFFLINE EXPORT");
    lyrics.updateTiming(0, 0.0);

    // /private/tmp is writable in the sandbox used by the automated smoke run.
    juce::File tempDirectory("/private/tmp");
    auto output = tempDirectory.getNonexistentChildFile("lyricvst_export_smoke", ".mp4", false);

    VideoExporter::ExportSettings settings;
    settings.width = 160;
    settings.height = 90;
    settings.fps = 10;
    settings.bitrate = 500000;
    settings.renderThreads = 2;
    settings.outputPath = output.getFullPathName();
    std::cout << "Destination: " << settings.outputPath << "\n";

    if (!processor.armDawExport(settings, processor.getCurrentCrtParams()))
    {
        std::cerr << "Could not arm exporter\n";
        return 1;
    }

    juce::AudioBuffer<float> audio(2, blockSize);
    juce::MidiBuffer midi;
    processor.setNonRealtime(true);

    double phase = 0.0;
    const double phaseStep = juce::MathConstants<double>::twoPi * 110.0 / sampleRate;
    for (int block = 0; block < 44; ++block)
    {
        for (int sample = 0; sample < blockSize; ++sample)
        {
            const float value = (float)(std::sin(phase) * 0.15);
            phase += phaseStep;
            audio.setSample(0, sample, value);
            audio.setSample(1, sample, value * 0.8f);
        }
        processor.processBlock(audio, midi);
    }

    processor.setNonRealtime(false);
    processor.processBlock(audio, midi); // Signals the offline-to-realtime transition.

    for (int attempt = 0; attempt < 600 && processor.isExporting(); ++attempt)
        juce::Thread::sleep(50);

    const auto progress = processor.getExportProgress();
    const bool succeeded = progress.state == VideoExporter::State::complete
                        && output.existsAsFile() && output.getSize() > 0;

    if (!succeeded)
    {
        std::cerr << "Export failed: " << progress.errorText << "\n";
        output.deleteFile();
        return 2;
    }

    std::cout << "Rendered " << progress.renderedFrames << " frames to "
              << output.getSize() << " bytes\n";
    output.deleteFile();
    return 0;
}
