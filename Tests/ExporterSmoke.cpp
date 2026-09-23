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

    const auto setParameter = [&](const char* id, float value)
    {
        if (auto* parameter = processor.getAPVTS().getParameter(id))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    };
    for (const auto* id : { "glow", "bloom", "scanlines", "warp", "noise", "chromatic",
                            "sensitivity", "shadow_brightness", "bg_brightness" })
        setParameter(id, 0.0f);
    setParameter("text_brightness", 1.0f);
    setParameter("gradient_amount", 1.0f);
    setParameter("gradient_hue", 225.0f);
    setParameter("grade_saturation", 0.0f);
    setParameter("letterbox_amount", 0.2f);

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

    // Check the actual encoded frame, not just the shared render function.
    // The monochrome backdrop and black bars must survive the offline path.
    juce::String ffmpeg = "ffmpeg";
    for (const auto* candidate : { "/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg", "/usr/bin/ffmpeg" })
        if (juce::File(candidate).existsAsFile()) { ffmpeg = candidate; break; }
    juce::ChildProcess decoder;
    const bool started = decoder.start(juce::StringArray { ffmpeg, "-v", "error", "-i",
        output.getFullPathName(), "-frames:v", "1", "-f", "image2pipe", "-vcodec", "png", "pipe:1" },
        juce::ChildProcess::wantStdOut);
    juce::MemoryOutputStream frameData;
    char chunk[4096];
    if (started)
        for (int bytes; (bytes = decoder.readProcessOutput(chunk, sizeof(chunk))) > 0;)
            frameData.write(chunk, (size_t)bytes);
    const auto frame = juce::ImageFileFormat::loadFrom(frameData.getData(), frameData.getDataSize());
    const bool decoded = started && decoder.waitForProcessToFinish(5000)
        && decoder.getExitCode() == 0 && frame.isValid();
    bool effectsPresent = false;
    if (decoded)
    {
        const auto top = frame.getPixelAt(settings.width / 2, 4);
        const auto bottom = frame.getPixelAt(settings.width / 2, settings.height - 5);
        const auto backdrop = frame.getPixelAt(12, settings.height / 2);
        effectsPresent = top.getBrightness() < 0.03f && bottom.getBrightness() < 0.03f
            && backdrop.getBrightness() > 0.04f
            && std::abs((int)backdrop.getRed() - (int)backdrop.getGreen()) <= 3
            && std::abs((int)backdrop.getGreen() - (int)backdrop.getBlue()) <= 3;
    }
    output.deleteFile();
    if (!effectsPresent)
    {
        std::cerr << "Exported frame is missing monochrome grading, gradient or letterboxing\n";
        return 3;
    }
    std::cout << "Verified creative effects in the encoded video frame\n";
    return 0;
}
