// Exports a saved project the way the app does (its song through the
// plug-in, offline), without the window, for reproducing export problems:
//   LyricVSTProjectExport <project> <output video> [width] [height] [fps] [bitrate Mbps]
// Prints the progress and what the exporter reported. A project without its
// song can be given one: PROJECT_EXPORT_SONG=<audio file>. Not a test.
#include "../Source/PluginProcessor.h"
#include "../Source/AppEngine.h"
#include "../Source/AppProject.h"
#include "../Source/AppMode.h"
#include <iostream>

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    if (argc < 3)
    {
        std::cerr << "LyricVSTProjectExport <project> <output video> [width] [height] [fps] [bitrate Mbps]\n";
        return 1;
    }
    AppMode::setStandalone(true);
    juce::PluginHostType::jucePlugInClientCurrentWrapperType = juce::AudioProcessor::wrapperType_Standalone;
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto project = cwd.getChildFile(juce::String::fromUTF8(argv[1]));
    LyricVSTAudioProcessor processor;
    AppEngine engine(processor);
    engine.onError = [](const juce::String& title, const juce::String& message)
    {
        std::cerr << title << ": " << message << '\n';
    };
    juce::File missingAudio;
    const auto loaded = AppProject::load(project, processor, engine, missingAudio);
    // A project without a song (or whose song is gone) can be given one:
    // PROJECT_EXPORT_SONG=<audio file>.
    if (const auto song = juce::SystemStats::getEnvironmentVariable("PROJECT_EXPORT_SONG", {}); song.isNotEmpty()
        && (!engine.hasAudio() || missingAudio != juce::File()))
    {
        missingAudio = juce::File();
        engine.loadAudioFile(cwd.getChildFile(song));
    }
    if (loaded.failed() || missingAudio != juce::File() || !engine.hasAudio())
    {
        std::cerr << "Could not load " << project.getFullPathName() << ": " << loaded.getErrorMessage()
                  << (missingAudio != juce::File() ? " (song missing: " + missingAudio.getFullPathName() + ")" : juce::String()) << '\n';
        return 1;
    }

    VideoExporter::ExportSettings settings;
    settings.outputPath = cwd.getChildFile(juce::String::fromUTF8(argv[2])).getFullPathName();
    if (argc > 3) settings.width = juce::String(argv[3]).getIntValue();
    if (argc > 4) settings.height = juce::String(argv[4]).getIntValue();
    if (argc > 5) settings.fps = juce::String(argv[5]).getIntValue();
    if (argc > 6) settings.bitrate = juce::roundToInt(juce::String(argv[6]).getDoubleValue() * 1.0e6);
    const auto look = processor.getCurrentLook();
    if (PresetBlend::usesTransparency(look)) VideoExporter::requireAlpha(settings);
    std::cout << "Exporting " << engine.getAudioLength() << " s at " << settings.width << "x" << settings.height << ", "
              << settings.fps << " fps" << (settings.alpha ? ", with alpha" : "") << " to " << settings.outputPath << '\n';

    juce::String error;
    if (!engine.startExport(settings, look, error))
    {
        std::cerr << "Could not start: " << error << '\n';
        return 1;
    }
    const auto started = juce::Time::getMillisecondCounterHiRes();
    juce::String lastStatus;
    while (engine.isRenderingExport())
    {
        juce::Thread::sleep(200);
        const auto progress = processor.getExportProgress();
        if (progress.statusText != lastStatus)
        {
            lastStatus = progress.statusText;
            std::cout << "  " << lastStatus << (progress.encoder.isNotEmpty() ? "  [" + progress.encoder + "]" : juce::String()) << '\n';
        }
    }
    engine.waitForExport();
    const auto progress = processor.getExportProgress();
    std::cout << (progress.state == VideoExporter::State::complete ? "Done" : "Failed") << " in "
              << (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0 << " s: " << progress.statusText << '\n';
    if (progress.errorText.isNotEmpty()) std::cout << "Error: " << progress.errorText << '\n';
    return progress.state == VideoExporter::State::complete ? 0 : 2;
}
