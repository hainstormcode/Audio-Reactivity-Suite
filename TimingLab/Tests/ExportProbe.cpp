// Export speed on a real project, for tuning the renderer (not a test).
//   TimingLabExportProbe project.timinglab frames [width height threads]
//     renders `frames` frames (runs of ten along the timeline, or from
//     PROBE_START seconds on) and says how long they took, by part of the look;
//     PROBE_PNG=file.png keeps the last one.
//   TimingLabExportProbe project.timinglab export seconds [gpu|cpu] [width height]
//     runs the app's own export for that many seconds and says how fast it went.
// A song the project cannot find (saved on another computer) is looked for
// beside the project.
#include "../Source/PluginProcessor.h"
#include "../Source/AppEngine.h"
#include "../Source/AppProject.h"
#include "../Source/TimingRender.h"
#include "../../Core/RenderCost.h"
#include <iostream>

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 3)
    {
        std::cout << "TimingLabExportProbe project.timinglab frames [width height threads]\n"
                     "TimingLabExportProbe project.timinglab export seconds [gpu|cpu] [width height]\n";
        return 1;
    }
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    juce::File missing;
    const auto result = AppProject::load(juce::File(argv[1]), *processor, engine, missing);
    if (result.failed()) { std::cout << "Could not open: " << result.getErrorMessage() << "\n"; return 1; }
    if (missing != juce::File())
    {
        const auto beside = juce::File(argv[1]).getSiblingFile(missing.getFileName());
        std::cout << "song " << (engine.loadAudioFile(beside, false) ? "found beside the project" : "missing") << "\n";
    }
    const double length = engine.getTimelineLength();
    std::cout << "timeline " << length << " s\n";
    const int cores = juce::jmax(1, (int)std::thread::hardware_concurrency());

    if (juce::String(argv[2]) == "export")
    {
        const double seconds = argc > 3 ? juce::String(argv[3]).getDoubleValue() : 20.0;
        VideoExporter::ExportSettings settings;
        settings.hardwareEncoding = argc <= 4 || juce::String(argv[4]) != "cpu";
        if (argc > 6) { settings.width = juce::String(argv[5]).getIntValue(); settings.height = juce::String(argv[6]).getIntValue(); }
        settings.renderThreads = cores;
        settings.outputPath = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("export_probe.mp4").getFullPathName();
        if (settings.hardwareEncoding) VideoExporter::findHardwareEncoder(); // (The probe first, as the panel waits for it.)
        juce::String error;
        if (!engine.startExport(settings, LookParams(), error)) { std::cout << "export: " << error << "\n"; return 1; }
        const auto start = juce::Time::getMillisecondCounterHiRes();
        juce::int64 framesAtFirst = 0;
        double first = 0.0;
        while (processor->isExporting() && juce::Time::getMillisecondCounterHiRes() - start < seconds * 1000.0)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
            const auto progress = processor->getExportProgress();
            if (first == 0.0 && progress.renderedFrames > 0) { first = juce::Time::getMillisecondCounterHiRes(); framesAtFirst = progress.renderedFrames; }
        }
        const auto progress = processor->getExportProgress();
        const double elapsed = juce::jmax(0.001, (juce::Time::getMillisecondCounterHiRes() - first) / 1000.0);
        std::cout << progress.encoder << ": " << progress.renderedFrames << " frames, "
                  << (double)(progress.renderedFrames - framesAtFirst) / elapsed << " frames/s after the first; "
                  << progress.statusText << progress.errorText << "\n";
        processor->getExporter().cancelExport();
        return 0;
    }

    const int frames = juce::jmax(1, juce::String(argv[2]).getIntValue());
    TimingRender::FrameRequest request;
    request.width = argc > 4 ? juce::String(argv[3]).getIntValue() : 1920;
    request.height = argc > 4 ? juce::String(argv[4]).getIntValue() : 1080;
    request.threads = argc > 5 ? juce::String(argv[5]).getIntValue() : cores;
    request.opaque = true;
    request.waitForTracking = true;
    auto snapshot = processor->getSnapshot();
    // The song's sound for the visualizers, as the export feeds it.
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> song(formats.createReaderFor(engine.getAudioFile()));
    AudioVisualFeed feed;
    if (song != nullptr) feed.prepare(song->sampleRate);
    juce::AudioBuffer<float> sound;
    double fed = -1.0;
    const auto feedTo = [&](double time)
    {
        if (song == nullptr) return;
        if (time < fed || time - fed > 2.0) { feed.reset(); fed = juce::jmax(0.0, time - 2.0); }
        const auto from = (juce::int64)(fed * song->sampleRate), to = (juce::int64)(time * song->sampleRate);
        if (to <= from) return;
        sound.setSize(2, (int)(to - from), false, false, true);
        song->read(&sound, 0, (int)(to - from), from, true, true);
        feed.process(sound.getReadPointer(0), sound.getReadPointer(1), sound.getNumSamples());
        fed = time;
        request.audio = feed.snapshot();
    };
    const char* startAt = std::getenv("PROBE_START");
    TimingRender::Renderer renderer;
    double total = 0.0, worst = 0.0;
    RenderCost cost;
    for (int i = 0; i < frames; ++i)
    {
        // Runs of consecutive frames, as an export reads them, at points along the timeline.
        const int run = 10;
        request.time = startAt != nullptr ? std::atof(startAt) + i / 30.0
                                          : length * (double)(i / run) / (double)juce::jmax(1, (frames + run - 1) / run) + (double)(i % run) / 30.0;
        feedTo(request.time);
        RenderCost::sink() = i > 0 ? &cost : nullptr; // (The first frame opens the files: not counted.)
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        auto image = renderer.render(*snapshot, request);
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        if (i > 0) { total += ms; worst = juce::jmax(worst, ms); }
        if (i % 10 == 0)
            std::cout << "frame at " << juce::String(request.time, 2) << " s: " << juce::roundToInt(ms) << " ms\n";
        if (i == frames - 1)
            if (const char* png = std::getenv("PROBE_PNG"))
            {
                juce::FileOutputStream out { juce::File(png) };
                out.setPosition(0);
                out.truncate();
                juce::PNGImageFormat().writeImageToStream(image, out);
            }
    }
    RenderCost::sink() = nullptr;
    const int counted = juce::jmax(1, frames - 1);
    for (int part = 0; part < RenderCost::partCount; ++part)
        std::cout << RenderCost::partName(part) << ": " << cost.ms[(size_t)part] / counted << " ms a frame\n";
    std::cout << "average " << total / counted << " ms (" << 1000.0 * counted / juce::jmax(0.001, total)
              << " frames/s), worst " << worst << " ms, " << request.threads << " threads\n";
    return 0;
}
