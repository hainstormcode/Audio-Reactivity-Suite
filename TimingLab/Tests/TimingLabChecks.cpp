// Timing Lab's checks: the app's identity and projects, and (as Timing Lab
// grows) its media, layers, rendering and window. Throws on the first
// failure; prints one line per part that passed.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/AppEngine.h"
#include "../Source/AppProject.h"
#include "../Source/Edition.h"
#include <iostream>
#include <stdexcept>

namespace
{
void require(bool condition, const juce::String& description)
{
    if (!condition) throw std::runtime_error(description.toStdString());
}

// A folder of this run's own (removed at the end).
juce::File scratchFolder()
{
    static const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                   .getChildFile("TimingLabChecks-" + juce::String(juce::Time::getCurrentTime().toMilliseconds()));
    folder.createDirectory();
    return folder;
}

void checkIdentity()
{
    require(juce::String(Edition::productName) == "Timing Lab", "the product is Timing Lab");
    require(juce::String(Edition::title) == "TL", "its short title is TL");
    require(AppProject::fileExtension() == ".timinglab", "its projects are .timinglab files");
    require(juce::String(JucePlugin_Name) == "Timing Lab", "the app is built as Timing Lab");
    std::cout << "Passed: Timing Lab's name, title and project files\n";
}

void checkProjects()
{
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    processor->setAppHost(&engine);
    processor->getLyricManager().addEvent(-1, "First line");
    processor->getLyricManager().addEvent(0, "Second line");

    const auto file = scratchFolder().getChildFile("Check" + AppProject::fileExtension());
    require(AppProject::save(file, *processor, engine).wasOk() && file.existsAsFile(), "a project saves");
    auto xml = juce::XmlDocument::parse(file);
    require(xml != nullptr && xml->getStringAttribute("product") == "Timing Lab", "the project says it is Timing Lab's");

    auto reopened = LyricVSTAudioProcessor::createForApp();
    AppEngine reopenedEngine(*reopened);
    reopened->setAppHost(&reopenedEngine);
    juce::File missing;
    require(AppProject::load(file, *reopened, reopenedEngine, missing).wasOk(), "the project opens again");
    require(reopened->getLyricManager().getNumEvents() == 2
                && reopened->getLyricManager().getEvents()[1].text == "Second line",
            "the reopened project has its script");

    // A Lyric Video Maker project opens too (Timing Lab grew out of it).
    xml->setAttribute("product", "Lyric Video Maker");
    const auto lyricProject = scratchFolder().getChildFile("FromLyricVideoMaker.lyricvideo");
    require(xml->writeTo(lyricProject), "a Lyric Video Maker project is written");
    auto converted = LyricVSTAudioProcessor::createForApp();
    AppEngine convertedEngine(*converted);
    converted->setAppHost(&convertedEngine);
    require(AppProject::load(lyricProject, *converted, convertedEngine, missing).wasOk()
                && converted->getLyricManager().getNumEvents() == 2,
            "a Lyric Video Maker project opens in Timing Lab");

    // Audio Playground's projects are refused.
    xml->setAttribute("product", "Audio Playground");
    const auto other = scratchFolder().getChildFile("Other.audioplayground");
    require(xml->writeTo(other), "an Audio Playground project is written");
    auto refused = LyricVSTAudioProcessor::createForApp();
    AppEngine refusedEngine(*refused);
    refused->setAppHost(&refusedEngine);
    require(AppProject::load(other, *refused, refusedEngine, missing).failed(), "an Audio Playground project is refused");
    std::cout << "Passed: projects save and open, Lyric Video Maker's open too, Audio Playground's are refused\n";
}

void checkEditor()
{
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    processor->setAppHost(&engine);
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditor());
        require(editor != nullptr, "the window's editor opens");
        editor->setSize(1280, 820);
        juce::Image picture(juce::Image::ARGB, 1280, 820, true);
        juce::Graphics g(picture);
        editor->paintEntireComponent(g, true);
    }
    std::cout << "Passed: the editor opens and paints\n";
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    AppMode::setStandalone(true);
    LyricVSTAudioProcessorEditor::setFirstLaunchDemoForTesting(0);
    int result = 0;
    try
    {
        checkIdentity();
        checkProjects();
        checkEditor();
        std::cout << "Timing Lab checks passed\n";
    }
    catch (const std::exception& failure)
    {
        std::cerr << "FAILED: " << failure.what() << "\n";
        result = 1;
    }
    scratchFolder().deleteRecursively();
    return result;
}
