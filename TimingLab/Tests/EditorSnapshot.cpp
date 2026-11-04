// Timing Lab's window as a picture, for reviewing it (not a test).
//
//   TimingLabEditorSnapshot out.png [width] [height] [scenario]
//
// Scenarios: editor (as it opens), effects, text, transitions, design,
// masking, lyric, media, export, looks.
// SNAPSHOT_PROJECT=<.timinglab>: that project. SNAPSHOT_VIDEOS=<a.mp4,b.mov>:
// a new project with those clips in the media script, timed one after
// another. SNAPSHOT_SONG=<audio>: with that song. SNAPSHOT_LYRICS=<a|b|c>:
// lyric lines, timed two seconds apart. SNAPSHOT_TIME=<seconds>: the playhead.
#include "../Source/TimingEditor.h"
#include "../Source/AppEngine.h"
#include "../Source/AppProject.h"

#include <iostream>

namespace
{
int dimension(const char* value, int fallback)
{
    return value == nullptr ? fallback : juce::jmax(320, juce::String(value).getIntValue());
}

void dispatch(int milliseconds)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil(milliseconds);
}

juce::File fromHere(const juce::String& path) { return juce::File::getCurrentWorkingDirectory().getChildFile(path); }
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    AppMode::setStandalone(true);
    const auto output = argc > 1 ? fromHere(juce::String::fromUTF8(argv[1])) : juce::File("/private/tmp/TimingLab.png");
    const int width = dimension(argc > 2 ? argv[2] : nullptr, 1440);
    const int height = dimension(argc > 3 ? argv[3] : nullptr, 900);
    const juce::String scenario = argc > 4 ? juce::String::fromUTF8(argv[4]) : "editor";
    if (!output.getParentDirectory().createDirectory())
    {
        std::cerr << "Could not make " << output.getParentDirectory().getFullPathName() << "\n";
        return 1;
    }

    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    engine.prepare(48000.0, 512);
    const auto get = [](const char* name) { return juce::SystemStats::getEnvironmentVariable(name, {}); };
    if (const auto project = get("SNAPSHOT_PROJECT"); project.isNotEmpty())
    {
        juce::File missing;
        const auto result = AppProject::load(fromHere(project), *processor, engine, missing);
        std::cout << (result.wasOk() ? "Opened " + project : "Could not open " + project + ": " + result.getErrorMessage()) << "\n";
    }
    if (const auto song = get("SNAPSHOT_SONG"); song.isNotEmpty())
        std::cout << (engine.loadAudioFile(fromHere(song)) ? "Loaded " : "Could not load ") << song << "\n";

    std::unique_ptr<juce::AudioProcessorEditor> owner(processor->createEditor());
    auto& editor = dynamic_cast<TimingEditor&>(*owner);
    editor.setSize(width, height);
    auto& context = editor.getContext();
    auto& timing = processor->getProject();

    if (const auto videos = get("SNAPSHOT_VIDEOS"); videos.isNotEmpty())
    {
        juce::Array<juce::File> files;
        for (const auto& path : juce::StringArray::fromTokens(videos, ",", "")) files.add(fromHere(path.trim()));
        editor.importVideos(files, context.getMediaLayer(), -1, 0.0);
    }
    if (const auto lines = get("SNAPSHOT_LYRICS"); lines.isNotEmpty())
    {
        auto& lyrics = processor->getLyricManager();
        int index = -1;
        for (const auto& line : juce::StringArray::fromTokens(lines, "|", "")) lyrics.addEvent(index++, line.trim());
        for (int i = 0; i < lyrics.getNumEvents(); ++i) lyrics.updateTiming(i, 0.5 + 2.0 * i);
    }
    dispatch(200);
    if (const auto time = get("SNAPSHOT_TIME"); time.isNotEmpty()) engine.setPlayPosition(time.getDoubleValue());

    // The first clip of a kind (video, text), on the timeline.
    const auto firstClip = [&timing](LayerKind kind)
    {
        for (const auto& layer : timing.getLayers())
            if (TimingProject::kindOf(layer) == kind)
                for (const auto& clip : layer)
                    if ((double)clip[TimingIds::start] >= 0.0) return clip[TimingIds::id].toString();
        return juce::String();
    };
    const auto video = firstClip(LayerKind::video);
    if (scenario == "effects" && video.isNotEmpty()) context.selectClips({ video });
    else if (scenario == "text") context.selectClips({ firstClip(LayerKind::text) });
    else if (scenario == "transitions")
    {
        const auto layer = timing.findClip(video).getParent();
        if (layer.getNumChildren() >= 2)
        {
            const auto transition = timing.addTransition(layer[TimingIds::id].toString(), layer.getChild(0)[TimingIds::id].toString(),
                                                         layer.getChild(1)[TimingIds::id].toString(), TransitionKind::paper, 0.8);
            context.selectTransition(transition);
        }
        editor.showInspector(1);
    }
    else if (scenario == "design") editor.showInspector(2);
    else if (scenario == "masking" && video.isNotEmpty())
    {
        context.maskClip(video);
        const auto subject = timing.subjectClipFor(video, false);
        ::Mask mask;
        mask.setKey(0.0, { { 0.3f, 0.2f }, { 0.7f, 0.25f }, { 0.75f, 0.8f }, { 0.5f, 0.9f }, { 0.25f, 0.75f } });
        timing.setClipMask(subject, mask);
    }
    else if (scenario == "lyric") editor.getScripts().showTab(ScriptPanel::lyricTab);
    else if (scenario == "media") editor.getScripts().showTab(ScriptPanel::mediaTab);
    else if (scenario == "export") editor.openExportPanel();
    else if (scenario == "looks")
    {
        if (video.isNotEmpty()) context.selectClips({ video });
        if (context.openLooks) context.openLooks(false);
    }
    // The preview's frame and the stills come from threads of their own, and
    // the stills are asked for as the window paints (off screen, only here):
    // paint, wait, paint again.
    juce::Image picture(juce::Image::ARGB, width, height, true);
    for (int pass = 0; pass < 3; ++pass)
    {
        for (int i = 0; i < 12; ++i) dispatch(100);
        picture.clear(picture.getBounds());
        juce::Graphics g(picture);
        editor.paintEntireComponent(g, true);
    }
    output.deleteFile();
    juce::FileOutputStream out(output);
    if (out.failedToOpen() || !juce::PNGImageFormat().writeImageToStream(picture, out))
    {
        std::cerr << "Could not write " << output.getFullPathName() << "\n";
        return 1;
    }
    std::cout << "Wrote " << output.getFullPathName() << "\n";
    owner.reset();
    return 0;
}
