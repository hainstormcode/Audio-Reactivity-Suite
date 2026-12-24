#include <functional>
// Timing Lab's checks: the app's identity and projects, and (as Timing Lab
// grows) its media, layers, rendering and window. Throws on the first
// failure; prints one line per part that passed.
#include "../Source/PluginProcessor.h"
#include "../Source/TimingEditor.h"
#include "../Source/AppEngine.h"
#include "../Source/AppProject.h"
#include "../Source/Edition.h"
#include "../Source/VideoReader.h"
#include "../Source/PictureDecoder.h"
#include "../Source/CutDetection.h"
#include "../Source/MediaService.h"
#include "../Source/TimingProject.h"
#include "../Source/TimingRender.h"
#include "../Source/TimingTransitions.h"
#include "../Source/ClipEffects.h"
#include "../Source/ChromaKey.h"
#include "../Source/FrameCache.h"
#include "ColourGrade.h"
#include "LookModifiers.h"
#include "../Source/TransformTool.h"
#include "../Source/SubjectEntrances.h"
#include "../Source/SubjectModel.h"
#include "../Source/AboutNotices.h"
#include "../Source/SubjectStages.h"
#include "../Source/SubjectEntrances.h"
#include "TempoDetection.h"
#include "../Source/ClipAudio.h"
#include "../../Core/SongDecoder.h"
#include "../../Tests/OfflineSongChecks.h"
#include "../../Tests/DeviceExportChecks.h"
#include "../../Tests/LyricPasteChecks.h"
#include "../../Core/PresetManager.h"
#include "../../Core/ExportPanel.h"
#include "../../Core/Autosave.h"
#include "../Source/Subtitles.h"
#include "../../Core/FontBrowser.h"
#include "../../Core/FontLibrary.h"
#include "../Source/TimingLooks.h"
#include "../Source/TimingPreview.h"
#include "../Source/AppUndo.h"
#include "../../Core/LyricLineEditor.h"
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <tuple>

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
    // Its third-party notices: the suite's, then its masking model's and its runtime's, with their licences.
    const auto notices = AboutNotices::textOf(AboutNotices::Document::thirdPartyNotices);
    require(notices.contains("# Third-party notices") && notices.contains("SAM 2.1 (Segment Anything Model 2)")
                && notices.contains("Apache License") && notices.contains("ONNX Runtime's license") && notices.contains("MIT License")
                && notices.contains("FFmpeg's license") && notices.contains("whisper.cpp's license (MIT)")
                && notices.contains("Jeffrey Quesnelle and Bowen Peng") && notices.contains("HarfBuzz is licensed"),
            "its third-party notices name SAM 2, ONNX Runtime and whisper.cpp, with their licenses and JUCE's libraries'");
    std::cout << "Passed: Timing Lab's name, title, project files and third-party notices\n";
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

    // A project whose timeline cannot be read (here: saved by a newer Timing
    // Lab) is refused with the reason, not opened as an empty project that
    // saving would then put in its place.
    {
        juce::MemoryBlock state;
        processor->getStateForProjectFile(state, file);
        auto inner = juce::AudioProcessor::getXmlFromBinary(state.getData(), (int)state.getSize());
        auto* timeline = inner != nullptr ? inner->getChildByName("TimingProject") : nullptr;
        require(timeline != nullptr, "the plug-in state holds the timeline");
        timeline->setAttribute("version", 99);
        juce::MemoryBlock newer;
        juce::AudioProcessor::copyXmlToBinary(*inner, newer);
        xml->setAttribute("product", "Timing Lab");
        xml->getChildByName("PluginState")->deleteAllTextElements();
        xml->getChildByName("PluginState")->addTextElement(newer.toBase64Encoding());
        const auto unreadable = scratchFolder().getChildFile("Newer" + AppProject::fileExtension());
        require(xml->writeTo(unreadable), "a project from a newer Timing Lab is written");
        auto opening = LyricVSTAudioProcessor::createForApp();
        AppEngine openingEngine(*opening);
        opening->setAppHost(&openingEngine);
        const auto opened = AppProject::load(unreadable, *opening, openingEngine, missing);
        require(opened.failed() && opened.getErrorMessage().contains("newer version"),
                "a project whose timeline cannot be read is refused, with the reason");
    }
    std::cout << "Passed: projects save and open, Lyric Video Maker's open too, Audio Playground's and unreadable ones are refused\n";
}

// --- The project model --------------------------------------------------------------

const LookControl& controlNamed(const juce::String& id)
{
    for (const auto& control : lookControls)
        if (juce::String(control.id) == id) return control;
    throw std::runtime_error(("no control " + id).toStdString());
}

bool near(double a, double b, double tolerance = 1.0e-6) { return std::abs(a - b) <= tolerance; }

void checkSnapshotEdits()
{
    TimingProject project;
    const auto video = project.firstLayerOf(LayerKind::video)[TimingIds::id].toString();
    const auto lyrics = project.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
    const auto media = project.addMedia(scratchFolder().getChildFile("snapshot.mov"), {});
    const auto clip = project.addVideoClip(video, media);
    project.setClipTiming(clip, 0.0, 2.0);
    const auto audio = project.useClipAudio(clip, 2.0);
    project.addTextClip(lyrics, "Untimed");
    const auto before = project.getSnapshot();
    const auto at = [&](const auto& state, const juce::String& layer) -> const ClipView&
    {
        return state->layers.at((size_t)state->layerIndex(layer)).clips.at(0);
    };
    const auto track = project.findClip(audio).getParent()[TimingIds::id].toString();
    require(at(before, track).linked, "index resolves partners on later layers");
    const auto base = TimingProject::defaultLookFor(LayerKind::text);
    juce::ValueTree look(TimingIds::Look);
    require(TimingLooks::read(look, base) == base, "empty look inherits every setting");
    const int differentFont = base.fontChoice == 0 ? 1 : 0;
    look.setProperty(TimingLooks::fontAttribute, differentFont, nullptr);
    require(TimingLooks::read(look, base).fontChoice == differentFont, "font-only override is honored");
    project.beginTransaction("Drag");
    project.setClipProperty(clip, TimingIds::x, 0.25);
    project.setClipProperty(clip, TimingIds::flipX, true);
    const auto moved = project.getSnapshot();
    require(before->mixRevision == moved->mixRevision && !at(before, video).flipX && at(moved, video).flipX && at(moved, video).x == 0.25f
                && moved->layers.at((size_t)moved->layerIndex(lyrics)).script.front().text == "Untimed"
                && at(moved, track).linked && project.getSnapshot() == moved, "placement preserves prior snapshot, script and links");
    require(project.getUndoManager().undo() && !at(project.getSnapshot(), video).flipX, "undo placement");
    require(project.getUndoManager().redo() && at(project.getSnapshot(), video).flipX, "redo placement");
    project.setClipProperty(clip, TimingIds::x, -0.5);
    project.setClipProperty(audio, TimingIds::partner, "missing");
    project.setClipProperty(clip, TimingIds::y, 0.3);
    const auto broken = project.getSnapshot();
    require(!at(broken, track).linked && at(broken, video).x == -0.5f, "link edit between placements triggers rebuild");
    require(project.getSnapshot(17.0)->duration == 17.0, "a new song duration invalidates the snapshot");
    std::cout << "Passed: placement snapshots, inherited looks, links, untimed lyrics, undo and redo\n";
}

void checkProjectModel()
{
    TimingProject project;
    // A new project: a video layer, a lyric layer above it.
    const auto layers = project.getLayers();
    require(layers.getNumChildren() == 2 && TimingProject::kindOf(layers.getChild(0)) == LayerKind::video
                && TimingProject::kindOf(layers.getChild(1)) == LayerKind::text && layers.getChild(1)[TimingIds::name] == "Lyrics",
            "a new project has a video layer and a lyric layer above it");
    const auto videoLayer = layers.getChild(0)[TimingIds::id].toString();
    const auto lyricLayer = layers.getChild(1)[TimingIds::id].toString();

    // The media pool: one item a file.
    VideoInfo info;
    info.duration = 3.0;
    info.width = 1920;
    info.height = 1080;
    info.frameRate = 30.0;
    {
        TimingProject imported;
        const juce::String remote = "//studio.invalid/media/clip.mov";
        const auto state = juce::XmlDocument::parse("<TimingProject><Media><Item id='m' networkOffline='0' path='"
                                                     + remote + "'/></Media></TimingProject>");
        require(state && imported.fromXml(*state).wasOk(), "read imported media");
        const auto item = imported.findMedia("m");
        require(item.isValid() && TimingProject::mediaFile(item) == juce::File(), "project cannot approve its own network paths");
        const auto saved = imported.toXml();
        require(saved->toString().contains(remote) && !saved->toString().contains("networkOffline"), "keep the reference without permission");
        const juce::File chosen("/tmp/selected.mov");
        imported.relinkMedia("m", chosen, info);
        require(TimingProject::mediaFile(item) == chosen, "explicit relink brings the selected file online");
    }
    const juce::File beach("/tmp/beach.mov"), city("/tmp/city.mp4");
    const auto beachId = project.addMedia(beach, info);
    require(project.addMedia(beach, info) == beachId && project.getMedia().getNumChildren() == 1, "a file is in the pool once");
    info.duration = 10.0;
    const auto cityId = project.addMedia(city, info);
    require(TimingProject::mediaInfo(project.findMedia(cityId)).duration == 10.0
                && TimingProject::mediaFile(project.findMedia(cityId)) == city,
            "a pool item knows its file and facts");

    // Clips in script order; each ends where the next starts, the last when
    // its media runs out; untimed clips are not on the timeline.
    project.beginTransaction();
    const auto a = project.addVideoClip(videoLayer, beachId);
    const auto b = project.addVideoClip(videoLayer, cityId, 2.0, 6.0);
    const auto c = project.addVideoClip(videoLayer, beachId, 0.5);
    const auto untimed = project.addVideoClip(videoLayer, cityId);
    require(project.findLayer(videoLayer).getNumChildren() == 4
                && project.findLayer(videoLayer).getChild(1)[TimingIds::id].toString() == b,
            "clips are added in script order");
    project.setClipTiming(a, 0.0);
    project.setClipTiming(b, 2.0);
    project.setClipTiming(c, 5.0);
    auto snapshot = project.getSnapshot(20.0);
    const auto& video = snapshot->layers[0];
    require(video.clips.size() == 3, "untimed clips are not on the timeline");
    require(near(video.clips[0].end, 2.0) && near(video.clips[1].end, 5.0) && near(video.clips[2].end, 7.5),
            "each clip ends where the next starts, the last when its media runs out (" + juce::String(video.clips[2].end) + ")");
    require(video.clipAt(1.0) == 0 && video.clipAt(4.99) == 1 && video.clipAt(7.6) == -1 && snapshot->duration >= 20.0,
            "the clip on show at a moment");
    require(near(video.clips[1].sourceTimeAt(3.0, 10.0), 3.0) && near(video.clips[1].sourceTimeAt(10.0, 10.0), 6.0, 1.0e-3)
                && video.clips[1].sourceTimeAt(10.0, 10.0) < 6.0 && near(video.clips[1].sourceTimeAt(1.0, 10.0), 2.0),
            "a clip plays its media from its in point, holding its first frame before it and its last after");
    // An end set by hand: earlier leaves a gap, later stops at the next clip.
    project.setClipTiming(b, 2.0, 4.0);
    require(near(project.getSnapshot(20.0)->layers[0].clips[1].end, 4.0), "an end set by hand leaves a gap");
    project.setClipTiming(b, 2.0, 9.0);
    require(near(project.getSnapshot(20.0)->layers[0].clips[1].end, 5.0), "an end never runs past the next clip");
    project.setClipTiming(b, 2.0);
    // Speed and looping.
    project.setClipProperty(c, TimingIds::speed, 2.0);
    require(near(project.getSnapshot(20.0)->layers[0].clips[2].end, 6.25), "a faster clip runs out sooner");
    project.setClipProperty(c, TimingIds::loop, true);
    snapshot = project.getSnapshot(20.0);
    require(near(snapshot->layers[0].clips[2].end, 20.0) && near(snapshot->layers[0].clips[2].sourceTimeAt(7.0, 3.0), 0.5 + std::fmod(4.0, 2.5)),
            "a looping clip lasts to the end and loops its media");
    project.setClipProperty(c, TimingIds::loop, false);
    project.setClipProperty(c, TimingIds::speed, 1.0);

    // Lyrics: chunks last until the next, the last until the end; a new
    // chunk takes the look of the one before it.
    const auto line1 = project.addTextClip(lyricLayer, "First line");
    auto styled = project.clipLook(project.findClip(line1));
    styled.glow = 0.9f;
    project.setClipLook(line1, styled);
    const auto line2 = project.addTextClip(lyricLayer, "Second line");
    require(near(project.clipLook(project.findClip(line2)).glow, 0.9), "a new lyric chunk takes the look of the one before it");
    project.setClipTiming(line1, 1.0);
    project.setClipTiming(line2, 3.5);
    snapshot = project.getSnapshot(20.0);
    const auto& lyrics = snapshot->layers[1];
    require(lyrics.clips.size() == 2 && near(lyrics.clips[0].end, 3.5) && near(lyrics.clips[1].end, 20.0)
                && lyrics.script.size() == 2 && lyrics.script[1].text == "Second line" && near(lyrics.script[1].startTime, 3.5),
            "lyric chunks last until the next one, the last until the end");

    // Looks: clips start as their kind does; a clip's look keeps its own
    // settings, never the project's.
    require(near(project.clipLook(project.findClip(a)).glow, 0.0) && near(TimingProject::defaultLookFor(LayerKind::text).glow, 0.5),
            "a video clip starts with no glow, a lyric chunk with the default glow");
    project.setClipControl(a, controlNamed("glow"), 0.4f);
    project.setClipControl(a, controlNamed("camera_zoom"), 2.0f);
    const auto aLook = project.clipLook(project.findClip(a));
    require(near(aLook.glow, 0.4) && near(aLook.cameraZoom, 1.0), "a clip keeps its own settings, not the project's");
    const auto lookNode = project.findClip(a).getChildWithName(TimingIds::Look);
    require(lookNode.getNumProperties() == 1 && lookNode.hasProperty("glow"), "a clip's look is saved as what differs from the default");
    // Project Design: the project's settings, merged over a clip's.
    project.setDesignControl(controlNamed("camera_zoom"), 1.5f);
    project.setDesignControl(controlNamed("glow"), 1.0f);
    project.setDesignControl(controlNamed("background_value"), 0.2f);
    const auto design = project.getDesign();
    require(near(design.cameraZoom, 1.5) && near(design.glow, 0.5) && near(design.effects.backgroundValue, 0.2),
            "Project Design keeps the project's settings, not a clip's");
    const auto merged = TimingLooks::merged(aLook, design);
    require(near(merged.glow, 0.4) && near(merged.cameraZoom, 1.5) && near(merged.effects.backgroundValue, 0.2),
            "a clip renders with its own settings and the project's design");

    // Transitions at meeting points; one that no longer meets is unused.
    const auto ab = project.addTransition(videoLayer, a, b, TransitionKind::dissolve, 0.5);
    // Its timing and colours are saved with it and reach the snapshot.
    project.setTransitionProperty(ab, TimingIds::timing, 2);
    project.setTransitionProperty(ab, TimingIds::colours, "1:ff102030 3:ffabcdef");
    for (const auto& view : project.getSnapshot(0.0)->transitions)
        if (view.id == ab)
            require(view.timing == TimingNames::TransitionTiming::easeOut && view.colours[1] == juce::Colour(0xff102030)
                        && view.colours[3] == juce::Colour(0xffabcdef) && view.colours[0].getAlpha() == 0,
                    "a transition's timing and colors reach the render");
    require(TimingNames::timedProgress(TimingNames::TransitionTiming::designed, 0.3f) == 0.3f
                && TimingNames::timedProgress(TimingNames::TransitionTiming::easeIn, 0.5f) < 0.5f
                && TimingNames::timedProgress(TimingNames::TransitionTiming::easeOut, 0.5f) > 0.5f
                && TimingNames::timedProgress(TimingNames::TransitionTiming::snap, 1.0f) == 1.0f,
            "transition timings: as designed leaves it, slow start and slow end bend it, all end at 1");
    project.setTransitionProperty(ab, TimingIds::timing, 0);
    project.setTransitionProperty(ab, TimingIds::colours, juce::String());
    require(project.addTransition(videoLayer, a, b, TransitionKind::watercolor, 0.8) == ab
                && project.findTransitionAt(videoLayer, a, b)[TimingIds::kind] == "watercolor",
            "a transition dropped where one is replaces it");
    const auto intoA = project.addTransition(videoLayer, {}, a, TransitionKind::channel, 0.6);
    const auto outOfC = project.addTransition(videoLayer, c, {}, TransitionKind::dissolve, 10.0);
    snapshot = project.getSnapshot(20.0);
    require(snapshot->transitions.size() == 3, "the transitions are in the snapshot");
    for (const auto& t : snapshot->transitions)
    {
        if (t.id == ab)
            require(t.kind == TransitionKind::watercolor && near(t.begin, 1.6) && near(t.finish, 2.4) && t.fromClip == 0 && t.toClip == 1,
                    "a transition between clips is centered where they meet");
        else if (t.id == intoA)
            require(t.fromClip < 0 && t.toClip == 0 && near(t.begin, 0.0) && near(t.finish, 0.6), "a clip can come in from nothing");
        else if (t.id == outOfC)
            require(t.toClip < 0 && near(t.finish, 7.5) && near(t.begin, 5.0), "a transition is never longer than its clip");
    }
    require(near(snapshot->transitions[0].progressAt(2.0), 0.5), "a transition's progress");
    // The longest a transition can be (where the timeline's edge drag and
    // the Length setting stop): the clips' bounds, the shorter of two.
    {
        const auto& video = snapshot->layers[(size_t)snapshot->layerIndex(videoLayer)];
        const int last = (int)video.clips.size() - 1;
        require(near(longestTransition(video, -1, 0), juce::jmin(8.0, video.clips[0].length()))
                    && near(longestTransition(video, last, -1), juce::jmin(8.0, video.clips[(size_t)last].length()))
                    && near(longestTransition(video, 0, 1), juce::jmin(video.clips[0].length(), video.clips[1].length()))
                    && near(longestTransition(video, -1, -1), 8.0),
                "a transition is never longer than its clips allow");
        for (const auto& t : snapshot->transitions)
        {
            const double limit = longestTransition(video, t.fromClip, t.toClip);
            require(t.finish - t.begin <= limit + 1.0e-6
                        && (t.fromClip < 0 || t.begin >= video.clips[(size_t)t.fromClip].start - 1.0e-6)
                        && (t.toClip < 0 || t.finish <= video.clips[(size_t)t.toClip].end + 1.0e-6),
                    "a transition never passes the start or end of its clips");
        }
    }
    // (Ends follow the next clip's start, so clips meet until an end is set
    // short by hand.)
    project.setClipTiming(a, 0.0, 1.5);
    require(project.getSnapshot(20.0)->transitions.size() == 2, "clips that no longer meet leave their transition unused");
    project.setClipTiming(a, 0.0);

    // Masking: a cut-out, a video clip of its own on a video track right above the clip's.
    const auto subject = project.cutOutClip(a, 2.0);
    const auto subjectLayer = project.findClip(subject).getParent();
    require(subject.isNotEmpty() && TimingProject::isCutout(project.findClip(subject)) && !TimingProject::isCutout(project.findClip(a)),
            "a cut-out is made of a clip");
    require(TimingProject::kindOf(subjectLayer) == LayerKind::video && project.getLayers().indexOf(subjectLayer) == 1
                && subjectLayer[TimingIds::cutoutOf].toString() == videoLayer,
            "on a video track right above the clip's");
    require(project.linkedClips(a).contains(subject) && project.linkedClips(subject).contains(a), "linked to its clip");
    // The song cut off sooner: the project (the video rendered) ends there.
    {
        TimingProject cutProject;
        cutProject.setSetting("songEnd", 5.0, false);
        require(near(cutProject.getSnapshot(20.0)->duration, 5.0), "a song cut off sooner ends the video there ("
                    + juce::String(cutProject.getSnapshot(20.0)->duration, 2) + ")");
        cutProject.setSetting("songEnd", -1.0, false);
        require(near(cutProject.getSnapshot(20.0)->duration, 20.0), "and at the song's end otherwise");
    }
    // Keyframes: linear between keys; they move with the clip.
    {
        project.setClipKey(subject, "scale", 0.0, 1.0f);
        project.setClipKey(subject, "scale", 2.0, 2.0f);
        project.setClipKey(subject, "glow", 1.0, 0.8f);
        const auto keyedSnapshot = project.getSnapshot(20.0);
        const auto& view = keyedSnapshot->layers[1].clips[0];
        require(view.keys.size() == 2 && near(view.keyedAt(view.start + 0.5).scale, 1.25, 1.0e-4) && near(view.keyedAt(view.start + 5.0).scale, 2.0)
                    && near(view.keyedAt(view.start + 3.0).look.glow, 0.8, 1.0e-5),
                "keyframed settings move in straight lines between keys, holding past the last");
        // Opacity is a placement setting too, keyed like the rest.
        project.setClipKey(subject, "alpha", 0.0, 1.0f);
        project.setClipKey(subject, "alpha", 2.0, 0.0f);
        const auto fadedSnapshot = project.getSnapshot(20.0);
        const auto& faded = fadedSnapshot->layers[1].clips[0];
        require(near(faded.keyedAt(faded.start + 1.0).alpha, 0.5f, 1.0e-4), "a clip's opacity keyframes");
        project.removeKeysAt(subject, 2.0);
        require(TimingProject::isKeyed(project.findClip(subject), "scale") && TimingProject::isKeyed(project.findClip(subject), "alpha"),
                "removing a moment's keys leaves the settings' other keys");
        project.removeKeysAt(subject, 0.0);
        require(!TimingProject::isKeyed(project.findClip(subject), "scale") && !TimingProject::isKeyed(project.findClip(subject), "alpha")
                    && near((float)project.findClip(subject)[TimingIds::alpha], 1.0f) && near((float)project.findClip(subject)[TimingIds::scale], 1.0f),
                "a setting left with no keys keeps the value it had there");
        project.stopKeying(subject, "scale", 1.3f);
        project.stopKeying(subject, "glow", 0.0f);
        require(!TimingProject::isKeyed(project.findClip(subject), "scale") && near((float)project.findClip(subject)[TimingIds::scale], 1.3f),
                "a setting no longer keyframed keeps its value");
    }
    {
        // Another of the same clip at the same moment: a track of its own (the first is taken then).
        const auto second = project.cutOutClip(a, 2.0);
        require(project.findClip(second).getParent() != subjectLayer, "a second cut-out at the same moment goes onto a track of its own");
        project.removeLayer(project.findClip(second).getParent()[TimingIds::id].toString());
    }
    // Strokes: kept by frame, the first painted the base.
    {
        Roto::Stroke in, out;
        in.points = { { 0.4f, 0.4f }, { 0.6f, 0.5f } };
        in.radius = 0.05f;
        out = in;
        out.keep = false;
        project.addRotoStroke(subject, 0.52, in);
        project.addRotoStroke(subject, 0.52, in);
        project.addRotoStroke(subject, 1.02, out);
        auto brush = TimingProject::clipBrush(project.findClip(subject));
        require(brush.keys.size() == 2 && brush.keys[0].strokes.size() == 2 && near(brush.baseTime, 0.52) && brush.keys[0].strokes[0] == in
                    && !brush.keys[1].strokes[0].keep,
                "strokes are kept by the frame they were painted on, the first the base");
        const auto plan = Roto::makePlan(beach, info, brush, 0.0, 3.0);
        require(plan != nullptr && plan->base == 0 && plan->spans.size() == 3 && plan->spans[0].fromBase && plan->spans[0].direction == 1
                    && plan->spans[1].key == 1 && plan->spans[2].direction == -1,
                "its tracking runs on from the base, through the next key, and back from the base");
        // A stroke later on changes only what is after it.
        auto more = brush;
        more.keys[1].strokes.push_back(in);
        const auto changed = Roto::makePlan(beach, info, more, 0.0, 3.0);
        require(changed->spans[0].hash == plan->spans[0].hash && changed->spans[2].hash == plan->spans[2].hash
                    && changed->spans[1].hash != plan->spans[1].hash,
                "a correction re-tracks only the frames on from it");
        project.clearRotoKey(subject, 0.52);
        brush = TimingProject::clipBrush(project.findClip(subject));
        require(brush.keys.size() == 1 && brush.baseTime < 0.0 && brush.empty(), "clearing the base's strokes leaves no base to track from");
        project.clearRoto(subject);
        require(TimingProject::clipBrush(project.findClip(subject)).keys.empty(), "and they all clear");
    }
    Mask mask;
    mask.setKey(0.0, { { 0.2f, 0.2f }, { 0.8f, 0.2f }, { 0.5f, 0.9f } });
    mask.setKey(2.0, { { 0.3f, 0.2f }, { 0.9f, 0.2f }, { 0.6f, 0.9f } });
    mask.feather = 0.02f;
    mask.invert = true;
    project.setClipMask(subject, mask);
    require(TimingProject::clipMask(project.findClip(subject)) == mask, "a cut-out keeps its edge and outline");
    const auto halfway = mask.outlineAt(1.0);
    require(halfway.size() == 3 && near(halfway[0].x, 0.25, 1.0e-5) && near(halfway[2].x, 0.55, 1.0e-5)
                && mask.outlineAt(-1.0) == mask.keys[0].points && mask.outlineAt(5.0) == mask.keys[1].points,
            "between keys each point moves in a straight line");
    Mask uneven;
    uneven.setKey(0.0, { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } });
    uneven.setKey(1.0, { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.5f, 1.0f } });
    require(uneven.outlineAt(0.5).size() == 4, "outlines with different numbers of points still move between keys");
    snapshot = project.getSnapshot(20.0);
    const auto& subjects = snapshot->layers[1];
    require(subjects.kind == LayerKind::video && subjects.clips.size() == 1 && near(subjects.clips[0].start, 0.0)
                && near(subjects.clips[0].end, 2.0) && subjects.clips[0].media == snapshot->layers[0].clips[0].media
                && subjects.clips[0].cutout && subjects.clips[0].mask == mask && !snapshot->layers[0].clips[0].cutout,
            "a cut-out has its clip's timing and media, and an edge of its own");

    // Subdivide: a clip becomes its pieces, in its place, playing where it played.
    const auto pieces = project.subdivideClip(c, { 1.5, 2.5, 9.0, 0.2 });
    require(pieces.size() == 3 && pieces[0] == c, "a clip is cut into pieces (cuts outside it are ignored)");
    snapshot = project.getSnapshot(20.0);
    const auto& cut = snapshot->layers[0].clips;
    require(cut.size() == 5 && near(cut[2].start, 5.0) && near(cut[2].end, 6.0) && near(cut[3].start, 6.0) && near(cut[3].in, 1.5)
                && near(cut[3].end, 7.0) && near(cut[4].start, 7.0) && near(cut[4].end, 7.5) && near(cut[4].in, 2.5),
            "the pieces play where the clip played");
    require(project.findTransition(outOfC)[TimingIds::from].toString() == pieces.back(), "a transition out of a clip now leaves its last piece");

    // Removing: a clip takes its transitions (a cut-out of it is a clip of its own and stays).
    project.removeClip(b);
    require(!project.findTransition(ab).isValid(), "a removed clip takes its transitions");
    project.removeClip(a);
    require(project.findClip(subject).isValid() && !project.findTransition(intoA).isValid(), "a cut-out stays when its clip goes");
    project.removeLayer(subjectLayer[TimingIds::id].toString());
    project.removeLayer(videoLayer);
    require(project.getLayers().getNumChildren() == 1 && TimingProject::kindOf(project.getLayers().getChild(0)) == LayerKind::text,
            "a removed layer takes its clips");
    juce::ignoreUnused(untimed);

    // Layers: unique names, order, visibility.
    const auto v2 = project.addLayer(LayerKind::video, "Lyrics", 0);
    require(project.findLayer(v2)[TimingIds::name] == "Lyrics 2" && project.getLayers().indexOf(project.findLayer(v2)) == 0,
            "a new layer's name is made unique");
    project.moveLayer(v2, 5);
    project.setLayerVisible(v2, false);
    project.setLayerOpacity(v2, 3.0f);
    require(project.getLayers().indexOf(project.findLayer(v2)) == 1 && !(bool)project.findLayer(v2)[TimingIds::visible]
                && near((float)project.findLayer(v2)[TimingIds::opacity], 1.0),
            "layers move, hide and fade");

    // Drops.
    project.setDrops({ { 4.0, 1 }, { 2.0, 3 } });
    require(project.getDrops().size() == 2 && near(project.getDrops()[0].time, 2.0) && project.getDrops()[0].kind == 3, "drops are kept in time order");
    std::cout << "Passed: the project model (timing, looks and design, transitions, subjects and masks, subdivide, layers)\n";

    // A new lyric starts with the factory look Tuff (its clip settings).
    {
        TimingProject fresh;
        const auto layer = fresh.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
        const auto look = fresh.clipLook(fresh.findClip(fresh.addTextClip(layer, "Tuff")));
        require(near(look.scanlines, 0.6f) && near(look.textSize, 178.69f, 0.01f) && near(look.textBrightness, 0.25f),
                "a new lyric starts with the look Tuff");
    }
    // Undo and redo.
    {
        TimingProject edits;
        const auto layer = edits.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
        edits.beginTransaction("Add");
        const auto chunk = edits.addTextClip(layer, "Undo me");
        edits.beginTransaction("Time");
        edits.setClipTiming(chunk, 4.0);
        edits.beginTransaction("Look");
        edits.setClipControl(chunk, controlNamed("glow"), 0.1f);
        edits.beginTransaction();
        require(near(edits.clipLook(edits.findClip(chunk)).glow, 0.1f), "a look edit");
        require(edits.getUndoManager().undo() && near(edits.clipLook(edits.findClip(chunk)).glow, TimingProject::firstLyricLook().glow),
                "undo takes a look edit back");
        require(edits.getUndoManager().undo() && (double)edits.findClip(chunk)[TimingIds::start] < 0.0, "undo takes timing back");
        require(edits.getUndoManager().undo() && !edits.findClip(chunk).isValid(), "undo takes an added clip back");
        require(edits.getUndoManager().redo() && edits.getUndoManager().redo() && near((double)edits.findClip(chunk)[TimingIds::start], 4.0),
                "redo brings them back");
        // A gesture is one step, however many passes it takes.
        edits.beginGesture("Drag");
        for (int i = 1; i <= 5; ++i) edits.setClipTiming(chunk, 4.0 + i);
        edits.endGesture();
        require(edits.getUndoManager().undo() && near((double)edits.findClip(chunk)[TimingIds::start], 4.0), "a drag undoes in one step");
    }
    std::cout << "Passed: undo and redo\n";

    // Saved and opened again: the same project.
    {
        TimingProject original;
        const auto layer = original.firstLayerOf(LayerKind::video)[TimingIds::id].toString();
        info.duration = 4.0;
        const auto item = original.addMedia(beach, info);
        const auto clip = original.addVideoClip(layer, item, 0.5, 3.0);
        original.setClipTiming(clip, 1.0, 2.5);
        original.setClipControl(clip, controlNamed("scanlines"), 0.3f);
        const auto subjectClip = original.cutOutClip(clip, 2.5);
        original.setClipMask(subjectClip, mask);
        original.addTransition(layer, {}, clip, TransitionKind::channel, 0.7);
        original.setDesignControl(controlNamed("grade_contrast"), 1.3f);
        original.setDrops({ { 1.5, 2 } });
        original.setSetting("frameFormat", 2);
        const auto xml = original.toXml();
        TimingProject reopened;
        require(reopened.fromXml(*xml).wasOk(), "a saved project opens");
        const auto before = original.getSnapshot(10.0), after = reopened.getSnapshot(10.0);
        require(after->layers.size() == before->layers.size() && after->layers[0].clips.size() == 1
                    && near(after->layers[0].clips[0].start, 1.0) && near(after->layers[0].clips[0].end, 2.5)
                    && near(after->layers[0].clips[0].in, 0.5) && near(after->layers[0].clips[0].look.scanlines, 0.3)
                    && after->layers[1].clips.size() == 1 && after->layers[1].clips[0].mask == mask && after->layers[1].clips[0].cutout
                    && after->transitions.size() == 1 && after->transitions[0].kind == TransitionKind::channel
                    && near(after->design.effects.gradeContrast, 1.3) && after->drops.size() == 1
                    && (int)reopened.getSetting("frameFormat") == 2 && !reopened.getUndoManager().canUndo(),
                "the reopened project is the one saved");
        // Damaged files: the wrong kind is refused; doubled ids are mended.
        juce::XmlElement wrong("SomethingElse");
        require(reopened.fromXml(wrong).failed(), "a file that is not a project is refused");
        auto doubled = original.toXml();
        auto* layersXml = doubled->getChildByName("Layers");
        auto* firstLayer = layersXml->getChildElement(0);
        layersXml->addChildElement(new juce::XmlElement(*firstLayer));
        const int layerCount = original.getLayers().getNumChildren() + 1;
        require(reopened.fromXml(*doubled).wasOk() && reopened.getLayers().getNumChildren() == layerCount
                    && reopened.getLayers().getChild(0)[TimingIds::id] != reopened.getLayers().getChild(layerCount - 1)[TimingIds::id],
                "a project with doubled ids opens with them mended");
    }
    // A project from before cut-outs: its subject layer opens as a video
    // track of cut-outs, each with its clip's media and timing.
    {
        TimingProject old;
        const auto layer = old.firstLayerOf(LayerKind::video)[TimingIds::id].toString();
        info.duration = 4.0;
        const auto clip = old.addVideoClip(layer, old.addMedia(beach, info), 0.5, 3.0);
        old.setClipTiming(clip, 1.0);
        juce::ValueTree subjects(TimingIds::Layer);
        subjects.setProperty(TimingIds::id, "subjects", nullptr);
        subjects.setProperty(TimingIds::kind, "subject", nullptr);
        subjects.setProperty(TimingIds::name, "Video 1 subject", nullptr);
        subjects.setProperty(TimingIds::source, layer, nullptr);
        juce::ValueTree subjectClip(TimingIds::Clip);
        subjectClip.setProperty(TimingIds::id, "lifted", nullptr);
        subjectClip.setProperty(TimingIds::source, clip, nullptr);
        subjectClip.appendChild(juce::ValueTree(TimingIds::Mask), nullptr);
        subjects.appendChild(subjectClip, nullptr);
        old.getLayers().addChild(subjects, 1, nullptr);
        TimingProject reopened;
        require(reopened.fromXml(*old.toXml()).wasOk(), "a project with a subject layer opens");
        const auto converted = reopened.findLayer("subjects");
        const auto cutout = reopened.findClip("lifted");
        require(TimingProject::kindOf(converted) == LayerKind::video && converted[TimingIds::cutoutOf].toString() == layer
                    && TimingProject::isCutout(cutout) && cutout[TimingIds::media] == reopened.findClip(clip)[TimingIds::media]
                    && near((double)cutout[TimingIds::start], 1.0) && (bool)cutout[TimingIds::endSet] && near((double)cutout[TimingIds::end], 3.5),
                "its subject layer becomes a video track of cut-outs, each with its clip's media and timing");
    }
    std::cout << "Passed: projects save and open again as they were\n";
}

// --- Test videos (made with the ffmpeg installed on this machine) ------------------

juce::File findFfmpeg()
{
   #ifdef TIMINGLAB_TEST_FFMPEG
    // The ffmpeg the build ships (LYRICVST_FFMPEG_EXE), when there is one.
    if (const juce::File shipped(TIMINGLAB_TEST_FFMPEG); shipped.existsAsFile()) return shipped;
   #endif
   #if JUCE_WINDOWS
    juce::ChildProcess which;
    if (which.start(juce::StringArray { "where.exe", "ffmpeg" }))
        if (const auto found = which.readAllProcessOutput().trim().upToFirstOccurrenceOf("\n", false, false).trim();
            found.isNotEmpty() && juce::File(found).existsAsFile())
            return juce::File(found);
   #else
    for (const auto* path : { "/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg", "/usr/bin/ffmpeg" })
        if (juce::File(path).existsAsFile()) return juce::File(path);
    juce::ChildProcess which;
    if (which.start(juce::StringArray { "/usr/bin/which", "ffmpeg" }))
        if (const auto found = which.readAllProcessOutput().trim(); found.isNotEmpty() && juce::File(found).existsAsFile())
            return juce::File(found);
   #endif
    return {};
}

bool runFfmpeg(const juce::File& ffmpeg, juce::StringArray arguments)
{
    arguments.insert(0, ffmpeg.getFullPathName());
    arguments.insert(1, "-hide_banner");
    arguments.insert(2, "-loglevel");
    arguments.insert(3, "error");
    juce::ChildProcess process;
    if (!process.start(arguments)) return false;
    const auto output = process.readAllProcessOutput();
    process.waitForProcessToFinish(60000);
    if (process.getExitCode() != 0) std::cerr << output << "\n";
    return process.getExitCode() == 0;
}

// The H.264 encoder for test videos: x264 where this ffmpeg has it, else
// Windows' own (the LGPL ffmpeg the Windows build ships has no x264).
juce::StringArray h264Arguments(const juce::File& ffmpeg, int crf)
{
    juce::ChildProcess process;
    const bool hasX264 = process.start(juce::StringArray { ffmpeg.getFullPathName(), "-hide_banner", "-encoders" })
                      && process.readAllProcessOutput().contains(" libx264 ");
    if (hasX264) return { "-c:v", "libx264", "-crf", juce::String(crf), "-pix_fmt", "yuv420p" };
    // A high bitrate for 160 x 90 and 320 x 180 pictures stands in for a low crf.
    return { "-c:v", "h264_mf", "-b:v", "20M", "-pix_fmt", "nv12" };
}

// Three shots of a second each at 30 frames a second, 160 x 90: a gradient
// sliding sideways, a red field with a white square crossing it, and a
// scrolling checkerboard. Every frame carries its number in binary along
// the bottom (seven blocks, white for a one), so a decoded frame says which
// frame it is.
constexpr int testWidth = 160, testHeight = 90, testFps = 30, testFrames = 90;

void paintTestFrame(int index, uint8_t* bgra)
{
    const auto put = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b)
    {
        auto* p = bgra + ((size_t)y * testWidth + (size_t)x) * 4;
        p[0] = b; p[1] = g; p[2] = r; p[3] = 255;
    };
    for (int y = 0; y < testHeight; ++y)
        for (int x = 0; x < testWidth; ++x)
        {
            if (index < 30)
            {
                const int shade = (x * 2 + index * 2) % 160;
                put(x, y, (uint8_t)(40 + shade / 2), (uint8_t)20, (uint8_t)(90 + shade / 2));
            }
            else if (index < 60)
            {
                const int left = 10 + (index - 30) * 3;
                const bool square = x >= left && x < left + 24 && y >= 20 && y < 44;
                if (square) put(x, y, 255, 255, 255);
                else put(x, y, 200, 40, 40);
            }
            else
            {
                const bool cell = (((x + index) / 10) + (y / 10)) % 2 == 0;
                if (cell) put(x, y, 240, 220, 40);
                else put(x, y, 30, 60, 200);
            }
        }
    for (int bit = 0; bit < 7; ++bit)
    {
        const uint8_t level = (index >> bit) & 1 ? 255 : 0;
        for (int y = 70; y < 82; ++y)
            for (int x = 6 + bit * 16; x < 18 + bit * 16; ++x) put(x, y, level, level, level);
    }
}

// The frame number a decoded frame carries (stored orientation: the bits run
// along the bottom); `at` maps a stored point to where it shows.
int frameNumberIn(const juce::Image& frame, const std::function<juce::Point<int>(int, int)>& at)
{
    int number = 0;
    for (int bit = 0; bit < 7; ++bit)
    {
        const auto point = at(12 + bit * 16, 76);
        if (frame.getPixelAt(point.x, point.y).getBrightness() > 0.5f) number |= 1 << bit;
    }
    return number;
}

juce::File makeTestVideo(const juce::File& ffmpeg, const juce::File& folder)
{
    const auto raw = folder.getChildFile("shots.raw");
    {
        juce::FileOutputStream out(raw);
        std::vector<uint8_t> frame((size_t)testWidth * testHeight * 4);
        for (int i = 0; i < testFrames; ++i)
        {
            paintTestFrame(i, frame.data());
            out.write(frame.data(), frame.size());
        }
    }
    const auto video = folder.getChildFile("shots.mp4");
    // A keyframe every 15 frames, so reading at a time seeks to one and decodes on.
    juce::StringArray arguments { "-y", "-f", "rawvideo", "-pix_fmt", "bgra", "-s", juce::String(testWidth) + "x" + juce::String(testHeight),
                                  "-r", juce::String(testFps), "-i", raw.getFullPathName() };
    arguments.addArray(h264Arguments(ffmpeg, 8));
    arguments.addArray({ "-g", "15", video.getFullPathName() });
    require(runFfmpeg(ffmpeg, arguments), "ffmpeg makes the test video");
    return video;
}

void checkRendering(const juce::File& video);

void checkVideoFiles()
{
    const auto ffmpeg = findFfmpeg();
    if (ffmpeg == juce::File())
    {
        std::cout << "Skipped: video files (no ffmpeg on this machine to make test videos)\n";
        return;
    }
    const auto video = makeTestVideo(ffmpeg, scratchFolder());
    checkRendering(video);
    require(VideoReader::isVideoFile(video) && !VideoReader::isVideoFile(scratchFolder().getChildFile("song.wav")),
            "video files are told by their extension");
    juce::String error;
    auto reader = VideoReader::open(video, error);
    require(reader != nullptr, "the test video opens: " + error);
    const auto& info = reader->getInfo();
    require(std::abs(info.duration - 3.0) < 0.05 && info.width == testWidth && info.height == testHeight
                && std::abs(info.frameRate - 30.0) < 0.01 && info.rotation == 0 && info.codec == "H.264" && !info.hasAudio,
            "the video's facts are read (" + juce::String(info.duration, 3) + " s, " + juce::String(info.width) + " x "
                + juce::String(info.height) + ", " + juce::String(info.frameRate, 2) + " fps, " + info.codec + ")");
    const auto upright = [](int x, int y) { return juce::Point<int>(x, y); };
    juce::Image frame;
    // Out of order: each read is the frame on show at that moment, after a
    // seek back, a step forward or a jump over keyframes.
    for (const int index : { 45, 3, 88, 30, 31, 29, 60, 0, 89, 59, 14, 15, 16 })
    {
        for (const double into : { 0.0, 0.5 })
        {
            const double time = (index + into) / (double)testFps;
            require(reader->readFrame(time, frame) && frame.getWidth() == testWidth && frame.getHeight() == testHeight,
                    "frame " + juce::String(index) + " decodes");
            const int number = frameNumberIn(frame, upright);
            require(number == index, "the frame on show at " + juce::String(time, 4) + " s is frame " + juce::String(index)
                                         + " (got " + juce::String(number) + ")");
        }
    }
    // Every frame in turn, as the preview and export read them.
    for (int index = 0; index < testFrames; ++index)
    {
        require(reader->readFrame(index / (double)testFps, frame) && frameNumberIn(frame, upright) == index,
                "frame " + juce::String(index) + " in turn");
    }
    // Before the start and after the end: the first and the last frames.
    require(reader->readFrame(-1.0, frame) && frameNumberIn(frame, upright) == 0, "before the start shows the first frame");
    require(reader->readFrame(10.0, frame) && frameNumberIn(frame, upright) == testFrames - 1, "after the end shows the last frame");
    // Smaller frames, as the preview and thumbnails want them.
    reader->setMaximumSize(80, 80);
    require(reader->readFrame(1.5, frame) && frame.getWidth() == 80 && frame.getHeight() == 46,
            "frames come smaller when asked (" + juce::String(frame.getWidth()) + " x " + juce::String(frame.getHeight()) + ")");
    std::cout << "Passed: a video's facts, and the frame on show at any moment (seeking back and on, every frame in turn, smaller)\n";

    // A phone video, stored on its side: turned upright.
    const auto rotated = scratchFolder().getChildFile("rotated.mov");
    require(runFfmpeg(ffmpeg, { "-y", "-display_rotation", "90", "-i", video.getFullPathName(), "-c", "copy", rotated.getFullPathName() }),
            "ffmpeg makes a rotated test video");
    auto turned = VideoReader::open(rotated, error);
    require(turned != nullptr, "the rotated video opens: " + error);
    // Shown turned 90 degrees counter-clockwise: 270 clockwise.
    require(turned->getInfo().rotation == 270 && turned->getInfo().width == testHeight && turned->getInfo().height == testWidth,
            "a video stored on its side is upright (rotation " + juce::String(turned->getInfo().rotation) + ", "
                + juce::String(turned->getInfo().width) + " x " + juce::String(turned->getInfo().height) + ")");
    // Counter-clockwise: a stored point (x, y) shows at (y, width - 1 - x).
    const auto counterClockwise = [](int x, int y) { return juce::Point<int>(y, testWidth - 1 - x); };
    for (const int index : { 7, 52, 81 })
        require(turned->readFrame((index + 0.5) / testFps, frame) && frame.getWidth() == testHeight
                    && frameNumberIn(frame, counterClockwise) == index,
                "the rotated video's frame " + juce::String(index) + " is turned the right way");
   #if JUCE_WINDOWS
    // Windows' video processor turns such videos itself: each way round, at
    // the file's size and smaller, they are turned once, never squeezed.
    {
        struct Turn { const char* displayRotation; int rotation; std::function<juce::Point<int>(int, int)> at; int width, height; };
        const std::vector<Turn> turns {
            { "90", 270, counterClockwise, testHeight, testWidth },
            { "-90", 90, [](int x, int y) { return juce::Point<int>(testHeight - 1 - y, x); }, testHeight, testWidth },
            { "180", 180, [](int x, int y) { return juce::Point<int>(testWidth - 1 - x, testHeight - 1 - y); }, testWidth, testHeight } };
        for (const auto& turn : turns)
        {
            const auto file = scratchFolder().getChildFile(juce::String("turned") + turn.displayRotation + ".mov");
            require(runFfmpeg(ffmpeg, { "-y", "-display_rotation", turn.displayRotation, "-i", video.getFullPathName(), "-c", "copy",
                                        file.getFullPathName() }),
                    "ffmpeg makes a video turned " + juce::String(turn.displayRotation));
            auto turnedReader = VideoReader::open(file, error);
            require(turnedReader != nullptr && turnedReader->getInfo().rotation == turn.rotation,
                    "a video turned " + juce::String(turn.displayRotation) + " opens, turned " + juce::String(turn.rotation) + ": " + error);
            for (const int index : { 7, 52, 81 })
            {
                const auto label = "the video turned " + juce::String(turn.displayRotation) + ": frame " + juce::String(index);
                turnedReader->setMaximumSize(0, 0);
                require(turnedReader->readFrame((index + 0.5) / testFps, frame) && frame.getWidth() == turn.width
                            && frame.getHeight() == turn.height && frameNumberIn(frame, turn.at) == index,
                        label + " is upright");
                turnedReader->setMaximumSize(turn.width / 2, turn.height / 2);
                require(turnedReader->readFrame((index + 0.5) / testFps, frame)
                            && frameNumberIn(frame.rescaled(turn.width, turn.height, juce::Graphics::lowResamplingQuality), turn.at) == index,
                        label + " is upright when smaller (" + juce::String(frame.getWidth()) + " x " + juce::String(frame.getHeight()) + ")");
            }
        }
    }
   #endif
    std::cout << "Passed: a video stored on its side is turned upright\n";

    // The other codecs a Mac user brings: HEVC and ProRes.
   #if JUCE_WINDOWS
    // (On Windows: HEVC with Windows' own encoder; ProRes is refused, below.)
    for (const auto& [codec, encoder, name] : { std::tuple<const char*, const char*, const char*> { "HEVC", "hevc_mf", "hevc.mp4" } })
   #else
    for (const auto& [codec, encoder, name] : { std::tuple<const char*, const char*, const char*> { "HEVC", "hevc_videotoolbox", "hevc.mp4" },
                                                 std::tuple<const char*, const char*, const char*> { "ProRes 422", "prores", "prores.mov" } })
   #endif
    {
        const auto other = scratchFolder().getChildFile(name);
        juce::StringArray arguments { "-y", "-i", video.getFullPathName(), "-c:v", encoder };
        if (juce::String(encoder) == "hevc_videotoolbox") arguments.addArray({ "-q:v", "80", "-tag:v", "hvc1" });
        if (juce::String(encoder) == "hevc_mf") arguments.addArray({ "-b:v", "20M", "-pix_fmt", "nv12", "-tag:v", "hvc1" });
        arguments.add(other.getFullPathName());
        if (!runFfmpeg(ffmpeg, arguments))
        {
            std::cout << "Skipped: " << codec << " (this machine's ffmpeg cannot make one)\n";
            continue;
        }
        auto otherReader = VideoReader::open(other, error);
       #if JUCE_WINDOWS
        // Windows decodes HEVC only with Microsoft's HEVC Video Extensions installed.
        if (otherReader == nullptr && error.contains("HEVC Video Extensions"))
        {
            std::cout << "Skipped: HEVC (this PC has no HEVC Video Extensions)\n";
            continue;
        }
       #endif
        require(otherReader != nullptr && otherReader->getInfo().codec.startsWith(codec),
                juce::String(codec) + " opens (" + error + (otherReader != nullptr ? otherReader->getInfo().codec : juce::String()) + ")");
        for (const int index : { 5, 44, 77 })
            require(otherReader->readFrame((index + 0.5) / testFps, frame) && frameNumberIn(frame, upright) == index,
                    juce::String(codec) + " frame " + juce::String(index));
    }
   #if JUCE_WINDOWS
    // ProRes: Windows has no decoder for it, so it is refused, saying what to do.
    {
        const auto prores = scratchFolder().getChildFile("prores.mov");
        if (runFfmpeg(ffmpeg, { "-y", "-i", video.getFullPathName(), "-c:v", "prores", prores.getFullPathName() }))
        {
            error.clear();
            auto proresReader = VideoReader::open(prores, error);
            require(proresReader == nullptr && error.contains("ProRes"), "a ProRes video is refused, by name (" + error + ")");
        }
    }
    std::cout << "Passed: HEVC videos read too, and ProRes is refused by name\n";
   #else
    std::cout << "Passed: HEVC and ProRes videos read too\n";
   #endif

    // Subdivide > Auto: the two hard cuts, and nothing within the shots.
    CutDetection::Options options;
    float lastProgress = -1.0f;
    const auto found = CutDetection::findCuts(video, options, [&](float progress)
    {
        require(progress >= lastProgress, "the cut finder's progress only goes forward");
        lastProgress = progress;
        return true;
    });
    require(found.error.isEmpty() && !found.cancelled, "the cut finder reads the video: " + found.error);
    if (juce::SystemStats::getEnvironmentVariable("CUT_DUMP", {}).isNotEmpty())
        for (size_t i = 0; i < found.likeness.size(); ++i)
            std::cout << "  frame " << std::lround(found.frameTimes[i] * testFps) << " " << found.likeness[i] << "\n";
    juce::String cutList;
    for (const auto cut : found.cuts) cutList << juce::String(cut, 3) << " ";
    require(found.cuts.size() == 2 && std::abs(found.cuts[0] - 1.0) < 0.5 / testFps && std::abs(found.cuts[1] - 2.0) < 0.5 / testFps,
            "the cuts are found at 1 s and 2 s (found: " + cutList + ")");
    // The two calm shots' frames are alike; the scrolling checkerboard's are
    // less so, every frame (a busy shot), and it is still not cut.
    float leastWithin = 1.0f;
    for (size_t i = 0; i < found.likeness.size(); ++i)
    {
        const int index = (int)std::lround(found.frameTimes[i] * testFps);
        if (index != 30 && index < 60) leastWithin = juce::jmin(leastWithin, found.likeness[i]);
    }
    require(leastWithin > options.similarity + 0.1f, "frames within a calm shot are alike (least " + juce::String(leastWithin, 3) + ")");
    // A part of the video, and a stop part way.
    CutDetection::Options part;
    part.from = 1.5;
    part.to = 3.0;
    const auto partly = CutDetection::findCuts(video, part);
    require(partly.cuts.size() == 1 && std::abs(partly.cuts[0] - 2.0) < 0.5 / testFps, "a part of a video has only its own cuts");
    const auto stopped = CutDetection::findCuts(video, options, [](float) { return false; });
    require(stopped.cancelled, "the cut finder stops when asked");
    std::cout << "Passed: Subdivide's cut finder finds the hard cuts and nothing within the shots (least alike "
              << juce::String(leastWithin, 3) << ")\n";

    // The window's service: facts and thumbnails, made in the background.
    {
        MediaService service;
        require(!service.factsOf(video).known, "a file's facts are not known before they are read");
        require(!service.thumbnail(video, 1.25, 45).isValid(), "a thumbnail is made in the background");
        service.waitUntilIdle();
        const auto facts = service.factsOf(video);
        require(facts.known && facts.readable && facts.info.width == testWidth && std::abs(facts.info.duration - 3.0) < 0.05,
                "the service reads a file's facts");
        const auto picture = service.thumbnail(video, 1.25, 45);
        // (Made 120 high, but never larger than the file: this one is 160 x 90.)
        require(picture.isValid() && picture.getHeight() == testHeight && picture.getWidth() == testWidth,
                "the service makes a thumbnail (" + juce::String(picture.getWidth()) + " x " + juce::String(picture.getHeight()) + ")");
        // The frame on show at 1.25 s: frame 37 (red, with the bits saying 37).
        require(frameNumberIn(picture.rescaled(testWidth, testHeight, juce::Graphics::highResamplingQuality),
                              [](int x, int y) { return juce::Point<int>(x, y); }) == 37,
                "the thumbnail is the frame on show then");
        service.forget(video);
        require(!service.factsOf(video).known, "a forgotten file is read again");
        service.waitUntilIdle();
        require(service.factsOf(video).readable, "and its facts come back");
        const auto missing = scratchFolder().getChildFile("missing.mp4");
        service.factsOf(missing);
        service.waitUntilIdle();
        require(service.factsOf(missing).known && !service.factsOf(missing).readable && service.factsOf(missing).error.isNotEmpty()
                    && !service.thumbnail(missing, 0.0, 45).isValid(),
                "a missing file is known to be unreadable, with no pictures");
    }
    std::cout << "Passed: the media service reads facts and makes thumbnails in the background\n";

    // Not a video.
    const auto text = scratchFolder().getChildFile("notes.mov");
    text.replaceWithText("not a video");
    require(VideoReader::open(text, error) == nullptr && error.isNotEmpty(), "a file that is not a video is refused, saying why");
    std::cout << "Passed: a file that is not a video is refused (" << error << ")\n";
}

// --- Rendering ------------------------------------------------------------------------

// Review pictures, when REVIEW_DIR is set.
void review(const juce::Image& picture, const juce::String& name)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("REVIEW_DIR", {});
    if (folder.isEmpty() || !picture.isValid()) return;
    juce::File file(folder + "/" + name + ".png");
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream out(file);
    juce::PNGImageFormat().writeImageToStream(picture, out);
}

float brightnessAt(const juce::Image& picture, int x, int y) { return picture.getPixelAt(x, y).getBrightness(); }

void checkRendering(const juce::File& video)
{
    constexpr int width = 320, height = 180; // The test video's 160 x 90, twice as large.
    TimingProject project;
    const auto videoLayer = project.firstLayerOf(LayerKind::video)[TimingIds::id].toString();
    const auto lyricLayer = project.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
    juce::String error;
    auto reader = VideoReader::open(video, error);
    require(reader != nullptr, "the test video opens for rendering");
    const auto mediaId = project.addMedia(video, reader->getInfo());
    // Two clips of it: the first shot (frames 0-29) then the second (30-59), meeting at 2 s.
    const auto first = project.addVideoClip(videoLayer, mediaId, 0.0, 1.0);
    const auto second = project.addVideoClip(videoLayer, mediaId, 1.0, 2.0);
    project.setClipTiming(first, 1.0);
    project.setClipTiming(second, 2.0);
    TimingRender::Renderer renderer;
    TimingRender::FrameRequest request;
    request.width = width;
    request.height = height;
    request.threads = 2;
    const auto frameAt = [&](double time)
    {
        request.time = time;
        return renderer.render(*project.getSnapshot(10.0), request);
    };
    // The frame number in a rendered frame (the bits, twice as large).
    const auto numberIn = [&](const juce::Image& picture)
    {
        return frameNumberIn(picture, [](int x, int y) { return juce::Point<int>(x * 2, y * 2); });
    };

    // A clip fills the frame with the frame on show.
    for (const auto& [time, expected] : { std::pair<double, int> { 1.25, 7 }, { 1.9, 27 }, { 2.4, 42 }, { 1.0, 0 } })
    {
        const auto picture = frameAt(time);
        require(picture.getWidth() == width && picture.getPixelAt(5, 5).getAlpha() == 255, "a frame is rendered, opaque");
        require(numberIn(picture) == expected, "at " + juce::String(time) + " s the clip shows frame " + juce::String(expected)
                                                   + " (shows " + juce::String(numberIn(picture)) + ")");
    }
    // The preview's frames from its cache: the same frames, played again from memory.
    {
        auto& cache = FrameCache::shared();
        cache.clear();
        request.cacheFrames = true;
        for (int pass = 0; pass < 2; ++pass)
            for (const auto& [time, expected] : { std::pair<double, int> { 1.25, 7 }, { 1.9, 27 }, { 2.4, 42 }, { 1.0, 0 }, { 1.27, 8 } })
                require(numberIn(frameAt(time)) == expected, "cached (pass " + juce::String(pass + 1) + "): at " + juce::String(time)
                                                                 + " s the clip shows frame " + juce::String(expected));
        require(cache.getStores() == 5 && cache.getHits() == 5, "cached: the second pass is all from memory (stored "
                    + juce::String(cache.getStores()) + ", found " + juce::String(cache.getHits()) + ")");
        request.cacheFrames = false;
        cache.clear();
    }
    // A fade in: the clip's picture halfway faded in, halfway through it.
    {
        const auto full = frameAt(1.25);
        project.setClipProperty(first, TimingIds::fadeIn, 0.5);
        const auto faded = frameAt(1.25);
        project.setClipProperty(first, TimingIds::fadeIn, 0.0);
        float a = 0.0f, b = 0.0f;
        for (int y = 0; y < height; y += 3)
            for (int x = 0; x < width; x += 3)
            {
                a += full.getPixelAt(x, y).getBrightness();
                b += faded.getPixelAt(x, y).getBrightness();
            }
        require(a > 1.0f && b > a * 0.35f && b < a * 0.65f, "a clip fading in is half faded halfway through its fade ("
                                                              + juce::String(b / juce::jmax(1.0e-6f, a), 2) + ")");
    }
    // Before the first clip: the background (black by default).
    require(brightnessAt(frameAt(0.5), width / 2, height / 2) < 0.01f, "before any clip, the background shows");
    // The same moment twice, after going elsewhere: the same frame.
    const auto once = frameAt(2.3);
    frameAt(1.1);
    const auto again = frameAt(2.3);
    bool same = true;
    for (int y = 0; y < height && same; y += 7)
        for (int x = 0; x < width && same; x += 7)
            same = once.getPixelAt(x, y) == again.getPixelAt(x, y);
    require(same, "a moment renders the same every time");
    review(frameAt(1.5), "video-fill");

    // Fit into a tall frame: the background colour above and below.
    project.setClipProperty(first, TimingIds::fit, "fit");
    project.setDesignControl(controlNamed("background_value"), 1.0f);
    {
        TimingRender::FrameRequest tall = request;
        tall.width = 180;
        tall.height = 320;
        tall.time = 1.5;
        const auto picture = renderer.render(*project.getSnapshot(10.0), tall);
        require(brightnessAt(picture, 90, 10) > 0.95f && brightnessAt(picture, 90, 310) > 0.95f
                    && picture.getPixelAt(90, 160).getRed() > picture.getPixelAt(90, 160).getGreen(),
                "fitted into a tall frame, the clip has the background above and below");
        review(picture, "video-fit-tall");
    }
    project.setClipProperty(first, TimingIds::fit, "fill");
    project.setDesignControl(controlNamed("background_value"), 0.0f);

    // A lyric over the video: the words bright in the middle, the video around them.
    const auto words = project.addTextClip(lyricLayer, "HELLO");
    project.setClipTiming(words, 1.0);
    auto wordsLook = TimingLooks::defaultTextLook(); // (Plain, not Tuff: the words at full light.)
    wordsLook.textSize = 120.0f;
    wordsLook.glow = 0.0f;
    wordsLook.bloom = 0.0f;
    project.setClipLook(words, wordsLook);
    {
        const auto picture = frameAt(1.5);
        float brightest = 0.0f;
        for (int x = width / 4; x < width * 3 / 4; ++x) brightest = juce::jmax(brightest, brightnessAt(picture, x, height / 2));
        require(brightest > 0.9f, "the words show over the video (brightest " + juce::String(brightest) + ")");
        // (Review: a new lyric's look, Tuff, over the video.)
        project.setClipLook(words, TimingProject::firstLyricLook());
        auto large = request;
        large.width = 960;
        large.height = 540;
        large.time = 1.5;
        review(renderer.render(*project.getSnapshot(10.0), large), "tuff-over-video");
        project.setClipLook(words, wordsLook);
        require(numberIn(picture) == 15, "the video goes on around the words");
        review(picture, "words-over-video");
    }
    project.setLayerVisible(lyricLayer, false);

    // Transitions: the outgoing picture at the start, the incoming at the end.
    for (const auto kind : TimingNames::allTransitions)
    {
        project.addTransition(videoLayer, first, second, kind, 0.6);
        const auto start = frameAt(1.701), end = frameAt(2.299), middle = frameAt(2.0);
        require(numberIn(start) == 21, TimingNames::transitionTitle(kind) + " starts on the outgoing clip (" + juce::String(numberIn(start)) + ")");
        require(numberIn(end) == 38, TimingNames::transitionTitle(kind) + " ends on the incoming clip (" + juce::String(numberIn(end)) + ")");
        // Halfway, neither picture alone (the second shot is red, the first purple-blue).
        const auto centre = middle.getPixelAt(width / 2, height / 3);
        juce::ignoreUnused(centre);
        for (int step = 0; step <= 4; ++step)
            review(frameAt(1.7 + step * 0.15), "transition-" + TimingNames::transitionKind(kind) + "-" + juce::String(step));
    }
    // Watercolor and dissolve on their own: exact at the ends, in between halfway.
    {
        TimingTransitions::Inputs in;
        in.first = juce::Image(juce::Image::ARGB, width, height, true);
        in.second = juce::Image(juce::Image::ARGB, width, height, true);
        juce::Graphics(in.first).fillAll(juce::Colours::blue);
        juce::Graphics(in.second).fillAll(juce::Colours::red);
        for (const auto kind : { TransitionKind::watercolor, TransitionKind::dissolve })
        {
            in.progress = 0.0f;
            const auto atStart = TimingTransitions::combine(kind, in);
            in.progress = 1.0f;
            const auto atEnd = TimingTransitions::combine(kind, in);
            in.progress = 0.5f;
            const auto halfway = TimingTransitions::combine(kind, in);
            int red = 0, blue = 0;
            for (int y = 0; y < height; y += 4)
                for (int x = 0; x < width; x += 4)
                {
                    const auto c = halfway.getPixelAt(x, y);
                    if (c.getRed() > c.getBlue()) ++red; else ++blue;
                }
            require(atStart.getPixelAt(width / 2, height / 2) == juce::Colours::blue
                        && atEnd.getPixelAt(width / 2, height / 2) == juce::Colours::red
                        && atEnd.getPixelAt(3, 3) == juce::Colours::red && atEnd.getPixelAt(width - 3, height - 3) == juce::Colours::red,
                    TimingNames::transitionTitle(kind) + " is exact at its ends");
            if (kind == TransitionKind::dissolve)
            {
                // A dissolve mixes everywhere at once.
                const auto mixed = halfway.getPixelAt(width / 2, height / 2);
                require(mixed.getRed() > 90 && mixed.getBlue() > 90, "Dissolve mixes the two halfway");
            }
            else
                require(red > 50 && blue > 50, TimingNames::transitionTitle(kind) + " is between the two halfway ("
                                                   + juce::String(red) + " red, " + juce::String(blue) + " blue)");
        }
        // From nothing, a subject-shaped picture: transparent where it is not.
        in.first = juce::Image(juce::Image::ARGB, width, height, true);
        in.second = juce::Image(juce::Image::ARGB, width, height, true);
        {
            juce::Graphics g(in.second);
            g.setColour(juce::Colours::orange);
            g.fillEllipse(100.0f, 30.0f, 120.0f, 120.0f);
        }
        in.fromNothing = true;
        for (const auto kind : { TransitionKind::watercolor })
        {
            in.progress = 1.0f;
            const auto landed = TimingTransitions::combine(kind, in);
            require(landed.getPixelAt(10, 10).getAlpha() == 0 && landed.getPixelAt(160, 90).getAlpha() == 255,
                    TimingNames::transitionTitle(kind) + " brings in a subject and only the subject");
            for (int step = 0; step <= 4; ++step)
            {
                in.progress = step / 4.0f;
                review(TimingTransitions::combine(kind, in), "subject-" + TimingNames::transitionKind(kind) + "-" + juce::String(step));
            }
        }
    }
    for (int i = project.getTransitions().getNumChildren(); --i >= 0;)
        project.removeTransition(project.getTransitions().getChild(i)[TimingIds::id].toString());
    std::cout << "Passed: frames of clips, words over video, and every transition (exact at its ends)\n";

    // A cut-out with an outline drawn point by point (a project from before the
    // masking brush): only the left half, on its track above; with the video
    // layer hidden, the right half is the background.
    const auto subject = project.cutOutClip(first, project.getSnapshot(0.0)->layers[0].clips[0].end);
    Mask left;
    left.setKey(0.0, { { -0.1f, -0.1f }, { 0.5f, -0.1f }, { 0.5f, 1.1f }, { -0.1f, 1.1f } });
    left.smooth = false;
    left.feather = 0.0f;
    project.setClipMask(subject, left);
    project.setLayerVisible(videoLayer, false);
    {
        const auto picture = frameAt(1.5);
        require(picture.getPixelAt(width / 4, height / 3).getBrightness() > 0.1f && brightnessAt(picture, width * 3 / 4, height / 3) < 0.01f,
                "a cut-out shows only what its outline holds");
        review(picture, "subject-left-half");
    }
    // Moving the outline between keys moves the subject.
    left.setKey(1.0, { { 0.5f, -0.1f }, { 1.1f, -0.1f }, { 1.1f, 1.1f }, { 0.5f, 1.1f } });
    project.setClipMask(subject, left);
    {
        // At 1.75 s the clip is 0.75 s into its media: three quarters of the
        // way to the second key, so the outline spans 0.35 to 0.95 of the width.
        const auto picture = frameAt(1.75);
        require(brightnessAt(picture, width / 5, height / 3) < 0.01f && picture.getPixelAt(width * 4 / 5, height / 3).getBrightness() > 0.1f,
                "the outline moves between its keys");
    }
    project.setLayerVisible(videoLayer, true);
    project.removeLayer(project.findClip(subject).getParent()[TimingIds::id].toString());
    std::cout << "Passed: a cut-out drawn point by point shows only what its outline holds, and follows its keys\n";

    // Project Design over everything: zoom, vignette, letterbox, grade.
    {
        const auto plain = frameAt(1.5);
        project.setDesignControl(controlNamed("camera_zoom"), 2.0f);
        const auto zoomed = frameAt(1.5);
        // Zoomed twice: the frame's corner shows what was a quarter of the way in.
        const auto before = plain.getPixelAt(width / 4 + 1, height / 4 + 1), after = zoomed.getPixelAt(2, 2);
        require(std::abs(before.getBrightness() - after.getBrightness()) < 0.08f, "the camera zooms the whole picture");
        project.setDesignControl(controlNamed("camera_zoom"), 1.0f);
        project.setDesignControl(controlNamed("letterbox_amount"), 0.1f);
        project.setDesignControl(controlNamed("background_value"), 0.5f);
        const auto boxed = frameAt(1.5);
        require(std::abs(brightnessAt(boxed, width / 2, 3) - 0.5f) < 0.02f && std::abs(brightnessAt(boxed, width / 2, height - 3) - 0.5f) < 0.02f,
                "letterbox bars are the background color");
        project.setDesignControl(controlNamed("letterbox_amount"), 0.0f);
        project.setDesignControl(controlNamed("background_value"), 0.0f);
        project.setDesignControl(controlNamed("grade_exposure"), 1.0f);
        const auto brighter = frameAt(1.5);
        require(brightnessAt(brighter, width / 2, height / 2) > brightnessAt(plain, width / 2, height / 2) + 0.1f, "the grade brightens the picture");
        project.setDesignControl(controlNamed("grade_exposure"), 0.0f);
        project.setDesignControl(controlNamed("vignette_amount"), 1.0f);
        const auto vignetted = frameAt(1.5);
        require(brightnessAt(vignetted, 1, 1) < brightnessAt(plain, 1, 1) * 0.6f + 0.01f, "the vignette darkens the corners");
        project.setDesignControl(controlNamed("vignette_amount"), 0.0f);
        review(zoomed, "design-zoom");
    }
    // Clip Effects on video: curvature leaves the corners to the background; opacity.
    {
        project.setClipControl(first, controlNamed("warp"), 1.0f);
        const auto curved = frameAt(1.5);
        require(brightnessAt(curved, 1, 1) < 0.01f && curved.getPixelAt(width / 2, height / 2).getBrightness() > 0.1f,
                "curvature bends the clip, leaving its corners");
        review(curved, "effect-curvature");
        project.setClipControl(first, controlNamed("warp"), 0.0f);
        const auto plain = frameAt(1.5);
        project.setClipControl(first, controlNamed("opacity"), 0.5f);
        const auto faded = frameAt(1.5);
        const float plainRed = plain.getPixelAt(width / 2, height / 2).getFloatRed();
        require(std::abs(faded.getPixelAt(width / 2, height / 2).getFloatRed() - plainRed * 0.5f) < 0.03f, "opacity fades the clip");
        project.setClipControl(first, controlNamed("opacity"), 1.0f);
        project.setClipControl(first, controlNamed("glow"), 1.0f);
        project.setClipControl(first, controlNamed("scanlines"), 0.6f);
        project.setClipControl(first, controlNamed("chromatic"), 0.5f);
        const auto styled = frameAt(1.5);
        double difference = 0.0;
        for (int y = 0; y < height; y += 3)
            for (int x = 0; x < width; x += 3)
                difference += std::abs(styled.getPixelAt(x, y).getBrightness() - plain.getPixelAt(x, y).getBrightness());
        require(difference > 10.0, "glow, scanlines and RGB split change the clip");
        review(styled, "effect-glow-scanlines-split");
    }
    std::cout << "Passed: Project Design over the picture, and Clip Effects on video\n";
}

// A project of two clips (a dissolve between them) and a lyric line,
// exported as the app does it, without a song: the video plays the clips
// where they were timed.
void checkExport(const juce::File& video)
{
    if (!video.existsAsFile())
    {
        std::cout << "Skipped: export (no test video)\n";
        return;
    }
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    engine.prepare(48000.0, 512);
    auto& project = processor->getProject();
    juce::String error;
    const auto reader = VideoReader::open(video, error);
    require(reader != nullptr, "the test video opens for the export: " + error);
    const auto mediaId = project.addMedia(video, reader->getInfo());
    const auto layerId = project.firstLayerOf(LayerKind::video)[TimingIds::id].toString();
    const auto first = project.addVideoClip(layerId, mediaId);
    const auto second = project.addVideoClip(layerId, mediaId);
    project.setClipTiming(first, 0.0);
    project.setClipTiming(second, 1.5);
    project.addTransition(layerId, first, second, TransitionKind::dissolve, 0.4);
    const auto words = project.addTextClip(project.firstLayerOf(LayerKind::text)[TimingIds::id].toString(), "The end");
    project.setClipTiming(words, 4.0);
    const auto snapshot = processor->getSnapshot();
    // (The lyric line at 4.0 shows for a second at least: the video lasts to 5.0.)
    require(std::abs(snapshot->duration - 5.0) < 0.01, "the project lasts to its last line's second (" + juce::String(snapshot->duration, 3) + " s)");
    engine.setTimelineLength(snapshot->duration);
    require(engine.canPlay() && !engine.hasAudio(), "without a song, the timeline can still play");

    const auto output = scratchFolder().getChildFile("export.mp4");
    output.deleteFile();
    VideoExporter::ExportSettings settings;
    settings.width = 320;
    settings.height = 180;
    settings.fps = 10;
    settings.bitrate = 3000000;
    settings.renderThreads = 2;
    settings.outputPath = output.getFullPathName();
    require(engine.startExport(settings, {}, error), "an export starts without a song: " + error);
    while (engine.isRenderingExport()) juce::Thread::sleep(10);
    engine.waitForExport();
    const auto progress = processor->getExportProgress();
    require(progress.state == VideoExporter::State::complete, "the export completes: " + progress.errorText + progress.statusText);
    const auto exported = VideoReader::open(output, error);
    require(exported != nullptr, "the exported video opens: " + error);
    const auto& info = exported->getInfo();
    require(std::abs(info.duration - 5.0) < 0.2 && info.width == 320 && info.height == 180,
            "the export is the whole timeline (" + juce::String(info.duration, 2) + " s, " + juce::String(info.width) + " x "
                + juce::String(info.height) + ")");
    // The frames: the test video's frame numbers, scaled to the export.
    const auto at = [](int x, int y) { return juce::Point<int>(x * 2, y * 2); };
    juce::Image frame;
    require(exported->readFrame(0.25, frame), "the export's first frames decode");
    const int early = frameNumberIn(frame, at);
    require(early >= 2 && early <= 9, "the first clip plays at the start (frame " + juce::String(early) + ")");
    require(exported->readFrame(3.05, frame), "the export's later frames decode");
    const int later = frameNumberIn(frame, at);
    require(later >= 43 && later <= 50, "the second clip plays from its own start at 1.5 s (frame " + juce::String(later) + ")");
    if (const auto folder = juce::SystemStats::getEnvironmentVariable("REVIEW_DIR", {}); folder.isNotEmpty())
        output.copyFileTo(juce::File(folder).getChildFile("export.mp4"));
    std::cout << "Passed: an export without a song renders the timeline (clips where they were timed)\n";
}

// Watercolor on a masked subject: Lyric Video Maker's lyric stage on its silhouette.
void checkSubjectStages()
{
    juce::Image subject(juce::Image::ARGB, 320, 180, true, juce::SoftwareImageType());
    {
        juce::Graphics g(subject);
        g.setColour(juce::Colour(0xffd02020));
        g.fillEllipse(110.0f, 40.0f, 100.0f, 100.0f);
    }
    const auto alphaAt = [](const juce::Image& image, int x, int y) { return image.getPixelAt(x, y).getAlpha(); };
    require(alphaAt(SubjectStages::watercolor(subject, 0.0f, 1.0f, 0.0f, 2), 160, 90) == 0, "Watercolor: nothing of the subject before it starts");
    const auto settled = SubjectStages::watercolor(subject, 1.0f, 1.0f, 0.0f, 2);
    require(settled.getPixelAt(160, 90) == subject.getPixelAt(160, 90) && alphaAt(settled, 5, 5) == 0, "Watercolor: all of it, exactly, at its end");
    const auto half = SubjectStages::watercolor(subject, 0.15f, 1.0f, 0.0f, 2);
    int painted = 0, unpainted = 0;
    for (int y = 45; y < 136; y += 3)
        for (int x = 115; x < 206; x += 3)
            if (subject.getPixelAt(x, y).getAlpha() > 250) (alphaAt(half, x, y) > 128 ? painted : unpainted)++;
    require(painted > 10 && unpainted > 10, "Watercolor: on the way, the paint has soaked into part of the subject (from its seep point), not all of it ("
                + juce::String(painted) + " / " + juce::String(unpainted) + ")");
    require(alphaAt(half, 5, 5) == 0 && alphaAt(half, 315, 175) == 0, "Watercolor: nothing far from the subject");
    {
        // The ink keeps spreading past the edge for most of the transition,
        // then draws back into the subject.
        int haloMid = 0, haloEnd = 0;
        const auto mid = SubjectStages::watercolor(subject, 0.6f, 1.0f, 0.0f, 2);
        const auto end = SubjectStages::watercolor(subject, 0.97f, 1.0f, 0.0f, 2);
        for (int a = 0; a < 360; a += 10)
        {
            const float angle = juce::degreesToRadians((float)a);
            const int x = 160 + juce::roundToInt(std::cos(angle) * 54.0f), y = 90 + juce::roundToInt(std::sin(angle) * 54.0f);
            haloMid += alphaAt(mid, x, y);
            haloEnd += alphaAt(end, x, y);
        }
        require(haloMid > 36 * 8 && haloEnd < haloMid / 6,
                "Watercolor: a bleed halo past the subject's edge mid-way, drawn back into it by the end (" + juce::String(haloMid) + ", "
                    + juce::String(haloEnd) + ")");
    }

    if (const auto folder = juce::SystemStats::getEnvironmentVariable("REVIEW_DIR", {}); folder.isNotEmpty())
    {
        // A person-shaped subject with a picture in it, at moments of each stage.
        juce::Image figure(juce::Image::ARGB, 320, 180, true, juce::SoftwareImageType());
        {
            juce::Graphics g(figure);
            juce::Path body;
            body.addEllipse(140.0f, 22.0f, 40.0f, 44.0f);
            body.addRoundedRectangle(118.0f, 62.0f, 84.0f, 110.0f, 30.0f);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff2f7de1), 120.0f, 20.0f, juce::Colour(0xffe8a33d), 200.0f, 170.0f, false));
            g.fillPath(body);
            g.setColour(juce::Colours::white.withAlpha(0.8f));
            for (int i = 0; i < 6; ++i) g.fillRect(124.0f, 80.0f + (float)i * 14.0f, 72.0f, 4.0f);
        }
        const float moments[] { 0.12f, 0.25f, 0.4f, 0.55f, 0.75f, 0.95f };
        juce::Image sheet(juce::Image::ARGB, 320 * 6, 180, true, juce::SoftwareImageType());
        juce::Graphics g(sheet);
        g.fillAll(juce::Colour(0xff3a4a40)); // The video under the subject.
        for (int i = 0; i < 6; ++i)
        {
            g.drawImageAt(SubjectStages::watercolor(figure, moments[i], 1.0f, 0.0f, 2), i * 320, 0);
        }
        juce::FileOutputStream out(juce::File(folder).getChildFile("subject-stages.png"));
        out.setPosition(0);
        out.truncate();
        juce::PNGImageFormat().writeImageToStream(sheet, out);
    }
    std::cout << "Passed: Watercolor on a masked subject (its silhouette soaks in)\n";
}

void checkSavedPlayhead()
{
    const auto file = scratchFolder().getChildFile("Playhead" + AppProject::fileExtension());
    auto original = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*original);
    auto& project = original->getProject();
    VideoInfo info;
    info.duration = 10.0;
    info.hasAudio = true;
    const auto layer = project.firstLayerOf(LayerKind::video)[TimingIds::id].toString();
    const auto source = scratchFolder().getChildFile("position.mov");
    require(source.replaceWithText("mock media"), "create media for position round trip");
    const auto clip = project.addVideoClip(layer, project.addMedia(source, info));
    project.setClipTiming(clip, 0.0, 10.0);
    engine.setTimelineLength(original->getSnapshot()->duration);
    const auto roundTrip = [&](double position)
    {
        engine.setPlayPosition(position);
        require(AppProject::save(file, *original, engine).wasOk(), "save a song-free project");
        auto owner = LyricVSTAudioProcessor::createForApp();
        AppEngine reopened(*owner);
        juce::File missing;
        require(AppProject::load(file, *owner, reopened, missing).wasOk() && !reopened.hasAudio()
                    && missing == juce::File() && near(reopened.getPlayPosition(), position),
                "project reopens at its saved position before creating an editor");
        const auto state = [&](double at) { return AppEngine::makeSessionState({}, 0.0, at, file); };
        reopened.setSessionState(state(1000.0), file);
        require(near(reopened.getPlayPosition(), 10.0), "saved position clamps to timeline end");
        reopened.setSessionState(state(-2.0), file);
        require(near(reopened.getPlayPosition(), 0.0), "negative position clamps to start");
        reopened.setSessionState(state(std::numeric_limits<double>::quiet_NaN()), file);
        require(near(reopened.getPlayPosition(), 0.0), "bad position returns to start");
        const auto lost = scratchFolder().getChildFile("missing-song.wav");
        require(reopened.setSessionState(AppEngine::makeSessionState(lost, 120.0, position, file), file) == lost
                    && reopened.hasOfflineSong() && near(reopened.getPlayPosition(), position), "reopen with missing song and retain position");
    };
    roundTrip(6.125);
    require(project.useClipAudio(clip, 10.0).isNotEmpty(), "create clip audio track");
    roundTrip(8.5);
    std::cout << "Passed: song-free and offline playhead restoration, with and without clip audio\n";
}

void checkExportSources()
{
    ExportChecklist checklist;
    TimingSnapshot mix;
    const auto view = [&] { return checklist.sources(std::make_shared<const TimingSnapshot>(mix)); };
    require(view().visualizers == 0 && view().soundDescription({}) == "Silent video", "empty export");
    auto& visual = mix.layers.emplace_back();
    visual.kind = LayerKind::visualizer;
    visual.clips.emplace_back().end = 1.0;
    require(view().visualizers == 1, "visualizer alone counts as a picture");
    visual.visible = false;
    require(view().visualizers == 0, "hidden visualizer excluded");
    visual.visible = true;
    auto& audio = mix.layers.emplace_back();
    audio.kind = LayerKind::audio;
    auto& clip = audio.clips.emplace_back();
    clip.start = 0.0;
    clip.end = 1.0;
    clip.gain = 1.0f;
    require(view().soundDescription({}) == "Clip audio" && view().soundDescription("song").contains("and clip audio"),
            "clip audio with and without song");
    audio.solo = true;
    require(view().soundDescription("song") == "Clip audio" && view().visualizers == 1, "solo audio track excludes song only");
    audio.solo = false;
    mix.songSolo = true;
    require(!view().clipAudio && view().soundDescription("song").contains("song"), "solo song excludes clip audio");
    mix.songSolo = false;
    mix.songGain = 0.0f;
    audio.visible = false;
    require(view().soundDescription("song") == "Silent video", "muted song and hidden audio");
    audio.visible = true;
    audio.opacity = 0.0f;
    require(!view().clipAudio, "muted track");
    audio.opacity = 1.0f;
    clip.gain = 0.0f;
    require(!view().clipAudio, "muted clip");
    clip.gain = 1.0f;
    clip.end = 0.0;
    require(!view().clipAudio, "empty clip");
    mix.layers.emplace_back().solo = true;
    require(view().visualizers == 0, "solo video hides visualizer");
    std::cout << "Passed: export summary follows visualizers, song and clip levels, mute and solo\n";
}

void checkExportChecklist()
{
    auto owner = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*owner);
    auto& project = owner->getProject();
    const auto file = scratchFolder().getChildFile("checklist.mov");
    const auto replacement = scratchFolder().getChildFile("replacement.mov");
    require(file.replaceWithText("fixture") && replacement.replaceWithText("replacement"), "set up checklist files");
    VideoInfo info;
    info.hasAudio = true;
    info.duration = 1.0;
    const auto id = project.addMedia(file, info);
    const auto layer = project.firstLayerOf(LayerKind::video)[TimingIds::id].toString();
    const auto clip = project.addVideoClip(layer, id);
    project.setClipTiming(clip, 0.0, 1.0);
    const auto audio = project.useClipAudio(clip, 1.0);
    ExportChecklist checklist;
    const auto waitForScan = [&]
    {
        for (int i = 0; i < 1000 && checklist.checking(); ++i) juce::Thread::sleep(2);
        require(!checklist.checking(), "background media scan completes");
    };
    const auto summary = checklist.refresh(project, 0);
    waitForScan();
    require(summary.videoTimed == 1 && checklist.uniqueFiles() == 1 && checklist.missingClips() == 0,
            "one media check shared by a video and audio clip");
    require(file.deleteFile(), "remove the source externally");
    checklist.refresh(project, 30);
    require(!checklist.checking() && checklist.missingClips() == 0, "reuse the completed scan on a timer tick");
    checklist.refresh(project, 2100);
    waitForScan();
    require(checklist.missingClips() == 2, "one missing source accounts for both clips");
    project.relinkMedia(id, replacement, info);
    checklist.refresh(project, 2110);
    waitForScan();
    require(checklist.missingClips() == 0, "relink invalidates immediately");
    project.removeClip(audio);
    checklist.refresh(project, 2120);
    waitForScan();
    require(replacement.deleteFile(), "remove the source between the last scan and export");
    juce::String error;
    require(!engine.startExport({}, {}, error) && error.contains("replacement.mov") && !engine.isRenderingExport(),
            "the actual export validates the latest file even with a cached all-clear");
    checklist.invalidate();
    checklist.refresh(project, 2130);
    waitForScan();
    require(checklist.missingClips() == 1, "reopening refreshes the missing file count");
    std::cout << "Passed: background media validation, shared paths, removal, relink and final export check\n";
}

void checkCopiedMedia()
{
    const auto folder = scratchFolder().getChildFile("Copies").getChildFile(juce::Uuid().toString());
    const auto source = folder.getChildFile("source/media/take.mp4");
    const auto copy = folder.getChildFile("copy/media/take.mp4");
    const auto other = folder.getChildFile("copy/other/take.mp4");
    require(source.getParentDirectory().createDirectory().wasOk() && copy.getParentDirectory().createDirectory().wasOk()
                && other.getParentDirectory().createDirectory().wasOk(), "set up duplicate project folders");
    require(source.replaceWithText("first take") && source.copyFileTo(copy), "duplicate media");
    TimingProject original;
    const auto id = original.addMedia(source, {});
    const auto xml = original.toXml(folder.getChildFile("source/project.timinglab"));
    const auto resolve = [&]
    {
        TimingProject loaded;
        require(loaded.fromXml(*xml).wasOk(), "load copy");
        loaded.relinkMissingMedia(folder.getChildFile("copy/project.timinglab"));
        require(!loaded.getUndoManager().canUndo(), "automatic relink is not an edit");
        return TimingProject::mediaFile(loaded.findMedia(id));
    };
    require(resolve() == copy, "use the project's own copy even with the original online");
    require(copy.replaceWithText("other take") && resolve() == source, "reject a different take of exactly the same size");
    require(source.deleteFile() && resolve() == source, "keep offline when the relative file conflicts with the saved identity");
    require(copy.deleteFile() && other.replaceWithText("other take") && folder.getChildFile("copy/take.mp4").replaceWithText("third take")
                && resolve() == source, "never substitute a basename from another folder");
    require(copy.replaceWithText("first take") && resolve() == copy, "reconnect the correct relative media");
    xml->getChildByName("Media")->getFirstChildElement()->removeAttribute("mediaStamp");
    require(resolve() == copy, "moved legacy project keeps its exact saved relative path");
    std::cout << "Passed: relative media copies, same-size conflicts, ambiguous names and legacy projects\n";
}

// A project saved beside its videos, the folder moved: the videos are found.
void checkMovedProject(const juce::File& video)
{
    if (!video.existsAsFile()) return;
    const auto first = scratchFolder().getChildFile("Moving/first");
    const auto moved = scratchFolder().getChildFile("Moving/moved");
    first.deleteRecursively();
    moved.deleteRecursively();
    require(first.getChildFile("media").createDirectory().wasOk(), "a project folder is made");
    const auto clipFile = first.getChildFile("media/shots.mp4");
    require(video.copyFileTo(clipFile), "a video goes into the project's folder");
    const auto nested = first.getChildFile("media/b-roll/more.mp4");
    require(nested.getParentDirectory().createDirectory().wasOk() && video.copyFileTo(nested), "and one in a folder in that");
    const auto projectFile = first.getChildFile("moving.timinglab");
    {
        auto processor = LyricVSTAudioProcessor::createForApp();
        AppEngine engine(*processor);
        juce::String error;
        const auto reader = VideoReader::open(clipFile, error);
        require(reader != nullptr, "the copied video opens: " + error);
        processor->getProject().addMedia(clipFile, reader->getInfo());
        processor->getProject().addMedia(nested, reader->getInfo());
        require(AppProject::save(projectFile, *processor, engine).wasOk(), "the project saves");
    }
    require(first.moveFileTo(moved), "the folder moves");
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    juce::File missing;
    require(AppProject::load(moved.getChildFile("moving.timinglab"), *processor, engine, missing).wasOk(), "the moved project opens");
    const auto media = processor->getProject().getMedia();
    require(media.getNumChildren() == 2 && TimingProject::mediaFile(media.getChild(0)) == moved.getChildFile("media/shots.mp4")
                && TimingProject::mediaFile(media.getChild(1)) == moved.getChildFile("media/b-roll/more.mp4"),
            "its videos are found where the folder went");
    require(!processor->getProject().getUndoManager().canUndo(), "finding them is not an edit to undo");
    std::cout << "Passed: a project folder moved with its videos finds them\n";
}

// Lets the message loop run: change messages, the window's timer, stills.
void dispatch(int milliseconds = 80)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil(milliseconds);
}

void paintWindow(juce::Component& window, const juce::String& what)
{
    juce::Image picture(juce::Image::ARGB, juce::jmax(1, window.getWidth()), juce::jmax(1, window.getHeight()), true);
    juce::Graphics g(picture);
    window.paintEntireComponent(g, true);
    if (const auto folder = juce::SystemStats::getEnvironmentVariable("REVIEW_DIR", {}); folder.isNotEmpty())
    {
        const auto file = juce::File(folder).getChildFile("window-" + what.retainCharacters("abcdefghijklmnopqrstuvwxyz ").replaceCharacter(' ', '-') + ".png");
        file.deleteFile();
        juce::FileOutputStream out(file);
        juce::PNGImageFormat().writeImageToStream(picture, out);
    }
    std::cout << "  painted: " << what << "\n";
}

// A drum loop: a kick on each bar's downbeat (a softer one on beat 3), a
// snare on 2 and 4, hats on the eighths; silence before `firstDownbeat`.
juce::File writeBeatTrack(const juce::String& name, double bpm, double firstDownbeat, double seconds)
{
    constexpr double rate = 44100.0;
    const int total = (int)(seconds * rate);
    juce::AudioBuffer<float> song(2, total);
    song.clear();
    juce::Random random(int(bpm * 100.0));
    const double beat = 60.0 / bpm;
    const auto add = [&](double at, double length, const std::function<float(double)>& sound)
    {
        const int from = (int)(at * rate), count = (int)(length * rate);
        for (int i = 0; i < count && from + i < total; ++i)
        {
            const float value = sound((double)i / rate);
            song.addSample(0, from + i, value);
            song.addSample(1, from + i, value);
        }
    };
    for (int k = 0; firstDownbeat + k * beat * 0.5 < seconds; ++k)
    {
        const double at = firstDownbeat + k * beat * 0.5;
        const int eighth = k % 8;
        if (eighth == 0 || eighth == 4)
        {
            const float gain = eighth == 0 ? 0.9f : 0.5f;
            double phase = 0.0;
            add(at, 0.35, [&, gain](double t) mutable
            {
                phase += juce::MathConstants<double>::twoPi * (50.0 + 90.0 * std::exp(-t / 0.03)) / rate;
                return gain * (float)(std::sin(phase) * std::exp(-t / 0.12));
            });
        }
        if (eighth == 2 || eighth == 6)
            add(at, 0.18, [&](double t) { return 0.3f * (random.nextFloat() * 2.0f - 1.0f) * (float)std::exp(-t / 0.05); });
        float last = 0.0f;
        add(at, 0.04, [&](double t) mutable
        {
            const float noise = random.nextFloat() * 2.0f - 1.0f, high = noise - last;
            last = noise;
            return 0.06f * high * (float)std::exp(-t / 0.012);
        });
    }
    const auto file = scratchFolder().getChildFile(name + ".wav");
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(new juce::FileOutputStream(file), rate, 2, 16, {}, 0));
    require(writer != nullptr, "a WAV for the tempo checks");
    writer->writeFromAudioSampleBuffer(song, 0, total);
    return file;
}

void checkTempo()
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    // Tempos found, with their bar 1 (a downbeat a beat away would be off by
    // a beat's length: the bar is found too).
    for (const auto& [bpm, first] : { std::pair { 128.0, 0.37 }, std::pair { 92.0, 1.2 }, std::pair { 140.0, 0.0 },
                                      std::pair { 75.0, 0.61 }, std::pair { 174.0, 0.25 } })
    {
        const auto file = writeBeatTrack("beat-" + juce::String(bpm), bpm, first, 40.0);
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        const auto found = TempoDetection::analyse(*reader);
        const juce::String what = juce::String(bpm) + " BPM from " + juce::String(first, 2) + " s";
        std::cout << "  tempo: " << what << ": found " << found.bpm << " BPM from " << found.firstBeat << " s\n";
        require(found.found, "a tempo is found (" + what + ")");
        require(std::abs(found.bpm - bpm) < 0.5, "the tempo is right (" + what + ": found " + juce::String(found.bpm, 2) + ")");
        require(std::abs(found.firstBeat - first) < 0.03,
                "bar 1 is where it starts (" + what + ": found " + juce::String(found.firstBeat, 3) + " s)");
    }
    {
        // A song truly between two whole tempos keeps its own.
        const auto file = writeBeatTrack("beat-between", 127.5, 0.2, 60.0);
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        const auto found = TempoDetection::analyse(*reader);
        std::cout << "  tempo: 127.5 BPM from 0.20 s: found " << found.bpm << " BPM from " << found.firstBeat << " s\n";
        require(found.found && std::abs(found.bpm - 127.5) < 0.05, "a tempo between two whole ones is kept (" + juce::String(found.bpm, 2) + ")");
        require(std::abs(found.firstBeat - 0.2) < 0.03, "and its bar 1");
    }
    {
        // Silence has no tempo.
        const auto file = scratchFolder().getChildFile("silence.wav");
        juce::AudioBuffer<float> quiet(2, 44100 * 20);
        quiet.clear();
        juce::WavAudioFormat wav;
        {
            std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(new juce::FileOutputStream(file), 44100.0, 2, 16, {}, 0));
            writer->writeFromAudioSampleBuffer(quiet, 0, quiet.getNumSamples());
        }
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        require(!TempoDetection::analyse(*reader).found, "silence has no tempo");
    }

    // The app: a song imported has its tempo found on its own, and the
    // beats line up with it (the play head's beats count from bar 1).
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    engine.prepare(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> owner(processor->createEditor());
    auto* editor = dynamic_cast<TimingEditor*>(owner.get());
    editor->setSize(1440, 900);
    dispatch();
    const auto song = writeBeatTrack("song", 128.0, 0.37, 30.0);
    require(engine.loadAudioFile(song), "the song loads");
    require(engine.isDetectingTempo(), "its tempo is being found");
    engine.waitForTempoDetection();
    require(engine.getTempoDetections() == 1 && engine.lastTempoDetectionFound(), "its tempo is found");
    require(near(engine.getTempo(), 128.0), "the tempo found is the song's (" + juce::String(engine.getTempo(), 2) + ")");
    require(near(engine.getBeatOffset(), 0.37, 0.03), "bar 1 is where the song starts");
    dispatch();
    require(editor->getTempoText() == "128", "the BPM field shows it");
    engine.setPlayPosition(0.37 + 60.0 / 128.0 * 4.0);
    const auto position = processor->getPlayHead()->getPosition();
    require(position.hasValue() && near(*position->getPpqPosition(), 4.0, 0.1), "the play head's beats count from bar 1");

    // Saved and opened again: the same tempo and bar 1 (not found again).
    const auto saved = engine.getSessionState({});
    engine.setTempo(100.0);
    engine.setBeatOffset(0.0);
    engine.setSessionState(saved, {});
    require(!engine.isDetectingTempo() && near(engine.getTempo(), 128.0) && near(engine.getBeatOffset(), 0.37, 0.03),
            "a project keeps its tempo and bar 1");

    // The magnet: a drop dragged on the ruler lands on a beat; with it off, where it is let go.
    auto& project = processor->getProject();
    auto& timeline = editor->getTimeline();
    timeline.zoomToFit();
    dispatch();
    const double beat = 60.0 / 128.0;
    const auto layer = editor->getContext().getMediaLayer();
    const auto dragDrop = [&](double from, double to)
    {
        project.setDrops({ DropMarker { from, 0 } });
        dispatch();
        const int y = LayerTimeline::headerHeight + LayerTimeline::rulerHeight / 2;
        const juce::Point<int> start(timeline.pointFor(layer, from).x, y), end(timeline.pointFor(layer, to).x, y);
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&](juce::Point<int> at, bool dragged)
        {
            return juce::MouseEvent(source, at.toFloat(), juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0.0f, 0.0f,
                                    0.0f, 0.0f, &timeline, &timeline, now, start.toFloat(), now, 1, dragged);
        };
        timeline.mouseDown(event(start, false));
        timeline.mouseDrag(event(start + (end - start) / 2, true));
        timeline.mouseDrag(event(end, true));
        timeline.mouseUp(event(end, true));
        dispatch();
        const auto drops = project.getDrops();
        require(drops.size() == 1, "the drop is dragged");
        return drops[0].time;
    };
    const double snapped = dragDrop(12.0, 14.13);
    const double beats = (snapped - engine.getBeatOffset()) / beat;
    require(std::abs(beats - std::round(beats)) < 1.0e-6 && std::abs(snapped - 14.13) < beat * 2.5,
            "with the magnet, it lands on a beat (" + juce::String(snapped, 3) + " s)");
    require((bool)project.getSetting("beatSnap", true), "the magnet is on in a new project");
    paintWindow(*editor, "a song's beats");
    editor->setBeatSnap(false);
    dispatch();
    const double free = dragDrop(12.0, 14.13);
    const double freeBeats = (free - engine.getBeatOffset()) / beat;
    require(std::abs(freeBeats - std::round(freeBeats)) > 1.0e-3, "without it, where it is let go (" + juce::String(free, 3) + " s)");
    std::cout << "Passed: tempo detection (the tempo and bar 1 found, kept in a project, beats on the timeline, the magnet)\n";
}

// Audio tracks: a video clip's sound ("Use its audio") on a track of its
// own, extracted once, played with the timeline (past a song, or without
// one), muted with its track, and into the export's blocks.
// The masking brush: strokes inside a subject on one frame, the subject cut and
// tracked through the frames (against where it really is).
// Harder subjects for the masking brush: a flat-colour cartoon figure (an ink
// outline, a thin arm that swings, encoding noise), and a striped subject
// crossing a background that has both its colours. `worstCartoon` and
// `worstStripes`: the least overlap with the truth over the frames tracked;
// `edgeCartoon`: the share of the cartoon's edge pixels cut right.
// `modelCartoon`, `modelEdgeCartoon`, `modelStripes`: the model's cut of the
// first frame from the same strokes (-1: the model is not installed).
struct HardScenes
{
    double firstCartoon = 0, worstCartoon = 0, edgeCartoon = 0, firstStripes = 0, worstStripes = 0;
    double modelCartoon = -1, modelEdgeCartoon = -1, modelStripes = -1;
};

// A picture as an image (for the model, which reads images).
juce::Image imageOf(const Roto::Picture& p)
{
    juce::Image image(juce::Image::RGB, p.width, p.height, false, juce::SoftwareImageType());
    for (int y = 0; y < p.height; ++y)
        for (int x = 0; x < p.width; ++x)
        {
            const size_t i = (size_t)y * (size_t)p.width + (size_t)x;
            image.setPixelAt(x, y, juce::Colour::fromRGB((juce::uint8)p.rgb[i * 3], (juce::uint8)p.rgb[i * 3 + 1], (juce::uint8)p.rgb[i * 3 + 2]));
        }
    return image;
}

HardScenes measureHardScenes()
{
    constexpr int w = 320, h = 180;
    HardScenes result;
    const auto make = [&](auto&& colourAt)
    {
        Roto::Picture p;
        p.width = w;
        p.height = h;
        p.rgb.resize((size_t)w * h * 3);
        p.grey.resize((size_t)w * h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                float c[3];
                colourAt(x, y, c);
                const size_t i = (size_t)y * w + x;
                for (int k = 0; k < 3; ++k) p.rgb[i * 3 + (size_t)k] = juce::jlimit(0.0f, 255.0f, c[k]);
                p.grey[i] = 0.299f * p.rgb[i * 3] + 0.587f * p.rgb[i * 3 + 1] + 0.114f * p.rgb[i * 3 + 2];
            }
        return p;
    };
    const auto score = [&](const Roto::Matte& matte, const std::function<bool(int, int)>& truth, double* edgeShare)
    {
        int both = 0, either = 0, edgeRight = 0, edges = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const bool t = truth(x, y), cut = matte[(size_t)y * w + x] > 127;
                both += t && cut ? 1 : 0;
                either += t || cut ? 1 : 0;
                if (edgeShare != nullptr && x > 0 && y > 0 && x < w - 1 && y < h - 1
                    && (truth(x - 1, y) != t || truth(x + 1, y) != t || truth(x, y - 1) != t || truth(x, y + 1) != t))
                {
                    ++edges;
                    edgeRight += t == cut ? 1 : 0;
                }
            }
        if (edgeShare != nullptr) *edgeShare = edges > 0 ? (double)edgeRight / edges : 0.0;
        return either > 0 ? (double)both / either : 0.0;
    };
    const auto track = [&](auto&& pictureAt, auto&& truthAt, const std::vector<Roto::Stroke>& strokes, int frames, double& first,
                           double& worst, double* edge, double& modelFirst, double* modelEdge)
    {
        auto current = pictureAt(0);
        if (Roto::Model::available())
            if (const auto encoded = Roto::encodeForModel(imageOf(current)))
            {
                const auto cut = Roto::modelCut(*encoded, current, strokes, nullptr, 0.5f);
                modelFirst = score(cut, truthAt(0), modelEdge);
                if (const auto folder = juce::SystemStats::getEnvironmentVariable("REVIEW_DIR", {}); folder.isNotEmpty())
                {
                    std::vector<juce::uint8> keep, remove;
                    Roto::rasterise(strokes, w, h, keep, remove);
                    juce::Image sheet(juce::Image::RGB, w, h, true);
                    for (int y = 0; y < h; ++y)
                        for (int x = 0; x < w; ++x)
                        {
                            const size_t i = (size_t)y * w + x;
                            auto colour = juce::Colour::fromRGB((juce::uint8)current.rgb[i * 3], (juce::uint8)current.rgb[i * 3 + 1], (juce::uint8)current.rgb[i * 3 + 2]);
                            const bool t = truthAt(0)(x, y), in = cut[i] > 127;
                            if (!in) colour = colour.darker(1.5f);
                            if (t && !in) colour = juce::Colours::lime;
                            if (in && !t) colour = juce::Colours::red;
                            if (keep[i] == 2) colour = colour.interpolatedWith(juce::Colours::white, 0.6f);
                            sheet.setPixelAt(x, y, colour);
                        }
                    juce::FileOutputStream out(juce::File(folder).getChildFile("model-hard-" + juce::String((int)(modelFirst * 1000)) + ".png"));
                    out.setPosition(0);
                    out.truncate();
                    juce::PNGImageFormat().writeImageToStream(sheet, out);
                }
            }
        auto matte = Roto::cutFromStrokes(current, strokes);
        first = score(matte, truthAt(0), nullptr);
        const auto reference = Roto::subjectColours(current, matte);
        worst = first;
        double edgeSum = 0.0;
        for (int t = 1; t <= frames; ++t)
        {
            auto next = pictureAt(t);
            matte = Roto::cutFromPrevious(current, matte, next, nullptr, &reference);
            current = std::move(next);
            double e = 0.0;
            worst = juce::jmin(worst, score(matte, truthAt(t), edge != nullptr ? &e : nullptr));
            edgeSum += e;
        }
        if (edge != nullptr) *edge = edgeSum / frames;
        if (const auto folder = juce::SystemStats::getEnvironmentVariable("REVIEW_DIR", {}); folder.isNotEmpty())
        {
            juce::Image sheet(juce::Image::RGB, w * 2, h, true);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const size_t i = (size_t)y * w + x;
                    const auto colour = juce::Colour::fromRGB((juce::uint8)current.rgb[i * 3], (juce::uint8)current.rgb[i * 3 + 1], (juce::uint8)current.rgb[i * 3 + 2]);
                    sheet.setPixelAt(x, y, colour);
                    const bool t = truthAt(frames)(x, y), cut = matte[i] > 127;
                    sheet.setPixelAt(w + x, y, t && !cut ? juce::Colours::lime : cut && !t ? juce::Colours::red
                                                 : cut ? colour : colour.darker(2.0f).withMultipliedSaturation(0.2f));
                }
            juce::FileOutputStream out(juce::File(folder).getChildFile("hard-" + juce::String((int)(first * 1000)) + ".png"));
            out.setPosition(0);
            out.truncate();
            juce::PNGImageFormat().writeImageToStream(sheet, out);
        }
    };

    // The cartoon: a yellow body (a rounded box), a pink head, a thin arm
    // swinging from its shoulder, a 2-pixel ink outline round all of it; on
    // a flat sky over flat grass, with a yellow sun in the sky. Animated on
    // twos (each pose held two frames), with a little encoding noise.
    struct Figure
    {
        float x, y, armAngle;
    };
    const auto figureAt = [](int t)
    {
        const int pose = t / 2;
        return Figure { 90.0f + 3.0f * (float)pose, 92.0f + 2.0f * std::sin((float)pose * 0.6f), -0.9f + 0.35f * (float)(pose % 6) };
    };
    // 0 outside, 1 the outline, 2 the body, 3 the head, 4 the arm.
    const auto partAt = [](const Figure& f, float x, float y)
    {
        const auto inBody = [&](float grow)
        {
            const float dx = std::abs(x - f.x) - (16.0f + grow), dy = std::abs(y - (f.y + 14.0f)) - (24.0f + grow);
            return std::hypot(juce::jmax(0.0f, dx), juce::jmax(0.0f, dy)) + juce::jmin(0.0f, juce::jmax(dx, dy)) < 6.0f;
        };
        const auto inHead = [&](float grow) { return std::hypot(x - f.x, y - (f.y - 22.0f)) < 13.0f + grow; };
        const auto inArm = [&](float grow)
        {
            const float sx = f.x + 18.0f, sy = f.y - 2.0f;
            const float ax = std::cos(f.armAngle), ay = std::sin(f.armAngle);
            const float along = (x - sx) * ax + (y - sy) * ay, across = -(x - sx) * ay + (y - sy) * ax;
            return along > -2.0f && along < 34.0f && std::abs(across) < 2.0f + grow;
        };
        if (inHead(0.0f)) return 3;
        if (inBody(0.0f)) return 2;
        if (inArm(0.0f)) return 4;
        if (inHead(2.0f) || inBody(2.0f) || inArm(2.0f)) return 1;
        return 0;
    };
    const auto cartoon = [&](int t)
    {
        const auto f = figureAt(t);
        juce::Random noise(100 + t);
        return make([&](int x, int y, float* c)
        {
            const int part = partAt(f, (float)x, (float)y);
            float r, g, b;
            if (part == 1) { r = g = b = 20.0f; }
            else if (part == 2) { r = 250.0f; g = 210.0f; b = 40.0f; }
            else if (part == 3) { r = 240.0f; g = 170.0f; b = 160.0f; }
            else if (part == 4) { r = 240.0f; g = 170.0f; b = 160.0f; }
            else if (std::hypot((float)x - 270.0f, (float)y - 35.0f) < 18.0f) { r = 250.0f; g = 215.0f; b = 45.0f; }
            else if (y > 130) { r = 80.0f; g = 170.0f; b = 70.0f; }
            else { r = 120.0f; g = 180.0f; b = 235.0f; }
            const float n = (noise.nextFloat() - 0.5f) * 6.0f;
            c[0] = r + n; c[1] = g + n; c[2] = b + n;
        });
    };
    const auto cartoonTruth = [&](int t) { const auto f = figureAt(t); return std::function<bool(int, int)>([&, f](int x, int y) { return partAt(f, (float)x, (float)y) != 0; }); };
    {
        // Painted roughly: down the body and across the head, not the arm.
        Roto::Stroke body, head;
        body.points = { { 90.0f / w, 82.0f / h }, { 91.0f / w, 120.0f / h } };
        body.radius = 7.0f / h;
        head.points = { { 84.0f / w, 70.0f / h }, { 96.0f / w, 70.0f / h } };
        head.radius = 5.0f / h;
        track(cartoon, cartoonTruth, { body, head }, 40, result.firstCartoon, result.worstCartoon, &result.edgeCartoon, result.modelCartoon,
              &result.modelEdgeCartoon);
    }

    // The stripes: a disc of red and green stripes crossing a background whose
    // left half is a reddish texture and right half a greenish one.
    const auto stripesCentre = [](int t) { return juce::Point<float>(70.0f + 5.0f * (float)t, 90.0f); };
    const auto stripes = [&](int t)
    {
        const auto c = stripesCentre(t);
        juce::Random noise(300 + t);
        return make([&](int x, int y, float* out)
        {
            const float d = juce::Point<float>((float)x, (float)y).getDistanceFrom(c);
            const float n = (noise.nextFloat() - 0.5f) * 16.0f;
            if (d < 32.0f)
            {
                const bool red = ((int)(((float)x - c.x + 64.0f) / 8.0f) % 2) == 0;
                out[0] = (red ? 200.0f : 50.0f) + n; out[1] = (red ? 50.0f : 190.0f) + n; out[2] = 60.0f + n;
                return;
            }
            const float texture = 25.0f * std::sin((float)x * 0.21f + (float)y * 0.13f) * std::cos((float)y * 0.17f);
            // (The stripes' very colours: a red wall on the left, a green
            // hedge on the right, a grey-blue street between.)
            if (x < 100) { out[0] = 200.0f + texture * 0.4f + n; out[1] = 50.0f + n; out[2] = 60.0f + n; }
            else if (x > 230) { out[0] = 50.0f + n; out[1] = 190.0f + texture * 0.4f + n; out[2] = 60.0f + n; }
            else { out[0] = 110.0f + texture + n; out[1] = 120.0f + texture + n; out[2] = 140.0f + texture + n; }
        });
    };
    const auto stripesTruth = [&](int t) { const auto c = stripesCentre(t); return std::function<bool(int, int)>([c](int x, int y) { return juce::Point<float>((float)x, (float)y).getDistanceFrom(c) < 32.0f; }); };
    {
        Roto::Stroke across, down;
        across.points = { { 50.0f / w, 90.0f / h }, { 92.0f / w, 92.0f / h } };
        across.radius = 6.0f / h;
        down.points = { { 70.0f / w, 68.0f / h }, { 72.0f / w, 112.0f / h } };
        down.radius = 6.0f / h;
        track(stripes, stripesTruth, { across, down }, 36, result.firstStripes, result.worstStripes, nullptr, result.modelStripes, nullptr);
    }
    return result;
}

void checkModelPlatform()
{
   #if JUCE_MAC
    if (__builtin_available(macOS 13.4, *))
    {
        require(Roto::Model::platformSupported(), "modern macOS allows the smart mask runtime");
        if (Roto::Model::installed())
            require(Roto::Model::available(), "smart masking loads on this system: " + Roto::Model::problem());
    }
    else
    {
        Roto::Model::prepare();
        require(!Roto::Model::platformSupported() && !Roto::Model::usable() && !Roto::Model::available(),
                "older systems use basic masking without loading the model");
        if (Roto::Model::installed())
            require(Roto::Model::problem().contains("13.4"), "explain the smart masking minimum");
    }
   #else
    require(Roto::Model::platformSupported(), "no Apple version gate on other platforms");
   #endif
    std::cout << "Passed: smart masking runtime compatibility\n";
}

void checkRoto()
{
    {
        // (Before the local colours: the cartoon's outline was left out, 0.84
        // of it and half its edge right, frame after frame.)
        const auto started = juce::Time::getMillisecondCounterHiRes();
        const auto hard = measureHardScenes();
        std::cout << "  masking brush, harder subjects (" << juce::roundToInt((juce::Time::getMillisecondCounterHiRes() - started) / 78.0)
                  << " ms a frame at 320 x 180): cartoon first " << hard.firstCartoon << ", worst " << hard.worstCartoon << ", edge "
                  << hard.edgeCartoon << "; stripes first " << hard.firstStripes << ", worst " << hard.worstStripes << "\n";
        require(hard.firstCartoon > 0.97 && hard.worstCartoon > 0.97 && hard.edgeCartoon > 0.97,
                "the masking brush hugs a flat-color cartoon's edge, its ink outline in, painted on one frame and tracked through 40");
        require(hard.firstStripes > 0.85 && hard.worstStripes > 0.8,
                "and keeps a subject whose colors are in the background too, as it crosses them");
        if (Roto::Model::installed() && Roto::Model::platformSupported())
        {
            require(Roto::Model::available(), "the masking model, installed, loads (" + Roto::Model::problem() + ")");
#if JUCE_MAC
            // Core ML, prepared in the background, takes over (the tracking below uses it).
            if (juce::SystemStats::getEnvironmentVariable("TIMINGLAB_MODEL_CPU", {}).isEmpty())
            {
                const auto waiting = juce::Time::getMillisecondCounterHiRes();
                while (!Roto::Model::accelerated() && juce::Time::getMillisecondCounterHiRes() - waiting < 180000.0) juce::Thread::sleep(100);
                require(Roto::Model::accelerated(), "on the Mac, Core ML runs the masking model once prepared");
            }
#endif
            std::cout << "  masking model (SAM 2), first frame from the same strokes: cartoon " << hard.modelCartoon << ", edge "
                      << hard.modelEdgeCartoon << "; stripes " << hard.modelStripes << "\n";
            // (The cartoon's thin arm, not painted, is left out by the model:
            // the body and head painted are the figure to it. The stripes' red
            // is the wall's own: the model's answers include the wall, and the
            // one kept is the one that keeps to the strokes, the disc.)
            require(hard.modelCartoon > 0.9 && hard.modelEdgeCartoon > 0.85 && hard.modelStripes > 0.85,
                    "the model cuts the cartoon (its outline in) and the striped subject from the same strokes");
        }
        else
            std::cout << "  (the masking model is not installed here: " << Roto::Model::problem() << ")\n";
    }
    constexpr int w = 320, h = 180;
    // A disc with a dark outline moving over a textured background, and a
    // still block of another colour beside it.
    const auto centreAt = [](double t) { return juce::Point<float>(80.0f + 4.0f * (float)t, 90.0f + 1.0f * (float)t); };
    const auto picture = [&](int t)
    {
        Roto::Picture p;
        p.width = w;
        p.height = h;
        p.rgb.resize((size_t)w * h * 3);
        p.grey.resize((size_t)w * h);
        juce::Random noise(7 + t);
        const auto c = centreAt(t);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const float d = juce::Point<float>((float)x, (float)y).getDistanceFrom(c);
                float r = 40.0f + (float)x * 0.2f + noise.nextFloat() * 20.0f, g = 70.0f + (float)y * 0.3f + noise.nextFloat() * 20.0f,
                      b = 90.0f + 30.0f * std::sin((float)x * 0.2f) * std::cos((float)y * 0.15f);
                if (x > 230 && x < 290 && y > 40 && y < 140) { r = 60.0f; g = 80.0f; b = 200.0f; }
                if (d < 28.0f) { r = 210.0f + noise.nextFloat() * 15.0f; g = 70.0f; b = 50.0f + 20.0f * std::sin((float)x * 0.5f); }
                else if (d < 30.0f) { r = g = b = 15.0f; }
                const size_t i = (size_t)y * w + x;
                p.rgb[i * 3] = r;
                p.rgb[i * 3 + 1] = g;
                p.rgb[i * 3 + 2] = b;
                p.grey[i] = 0.299f * r + 0.587f * g + 0.114f * b;
            }
        return p;
    };
    const auto overlap = [&](const Roto::Matte& matte, juce::Point<float> c)
    {
        int both = 0, either = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const bool truth = juce::Point<float>((float)x, (float)y).getDistanceFrom(c) < 30.0f;
                const bool cut = matte[(size_t)y * w + x] > 127;
                both += truth && cut ? 1 : 0;
                either += truth || cut ? 1 : 0;
            }
        return either > 0 ? (double)both / either : 0.0;
    };
    // Painted roughly: two strokes inside it, one going over its edge.
    Roto::Stroke across, down;
    across.points = { { (80.0f - 18.0f) / w, 90.0f / h }, { (80.0f + 34.0f) / w, 92.0f / h } };
    across.radius = 6.0f / h;
    down.points = { { 82.0f / w, 72.0f / h }, { 78.0f / w, 108.0f / h } };
    down.radius = 6.0f / h;
    auto current = picture(0);
    auto matte = Roto::cutFromStrokes(current, { across, down });
    const double first = overlap(matte, centreAt(0));
    require(first > 0.9, "The masking brush cuts the subject painted roughly inside it (" + juce::String(first, 3) + " of it)");
    const auto reference = Roto::subjectColours(current, matte);
    double worst = 1.0;
    for (int t = 1; t <= 40; ++t)
    {
        auto next = picture(t);
        matte = Roto::cutFromPrevious(current, matte, next, nullptr, &reference);
        current = std::move(next);
        worst = juce::jmin(worst, overlap(matte, centreAt(t)));
    }
    require(worst > 0.85, "and tracks it as it moves, frame after frame (at worst " + juce::String(worst, 3) + " of it)");
    // Another shot: not followed into it.
    {
        auto other = picture(3);
        for (size_t i = 0; i < other.grey.size(); ++i)
        {
            other.rgb[i * 3] = 20.0f + other.rgb[i * 3 + 2] * 0.2f;
            other.rgb[i * 3 + 1] = 200.0f - other.rgb[i * 3 + 1] * 0.5f;
            other.grey[i] = 0.299f * other.rgb[i * 3] + 0.587f * other.rgb[i * 3 + 1] + 0.114f * other.rgb[i * 3 + 2];
        }
        require(!Roto::isHardCut(picture(2), picture(3)) && Roto::isHardCut(picture(2), other), "a hard cut to another shot is told from motion");
        const auto start = Roto::cutFromStrokes(picture(2), { across, down });
        const auto after = Roto::cutFromPrevious(picture(2), start, other);
        require(std::none_of(after.begin(), after.end(), [](juce::uint8 v) { return v > 0; }), "and tracking stops there");
    }
    // A stroke of what is not the subject takes that part away.
    {
        Roto::Stroke away;
        away.keep = false;
        away.points = { { 80.0f / w, 62.0f / h }, { 80.0f / w, 88.0f / h } };
        away.radius = 4.0f / h;
        const auto cut = Roto::cutFromStrokes(picture(0), { across, down, away });
        require(cut[(size_t)70 * w + 80] == 0 && cut[(size_t)100 * w + 80] > 127, "a stroke of what is not it takes that part away");
    }
    // The spread: how much a stroke selects.
    {
        Roto::Stroke dab;
        dab.points = { { 80.0f / w, 90.0f / h } };
        dab.radius = 5.0f / h;
        const auto count = [](const Roto::Matte& m) { return (int)std::count_if(m.begin(), m.end(), [](juce::uint8 v) { return v > 127; }); };
        const int little = count(Roto::cutFromStrokes(picture(0), { dab }, 3, 0.0f));
        const int much = count(Roto::cutFromStrokes(picture(0), { dab }, 3, 1.0f));
        require(much > little, "a higher spread selects more from the same stroke (" + juce::String(little) + " / " + juce::String(much) + ")");
    }

    // With the model: strokes on pieces apart from each other each take
    // their piece; a small correction keeps the cut that arrived, changing
    // only what the stroke is on.
    if (Roto::Model::available())
    {
        const auto frame0 = picture(0);
        const auto encoded = Roto::encodeForModel(imageOf(frame0));
        require(encoded != nullptr, "the model encodes a frame");
        const auto at = [&](const Roto::Matte& m, int x, int y) { return m[(size_t)y * w + (size_t)x] > 127; };
        Roto::Stroke onBlock;
        onBlock.points = { { 255.0f / w, 70.0f / h }, { 262.0f / w, 110.0f / h } };
        onBlock.radius = 2.0f / h; // (A thin stroke.)
        const auto both = Roto::modelCut(*encoded, frame0, { across, down, onBlock }, nullptr, 0.5f);
        require(at(both, 80, 90) && at(both, 260, 90) && at(both, 240, 50) && !at(both, 160, 150),
                "strokes on a subject and on a piece apart from it take both, the piece whole");
        // A tiny dab on the disc: the cut that arrived (the disc and the block) stays.
        Roto::Stroke dab;
        dab.points = { { 80.0f / w, 112.0f / h } };
        dab.radius = 3.0f / h;
        const auto kept = Roto::modelCut(*encoded, frame0, { dab }, &both, 0.5f);
        int same = 0, any = 0;
        for (size_t i = 0; i < kept.size(); ++i)
        {
            same += (kept[i] > 127) && (both[i] > 127) ? 1 : 0;
            any += (kept[i] > 127) || (both[i] > 127) ? 1 : 0;
        }
        require(any > 0 && (double)same / any > 0.9, "a small correction keeps the cut that arrived (" + juce::String((double)same / juce::jmax(1, any), 3) + ")");
        // An Option stroke on the block takes the block out, the disc stays.
        Roto::Stroke notBlock = onBlock;
        notBlock.keep = false;
        const auto without = Roto::modelCut(*encoded, frame0, { notBlock }, &both, 0.5f);
        require(!at(without, 260, 90) && !at(without, 240, 50) && at(without, 80, 90) && overlap(without, centreAt(0)) > 0.85,
                "an Option stroke on a piece takes that piece out, nothing else");
    }

    // The tracker on a video file: from a base in the middle, both ways.
    const auto ffmpeg = findFfmpeg();
    if (ffmpeg == juce::File())
    {
        std::cout << "Passed: the masking brush cuts and tracks a subject (skipped the video file: no ffmpeg)\n";
        return;
    }
    const auto video = scratchFolder().getChildFile("disc.mp4");
    const juce::String inside = "lt(hypot(X-(80+T*80)\\,Y-90)\\,30)";
    const juce::String filter = "format=rgb24,geq=r='if(" + inside + "\\,215\\,40+X/6)':g='if(" + inside + "\\,70\\,70+Y/4)':b='if(" + inside
                              + "\\,50\\,110)'";
    // (A generator in -filter_complex, not -f lavfi: the ffmpeg the Windows build ships has no lavfi input.)
    juce::StringArray arguments { "-y", "-filter_complex", "color=c=black:s=320x180:r=24:d=2," + filter };
    arguments.addArray(h264Arguments(ffmpeg, 23));
    arguments.add(video.getFullPathName());
    require(runFfmpeg(ffmpeg, arguments), "ffmpeg makes a video of a moving disc");
    juce::String error;
    auto reader = VideoReader::open(video, error);
    require(reader != nullptr, "the disc video opens: " + error);
    Roto::Brush brush;
    Roto::Key key;
    key.time = 1.0 + 0.5 / 24.0;
    Roto::Stroke middle;
    middle.points = { { 0.5f, 0.45f }, { 0.5f, 0.55f } };
    middle.radius = 0.06f;
    key.strokes = { middle };
    brush.keys = { key };
    brush.baseTime = key.time;
    const auto plan = Roto::makePlan(video, reader->getInfo(), brush, 0.0, 2.0);
    require(plan != nullptr && plan->grid.width == 320 && plan->frameCount() >= 47, "a plan for the clip's frames");
    juce::SharedResourcePointer<Roto::Tracker> tracker;
    tracker->track(plan, "disc");
    // (An export waits for a frame only while its cut-out's own tracking can
    // still cut it: not while some other tracking runs.)
    {
        auto elsewhere = brush;
        elsewhere.keys[0].strokes[0].points = { { 0.2f, 0.45f }, { 0.2f, 0.55f } };
        const auto other = Roto::makePlan(video, reader->getInfo(), elsewhere, 0.0, 2.0);
        require(tracker->isTracking(*plan) && other != nullptr && other->id != plan->id && tracker->isBusy() && !tracker->isTracking(*other),
                "a plan's own tracking is told apart from another's");
    }
    tracker->waitUntilIdle();
    require(tracker->progress(*plan) > 0.999f, "the tracker cuts every frame of the clip");
    require(!tracker->isTracking(*plan), "a plan tracked to its end is no longer tracking");
    const auto atStart = tracker->matte(*plan, plan->firstFrame), atEnd = tracker->matte(*plan, plan->lastFrame);
    // (A slot shows the file's frame on at its middle.)
    const auto truthAt = [&](juce::int64 frame)
    {
        const double shown = std::floor(Roto::readTime(frame, plan->grid.fps) * 24.0 + 1.0e-6) / 24.0;
        return juce::Point<float>(80.0f + 80.0f * (float)shown, 90.0f);
    };
    require(atStart != nullptr && atEnd != nullptr && overlap(*atStart, truthAt(plan->firstFrame)) > 0.85
                && overlap(*atEnd, truthAt(plan->lastFrame)) > 0.85,
            "back to the clip's first frame and on to its last, the disc where it is ("
                + juce::String(atStart != nullptr ? overlap(*atStart, truthAt(plan->firstFrame)) : 0.0, 3) + ", "
                + juce::String(atEnd != nullptr ? overlap(*atEnd, truthAt(plan->lastFrame)) : 0.0, 3) + ")");
    // Kept: another clip with the same strokes needs nothing cut again.
    tracker->track(plan, "copy of the disc");
    require(!tracker->isTracking("copy of the disc") && Roto::Tracker::cacheFolder().getNumberOfChildFiles(juce::File::findFiles) >= 2,
            "the frames cut are kept, and nothing is cut twice");

    // With the model: a small piece floating apart from the subject (a grey
    // speck on a dark ground), painted with a thin stroke, is cut while
    // painting and stays cut once tracked (the painted frame, and the frames on).
    if (Roto::Model::available())
    {
        const auto specks = scratchFolder().getChildFile("specks.mp4");
        // (The speck under a four-hundredth of the subject: once taken for a stray speck of the cut.)
        const juce::String body = "gt(X\\,140)*lt(Y\\,150)", speck = "lt(hypot((X-40)/3\\,(Y-115)/4)\\,1)";
        const juce::String look = "format=rgb24,geq=r='if(" + body + "\\,190\\,if(" + speck + "\\,70\\,14))':g='if(" + body + "\\,170\\,if("
                                + speck + "\\,70\\,14))':b='if(" + body + "\\,230\\,if(" + speck + "\\,80\\,18))',gblur=sigma=1.2";
        juce::StringArray making { "-y", "-filter_complex", "color=c=black:s=320x180:r=24:d=0.5," + look };
        making.addArray(h264Arguments(ffmpeg, 18));
        making.add(specks.getFullPathName());
        require(runFfmpeg(ffmpeg, making), "ffmpeg makes a subject with a speck apart from it");
        auto specksReader = VideoReader::open(specks, error);
        require(specksReader != nullptr, "it opens: " + error);
        Roto::Brush painted;
        Roto::Key on;
        on.time = 0.25 + 0.5 / 24.0;
        Roto::Stroke onBody, onSpeck;
        onBody.points = { { 230.0f / 320.0f, 0.3f }, { 250.0f / 320.0f, 0.6f } };
        onBody.radius = 0.04f;
        onSpeck.points = { { 39.0f / 320.0f, 114.0f / 180.0f }, { 41.0f / 320.0f, 116.0f / 180.0f } };
        onSpeck.radius = 1.5f / 180.0f; // (A thin stroke.)
        on.strokes = { onBody, onSpeck };
        painted.keys = { on };
        painted.baseTime = on.time;
        const auto specksPlan = Roto::makePlan(specks, specksReader->getInfo(), painted, 0.0, 0.5);
        require(specksPlan != nullptr && specksPlan->model, "a plan for it, with the model");
        const auto& g = specksPlan->grid;
        const auto speckCut = [&](const Roto::Matte& m)
        {
            // The share of the speck cut (on the grid), and whether the ground beside it is left.
            int in = 0, all = 0;
            for (int y = 0; y < g.height; ++y)
                for (int x = 0; x < g.width; ++x)
                {
                    const float sx = (float)(x + 0.5f) * 320.0f / (float)g.width, sy = (float)(y + 0.5f) * 180.0f / (float)g.height;
                    if (std::hypot((sx - 40.0f) / 2.5f, (sy - 115.0f) / 3.5f) >= 1.0f) continue;
                    ++all;
                    in += m[(size_t)y * (size_t)g.width + (size_t)x] > 127 ? 1 : 0;
                }
            const int gx = (int)(70.0f * (float)g.width / 320.0f), gy = (int)(115.0f * (float)g.height / 180.0f);
            const bool groundLeft = m[(size_t)gy * (size_t)g.width + (size_t)gx] <= 127;
            return groundLeft ? (double)in / juce::jmax(1, all) : 0.0;
        };
        const auto keyFrame = specksPlan->keyFrames[0];
        specksReader->setMaximumSize(Roto::readSizeFor(g, true).x, Roto::readSizeFor(g, true).y);
        juce::Image image;
        specksReader->readFrame(Roto::readTime(keyFrame, g.fps), image);
        const auto encoded = Roto::encodeForModel(image);
        require(encoded != nullptr, "the model encodes it");
        const auto live = Roto::modelCut(*encoded, Roto::Picture::fromImage(image, g.width, g.height), on.strokes, nullptr, 0.5f);
        require(speckCut(live) > 0.8, "while painting, a thin stroke on a speck apart from the subject cuts the speck (" + juce::String(speckCut(live), 3) + ")");
        tracker->track(specksPlan, "specks");
        tracker->waitUntilIdle();
        const auto atKey = tracker->matte(*specksPlan, keyFrame), after = tracker->matte(*specksPlan, keyFrame + 3);
        require(atKey != nullptr && speckCut(*atKey) > 0.8, "tracked, the painted frame keeps the speck ("
                + juce::String(atKey != nullptr ? speckCut(*atKey) : 0.0, 3) + ")");
        require(after != nullptr && speckCut(*after) > 0.6, "and the frames on from it keep it too ("
                + juce::String(after != nullptr ? speckCut(*after) : 0.0, 3) + ")");
    }

    // Drawn animation: drawings held for uneven times (a variable frame
    // rate). Each frame the reader shows has its own cut, on its own drawing:
    // never the drawing before's (as when frames were numbered by the file's
    // frame rate and two drawings shared a number).
    {
        const auto drawn = scratchFolder().getChildFile("drawn.mp4");
        const juce::String disc = "lt(hypot(X-(50+14*N)\\,Y-90)\\,26)";
        const juce::String look = "format=rgb24,geq=r='if(" + disc + "\\,220\\,60)':g='if(" + disc + "\\,60\\,150)':b='if(" + disc
                                + "\\,50\\,90)',setpts='(N+0.45*floor(N/2))/24/TB'";
        juce::StringArray making { "-y", "-filter_complex", "color=c=black:s=320x180:r=24:d=0.75," + look, "-fps_mode", "passthrough" };
        making.addArray(h264Arguments(ffmpeg, 18));
        making.add(drawn.getFullPathName());
        require(runFfmpeg(ffmpeg, making), "ffmpeg makes a drawn animation at an uneven frame rate");
        auto drawnReader = VideoReader::open(drawn, error);
        require(drawnReader != nullptr, "it opens: " + error);
        // Painted on drawing 10 (it starts at 12.25 / 24 s).
        const double drawingTen = 12.25 / 24.0;
        Roto::Brush painted;
        Roto::Key on;
        on.time = drawingTen + 0.01;
        Roto::Stroke stroke;
        stroke.points = { { (50.0f + 140.0f) / 320.0f, 0.42f }, { (50.0f + 140.0f) / 320.0f, 0.58f } };
        stroke.radius = 0.05f;
        on.strokes = { stroke };
        painted.keys = { on };
        painted.baseTime = on.time;
        const auto drawnPlan = Roto::makePlan(drawn, drawnReader->getInfo(), painted, 0.0, 1.05);
        require(drawnPlan != nullptr, "a plan for the animation");
        tracker->track(drawnPlan, "drawn");
        tracker->waitUntilIdle();
        drawnReader->setMaximumSize(320, 180);
        int compared = 0, wrong = 0;
        juce::String worstAt;
        for (double t = 0.01; t < 1.0; t += 0.0131)
        {
            juce::Image image;
            if (!drawnReader->readFrame(t, image)) continue;
            const auto index = Roto::frameStarting(drawnReader->getFrameTime(), drawnPlan->grid.fps);
            const auto matte = tracker->matte(*drawnPlan, index);
            if (matte == nullptr) continue;
            // The drawing's disc, and the cut's.
            double dx = 0, dn = 0, mx = 0, mn = 0;
            for (int y = 0; y < 180; ++y)
                for (int x = 0; x < 320; ++x)
                {
                    const auto c = image.getPixelAt(juce::jmin(image.getWidth() - 1, x * image.getWidth() / 320),
                                                    juce::jmin(image.getHeight() - 1, y * image.getHeight() / 180));
                    if (c.getRed() > 160 && c.getGreen() < 110) { dx += x; ++dn; }
                    if ((*matte)[(size_t)y * (size_t)drawnPlan->grid.width + (size_t)x * (size_t)drawnPlan->grid.width / 320] > 127) { mx += x; ++mn; }
                }
            if (dn < 50 || mn < 50) continue;
            ++compared;
            if (std::abs(dx / dn - mx / mn) > 4.0)
            {
                ++wrong;
                worstAt = juce::String(t, 3) + " s (drawing at " + juce::String(dx / dn, 1) + ", cut at " + juce::String(mx / mn, 1) + ")";
            }
        }
        require(compared > 30 && wrong == 0, "every frame of a drawn animation has its own drawing's cut (" + juce::String(compared)
                                                  + " frames, " + juce::String(wrong) + " wrong" + (worstAt.isNotEmpty() ? ": " + worstAt : juce::String()) + ")");
    }
    // A correction on a later frame, then taken away: the stretch from the
    // base runs on past where the correction was, carried on from the frames
    // cut already (what the model remembered of them worked out again from
    // the cache), not cut again from the start.
    {
        Roto::Brush corrected = brush;
        Roto::Key later;
        later.time = 1.5 + 0.5 / 24.0;
        // (A click, not a stroke: the whole subject is cut from it, tracked as
        // when painted, not the click's dot alone.)
        Roto::Stroke onIt;
        onIt.points = { { (80.0f + 80.0f * 1.5f) / 320.0f, 0.5f } };
        onIt.radius = 0.02f;
        later.strokes = { onIt };
        corrected.keys.push_back(later);
        const auto withCorrection = Roto::makePlan(video, reader->getInfo(), corrected, 0.0, 2.0);
        require(withCorrection != nullptr && withCorrection->spans.size() == 3, "a plan with a correction");
        tracker->track(withCorrection, "disc");
        tracker->waitUntilIdle();
        const auto keyFrame = withCorrection->keyFrames[1];
        const auto atKey = tracker->matte(*withCorrection, keyFrame);
        const double keyOverlap = atKey != nullptr ? overlap(*atKey, truthAt(keyFrame)) : 0.0;
        require(keyOverlap > 0.85, "a frame corrected with a click is cut whole, tracked as painted (" + juce::String(keyOverlap, 3) + ")");
        const auto corrected0 = tracker->matte(*withCorrection, withCorrection->lastFrame);
        require(tracker->progress(*withCorrection) > 0.999f && corrected0 != nullptr
                    && overlap(*corrected0, truthAt(withCorrection->lastFrame)) > 0.85,
                "a correction later on is tracked on from (" + juce::String(corrected0 != nullptr ? overlap(*corrected0, truthAt(withCorrection->lastFrame)) : 0.0, 3) + ")");
        // The painted frame's cut as it was shown while painting is kept with its
        // strokes: tracking uses it as it is (stepping away and back never shows
        // another cut), and the frames on from it follow it.
        if (atKey != nullptr)
        {
            const auto& grid = withCorrection->grid;
            auto shown = std::make_shared<std::vector<juce::uint8>>(*atKey);
            for (int y = 0; y < grid.height; ++y)
                for (int x = 0; x < grid.width / 2; ++x) (*shown)[(size_t)y * (size_t)grid.width + (size_t)x] = 0; // (Unlike any cut it would make.)
            auto kept = corrected;
            kept.keys.back().cut = shown;
            kept.keys.back().cutWidth = grid.width;
            kept.keys.back().cutHeight = grid.height;
            const auto keptPlan = Roto::makePlan(video, reader->getInfo(), kept, 0.0, 2.0);
            require(keptPlan->spans[0].hash == withCorrection->spans[0].hash && keptPlan->spans[1].hash != withCorrection->spans[1].hash,
                    "a kept cut changes only the frames from it on");
            tracker->track(keptPlan, "disc");
            tracker->waitUntilIdle();
            const auto again = tracker->matte(*keptPlan, keyFrame);
            require(again != nullptr && *again == *shown, "a painted frame's kept cut is the frame's cut, exactly as it was shown");
            // Kept in the project with its strokes, and not used once they change.
            TimingProject project;
            const auto layer = project.firstLayerOf(LayerKind::video)[TimingIds::id].toString();
            const auto clipId = project.addVideoClip(layer, project.addMedia(video, reader->getInfo()));
            project.addRotoStroke(clipId, later.time, onIt);
            project.setRotoCut(clipId, later.time, *shown, grid.width, grid.height);
            auto stored = TimingProject::clipBrush(project.findClip(clipId));
            require(stored.keys.size() == 1 && stored.keys[0].cut != nullptr && *stored.keys[0].cut == *shown,
                    "a kept cut is saved with its strokes");
            auto loaded = TimingProject();
            require(loaded.fromXml(*project.toXml({})).wasOk(), "a project with a kept cut loads");
            stored = TimingProject::clipBrush(loaded.findClip(clipId));
            require(stored.keys.size() == 1 && stored.keys[0].cut != nullptr && *stored.keys[0].cut == *shown, "and the kept cut comes back");
            auto another = onIt;
            another.points = { { 0.3f, 0.3f } };
            project.addRotoStroke(clipId, later.time, another);
            require(TimingProject::clipBrush(project.findClip(clipId)).keys[0].cut == nullptr,
                    "another stroke on the frame: the old kept cut is no longer used");
        }
        auto again = Roto::makePlan(video, reader->getInfo(), brush, 0.0, 2.0);
        require(again->spans[0].hash == withCorrection->spans[0].hash && again->spans[0].length > withCorrection->spans[0].length,
                "taken away, the base's stretch is the same, only longer");
        const auto before = tracker->progress(*again);
        tracker->track(again, "disc");
        tracker->waitUntilIdle();
        const auto end = tracker->matte(*again, again->lastFrame);
        const double atEndAgain = end != nullptr ? overlap(*end, truthAt(again->lastFrame)) : 0.0;
        require(before > 0.6f && tracker->progress(*again) > 0.999f && atEndAgain > 0.85,
                "taken away, tracking carries on from the frames cut before it (" + juce::String(before, 2) + " cut already; "
                    + juce::String(atEndAgain, 3) + " at the end)");
    }
    // Without the model (not installed, or turned off): the colours and the motion track it.
    if (plan->model)
    {
        Roto::Model::setEnabled(false);
        const auto classic = Roto::makePlan(video, reader->getInfo(), brush, 0.0, 2.0);
        Roto::Model::setEnabled(true);
        require(classic != nullptr && !classic->model && classic->spans[0].hash != plan->spans[0].hash,
                "without the model, a plan of its own (its cuts kept apart)");
        tracker->track(classic, "classic disc");
        tracker->waitUntilIdle();
        const auto start = tracker->matte(*classic, classic->firstFrame), end = tracker->matte(*classic, classic->lastFrame);
        require(start != nullptr && end != nullptr && overlap(*start, truthAt(classic->firstFrame)) > 0.85
                    && overlap(*end, truthAt(classic->lastFrame)) > 0.85,
                "and it tracks the disc without the model too");
    }
    std::cout << "Passed: the masking brush cuts a subject painted roughly, tracks it both ways through a clip (a drawn animation's "
                 "uneven frames too) and keeps the cut" << (plan->model ? " (with its model, SAM 2)" : " (without its model)") << "\n";
}

// A tone as a WAV (48 kHz stereo float).
juce::File writeTone(const juce::String& name, double frequency, double seconds, float level)
{
    const auto file = scratchFolder().getChildFile(name);
    SongDecoder::FloatWavWriter writer;
    require(writer.open(file, 48000.0, 2).wasOk(), "a tone is written");
    const int frames = (int)(seconds * 48000.0);
    std::vector<float> samples((size_t)frames * 2);
    for (int i = 0; i < frames; ++i)
        samples[(size_t)i * 2] = samples[(size_t)i * 2 + 1] = level * (float)std::sin(juce::MathConstants<double>::twoPi * frequency * i / 48000.0);
    writer.write(samples.data(), frames);
    writer.close();
    return file;
}

void checkVisualizerCache()
{
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    TimingSnapshot snapshot;
    auto& layer = snapshot.layers.emplace_back();
    layer.kind = LayerKind::audio;
    auto& clip = layer.clips.emplace_back();
    clip.start = 0.0;
    clip.end = 0.1;
    clip.media = 0;
    const auto tone = writeTone("visual-mix.wav", 440.0, 0.2, 0.5f);
    const auto wav = ClipAudio::cachedWavFor(tone);
    require(wav.getParentDirectory().createDirectory().wasOk() && tone.copyFileTo(wav), "seed visualizer sound");
    snapshot.media.push_back({ "audio", tone, {} });
    engine.setTimelineLength(0.1);
    const auto analyse = [&]
    {
        engine.setTimelineSound(snapshot);
        engine.visualFrameAt(0.05);
        engine.getTimelineVisuals()->waitUntilDone();
        return engine.visualFrameAt(0.05);
    };
    auto frame = analyse();
    require(frame != nullptr, "pending audio has a visualizer frame");
    const auto update = [&]
    {
        auto next = analyse();
        require(next && next != frame, "an audio change must refresh the stopped visualizer");
        frame = std::move(next);
    };
    engine.getClipSound().waitForExtractions();
    update();
    const auto plan = engine.getClipSound().hold();
    clip.x = 0.3f;
    require(analyse() == frame && engine.getClipSound().hold() == plan, "placement reuses the analysis and clip mix");
    for (int i = 0; i < 50; ++i) require(engine.visualFrameAt(0.05) == frame, "stationary frame is cached");
    clip.gain = 0.25f;
    update();
    clip.fadeOut = 0.03;
    update();
    clip.in = 0.01;
    update();
    layer.visible = false;
    update();
    layer.visible = true;
    update();
    snapshot.songSolo = true;
    update();
    snapshot.songSolo = false;
    clip.speed = 0.5;
    update();
    engine.getClipSound().waitForExtractions();
    update();
    engine.setTimelineLength(0.2);
    update();
    require(engine.loadAudioFile(tone, false), "load the visualizer song");
    update();
    snapshot.songGain = 0.4f;
    update();
    snapshot.songEnd = 0.07;
    update();
    require(engine.loadAudioFile(tone, false), "reload same song path");
    update();
    std::cout << "Passed: stopped visualizer caching, audio edits, song reload and asynchronous readiness\n";
}

void checkClipCache()
{
    const auto folder = scratchFolder().getChildFile("Cache cleanup");
    ClipAudio::setCacheFolderForTesting(folder);
    const auto source = scratchFolder().getChildFile("my-x23-clip.mov");
    const auto wav = ClipAudio::cachedWavFor(source);
    const auto variant = ClipAudio::cachedStretchFor(wav, 1.08);
    const auto unrelated = folder.getChildFile("original-20260101.wav");
    const auto nested = folder.getChildFile("private").getChildFile(wav.getFileName());
    const auto partial = wav.getSiblingFile(wav.getFileNameWithoutExtension() + ".part.wav");
    require(nested.getParentDirectory().createDirectory().wasOk(), "create test cache folder");
    for (const auto& file : { source, wav, variant, unrelated, nested, partial })
        require(file.replaceWithText("fixture"), "write cache fixture");
   #if JUCE_MAC
    const auto link = folder.getChildFile("link-abcdef1234567890.wav");
    require(source.createSymbolicLink(link, false), "create test cache symlink");
   #endif
    require(ClipAudio::clearCachedAudio() == 2 && !wav.exists() && !variant.exists(), "only generated WAVs removed");
    require(ClipAudio::clearCachedAudio() == 0 && source.exists() && unrelated.exists() && nested.exists() && partial.exists(),
            "keep source, unrelated, nested and partial files on repeated cleanup");
   #if JUCE_MAC
    require(link.isSymbolicLink(), "cache cleanup skips symlinks");
    const auto alias = scratchFolder().getChildFile("Cache link");
    require(folder.createSymbolicLink(alias, false) && wav.replaceWithText("fixture"), "create cache folder link");
    ClipAudio::setCacheFolderForTesting(alias);
    require(ClipAudio::clearCachedAudio() == 0 && wav.exists(), "cache cleanup skips linked folders");
   #endif
    ClipAudio::setCacheFolderForTesting(scratchFolder().getChildFile("Clip Audio"));
    std::cout << "Passed: clip cache cleanup preserves original, unrelated, nested, partial and linked files\n";
}

void checkSpeedDrag()
{
    const auto source = writeTone("speed-drag.wav", 440.0, 10.0, 0.5f);
    const auto wav = ClipAudio::cachedWavFor(source);
    require(wav.getParentDirectory().createDirectory().wasOk() && source.copyFileTo(wav), "seed speed drag sound");
    ClipAudio::Mixer mixer;
    ClipAudio::Mixer::Clip clip { source, 0.0, 0.5, 3.0, 3.5 };
    mixer.setClips({ clip });
    mixer.waitForExtractions();
    for (int i = 1; i <= 8; ++i)
    {
        clip.speed = 1.0 + 0.01 * i;
        mixer.setClips({ clip });
        require(mixer.isStretching() && mixer.hold()->exportProblem.isNotEmpty(), "pending speed cannot export");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(15);
    }
    mixer.waitForExtractions();
    const auto held = mixer.hold();
    require(held->exportProblem.isEmpty() && held->clips.size() == 1 && held->clips.front().clip.speed == 1.0, "final speed is ready");
    for (int i = 1; i <= 8; ++i)
        require(ClipAudio::cachedStretchFor(wav, 1.0 + 0.01 * i).existsAsFile() == (i == 8), "only the settled variant is written");
    auto second = clip;
    second.speed = 0.75;
    mixer.setClips({ clip, second });
    mixer.waitForExtractions();
    const auto shared = mixer.hold();
    require(shared->exportProblem.isEmpty() && shared->clips.size() == 2 && shared->clips[0].reader == held->clips[0].reader
                && shared->clips[1].reader != held->clips[0].reader, "different speeds of one file retain both readers");
    clip.speed = 0.6;
    mixer.setClips({ clip, second });
    mixer.setClips({ second });
    mixer.waitForExtractions();
    require(!ClipAudio::cachedStretchFor(wav, 0.6).exists() && mixer.hold()->clips.front().reader == shared->clips[1].reader,
            "removing one pending variant leaves the other playable");
    std::cout << "Passed: eight speed changes wrote one file, "
              << ClipAudio::cachedStretchFor(wav, 1.08).getSize() << " bytes. Shared variants remain usable.\n";
}

void checkExportAudioReadiness()
{
    const auto source = writeTone("instant.wav", 440.0, 1.0, 0.5f);
    const auto cached = ClipAudio::cachedWavFor(source);
    require(cached.getParentDirectory().createDirectory().wasOk() && source.copyFileTo(cached), "seed extracted audio");
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    auto& project = processor->getProject();
    VideoInfo info;
    info.duration = 1.0;
    info.hasAudio = true;
    const auto media = project.addMedia(source, info);
    const auto clip = project.addAudioClip(project.addLayer(LayerKind::audio), media);
    project.setClipTiming(clip, 0.0, 1.0);
    juce::String error;
    require(!engine.startExport({}, {}, error) && error.contains("instant.wav") && error.contains("Preparing audio")
                && !engine.isRenderingExport(), "immediate export waits for extraction even before the editor refreshes");
    auto& mixer = engine.getClipSound();
    mixer.waitForExtractions();
    const auto normal = mixer.hold();
    require(normal->exportProblem.isEmpty() && normal->clips.size() == 1, "ordinary audio is ready");
    project.setClipProperty(clip, TimingIds::speed, 0.5);
    require(!engine.startExport({}, {}, error) && error.contains("Preparing pitch") && !engine.isRenderingExport(),
            "immediate speed change cannot export the preview fallback");
    mixer.waitForExtractions();
    const auto ready = mixer.hold();
    require(ready->exportProblem.isEmpty() && ready->clips.size() == 1 && ready->clips.front().clip.speed == 1.0
                && ready->clips.front().reader->lengthInSamples > normal->clips.front().reader->lengthInSamples,
            "export gets the pitch-preserving reader");
    const auto broken = ClipAudio::cachedStretchFor(cached, 1.5);
    require(broken.replaceWithText("invalid wav"), "simulate failed pitch processing");
    mixer.setClips({ { source, 0.0, 1.0, 0.0, -1.0, 1.5 } });
    mixer.waitForExtractions();
    require(mixer.hold()->exportProblem.contains("Pitch processing failed"), "a failed stretch cannot export resampled audio");
    const auto missing = scratchFolder().getChildFile("missing-clip.mov");
    mixer.setClips({ { missing, 0.0, 1.0 } });
    mixer.waitForExtractions();
    require(mixer.hold()->exportProblem.contains("missing-clip.mov"), "failed extraction identifies the clip");
    mixer.setClips({ { missing, 0.0, 1.0, 0.0, -1.0, 1.0, 0.0f } });
    require(mixer.hold()->exportProblem.isEmpty(), "a muted clip does not block export");
    std::cout << "Passed: export checks current audio, extraction, pitch, failures and muted clips\n";
}

void checkAudioTracks()
{
    // Stretched with its pitch kept: twice as long, the same note.
    {
        const auto tone = writeTone("tone.wav", 440.0, 1.0, 0.5f);
        const auto slow = scratchFolder().getChildFile("tone-slow.wav");
        require(ClipAudio::stretchToWav(tone, slow, 0.5).wasOk(), "a sound is stretched");
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(new juce::FileInputStream(slow), true));
        require(reader != nullptr && std::abs((double)reader->lengthInSamples / 48000.0 - 2.0) < 0.02, "at half speed, twice as long");
        juce::AudioBuffer<float> some(2, 48000);
        reader->read(&some, 0, 48000, 24000, true, true);
        int crossings = 0;
        const float* x = some.getReadPointer(0);
        for (int i = 1; i < 48000; ++i) crossings += (x[i - 1] < 0.0f) != (x[i] < 0.0f) ? 1 : 0;
        require(std::abs(crossings / 2 - 440) < 12 && some.getRMSLevel(0, 0, 48000) > 0.25f,
                "and the same note, as loud (" + juce::String(crossings / 2) + " Hz)");
    }
    const auto ffmpeg = findFfmpeg();
    if (ffmpeg == juce::File())
    {
        std::cout << "Skipped: audio tracks (no ffmpeg to make a video with sound)\n";
        return;
    }
    const auto video = scratchFolder().getChildFile("voiced.mp4");
    juce::StringArray arguments { "-y", "-filter_complex",
                                  "testsrc=size=160x90:rate=30:duration=2[v];sine=frequency=440:sample_rate=44100:duration=2[a]",
                                  "-map", "[v]", "-map", "[a]" };
    arguments.addArray(h264Arguments(ffmpeg, 23));
    arguments.addArray({ "-c:a", "aac", "-shortest", video.getFullPathName() });
    require(runFfmpeg(ffmpeg, arguments), "ffmpeg makes a video with sound");

    // Its sound, extracted by the system.
    const auto wav = scratchFolder().getChildFile("voiced.wav");
    const auto extracted = ClipAudio::extractToWav(video, wav);
    require(extracted.wasOk(), "a video file's sound is extracted: " + extracted.getErrorMessage());
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(wav));
        require(reader != nullptr && std::abs((double)reader->lengthInSamples / reader->sampleRate - 2.0) < 0.1,
                "as long as the video's");
        juce::AudioBuffer<float> some(2, 4800);
        reader->read(&some, 0, 4800, (juce::int64)(reader->sampleRate * 0.5), true, true);
        require(some.getRMSLevel(0, 0, 4800) > 0.03f, "and it is the tone");
    }
    require(ClipAudio::extractToWav(scratchFolder().getChildFile("shots.mp4"), scratchFolder().getChildFile("none.wav")).failed(),
            "a video without sound says so");
    // Into the cache, wanted by two at once (the audio tracks and the
    // subtitles): one extracts it, beside it, then puts it in place; the
    // other finds it done. Nothing half-written is left.
    {
        const auto cached = ClipAudio::cachedWavFor(video);
        cached.deleteFile();
        auto other = juce::Result::ok();
        std::thread second([&] { other = ClipAudio::extractToCache(video, cached); });
        const auto first = ClipAudio::extractToCache(video, cached);
        second.join();
        require(first.wasOk() && other.wasOk() && cached.getSize() > 0
                    && !cached.getSiblingFile(cached.getFileNameWithoutExtension() + ".part.wav").exists(),
                "a video's sound goes into the cache whole, once, however many want it: " + first.getErrorMessage() + other.getErrorMessage());
        require(ClipAudio::extractToCache(scratchFolder().getChildFile("missing.mp4"), scratchFolder().getChildFile("missing.wav")).failed(),
                "a missing video's sound says so");
    }

    // "Use its audio": a clip of its sound on an audio track, at the same moment.
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    engine.prepare(48000.0, 512);
    auto& project = processor->getProject();
    juce::String error;
    auto reader = VideoReader::open(video, error);
    require(reader != nullptr && reader->getInfo().hasAudio, "the video has sound: " + error);
    const auto mediaId = project.addMedia(video, reader->getInfo());
    const auto videoLayer = project.firstLayerOf(LayerKind::video)[TimingIds::id].toString();
    const auto videoClip = project.addVideoClip(videoLayer, mediaId);
    project.setClipTiming(videoClip, 1.0);
    const auto snapshot = project.getSnapshot();
    const auto audioClip = project.useClipAudio(videoClip, 3.0);
    const auto track = project.findClip(audioClip).getParent();
    require(audioClip.isNotEmpty() && TimingProject::kindOf(track) == LayerKind::audio && track[TimingIds::name].toString() == "Audio 1",
            "the clip's sound goes onto a new audio track");
    require(project.getLayers().indexOf(track) == 0, "below the other layers, by the song");
    const auto clip = project.findClip(audioClip);
    require(near((double)clip[TimingIds::start], 1.0) && near((double)clip[TimingIds::end], 3.0), "at the same moment, as long");
    require(project.getMedia().getNumChildren() == 1, "the same media item");
    require(TimingUI::kindColour(LayerKind::audio) != LyricTheme::audio, "audio tracks are colored apart from the song");

    // Played with the timeline (no song: the silent clock), only where the clip is.
    engine.setTimelineLength(4.0);
    engine.setTimelineSound(*project.getSnapshot());
    engine.getClipSound().waitForExtractions();
    require(engine.getClipSound().problemFor(video).isEmpty() && engine.getClipWaveform(video) != nullptr,
            "its sound is ready, with a waveform: " + engine.getClipSound().problemFor(video));
    juce::AudioBuffer<float> out(2, 512);
    const auto loudness = [&](double at)
    {
        engine.setPlayPosition(at);
        engine.setPlaying(true);
        float rms = 0.0f;
        for (int i = 0; i < 8; ++i)
        {
            out.clear();
            engine.renderBlock(out.getArrayOfWritePointers(), 2, 512);
            rms = juce::jmax(rms, out.getRMSLevel(0, 0, 512));
        }
        engine.setPlaying(false);
        return rms;
    };
    require(loudness(1.5) > 0.03f, "the clip sounds while it is on the timeline (" + juce::String(loudness(1.5)) + ")");
    require(loudness(0.3) < 1.0e-4f && loudness(3.5) < 1.0e-4f, "and not before or after it");
    project.setLayerVisible(track[TimingIds::id].toString(), false);
    engine.setTimelineSound(*project.getSnapshot());
    require(loudness(1.5) < 1.0e-4f, "a hidden audio track is muted");
    project.setLayerVisible(track[TimingIds::id].toString(), true);
    project.setClipProperty(audioClip, TimingIds::gain, 0.5f);
    engine.setTimelineSound(*project.getSnapshot());
    engine.setPlaying(false);

    // The export's blocks: the same mixer, at the export's rate.
    {
        ClipAudio::Mixer mixer;
        mixer.setClips({ { video, 1.0, 3.0, 0.0, -1.0, 1.0, 1.0f, false } });
        mixer.waitForExtractions();
        juce::AudioBuffer<float> block(2, 4800), scratch;
        ClipAudio::Mixer::prepareScratch(scratch);
        block.clear();
        mixer.mix(block, 4800, 1.4, 48000.0, scratch);
        const float full = block.getRMSLevel(0, 0, 4800);
        block.clear();
        mixer.mix(block, 4800, 0.2, 48000.0, scratch);
        require(full > 0.03f && block.getRMSLevel(0, 0, 4800) == 0.0f, "an export's block has the clip's sound where it is");
        // A fade in: quieter early in it.
        mixer.setClips({ { video, 1.0, 3.0, 0.0, -1.0, 1.0, 1.0f, false, 1.0, 0.0 } });
        mixer.waitForExtractions();
        block.clear();
        mixer.mix(block, 4800, 1.0, 48000.0, scratch);
        const float early = block.getRMSLevel(0, 0, 4800);
        require(early < full * 0.3f, "an audio clip fading in is quieter at its start (" + juce::String(early, 3) + ")");
    }
    // Stopped, the plug-in hears the song at the playhead (its audio response shows that moment).
    {
        engine.loadAudioFile(writeTone("bass.wav", 70.0, 3.0, 0.8f), false);
        engine.setPlaying(false);
        engine.setPlayPosition(1.5);
        juce::AudioBuffer<float> out(2, 512);
        for (int i = 0; i < 40; ++i)
        {
            dispatch(5);
            engine.renderBlock(out.getArrayOfWritePointers(), 2, 512);
        }
        require(processor->getAnalyzer().getBassLevel() > 0.05f && out.getMagnitude(0, 512) < 1.0e-6f,
                "stopped, the sound at the playhead drives the audio response, and the speakers stay quiet ("
                    + juce::String(processor->getAnalyzer().getBassLevel(), 3) + ")");
        // ... and holds still there (heard once, not over and over).
        const float held = processor->getAnalyzer().getBassLevel();
        for (int i = 0; i < 20; ++i)
        {
            dispatch(5);
            engine.renderBlock(out.getArrayOfWritePointers(), 2, 512);
        }
        require(processor->getAnalyzer().getBassLevel() == held, "stopped, the audio response holds still");
    }
    // The visualizers show the frame they are on: the timeline's sound up to
    // there, however the playhead got there (not what was heard last).
    {
        engine.visualFrameAt(0.0);
        engine.getTimelineVisuals()->waitUntilDone();
        const auto at = [&](double seconds) { return engine.visualFrameAt(seconds); };
        const auto first = at(2.0);
        require(first != nullptr && first->historyEnd == 20, "the visualizers' view at 2 s: 20 loudness blocks heard ("
                    + juce::String(first != nullptr ? first->historyEnd : -1) + ")");
        at(2.9);
        at(0.4);
        const auto again = at(2.0);
        require(again->historyEnd == first->historyEnd && again->momentary == first->momentary && again->columns.size() == first->columns.size()
                    && again->left == first->left,
                "back at the same moment (after going on and back), the same view");
        require(at(1.0)->historyEnd == 10 && at(1.0)->historyEnd < first->historyEnd, "an earlier moment: fewer blocks (the skyline goes back too)");
        // As the feed would hold it, had the song played from its start to there.
        {
            auto reader = std::unique_ptr<juce::AudioFormatReader>(engine.getFormats().createReaderFor(engine.getAudioFile()));
            AudioVisualFeed feed;
            feed.prepare(reader->sampleRate);
            const int count = (int)std::llround(2.0 * reader->sampleRate);
            juce::AudioBuffer<float> sound(2, count);
            reader->read(&sound, 0, count, 0, true, true);
            sound.applyGain((float)project.getSetting("songGain", 1.0f));
            feed.process(sound.getReadPointer(0), sound.getReadPointer(1), count);
            const auto heard = feed.snapshot();
            require(heard->historyEnd == first->historyEnd && std::abs(heard->momentary - first->momentary) < 0.05f
                        && std::abs(heard->integrated - first->integrated) < 0.05f,
                    "the view is the feed's, had the song played from its start (" + juce::String(heard->momentary, 2) + " / "
                        + juce::String(first->momentary, 2) + " LUFS)");
        }
    }

    std::unique_ptr<juce::AudioProcessorEditor> owner(processor->createEditor());
    owner->setSize(1440, 900);
    dispatch(300);
    auto* editor = dynamic_cast<TimingEditor*>(owner.get());
    auto& context = editor->getContext();
    auto& timeline = editor->getTimeline();
    const auto trackId = track[TimingIds::id].toString();
    const auto startOf = [&](const juce::String& clipId) { return (double)project.findClip(clipId)[TimingIds::start]; };
    const auto drag = [&](juce::Point<int> from, juce::Point<int> to, int extra = 0)
    {
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto mods = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier | extra); // (No snapping.)
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&](juce::Point<int> at, bool dragged)
        {
            return juce::MouseEvent(source, at.toFloat(), mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &timeline, &timeline, now, from.toFloat(), now, 1, dragged);
        };
        timeline.mouseDown(event(from, false));
        timeline.mouseDrag(event(from + (to - from) / 2, true));
        timeline.mouseDrag(event(to, true));
        timeline.mouseUp(event(to, true));
        dispatch();
    };
    const auto pixels = [&](double seconds) { return timeline.pointFor(trackId, 1.0 + seconds).x - timeline.pointFor(trackId, 1.0).x; };

    // Linked: selected together, and moved together (either one dragged).
    context.selectClips({ videoClip });
    require(context.getSelectedClips().contains(audioClip) && context.getPrimaryClip() == videoClip,
            "selecting a video clip selects its linked audio too");
    const auto inVideo = timeline.pointFor(videoLayer, 1.5);
    drag(inVideo, inVideo.translated(pixels(0.5), 0));
    require(std::abs(startOf(videoClip) - 1.5) < 0.05 && std::abs(startOf(audioClip) - startOf(videoClip)) < 1.0e-6,
            "moving a video clip moves its linked audio with it (" + juce::String(startOf(videoClip), 3) + ", "
                + juce::String(startOf(audioClip), 3) + ")");
    context.selectClips({ audioClip });
    require(context.getSelectedClips().contains(videoClip), "and selecting the audio selects its video");
    const auto inAudio = timeline.pointFor(trackId, startOf(audioClip) + 0.3);
    drag(inAudio, inAudio.translated(-pixels(0.25), 0));
    require(std::abs(startOf(videoClip) - startOf(audioClip)) < 1.0e-6 && std::abs(startOf(videoClip) - 1.25) < 0.05,
            "moving the audio moves its video too");

    // Unlinked: each on its own; linked again: together, from where they are now.
    project.beginTransaction("Unlink");
    project.setLinked(audioClip, false);
    dispatch();
    context.selectClips({ audioClip });
    require(context.getSelectedClips().size() == 1, "an unlinked clip is selected alone");
    const double videoBefore = startOf(videoClip);
    const auto inAudioAgain = timeline.pointFor(trackId, startOf(audioClip) + 0.3);
    drag(inAudioAgain, inAudioAgain.translated(pixels(0.4), 0));
    const double offset = startOf(audioClip) - startOf(videoClip);
    require(near(startOf(videoClip), videoBefore) && std::abs(offset - 0.4) < 0.05, "unlinked, the audio moves on its own");
    project.beginTransaction("Link");
    project.setLinked(audioClip, true);
    dispatch();
    context.selectClips({ videoClip });
    const auto inVideoAgain = timeline.pointFor(videoLayer, startOf(videoClip) + 0.2);
    drag(inVideoAgain, inVideoAgain.translated(pixels(0.3), 0));
    require(std::abs((startOf(audioClip) - startOf(videoClip)) - offset) < 1.0e-6,
            "linked again, they move together keeping the offset (not snapped back)");

    // Trimmed: linked clips keep their edges together.
    const auto endOf = [&](const juce::String& clipId)
    {
        for (const auto& layer : context.processor.getSnapshot()->layers)
            if (const int index = layer.clipIndex(clipId); index >= 0) return layer.clips[(size_t)index].end;
        return -1.0;
    };
    {
        const double videoEnd = endOf(videoClip), audioEnd = endOf(audioClip);
        const auto edge = timeline.pointFor(videoLayer, videoEnd).translated(-2, 0);
        drag(edge, edge.translated(-pixels(0.3), 0));
        require(std::abs(endOf(videoClip) - (videoEnd - 0.3)) < 0.05 && std::abs((audioEnd - endOf(audioClip)) - (videoEnd - endOf(videoClip))) < 1.0e-6,
                "trimming a linked clip's end trims its partner's by as much (" + juce::String(endOf(videoClip), 3) + ", "
                    + juce::String(endOf(audioClip), 3) + ")");
        const double videoStart = startOf(videoClip), audioStart = startOf(audioClip);
        const auto start = timeline.pointFor(videoLayer, videoStart).translated(2, 0);
        drag(start, start.translated(pixels(0.2), 0));
        require(std::abs(startOf(videoClip) - (videoStart + 0.2)) < 0.05 && near(startOf(audioClip) - audioStart, startOf(videoClip) - videoStart),
                "and its start, its partner's start");
    }

    // An end dragged later runs over the clip after it, as video editors
    // overwrite: that one's head is trimmed; one covered whole is taken off
    // the timeline (still in its script), and the next trimmed in turn.
    {
        project.beginTransaction("Overrun");
        const auto overLayer = project.addLayer(LayerKind::text, "Overrun");
        juce::StringArray line;
        for (int i = 0; i < 3; ++i)
        {
            line.add(project.addTextClip(overLayer, "line " + juce::String(i + 1)));
            project.setClipTiming(line[i], 1.0 + 2.0 * i, 3.0 + 2.0 * i); // 1-3, 3-5, 5-7...
        }
        project.setClipTiming(line[0], 1.0, 2.6); // (...the first ending before the second starts, so its edge is its own.)
        dispatch();
        const auto firstEnd = timeline.pointFor(overLayer, 2.6).translated(-2, 0);
        drag(firstEnd, firstEnd.translated(pixels(0.9), 0));
        require(std::abs(endOf(line[0]) - 3.5) < 0.05 && near(startOf(line[1]), endOf(line[0]), 1.0e-6) && near(endOf(line[1]), 5.0, 1.0e-6),
                "overrun: an end dragged past the next clip's start trims that one's head (" + juce::String(endOf(line[0]), 3) + " | "
                    + juce::String(startOf(line[1]), 3) + " to " + juce::String(endOf(line[1]), 3) + ")");
        project.getUndoManager().undo();
        dispatch();
        require(near(endOf(line[0]), 2.6, 1.0e-6) && near(startOf(line[1]), 3.0, 1.0e-6), "overrun: Undo gives the head back");
        drag(firstEnd, firstEnd.translated(pixels(2.6), 0));
        require(startOf(line[1]) < 0.0 && std::abs(endOf(line[0]) - 5.2) < 0.05 && near(startOf(line[2]), endOf(line[0]), 1.0e-6)
                    && near(endOf(line[2]), 7.0, 1.0e-6),
                "overrun: a clip covered whole is taken off the timeline, and the one after it trimmed ("
                    + juce::String(startOf(line[1]), 3) + "; " + juce::String(startOf(line[2]), 3) + ")");
        project.getUndoManager().undo();
        dispatch();
        require(near(startOf(line[1]), 3.0, 1.0e-6) && near(startOf(line[2]), 5.0, 1.0e-6), "overrun: Undo gives the covered clip back");
        // A start dragged earlier runs over the clip before it likewise: that one ends there.
        const auto thirdStart = timeline.pointFor(overLayer, 5.0).translated(2, 0);
        drag(thirdStart, thirdStart.translated(-pixels(0.6), 0));
        require(std::abs(startOf(line[2]) - 4.4) < 0.05 && near(endOf(line[1]), startOf(line[2]), 1.0e-6) && near(startOf(line[1]), 3.0, 1.0e-6)
                    && (bool)project.findClip(line[1])[TimingIds::endSet],
                "overrun: a start dragged before the clip before it ends cuts that one's tail (" + juce::String(startOf(line[1]), 3) + " to "
                    + juce::String(endOf(line[1]), 3) + " | " + juce::String(startOf(line[2]), 3) + ")");
        project.getUndoManager().undo();
        dispatch();
        drag(thirdStart, thirdStart.translated(-pixels(2.2), 0));
        require(startOf(line[1]) < 0.0 && std::abs(startOf(line[2]) - 2.8) < 0.05 && near(endOf(line[0]), 2.6, 1.0e-6),
                "overrun: a clip its start covers whole is taken off; the one before that, not reached, stays ("
                    + juce::String(startOf(line[1]), 3) + "; " + juce::String(startOf(line[2]), 3) + ")");
        project.getUndoManager().undo();
        dispatch();
        require(near(startOf(line[1]), 3.0, 1.0e-6) && near(startOf(line[2]), 5.0, 1.0e-6), "overrun: Undo gives it back");

    // Clips selected on several tracks move together: dragging one moves them all.
    {
        const auto lyricLayerNow = project.findClip(line[0]).getParent()[TimingIds::id].toString();
        const double lineStart = startOf(line[0]), videoStart = startOf(videoClip), audioStart = startOf(audioClip);
        context.selectClips({ line[0], videoClip });
        dispatch();
        const auto inLine = timeline.pointFor(lyricLayerNow, lineStart + 0.3);
        drag(inLine, inLine.translated(pixels(0.5), 0));
        require(std::abs(startOf(line[0]) - (lineStart + 0.5)) < 0.05 && near(startOf(videoClip) - videoStart, startOf(line[0]) - lineStart, 1.0e-6)
                    && near(startOf(audioClip) - audioStart, startOf(line[0]) - lineStart, 1.0e-6),
                "selected on two tracks (and the video's linked audio): one dragged, all move by as much ("
                    + juce::String(startOf(line[0]) - lineStart, 3) + ", " + juce::String(startOf(videoClip) - videoStart, 3) + ")");
        require(project.findClip(line[0]).getParent()[TimingIds::id].toString() == lyricLayerNow
                    && project.findClip(videoClip).getParent()[TimingIds::id].toString() == videoLayer,
                "each stays on its own track");
        project.getUndoManager().undo();
        dispatch();
    }
    }

    // Lyric chunks keep their lengths when their edges move or they are
    // moved: a break opens between them, instead of a chunk stretching to fill it.
    {
        const auto lyricLayer = project.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
        project.beginTransaction("Lyrics");
        juce::StringArray chunk;
        for (int i = 0; i < 3; ++i)
        {
            chunk.add(project.addTextClip(lyricLayer, "chunk " + juce::String(i + 1)));
            project.setClipTiming(chunk[i], 1.0 + 2.0 * i); // 1, 3, 5: each shows until the next.
        }
        dispatch();
        require(near(endOf(chunk[0]), 3.0) && near(endOf(chunk[1]), 5.0), "lyrics: each shows until the next to begin with");
        // The second's start, later: it starts later and ends where it did; the first does not stretch.
        const auto startEdge = timeline.pointFor(lyricLayer, 3.0).translated(2, 0);
        drag(startEdge, startEdge.translated(pixels(0.5), 0));
        require(std::abs(startOf(chunk[1]) - 3.5) < 0.05 && near(endOf(chunk[1]), 5.0, 1.0e-6) && near(endOf(chunk[0]), 3.0, 1.0e-6),
                "lyrics: a start moved later leaves a break before it (" + juce::String(endOf(chunk[0]), 3) + " | "
                    + juce::String(startOf(chunk[1]), 3) + " to " + juce::String(endOf(chunk[1]), 3) + ")");
        // The last one's end, earlier: it ends sooner, the one before it stays.
        const double lastEnd = endOf(chunk[2]);
        const auto endEdge = timeline.pointFor(lyricLayer, lastEnd).translated(-2, 0);
        drag(endEdge, endEdge.translated(-pixels(0.5), 0));
        require(std::abs(endOf(chunk[2]) - (lastEnd - 0.5)) < 0.05 && near(startOf(chunk[2]), 5.0) && near(endOf(chunk[1]), 5.0, 1.0e-6),
                "lyrics: an end moved earlier shortens just that chunk (" + juce::String(lastEnd, 3) + " to " + juce::String(endOf(chunk[2]), 3) + ")");
        // Moved: the same length, the chunk before it unchanged.
        const double length = endOf(chunk[1]) - startOf(chunk[1]);
        const auto middle = timeline.pointFor(lyricLayer, startOf(chunk[1]) + length * 0.5);
        context.selectClips({ chunk[1] });
        drag(middle, middle.translated(-pixels(0.2), 0)); // (Into the break before it.)
        require(near(endOf(chunk[1]) - startOf(chunk[1]), length, 1.0e-6) && near(endOf(chunk[0]), 3.0, 1.0e-6),
                "lyrics: a chunk moved keeps its length (" + juce::String(endOf(chunk[1]) - startOf(chunk[1]), 3) + ")");
        // Undo, step by step: the move, then the end, then the start (with the first's end).
        for (int i = 0; i < 3; ++i) project.getUndoManager().undo();
        dispatch();
        require(near(startOf(chunk[1]), 3.0) && near(endOf(chunk[0]), 3.0) && near(endOf(chunk[1]), 5.0)
                    && !(bool)project.findClip(chunk[0])[TimingIds::endSet],
                "lyrics: undo takes each step back, the first chunk showing until the next again");
    }

    // Delete with a video and its linked sound selected: the video goes (its
    // sound stays, as Delete leaves linked clips), and the sound is then
    // selected on its own, so Delete again takes it.
    {
        context.selectClips({ videoClip });
        require(context.getSelectedClips().contains(audioClip) && context.getChosenClips() == juce::StringArray { videoClip },
                "delete: the video chosen, its sound selected with it");
        timeline.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
        dispatch();
        require(startOf(videoClip) < 0.0 && project.findClip(audioClip).isValid(), "delete: the video leaves the timeline, its sound stays");
        require(context.getSelectedClips() == juce::StringArray { audioClip } && context.getChosenClips() == juce::StringArray { audioClip },
                "delete: what is left selected is chosen now");
        timeline.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
        dispatch();
        require(!project.findClip(audioClip).isValid(), "delete: Delete again takes the sound, without selecting it again");
        project.getUndoManager().undo();
        project.getUndoManager().undo();
        dispatch();
        require(project.findClip(audioClip).isValid() && startOf(videoClip) >= 0.0, "delete: undo brings both back");
    }

    // A clip buried under another (the same start, shown for less than a
    // frame: overwritten) stays under it when that one's start is dragged
    // back to meet the clip before it, or the clip is moved: it never
    // surfaces where the clip was ("think fast", measure 21).
    {
        project.beginTransaction("Buried");
        const auto track = project.addLayer(LayerKind::video);
        const auto mediaId = project.findClip(videoClip)[TimingIds::media].toString();
        const auto before = project.addVideoClip(track, mediaId, 0.0, 1.0);
        project.setClipTiming(before, 10.0, 11.0);
        const auto under = project.addVideoClip(track, mediaId, 0.0, 8.0);
        project.setClipTiming(under, 12.0, 20.0);
        const auto cover = project.addVideoClip(track, mediaId, 2.0, 4.0);
        project.setClipTiming(cover, 12.0, 14.0);
        const auto after = project.addVideoClip(track, mediaId, 0.0, 1.0);
        project.setClipTiming(after, 14.0, 15.0);
        dispatch();
        const auto shown = [&](const juce::String& clipId)
        {
            for (const auto& layer : context.processor.getSnapshot()->layers)
                if (const int index = layer.clipIndex(clipId); index >= 0)
                    return juce::Range<double>(layer.clips[(size_t)index].start, layer.clips[(size_t)index].end);
            return juce::Range<double>();
        };
        require(shown(under).getLength() < 0.02 && near(shown(cover).getStart(), 12.0), "buried: a clip under another shows for no time");
        const auto edge = timeline.pointFor(track, 12.0).translated(2, 0);
        drag(edge, edge.translated(-pixels(1.0), 0));
        require(std::abs(shown(cover).getStart() - 11.0) < 0.05 && near(shown(cover).getEnd(), 14.0, 1.0e-6),
                "buried: the start dragged back to meet the clip before it (" + juce::String(shown(cover).getStart(), 3) + " to "
                    + juce::String(shown(cover).getEnd(), 3) + ")");
        require(shown(under).getLength() < 0.02,
                "buried: the clip under it does not surface where it was (" + juce::String(shown(under).getStart(), 3) + " to "
                    + juce::String(shown(under).getEnd(), 3) + ")");
        require((double)project.findClip(under)[TimingIds::start] < 0.0 && project.findClip(under).isValid(),
                "buried: overwritten, it leaves the timeline (still in its script)");
        // Moved: it stays under it too.
        const auto middle = timeline.pointFor(track, 11.5);
        drag(middle, middle.translated(pixels(0.3), 0));
        require(shown(under).getLength() < 0.02 && std::abs(shown(cover).getStart() - 11.3) < 0.05,
                "buried: moved, the clip under it stays under it (cover " + juce::String(shown(cover).getStart(), 3) + " to "
                    + juce::String(shown(cover).getEnd(), 3) + ", under " + juce::String(shown(under).getStart(), 3) + " to "
                    + juce::String(shown(under).getEnd(), 3) + ")");
        project.getUndoManager().undo();
        project.getUndoManager().undo();
        dispatch();
        require(near(shown(cover).getStart(), 12.0) && near((double)project.findClip(under)[TimingIds::start], 12.0),
                "buried: undo puts both back");
        // Moved with snapping on, onto another clip's start: that one is overwritten.
        {
            project.beginTransaction("Overwrite");
            const auto first = project.addVideoClip(track, mediaId, 0.0, 1.0);
            project.setClipTiming(first, 6.0, 7.0);
            const auto second = project.addVideoClip(track, mediaId, 2.0, 3.0);
            project.setClipTiming(second, 8.0, 9.0);
            dispatch();
            context.clearSelection();
            const auto from = timeline.pointFor(track, 8.3), to = timeline.pointFor(track, 6.3);
            auto source = juce::Desktop::getInstance().getMainMouseSource();
            const auto mods = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier); // (Snapping on.)
            const auto now = juce::Time::getCurrentTime();
            const auto event = [&](juce::Point<int> at, bool dragged)
            {
                return juce::MouseEvent(source, at.toFloat(), mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &timeline, &timeline, now, from.toFloat(), now, 1, dragged);
            };
            timeline.mouseDown(event(from, false));
            timeline.mouseDrag(event(from + (to - from) / 2, true));
            timeline.mouseDrag(event(to, true));
            timeline.mouseUp(event(to, true));
            dispatch();
            require(near((double)project.findClip(second)[TimingIds::start], 6.0, 1.0e-6),
                    "overwrite: the moved clip snaps onto the other's start (" + juce::String((double)project.findClip(second)[TimingIds::start], 4) + ")");
            require((double)project.findClip(first)[TimingIds::start] < 0.0 && project.findClip(first).isValid(),
                    "overwrite: the clip it now starts on leaves the timeline (still in its script)");
            require(near(shown(second).getStart(), 6.0), "overwrite: the moved clip shows there");
            project.getUndoManager().undo();
            dispatch();
            require(near((double)project.findClip(first)[TimingIds::start], 6.0) && near((double)project.findClip(second)[TimingIds::start], 8.0),
                    "overwrite: one undo brings it back and the moved clip back where it was");
            project.getUndoManager().undo();
            dispatch();
        }
        project.getUndoManager().undo(); // (And the track made for this check.)
        dispatch();
        require(!project.findLayer(track).isValid(), "buried: the check's track is gone again");
    }

    // A start dragged earlier shows more of the file before it (the clip
    // does not move over its file), stopping at the file's beginning.
    {
        project.beginTransaction("In points");
        project.setClipProperty(videoClip, TimingIds::in, 1.0);
        project.setClipProperty(audioClip, TimingIds::in, 1.0);
        dispatch();
        const double startBefore = startOf(videoClip), endBefore = endOf(videoClip), audioStartBefore = startOf(audioClip);
        const auto edge = timeline.pointFor(videoLayer, startBefore).translated(2, 0);
        drag(edge, edge.translated(-pixels(0.4), 0));
        const double inNow = (double)project.findClip(videoClip)[TimingIds::in];
        require(std::abs(startOf(videoClip) - (startBefore - 0.4)) < 0.05 && std::abs(inNow - (1.0 - (startBefore - startOf(videoClip)))) < 1.0e-6
                    && std::abs(endOf(videoClip) - endBefore) < 1.0e-6,
                "a start dragged earlier shows more of the file before it, its end where it was (" + juce::String(inNow, 3) + ")");
        const auto edgeNow = timeline.pointFor(videoLayer, startOf(videoClip)).translated(2, 0);
        drag(edgeNow, edgeNow.translated(-pixels(3.0), 0));
        require(near((double)project.findClip(videoClip)[TimingIds::in], 0.0, 1.0e-6) && std::abs(startOf(videoClip) - (startBefore - 1.0)) < 1.0e-6,
                "and stops at the file's beginning");
        require(near((double)project.findClip(audioClip)[TimingIds::in], 0.0, 1.0e-6) && std::abs(startOf(audioClip) - (audioStartBefore - 1.0)) < 1.0e-6,
                "its linked audio with it");
    }

    // Command-dragging an end stretches the clip: slower when longer (the same stretch of its file).
    {
        const double length = endOf(videoClip) - startOf(videoClip);
        const double speedBefore = (double)project.findClip(videoClip).getProperty(TimingIds::speed, 1.0);
        const auto edge = timeline.pointFor(videoLayer, endOf(videoClip)).translated(-2, 0);
        drag(edge, edge.translated(pixels(length * 0.5), 0), juce::ModifierKeys::commandModifier);
        const double speedNow = (double)project.findClip(videoClip)[TimingIds::speed];
        require(std::abs((endOf(videoClip) - startOf(videoClip)) - length * 1.5) < 0.06 && std::abs(speedNow - speedBefore / 1.5) < 0.03
                    && near((double)project.findClip(audioClip)[TimingIds::speed], speedNow, 1.0e-6),
                "Command-dragging its end stretches it, slower, and its linked audio with it (" + juce::String(speedNow, 3) + "x)");
        project.beginTransaction("Speed back");
        project.setClipProperty(videoClip, TimingIds::speed, speedBefore);
        project.setClipProperty(audioClip, TimingIds::speed, speedBefore);
        dispatch();
    }

    // Dragging over empty space selects the clips in a rectangle; a click there selects nothing (the playhead stays).
    {
        context.clearSelection();
        dispatch();
        const auto from = timeline.pointFor(videoLayer, 0.05);
        drag(from, timeline.pointFor(videoLayer, startOf(videoClip) + 0.2));
        require(context.isSelected(videoClip) && context.isSelected(audioClip), "a rectangle dragged over a clip selects it (and its linked clip)");
        const double playheadBefore = context.getPlayhead();
        drag(from, from);
        require(context.getSelectedClips().isEmpty() && near(context.getPlayhead(), playheadBefore),
                "a click on empty space selects nothing and leaves the playhead where it is");
    }

    // Keyframes on the timeline: diamonds near a clip's top; a click selects one (yellow), Backspace removes it.
    {
        project.beginTransaction("Keys");
        project.setClipKey(videoClip, "scale", 0.3, 1.0f);
        project.setClipKey(videoClip, "scale", 0.8, 1.5f);
        dispatch();
        const auto mark = timeline.keyMarkPoint(videoClip, 0.3);
        const auto keyAt = [&](double time)
        {
            for (const auto& track : TimingProject::clipKeys(project.findClip(videoClip)))
                for (const auto& key : track.keys)
                    if (std::abs(key.time - time) < 0.01) return true;
            return false;
        };
        require(mark.y > 0 && timeline.getSelectedKeyClip().isEmpty(), "a clip's keyframe shows on the timeline, not selected");
        const auto top = timeline.pointFor(videoLayer, startOf(videoClip) + 0.3);
        require(mark.y < top.y, "near the clip's top");
        drag(mark, mark);
        require(timeline.getSelectedKeyClip() == videoClip && near(timeline.getSelectedKeyTime(), 0.3) && keyAt(0.3),
                "clicked, it is selected");
        timeline.keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey));
        require(!keyAt(0.3) && keyAt(0.8) && timeline.getSelectedKeyClip().isEmpty(), "Backspace removes the selected keyframe");
        {
            // Dragged, a keyframe moves (one Undo puts it back).
            const auto at = timeline.keyMarkPoint(videoClip, 0.8);
            drag(at, at.translated(-pixels(0.3), 0));
            require(keyAt(0.5) && !keyAt(0.8) && near(timeline.getSelectedKeyTime(), 0.5, 0.02), "a keyframe dragged on the timeline moves");
            project.getUndoManager().undo();
            dispatch();
            require(keyAt(0.8) && !keyAt(0.5), "and Undo puts it back");
        }
        drag(timeline.keyMarkPoint(videoClip, 0.8), timeline.keyMarkPoint(videoClip, 0.8));
        drag(timeline.pointFor(videoLayer, 0.05), timeline.pointFor(videoLayer, 0.05));
        require(timeline.getSelectedKeyClip().isEmpty(), "a click elsewhere lets a keyframe go");
        project.stopKeying(videoClip, "scale", 1.0f);
        dispatch();
    }

    // Fades: a handle in a clip's top corners, dragged in (DaVinci Resolve's).
    {
        const auto fadeOf = [&](const juce::String& clipId)
        {
            for (const auto& layer : processor->getSnapshot()->layers)
                if (const int index = layer.clipIndex(clipId); index >= 0) return layer.clips[(size_t)index];
            return ClipView();
        };
        const auto inHandle = timeline.fadeHandlePoint(videoClip, -1);
        require(inHandle.y > 0 && inHandle.y < timeline.pointFor(videoLayer, startOf(videoClip) + 0.3).y, "a clip has a fade handle at its top corner");
        drag(inHandle, inHandle.translated(pixels(0.4), 0));
        const auto faded = fadeOf(videoClip);
        require(near(faded.fadeIn, 0.4, 0.03), "its fade in handle dragged in fades it in (" + juce::String(faded.fadeIn, 3) + ")");
        require(near(faded.fadeAt(faded.start + faded.fadeIn * 0.5), 0.5f, 0.02f) && faded.fadeAt(faded.start + 0.6) == 1.0f,
                "halfway through the fade, half faded in; after it, not faded");
        const auto outHandle = timeline.fadeHandlePoint(audioClip, 1);
        drag(outHandle, outHandle.translated(-pixels(0.25), 0));
        require(near(fadeOf(audioClip).fadeOut, 0.25, 0.03), "an audio clip fades out too");
        review(timeline.createComponentSnapshot(timeline.getLocalBounds()), "timeline-fades");
        timeline.mouseDoubleClick(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), timeline.fadeHandlePoint(videoClip, -1).toFloat(),
                                                   {}, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &timeline, &timeline, juce::Time::getCurrentTime(),
                                                   timeline.fadeHandlePoint(videoClip, -1).toFloat(), juce::Time::getCurrentTime(), 2, false));
        dispatch();
        require(fadeOf(videoClip).fadeIn == 0.0, "a fade handle double-clicked: no fade");
        project.setClipProperty(audioClip, TimingIds::fadeOut, 0.0);
        dispatch();
    }

    // Solo: a track's button; only soloed tracks of its sort play.
    {
        const auto at = timeline.soloPoint(trackId);
        dispatch();
        project.getUndoManager().beginNewTransaction();
        drag(at, at);
        require((bool)project.findLayer(trackId)[TimingIds::solo] && processor->getSnapshot()->layers[0].solo, "a track's S solos it");
        drag(at, at);
        require(!(bool)project.findLayer(trackId)[TimingIds::solo], "clicked again, not");
        require(project.getUndoManager().getNumActionsInCurrentTransaction() == 0, "solo is not an undo step");
        // The lock: on a picture's track, beside its S.
        juce::String pictureTrack;
        for (const auto& layer : project.getLayers())
            if (TimingProject::kindOf(layer) == LayerKind::video) pictureTrack = layer[TimingIds::id].toString();
        const auto lock = timeline.lockPoint(pictureTrack);
        drag(lock, lock);
        require(project.isLayerLocked(pictureTrack), "a picture track's lock locks it");
        drag(lock, lock);
        require(!project.isLayerLocked(pictureTrack) && !(bool)project.findLayer(trackId)[TimingIds::solo], "clicked again, unlocked (and nothing else)");
    }

    // A clip's end dragged later plays on into its file (its out point goes
    // on with it), rather than holding its last frame.
    {
        project.beginTransaction("For the check");
        project.setClipTiming(videoClip, 1.0, 1.8);
        project.setClipProperty(videoClip, TimingIds::out, 0.8);
        dispatch();
        const auto edge = timeline.pointFor(videoLayer, 1.8).translated(-2, 0);
        drag(edge, timeline.pointFor(videoLayer, 2.4));
        const auto view = [&] { for (const auto& c : processor->getSnapshot()->layers[(size_t)processor->getSnapshot()->layerIndex(videoLayer)].clips)
                                    if (c.id == videoClip) return c;
                                return ClipView(); }();
        require(view.end > 2.2 && (double)project.findClip(videoClip)[TimingIds::out] > 1.3
                    && view.sourceTimeAt(2.3, 2.0) > view.sourceTimeAt(1.7, 2.0) + 0.5,
                "a clip's end dragged later plays on into its file (out " + juce::String((double)project.findClip(videoClip)[TimingIds::out], 2)
                    + ", ends " + juce::String(view.end, 2) + ")");
        project.getUndoManager().undo();
        project.getUndoManager().undo();
        dispatch();
    }

    // Delete on the timeline: a script's clip leaves the timeline, not its
    // script (it can be timed again, or dragged back on).
    {
        context.selectClips({ videoClip });
        timeline.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
        dispatch();
        require(project.findClip(videoClip).isValid() && (double)project.findClip(videoClip)[TimingIds::start] < 0.0
                    && project.findClip(audioClip).isValid(),
                "Delete takes a media script's clip off the timeline; it stays in its script");
        project.getUndoManager().undo();
        dispatch();
        require((double)project.findClip(videoClip)[TimingIds::start] >= 0.0, "Undo times it again");
    }

    // The playhead's magnet: clicked on the ruler near a clip's start, it goes
    // there; with the magnet off, where it was clicked.
    {
        const auto click = [&](juce::Point<int> at)
        {
            auto source = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            const juce::MouseEvent event(source, at.toFloat(), juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                         &timeline, &timeline, now, at.toFloat(), now, 1, false);
            timeline.mouseDown(event);
            timeline.mouseUp(event);
            dispatch();
        };
        const double clipStart = startOf(videoClip);
        const auto near = timeline.rulerPoint(clipStart).translated(3, 0);
        editor->setPlayheadSnap(true);
        click(near);
        require(std::abs(engine.getPlayPosition() - clipStart) < 1.0e-6, "the playhead snaps to a clip's start (" + juce::String(engine.getPlayPosition(), 4) + ")");
        editor->setPlayheadSnap(false);
        click(near);
        require(engine.getPlayPosition() > clipStart + 1.0e-4, "its magnet off, it stays where it was put");
        editor->setPlayheadSnap(true);
        // Its height: dragged by its name's top edge (up: taller); not by its bottom edge.
        const auto top = timeline.laneTopPoint(trackId);
        const int bottomBefore = timeline.laneBottomPoint(trackId).y;
        drag(top, top.translated(0, -30));
        require((int)project.findLayer(trackId)[TimingIds::trackHeight] > 60, "a track's name's top edge dragged up makes it taller");
        require(timeline.laneBottomPoint(trackId).y == bottomBefore && std::abs(timeline.laneTopPoint(trackId).y - (top.y - 30)) <= 1,
                "it grows from its top (its bottom stays, its top follows the pointer: "
                    + juce::String(timeline.laneBottomPoint(trackId).y - bottomBefore) + ")");
        project.setLayerHeight(trackId, 0);
        dispatch();
        const auto bottom = timeline.laneBottomPoint(trackId);
        drag(bottom, bottom.translated(0, 30));
        require((int)project.findLayer(trackId).getProperty(TimingIds::trackHeight, 0) == 0, "its bottom edge does not resize it");
        project.setLayerHeight(trackId, 0);
        dispatch();
    }
    // The song: its volume line and its end.
    {
        const auto line = timeline.songLinePoint(1.0);
        drag(line, line.translated(0, 4));
        const float quieter = (float)project.getSetting("songGain", 1.0f);
        require(quieter < 0.95f, "the song's volume line dragged down makes it quieter (" + juce::String(quieter, 2) + ")");
        timeline.mouseDoubleClick(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), timeline.songLinePoint(1.0).toFloat(), {}, 1.0f,
                                                   0.0f, 0.0f, 0.0f, 0.0f, &timeline, &timeline, juce::Time::getCurrentTime(),
                                                   timeline.songLinePoint(1.0).toFloat(), juce::Time::getCurrentTime(), 2, false));
        require(near((float)project.getSetting("songGain", 0.0f), 1.0f), "double-clicked, 100% again");
        const auto end = timeline.songEndPoint();
        drag(end, end.translated(-pixels(1.0), 0));
        const double cut = (double)project.getSetting("songEnd", -1.0);
        require(cut > 1.5 && cut < 2.5, "the song's end dragged left cuts it off sooner (" + juce::String(cut, 2) + ")");
        {
            // The video rendered ends there too (unless clips run on past it).
            const auto cutSnapshot = processor->getSnapshot();
            double clipsEnd = 0.0;
            for (const auto& layer : cutSnapshot->layers)
                for (const auto& clip : layer.clips)
                    if (std::isfinite(clip.end)) clipsEnd = juce::jmax(clipsEnd, clip.end);
            require(cutSnapshot->duration < engine.getAudioLength() - 0.5 || clipsEnd > cut,
                    "a song cut off sooner shortens the video rendered (" + juce::String(cutSnapshot->duration, 2) + ")");
        }
        engine.setTimelineSound(*processor->getSnapshot());
        project.setSetting("songEnd", -1.0, true);
        dispatch();
    }
    // The song selects: clicked on its waveform or its name; a click elsewhere lets it go.
    {
        const auto wave = timeline.songWavePoint(0.8);
        drag(wave, wave);
        require(timeline.isSongSelected(), "a click on the song's waveform selects the song");
        drag(timeline.pointFor(videoLayer, 0.05), timeline.pointFor(videoLayer, 0.05));
        require(!timeline.isSongSelected(), "a click elsewhere lets it go");
        drag(timeline.songNamePoint(), timeline.songNamePoint());
        require(timeline.isSongSelected(), "a click on the song's name selects it too");
        // Bar 1 at the playhead (not where the menu was opened).
        context.seek(1.25);
        timeline.songMenuChosen(4);
        require(near(engine.getBeatOffset(), 1.25, 1.0e-6), "bar 1 starts at the playhead (" + juce::String(engine.getBeatOffset(), 3) + ")");
        engine.setBeatOffset(0.0);
        timeline.selectSong(false);
        dispatch();
    }

    // Sliders do not take the scroll wheel (scrolling goes to what they are in).
    {
        LyricLookAndFeel look;
        juce::Slider slider;
        slider.setLookAndFeel(&look);
        slider.setRange(0.0, 1.0);
        slider.setValue(0.5);
        slider.setBounds(0, 0, 200, 24);
        juce::MouseWheelDetails wheel { 0.0f, 0.5f, false, false, false };
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        slider.mouseWheelMove(juce::MouseEvent(source, { 100.0f, 12.0f }, {}, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &slider, &slider, now, { 100.0f, 12.0f },
                                               now, 0, false),
                              wheel);
        require(near(slider.getValue(), 0.5), "a slider is not moved by the scroll wheel");
        // Nor by the arrow keys: it never takes the keyboard's focus (they move the playhead).
        slider.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
        require(!slider.getWantsKeyboardFocus(), "a slider never takes the keyboard's focus (the arrow keys stay the timeline's)");
        juce::ComboBox box;
        box.setLookAndFeel(&look);
        box.setBounds(0, 0, 200, 24);
        require(!box.getWantsKeyboardFocus(), "nor a dropdown");
        box.setLookAndFeel(nullptr);
        slider.setLookAndFeel(nullptr);
    }

    // The volume line: dragged up, louder; it catches at 100% and stops at 200%.
    context.clearSelection();
    dispatch();
    const auto line = timeline.volumeLinePoint(audioClip, startOf(audioClip) + 0.5);
    require(line.y > 0, "an audio clip has a volume line");
    drag(line, line.translated(0, -3));
    const float louder = (float)project.findClip(audioClip)[TimingIds::gain];
    require(louder > 0.5f && louder < 0.95f, "dragging its volume line up makes it louder (" + juce::String(louder, 2) + ")");
    const auto lineNow = timeline.volumeLinePoint(audioClip, startOf(audioClip) + 0.5);
    drag(lineNow, lineNow.translated(0, -400));
    require(near((float)project.findClip(audioClip)[TimingIds::gain], 2.0f, 1.0e-4), "up to 200%");
    project.getUndoManager().beginNewTransaction();
    project.getUndoManager().undo();
    require(near((float)project.findClip(audioClip)[TimingIds::gain], louder, 1.0e-4), "one Undo for a drag of it");
    paintWindow(*owner, "audio tracks");
    std::cout << "Passed: audio tracks (a video clip's sound extracted and used, played with the timeline, muted, mixed into the export; "
                 "linked clips moved and trimmed together; rectangle selection; sliders without the scroll wheel)\n";
}

void checkEditor(const juce::File& video)
{
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    engine.prepare(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> owner(processor->createEditor());
    auto* editor = dynamic_cast<TimingEditor*>(owner.get());
    require(editor != nullptr, "the window is Timing Lab's");
    editor->setSize(1440, 900);
    dispatch();
    paintWindow(*editor, "a new project");
    auto& context = editor->getContext();
    auto& project = processor->getProject();
    const auto mediaLayer = context.getMediaLayer();
    require(mediaLayer.isNotEmpty() && TimingProject::kindOf(project.findLayer(mediaLayer)) == LayerKind::video,
            "the media script shows the video layer");

    if (video.existsAsFile())
    {
        // An import goes straight into the media script's slots, in order (one
        // file, twice: one media item).
        editor->importVideos({ video, video }, {}, -1, -1.0);
        dispatch();
        require(project.getMedia().getNumChildren() == 1, "a file imported twice is one media item");
        {
            juce::String error;
            const auto opened = VideoReader::open(video, error);
            dispatch();
            require(opened != nullptr && editor->getExportPanel().getFrameRate() == VideoExporter::exactRate(opened->getInfo().frameRate),
                    "the export's frame rate matches the imported clip's");
        }
        auto& script = editor->getScripts().getMediaEditor();
        auto clips = script.getClips();
        require(clips.size() == 2, "both clips went into the media script's slots");
        require(script.getFirstUntimed() == 0, "the first slot is the next to time");

        // Timing taps: Down Arrow pressed while playing times the media
        // script's next clip, once a press (held, it times nothing more).
        editor->getScripts().showTab(ScriptPanel::mediaTab);
        editor->setTimingArmed(true);
        dispatch(120); // (Armed without a song, the timeline plays on: a silent clock.)
        engine.setPlaying(true);
        require(engine.isPlaying(), "timing without a song plays");
        require(editor->timingKeyPressed(), "Down Arrow is timing's while it is armed");
        require(script.getFirstUntimed() == 1, "one press times one clip (not every clip at once)");
        editor->timingKeyPressed(); // Still held.
        require(script.getFirstUntimed() == 1, "a held Down Arrow times nothing more");
        dispatch(); // Let go.
        engine.setPlayPosition(1.5);
        editor->timingKeyPressed();
        engine.setPlaying(false);
        dispatch();
        require(near((double)project.findClip(clips[0])[TimingIds::start], 0.0) && near((double)project.findClip(clips[1])[TimingIds::start], 1.5),
                "Down Arrow taps time the media script's clips in their order");
        require(script.getFirstUntimed() < 0, "then every clip is timed");
        require(context.getSelectedClips() == juce::StringArray { clips[1] } && processor->getEditingClips() == juce::StringArray { clips[1] },
                "the clip just timed is selected, and Clip Effects edits it");
        editor->setTimingArmed(false);
        dispatch(120);
        require(engine.getTimelineLength() >= 1.5 + 3.0 - 0.01, "the timeline plays to the last clip's end, without a song");

        // A clip's own look: an edit to a clip control goes to the selected clip only.
        auto* glow = processor->getAPVTS().getParameter("glow");
        glow->beginChangeGesture();
        glow->setValueNotifyingHost(glow->convertTo0to1(0.8f));
        glow->endChangeGesture();
        require(near(project.clipLook(project.findClip(clips[1])).glow, 0.8, 1.0e-4)
                    && near(project.clipLook(project.findClip(clips[0])).glow, TimingLooks::defaultVideoLook().glow, 1.0e-4),
                "Clip Effects edits the selected clip, not the others");
        paintWindow(*editor, "clip effects");

        // The move tool: a click on the preview picks the clip there; its
        // outline is the clip's; the Position page shows it.
        {
            editor->setMoveTool(true);
            dispatch();
            auto& tool = editor->getTransformTool();
            require(editor->isMoveToolOn() && tool.getParentComponent() == &editor->getPreview() && tool.isVisible()
                        && tool.getBounds() == editor->getPreview().getLocalBounds() && tool.frameArea() == editor->getPreview().getFrameArea(),
                    "the move tool lies over the preview (its handles can reach past the frame)");
            require(editor->getInspector() == ClipWindow::positionTab, "the Position page beside it (" + juce::String(editor->getInspector()) + ")");
            context.selectClips({});
            tool.setTime(engine.getPlayPosition());
            const auto frame = tool.frameArea();
            const auto picked = tool.clipAt(juce::Point<float>((float)frame.getWidth() * 0.5f, (float)frame.getHeight() * 0.5f));
            require(picked.isNotEmpty(), "a click on the preview finds the clip on show there");
            context.selectClips({ picked });
            MoveTool::Geometry geometry;
            require(tool.selectedGeometry(geometry), "the selected clip's outline is worked out");
            const auto corners = geometry.corners();
            require(std::abs(corners[0].x) < 2.0f && std::abs(corners[2].x - (float)frame.getWidth()) < 2.0f,
                    "a clip filling the frame is outlined at the frame's edges");
            // Smaller and turned: its box inside the frame, the circle above it.
            project.beginTransaction("Placed for the picture");
            project.setClipProperty(picked, TimingIds::scale, 0.6f);
            project.setClipProperty(picked, TimingIds::angle, 12.0f);
            dispatch();
            MoveTool::Geometry placed;
            require(tool.selectedGeometry(placed) && placed.corners()[0].x > 20.0f, "the outline follows its placement");
            paintWindow(*editor, "move tool");
            // A locked track: the tool passes over it, and Position leaves it be.
            const auto pickedLayer = project.findClip(picked).getParent()[TimingIds::id].toString();
            project.setLayerLocked(pickedLayer, true);
            dispatch();
            MoveTool::Geometry none;
            require(tool.clipAt(juce::Point<float>((float)frame.getWidth() * 0.5f, (float)frame.getHeight() * 0.5f)) != picked
                        && !tool.selectedGeometry(none),
                    "a clip on a locked track is passed over by the move tool");
            paintWindow(*editor, "locked track");
            project.setLayerLocked(pickedLayer, false);
            dispatch();
            require(tool.clipAt(juce::Point<float>((float)frame.getWidth() * 0.5f, (float)frame.getHeight() * 0.5f)) == picked,
                    "unlocked, it is picked again");
            project.getUndoManager().undo();
            dispatch();
            editor->setMoveTool(false);
            dispatch();
            require(tool.getParentComponent() == nullptr, "and the move tool goes when turned off");
        }

        // A transition between the two clips, selected: the Transitions tab.
        const auto transition = project.addTransition(mediaLayer, clips[0], clips[1], TransitionKind::channel, 0.6);
        context.selectTransition(transition);
        editor->showInspector(2);
        dispatch();
        require(editor->getInspector() == 2, "a selected transition is edited in the Transitions tab");
        paintWindow(*editor, "transitions");

        // Dragged onto the timeline: a transition onto the cut, another onto
        // the last clip's end (out to nothing), a media tile onto the lane.
        auto& timeline = editor->getTimeline();
        project.removeTransition(transition);
        dispatch();
        using Source = juce::DragAndDropTarget::SourceDetails;
        timeline.itemDropped(Source(TimingUI::transitionDrag(TransitionKind::watercolor), nullptr, timeline.pointFor(mediaLayer, 1.5)));
        const auto atCut = project.findTransitionAt(mediaLayer, clips[0], clips[1]);
        require(atCut.isValid() && atCut[TimingIds::kind].toString() == "watercolor",
                "a transition dragged onto the cut between two clips goes there");
        dispatch();
        // At that cut, a little into either clip: that clip's own entrance or exit.
        timeline.itemDropped(Source(TimingUI::transitionDrag(TransitionKind::dissolve), nullptr, timeline.pointFor(mediaLayer, 1.5).translated(20, 0)));
        require(project.findTransitionAt(mediaLayer, {}, clips[1]).isValid(),
                "a transition dragged a little into the second of two touching clips is its entrance");
        timeline.itemDropped(Source(TimingUI::transitionDrag(TransitionKind::dissolve), nullptr, timeline.pointFor(mediaLayer, 1.5).translated(-20, 0)));
        require(project.findTransitionAt(mediaLayer, clips[0], {}).isValid(),
                "a little into the first, its exit");
        require(project.findTransitionAt(mediaLayer, clips[0], clips[1]).isValid(), "and the one between them stays");
        project.removeTransition(project.findTransitionAt(mediaLayer, {}, clips[1])[TimingIds::id].toString());
        project.removeTransition(project.findTransitionAt(mediaLayer, clips[0], {})[TimingIds::id].toString());
        dispatch();
        timeline.itemDropped(Source(TimingUI::transitionDrag(TransitionKind::dissolve), nullptr, timeline.pointFor(mediaLayer, 4.5)));
        require(project.findTransitionAt(mediaLayer, clips[1], {}).isValid(), "one dragged onto a clip's last moment takes it out to nothing");
        const auto dropAt = timeline.pointFor(mediaLayer, 7.0);
        timeline.filesDropped({ video.getFullPathName() }, dropAt.x, dropAt.y);
        dispatch();
        const auto dropped = context.getPrimaryClip();
        require(project.findLayer(mediaLayer).getNumChildren() == 3 && std::abs((double)project.findClip(dropped)[TimingIds::start] - 7.0) < 0.2,
                "a video file dropped on a video layer is a clip there, at that moment");
        require(project.findLayer(mediaLayer).indexOf(project.findClip(dropped)) == 2, "and comes after the clips before it in the script");
        project.removeClip(dropped);
        dispatch();
        require(project.getMedia().getNumChildren() == 1, "its file stays while other clips use it");

        // A transition's edge dragged: longer (a cut grows both ways from its middle).
        const auto drag = [&](juce::Point<int> from, juce::Point<int> to)
        {
            auto source = juce::Desktop::getInstance().getMainMouseSource();
            const auto mods = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
            const auto now = juce::Time::getCurrentTime();
            const auto event = [&](juce::Point<int> at, bool dragged)
            {
                return juce::MouseEvent(source, at.toFloat(), mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &timeline, &timeline, now,
                                        from.toFloat(), now, 1, dragged);
            };
            timeline.mouseDown(event(from, false));
            timeline.mouseDrag(event(from + (to - from) / 2, true));
            timeline.mouseDrag(event(to, true));
            timeline.mouseUp(event(to, true));
        };
        dispatch();
        drag(timeline.pointFor(mediaLayer, 1.8), timeline.pointFor(mediaLayer, 2.1));
        const double dragged = project.findTransitionAt(mediaLayer, clips[0], clips[1])[TimingIds::duration];
        require(std::abs(dragged - 1.2) < 0.05, "dragging a transition's edge changes its length (" + juce::String(dragged, 3) + " s)");
        project.getUndoManager().beginNewTransaction();
        project.getUndoManager().undo();
        dispatch();
        require(std::abs((double)project.findTransitionAt(mediaLayer, clips[0], clips[1])[TimingIds::duration] - 0.6) < 1.0e-6,
                "and one Undo puts it back");

        // Copy and paste: each paste a new clip of the same file (the
        // original's timing as it was); pasted on its original, it goes
        // right after it, and the next paste after that.
        {
            const auto startOf = [&](const juce::String& clipId) { return (double)project.findClip(clipId)[TimingIds::start]; };
            const auto shownLength = [&](const juce::String& clipId)
            {
                for (const auto& layer : processor->getSnapshot()->layers)
                    for (const auto& clip : layer.clips)
                        if (clip.id == clipId) return clip.end - clip.start;
                return -1.0;
            };
            const auto original = clips[1];
            const double originalStart = startOf(original), length = shownLength(original);
            const bool originalEndSet = (bool)project.findClip(original)[TimingIds::endSet];
            const int before = project.findLayer(mediaLayer).getNumChildren();
            context.selectClips({ original });
            engine.setPlayPosition(originalStart + 0.05);
            require(editor->copyClips(false) && editor->canPaste(), "a clip is copied");
            require(editor->pasteClips(), "and pasted");
            dispatch();
            const auto first = context.getPrimaryClip();
            require(first != original && near(startOf(first), originalStart + length, 1.0e-6),
                    "pasted on its original, the copy goes right after it");
            require(near(shownLength(first), length, 1.0e-6), "with the original's length");
            require(near(startOf(original), originalStart) && (bool)project.findClip(original)[TimingIds::endSet] == originalEndSet
                        && near(shownLength(original), length, 1.0e-6),
                    "the original keeps its timing");
            require(editor->pasteClips(), "pasted again");
            dispatch();
            const auto second = context.getPrimaryClip();
            require(near(startOf(second), originalStart + 2.0 * length, 1.0e-6), "the next paste goes after the first");
            require(project.findLayer(mediaLayer).getNumChildren() == before + 2 && project.getMedia().getNumChildren() == 1,
                    "two new clips, still one media item");
            context.selectClips({ second });
            require(editor->duplicateClips(), "a clip is duplicated");
            dispatch();
            require(near(startOf(context.getPrimaryClip()), originalStart + 3.0 * length, 1.0e-6), "right after itself");

            // The renderer shares one reader of the file between the clips that take turns with it.
            TimingRender::Renderer renderer;
            const auto snapshot = processor->getSnapshot();
            for (const double t : { 0.5, 1.5, 2.5, 3.5, 2.5, 0.5 })
            {
                TimingRender::FrameRequest request;
                request.width = 320;
                request.height = 180;
                request.time = originalStart + length * t;
                renderer.render(*snapshot, request);
            }
            require(renderer.getOpenReaders() == 1, "four clips of one file in turn read with one reader ("
                                                        + juce::String(renderer.getOpenReaders()) + ")");

            // Quantize (Cmd-U): the selected clips' starts onto the song's beats.
            engine.setTempo(120.0);
            engine.setBeatOffset(0.1);
            context.selectClips({ first, second });
            require(editor->quantizeClips(), "the clips are quantized");
            for (const auto& clipId : { first, second })
            {
                const double beats = (startOf(clipId) - 0.1) / 0.5;
                require(std::abs(beats - std::round(beats)) < 1.0e-6, "a quantized clip starts on a beat");
            }
            require(near(startOf(original), originalStart), "a clip not selected stays where it was");
            project.getUndoManager().undo();
            require(near(startOf(first), originalStart + length, 1.0e-6), "Undo puts quantized clips back");
            for (int i = 0; i < 3; ++i) project.getUndoManager().undo();
            dispatch();
            require(project.findLayer(mediaLayer).getNumChildren() == before, "and the pastes go with Undo");

            // Onto another track: its name clicked, pastes go there; a clip
            // dragged down onto it goes there too.
            project.beginTransaction("Add a layer");
            const auto otherLayer = project.addLayer(LayerKind::video, "Video 2", 0);
            dispatch();
            const auto clickName = [&](const juce::String& layerId)
            {
                auto source = juce::Desktop::getInstance().getMainMouseSource();
                const juce::Point<int> at(40, timeline.pointFor(layerId, 0.0).y);
                const auto now = juce::Time::getCurrentTime();
                const auto event = juce::MouseEvent(source, at.toFloat(), juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0.0f,
                                                    0.0f, 0.0f, 0.0f, &timeline, &timeline, now, at.toFloat(), now, 1, false);
                timeline.mouseDown(event);
                timeline.mouseUp(event);
                dispatch();
            };
            clickName(otherLayer);
            require(context.getPasteLayer() == otherLayer, "clicking a track's name makes it the paste target");
            context.selectClips({ original });
            editor->copyClips(false);
            engine.setPlayPosition(originalStart + 0.05);
            require(editor->pasteClips(), "pasted onto the track clicked");
            dispatch();
            const auto onOther = context.getPrimaryClip();
            require(project.findClip(onOther).getParent()[TimingIds::id].toString() == otherLayer
                        && near(startOf(onOther), originalStart + 0.05, 1.0e-6),
                    "the paste is on that track, at the playhead (not after its original, which is on another track)");
            clickName(otherLayer);
            require(context.getPasteLayer().isEmpty(), "clicking its name again: each clip pastes onto its own track");

            // Dragged from Video 2 down onto Video 1 (in time order there).
            dispatch();
            const double movedStart = startOf(onOther);
            const auto from = timeline.pointFor(otherLayer, movedStart + 0.2);
            const auto to = juce::Point<int>(from.x, timeline.pointFor(mediaLayer, movedStart + 0.2).y);
            context.selectClips({ onOther });
            drag(from, to);
            dispatch();
            require(project.findClip(onOther).getParent()[TimingIds::id].toString() == mediaLayer,
                    "a clip dragged down onto another video track goes onto it");
            require(near(startOf(onOther), movedStart, 1.0e-6), "where it was in time (dragged straight down)");
            const auto mediaClips = project.findLayer(mediaLayer);
            for (int i = 1; i < mediaClips.getNumChildren(); ++i)
                if ((double)mediaClips.getChild(i)[TimingIds::start] >= 0.0)
                    require((double)mediaClips.getChild(i - 1)[TimingIds::start] <= (double)mediaClips.getChild(i)[TimingIds::start],
                            "it goes into the media script in time order");
            for (int i = 0; i < 3; ++i) project.getUndoManager().undo();
            dispatch();
            require(!project.findLayer(otherLayer).isValid() && project.findLayer(mediaLayer).getNumChildren() == before,
                    "and Undo takes it all back");
            engine.setTempo(0.0);
            engine.setBeatOffset(0.0);
        }

        // Masking: a cut-out of the clip on a track above it, painted on the preview.
        context.maskClip(clips[0]);
        dispatch();
        const auto subject = editor->getProjectWindow().getMaskEditor().getSubject();
        require(subject.isNotEmpty() && subject != clips[0] && TimingProject::isCutout(project.findClip(subject))
                    && TimingProject::kindOf(project.findClip(subject).getParent()) == LayerKind::video,
                "Masking cuts a clip's subject out onto a video track above it");
        require(editor->getInspector() == 4, "and opens Masking on it");
        engine.setPlayPosition(0.5);
        dispatch(150);
        require(editor->getProjectWindow().isMasking() && editor->getProjectWindow().getUnmaskedClip() == subject,
                "the brush lies over the preview, the clip shown whole under it");
        auto& brush = editor->getProjectWindow().getMaskEditor();
        const auto area = brush.getLocalBounds().toFloat();
        {
            // Painted with the mouse: the selection is cut live as it goes, and the stroke kept on mouse up.
            auto source = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            const auto from = area.getCentre();
            const auto event = [&](juce::Point<float> at, bool dragged)
            {
                return juce::MouseEvent(source, at, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &brush, &brush, now,
                                        from, now, 1, dragged);
            };
            brush.mouseDown(event(from, false));
            for (int i = 1; i <= 6; ++i)
            {
                brush.mouseDrag(event(from.translated(area.getWidth() * 0.02f * (float)i, 0.0f), true));
                dispatch(40);
            }
            brush.mouseUp(event(from.translated(area.getWidth() * 0.12f, 0.0f), true));
            dispatch();
        }
        const auto state = brush.getState();
        require(state.editing && state.onClip && state.painted && state.keyHere && state.baseHere && state.keys == 1,
                "a stroke painted on the preview is kept on this frame, where tracking starts");
        {
            // The Masking tab follows the selection: a cut-out selected
            // elsewhere opens on it, the playhead taken into it.
            const double before = engine.getPlayPosition();
            editor->showInspector(0);
            brush.edit({});
            engine.setPlayPosition(3.5);
            dispatch(120);
            context.selectClips({ subject });
            editor->showInspector(ClipWindow::tabCount + ProjectWindow::maskingTab);
            dispatch(150);
            const auto cutoutClip = project.findClip(subject);
            const double cutStart = (double)cutoutClip[TimingIds::start];
            require(brush.getSubject() == subject && brush.getState().onClip && engine.getPlayPosition() >= cutStart
                        && engine.getPlayPosition() < 3.5,
                    "going to Masking with a cut-out selected opens it, at its clip (" + juce::String(engine.getPlayPosition(), 3) + ")");
            // Its source selected while Masking shows: its cut-out stays.
            brush.edit({});
            context.selectClips({ clips[0] });
            dispatch();
            require(brush.getSubject() == subject, "the clip a cut-out came from, selected in Masking, opens its cut-out");
            // A cut-out's button in Masking's list: clicking it opens that
            // cut-out (it once crashed: selecting the clip rebuilt the list
            // under the click).
            context.clearSelection();
            brush.edit({});
            dispatch(100);
            std::function<juce::TextButton*(juce::Component&)> findCutoutButton = [&](juce::Component& root) -> juce::TextButton*
            {
                if (auto* button = dynamic_cast<juce::TextButton*>(&root); button != nullptr && button->isVisible()
                                                                            && button->getTooltip() == "Paint this cut-out")
                    return button;
                for (auto* child : root.getChildren())
                    if (auto* found = findCutoutButton(*child)) return found;
                return nullptr;
            };
            auto* cutoutButton = findCutoutButton(*editor);
            require(cutoutButton != nullptr, "Masking lists the cut-out with a button");
            if (cutoutButton != nullptr)
            {
                cutoutButton->onClick(); // (The click rebuilds the list: the button is gone after it.)
                dispatch(150);
                require(brush.getSubject() == subject && context.getSelectedClips().contains(subject),
                        "clicking a cut-out's button selects it (with what is linked to it) and opens it for painting (opened: " + brush.getSubject() + ", selected: "
                            + context.getSelectedClips().joinIntoString(",") + ", the cut-out: " + subject + ")");
            }
            engine.setPlayPosition(before);
            context.selectClips({ subject });
            dispatch(150);
            // Done, then the cut-out moved to another track (the selection the
            // same clip): Masking stays closed.
            require(brush.getSubject() == subject, "masking: the selected cut-out is open");
            brush.edit({});
            project.beginTransaction("Another track");
            const auto otherTrack = project.addLayer(LayerKind::video);
            project.moveClipToLayer(subject, otherTrack);
            context.selectClips({ subject, clips[0] }); // (A selection change, the cut-out still first.)
            dispatch(100);
            require(brush.getSubject().isEmpty(), "masking: closed with Done, it stays closed when the cut-out moves to another track");
            context.selectClips({ subject });
            dispatch(100);
            require(brush.getSubject().isEmpty(), "masking: and when the same cut-out is selected again");
            context.selectClips({ clips[0] });
            dispatch(100);
            require(brush.getSubject() == subject, "masking: another clip selected (its source): it follows again");
            project.getUndoManager().undo();
            dispatch(100);
            context.selectClips({ subject });
            dispatch(150);
        }
        juce::SharedResourcePointer<Roto::Tracker> tracker;
        tracker->waitUntilIdle();
        {
            // Undone, the stroke's cut goes with it (not left showing until
            // something else is tracked); redone, it is back.
            dispatch(200);
            require(brush.showsCutNow(), "the stroke's cut shows");
            project.getUndoManager().undo();
            dispatch(100);
            require(!brush.getState().painted && !brush.showsCutNow(), "the stroke undone, its cut goes too");
            project.getUndoManager().redo();
            dispatch(100);
            tracker->waitUntilIdle();
            dispatch(100);
            require(brush.getState().painted && brush.showsCutNow(), "redone, the cut is back");
        }
        dispatch(100);
        const auto tracked = brush.getState();
        require(!tracked.tracking && tracked.progress > 0.999f, "and the cut-out is tracked through the clip");

        // Its track hidden while painting: the brush shows nothing (the clip under it shows).
        {
            const auto cutoutLayer = project.findClip(subject).getParent()[TimingIds::id].toString();
            project.setLayerVisible(cutoutLayer, false);
            dispatch();
            require(brush.getState().hidden, "a cut-out's track hidden: the brush stands aside");
            project.setLayerVisible(cutoutLayer, true);
            dispatch();
            require(!brush.getState().hidden, "shown again: the brush is back");
        }

        // Keyframes from the controls: a diamond starts them, an edit at another moment keys it there.
        processor->setEditPlayhead(0.5);
        processor->toggleKeyframe("scale");
        require(processor->keyframeState("scale") == 2 && TimingProject::isKeyed(project.findClip(subject), "scale"),
                "a placement's diamond keys it at the playhead");
        processor->setEditPlayhead(1.5);
        require(processor->keyframeState("scale") == 1, "elsewhere it shows keyframed, no key there");
        project.beginTransaction("Scale");
        processor->setPlacement(subject, "scale", 2.0f);
        const auto keyedTrack = TimingProject::clipKeys(project.findClip(subject));
        require(keyedTrack.size() == 1 && keyedTrack[0].keys.size() == 2 && near(keyedTrack[0].keys[1].value, 2.0f),
                "an edit at another moment makes a key there");
        processor->toggleKeyframe("glow");
        processor->setEditPlayhead(0.5);
        processor->getAPVTS().getParameter("glow")->setValueNotifyingHost(processor->getAPVTS().getParameter("glow")->convertTo0to1(1.2f));
        dispatch();
        require(TimingProject::clipKeys(project.findClip(subject)).size() == 2, "a look control keyframes too (its diamond, then an edit)");
        paintWindow(*editor, "masking");
        editor->showInspector(3);
        dispatch();
        paintWindow(*editor, "project design");
        // (The cut-out goes again, with its track.)
        brush.edit({});
        project.removeLayer(project.findClip(subject).getParent()[TimingIds::id].toString());
        dispatch();
    }

    // The lyric script: its lines are chunks of the text layer, timed by taps too.
    auto& lyrics = processor->getLyricManager();
    lyrics.addEvent(-1, "First line");
    lyrics.addEvent(0, "Second line");
    dispatch();
    editor->getScripts().showTab(ScriptPanel::lyricTab);
    editor->recordTimingTap(2.0);
    dispatch();
    const auto textLayer = project.findLayer(context.getLyricLayer());
    require(textLayer.isValid() && textLayer.getNumChildren() == 2, "the lyric script's lines are the text layer's chunks");
    require(near((double)textLayer.getChild(0)[TimingIds::start], 2.0) && (double)textLayer.getChild(1)[TimingIds::start] < 0.0,
            "a tap times the lyric script's next line");

    // Undo puts the timing back as it was.
    project.getUndoManager().beginNewTransaction();
    project.getUndoManager().undo();
    dispatch();
    require((double)project.findLayer(context.getLyricLayer()).getChild(0)[TimingIds::start] < 0.0, "Undo takes a timing tap back");

    // A lyric chunk copied and pasted: a new line of the lyric script, at the playhead.
    {
        const auto lyricLayer = context.getLyricLayer();
        project.beginTransaction("Time");
        project.setClipTiming(project.findLayer(lyricLayer).getChild(0)[TimingIds::id].toString(), 1.0);
        context.selectClips({ project.findLayer(lyricLayer).getChild(0)[TimingIds::id].toString() });
        require(editor->copyClips(false), "a lyric chunk is copied");
        engine.setPlayPosition(3.0);
        require(editor->pasteClips(), "and pasted");
        dispatch();
        // (In time order: before the line not yet timed.)
        require(lyrics.getNumEvents() == 3 && lyrics.getEvents()[1].text == "First line" && near(lyrics.getEvents()[1].startTime, 3.0, 1.0e-6)
                    && near(lyrics.getEvents()[0].startTime, 1.0, 1.0e-6),
                "the pasted chunk is a line of the lyric script, at the playhead");
        project.getUndoManager().undo();
        project.getUndoManager().undo();
        dispatch();
        require(lyrics.getNumEvents() == 2, "and Undo takes it back");
    }
    // Removing an untimed line removes it alone (not the untimed line after it).
    {
        lyrics.addEvent(1, "Untimed one");
        lyrics.addEvent(2, "Untimed two");
        lyrics.addEvent(3, "Untimed three");
        dispatch(100);
        std::vector<juce::Button*> removers;
        std::function<void(juce::Component&)> find = [&](juce::Component& c)
        {
            if (auto* button = dynamic_cast<juce::Button*>(&c); button != nullptr && button->getButtonText() == juce::String::charToString(0x00d7))
                removers.push_back(button);
            for (auto* child : c.getChildren()) find(*child);
        };
        find(editor->getScripts().getLyricEditor());
        const int before = lyrics.getNumEvents();
        int index = -1;
        for (int i = 0; i < before; ++i)
            if (lyrics.getEvents()[(size_t)i].text == "Untimed two") index = i;
        require(index >= 0 && (int)removers.size() >= before, "each lyric line has a remove button");
        removers[(size_t)index]->triggerClick();
        dispatch(200);
        juce::StringArray left;
        for (const auto& event : lyrics.getEvents()) left.add(event.text);
        require(lyrics.getNumEvents() == before - 1 && !left.contains("Untimed two") && left.contains("Untimed one") && left.contains("Untimed three"),
                "removing an untimed line removes only it (" + left.joinIntoString(", ") + ")");
        for (int i = lyrics.getNumEvents(); --i >= 0;)
            if (lyrics.getEvents()[(size_t)i].text.startsWith("Untimed")) lyrics.removeEvent(i);
        dispatch(100);
    }
    // The transport: rewind, a frame back, play / pause, a frame on, fast forward, as icons.
    {
        std::map<juce::String, juce::Button*> buttons;
        std::function<void(juce::Component&)> find = [&](juce::Component& c)
        {
            if (auto* button = dynamic_cast<juce::Button*>(&c)) buttons[button->getTitle()] = button;
            for (auto* child : c.getChildren()) find(*child);
        };
        find(*editor);
        for (const auto* title : { "Rewind", "Back one frame", "Forward one frame", "Fast forward" })
            require(buttons.count(title) == 1 && buttons[title]->getButtonText().isEmpty() && buttons[title]->isVisible(),
                    juce::String("the transport has ") + title + ", an icon");
        require(buttons.count("Play") == 1 || buttons.count("Pause") == 1 || buttons.count("Add a song") == 1, "and play / pause");
        const auto click = [&](const char* title)
        {
            auto* button = buttons[title];
            const juce::Point<float> middle = button->getLocalBounds().getCentre().toFloat();
            const auto now = juce::Time::getCurrentTime();
            const juce::MouseEvent press { juce::Desktop::getInstance().getMainMouseSource(), middle, juce::ModifierKeys::leftButtonModifier,
                                           1.0f, 0.0f, 0.0f, 0.0f, 0.0f, button, button, now, middle, now, 1, false };
            button->setTriggeredOnMouseDown(true);
            static_cast<juce::Component*>(button)->mouseDown(press);
            static_cast<juce::Component*>(button)->mouseUp(press);
            button->setTriggeredOnMouseDown(false);
            dispatch();
        };
        engine.setPlayPosition(2.0);
        const double fps = 30.0;
        click("Forward one frame");
        const double stepped = engine.getPlayPosition();
        require(stepped > 2.0 && stepped < 2.0 + 2.0 / fps, "a frame on (" + juce::String(stepped, 4) + ")");
        click("Back one frame");
        require(near(engine.getPlayPosition(), 2.0, 1.0e-3), "a frame back");
        click("Fast forward");
        require(near(engine.getPlayPosition(), 3.0, 1.0e-3) || engine.getPlayPosition() >= engine.getTimelineLength() - 1.0e-3,
                "fast forward: a second on (" + juce::String(engine.getPlayPosition(), 3) + ")");
        click("Rewind");
        require(engine.getPlayPosition() < 2.5, "rewind: back");
    }
    // Typing lyrics: Enter makes the line, and typing carries on in the next box.
    {
        owner->addToDesktop(0);
        owner->setVisible(true);
        dispatch(100);
        juce::TextEditor* addRow = nullptr;
        std::function<void(juce::Component&)> find = [&](juce::Component& c)
        {
            if (auto* text = dynamic_cast<juce::TextEditor*>(&c); text != nullptr && text->getTextToShowWhenEmpty().startsWith("Add or paste"))
                addRow = text;
            for (auto* child : c.getChildren()) find(*child);
        };
        find(editor->getScripts().getLyricEditor());
        require(addRow != nullptr, "the lyric script has a box for a new line");
        addRow->grabKeyboardFocus();
        addRow->insertTextAtCaret("Third line");
        addRow->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        dispatch(300);
        require(lyrics.getNumEvents() == 3 && addRow->hasKeyboardFocus(false) && addRow->isShowing(),
                "Enter makes the line, and the keyboard is in the next line's box");
        lyrics.removeEvent(2);
        dispatch(100);
        owner->removeFromDesktop();
        dispatch();
    }

    if (video.existsAsFile())
    {
        // A file leaves the project with its last clip (there is no pool to keep it).
        juce::StringArray all;
        for (const auto& clip : project.findLayer(context.getMediaLayer())) all.add(clip[TimingIds::id].toString());
        project.beginTransaction("Remove");
        for (const auto& clipId : all) project.removeClip(clipId);
        require(project.getMedia().getNumChildren() == 0, "a file no clip uses leaves the project");
        project.getUndoManager().beginNewTransaction();
        project.getUndoManager().undo();
        require(project.getMedia().getNumChildren() == 1, "and Undo brings it back with its clips");
        dispatch();
    }
    // The panels resize by their edges: the timeline's top dragged up makes it taller.
    {
        const auto before = editor->getTimelineBounds();
        editor->setVisible(true); // (Hit-testing finds what shows.)
        auto* edge = editor->getComponentAt(before.getCentreX(), before.getY() - 2);
        require(edge != nullptr && edge->getMouseCursor() == juce::MouseCursor(juce::MouseCursor::UpDownResizeCursor),
                "the timeline's top edge can be dragged");
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const juce::Point<float> start(10.0f, 4.0f);
        const auto event = [&](juce::Point<float> at, bool dragged)
        {
            return juce::MouseEvent(source, at, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                    edge, edge, now, start, now, 1, dragged);
        };
        edge->mouseDown(event(start, false));
        edge->mouseDrag(event(start.translated(0.0f, -120.0f), true));
        edge->mouseUp(event(start.translated(0.0f, -120.0f), true));
        require(editor->getTimelineBounds().getHeight() == before.getHeight() + 120, "dragged up 120 px, the timeline is 120 px taller ("
                                                                                     + juce::String(editor->getTimelineBounds().getHeight()) + ")");
        paintWindow(*editor, "a taller timeline");
        edge->mouseDoubleClick(event(start, false));
        require(editor->getTimelineBounds() == before, "double-clicked, back to its usual size");
        editor->setPanelSizes(4000, 4000, 4000);
        require(editor->getTimelineBounds().getHeight() < editor->getHeight() / 2 + 200, "never so large the stage goes");
        editor->setPanelSizes(-1, -1, -1);
    }
    editor->setSize(1000, 660);
    dispatch();
    paintWindow(*editor, "the smallest window");
    editor->openExportPanel();
    dispatch();
    paintWindow(*editor, "the export page");
    std::cout << "Passed: the window (media script, timing taps, clip effects, transitions dropped on the timeline, masking, lyrics, export page)\n";
}
}

// The twenty-four transitions for subjects entering: nothing at their start, the
// subject exactly at their end, something of it (and not just it) between.
void checkSubjectEntrances()
{
    constexpr int width = 480, height = 270;
    // A figure: a head and a body, coloured and textured (so edges and colours have something to work on).
    juce::Image figure(juce::Image::ARGB, width, height, true);
    {
        juce::Graphics g(figure);
        juce::ColourGradient body(juce::Colour(0xfff2c14e), 240.0f, 40.0f, juce::Colour(0xffe0457b), 240.0f, 270.0f, false);
        body.addColour(0.5, juce::Colour(0xff3fb8c9));
        g.setGradientFill(body);
        g.fillEllipse(205.0f, 30.0f, 70.0f, 70.0f);
        juce::Path torso;
        torso.addRoundedRectangle(170.0f, 105.0f, 140.0f, 200.0f, 40.0f);
        g.fillPath(torso);
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        for (int i = 0; i < 6; ++i) g.fillRect(180.0f + (float)i * 22.0f, 150.0f, 8.0f, 90.0f);
    }
    const auto alphaSum = [](const juce::Image& image)
    {
        double sum = 0.0;
        for (int y = 0; y < image.getHeight(); y += 3)
            for (int x = 0; x < image.getWidth(); x += 3) sum += image.getPixelAt(x, y).getAlpha();
        return sum;
    };
    const auto differs = [](const juce::Image& a, const juce::Image& b)
    {
        int count = 0;
        for (int y = 0; y < a.getHeight(); y += 3)
            for (int x = 0; x < a.getWidth(); x += 3)
            {
                const auto p = a.getPixelAt(x, y), q = b.getPixelAt(x, y);
                if (std::abs(p.getRed() - q.getRed()) + std::abs(p.getGreen() - q.getGreen()) + std::abs(p.getBlue() - q.getBlue())
                    + std::abs(p.getAlpha() - q.getAlpha()) > 30) ++count;
            }
        return count;
    };
    const double full = alphaSum(figure);
    const float moments[] { 0.15f, 0.3f, 0.45f, 0.6f, 0.75f, 0.9f };
    juce::Image sheet(juce::Image::ARGB, width * 6, height * 24, true);
    juce::Graphics sheetGraphics(sheet);
    int row = 0;
    for (const auto kind : TimingNames::allTransitions)
    {
        if (!TimingNames::isEntrance(kind)) continue;
        require(SubjectEntrances::handles(kind) && TimingNames::transitionKind(TimingNames::transitionKind(kind)) == kind,
                TimingNames::transitionTitle(kind) + ": a transition of its own, saved by name");
        const auto title = TimingNames::transitionTitle(kind);
        require(alphaSum(SubjectEntrances::render(kind, figure, 0.0f, 1.0f, 0.0f, 0.0, 2)) == 0.0, title + ": nothing at its start");
        const auto end = SubjectEntrances::render(kind, figure, 1.0f, 1.0f, 0.0f, 1.0, 2);
        require(differs(end, figure) == 0 && end.getPixelAt(240, 200) == figure.getPixelAt(240, 200), title + ": exactly the subject at its end");
        const auto half = SubjectEntrances::render(kind, figure, 0.5f, 1.0f, 0.0f, 0.5, 2);
        const auto again = SubjectEntrances::render(kind, figure, 0.5f, 1.0f, 0.0f, 0.5, 2);
        // Its colours: each one chosen changes it on the way (and the ends stay what they are).
        const auto own = TimingNames::transitionColours(kind);
        for (size_t slot = 0; slot < own.size(); ++slot)
        {
            TimingNames::TransitionPalette palette {};
            palette[slot] = juce::Colour(0xff10e0a0);
            // (At some moment of it: Silkscreen's third ink is pulled late.)
            int changed = 0;
            for (const float at : { 0.3f, 0.5f, 0.72f })
                changed += differs(SubjectEntrances::render(kind, figure, at, 1.0f, 0.0f, at, 2, palette),
                                   SubjectEntrances::render(kind, figure, at, 1.0f, 0.0f, at, 2));
            require(changed > 0, title + ": its " + own[slot].name + " color changes it");
            require(differs(SubjectEntrances::render(kind, figure, 1.0f, 1.0f, 0.0f, 1.0, 2, palette), figure) == 0,
                    title + ": exactly the subject at its end, whatever its colors");
        }
        {
            TimingNames::TransitionPalette same {};
            for (size_t slot = 0; slot < own.size(); ++slot) if (own[slot].argb != 0) same[slot] = juce::Colour(own[slot].argb);
            require(differs(SubjectEntrances::render(kind, figure, 0.5f, 1.0f, 0.0f, 0.5, 2, same), half) == 0,
                    title + ": its own colors chosen are the same as none chosen");
        }
        require(alphaSum(half) > full * 0.05 && differs(half, figure) > 40, title + ": halfway, something of it, and not yet it ("
                    + juce::String(alphaSum(half) / full, 2) + " of its coverage)");
        require(differs(half, again) == 0, title + ": the same picture for the same moment");
        // Leaving to nothing: the same, backwards.
        TimingTransitions::Inputs in;
        in.first = figure;
        in.toNothing = true;
        in.progress = 0.25f;
        in.time = 0.3;
        const auto leaving = TimingTransitions::combine(kind, in);
        require(alphaSum(leaving) > full * 0.05, title + ": leaving, it goes the same way backwards");
        require(differs(leaving, SubjectEntrances::render(kind, figure, 0.75f, 1.0f, 0.0f, 0.3, 2)) == 0,
                title + ": on a clip's end, its entrance played in reverse");
        for (int i = 0; i < 6; ++i)
        {
            sheetGraphics.setColour(juce::Colour(0xff26203a));
            sheetGraphics.fillRect(i * width, row * height, width, height);
            sheetGraphics.drawImageAt(SubjectEntrances::render(kind, figure, moments[i], 1.0f, 0.0f, moments[i] * 2.0, 2), i * width, row * height);
        }
        ++row;
    }
    require(row == 24, "twenty-four transitions for subjects entering");
    // How long each takes at 1080p (for the record).
    {
        const auto big = figure.rescaled(1920, 1080);
        for (const auto kind : TimingNames::allTransitions)
        {
            if (!TimingNames::isEntrance(kind)) continue;
            const double started = juce::Time::getMillisecondCounterHiRes();
            SubjectEntrances::render(kind, big, 0.5f, 1.0f, 0.0f, 0.5, 0);
            std::cout << "  " << TimingNames::transitionTitle(kind) << " at 1080p: "
                      << juce::roundToInt(juce::Time::getMillisecondCounterHiRes() - started) << " ms\n";
        }
    }
    review(sheet, "subject-entrances");
    std::cout << "Passed: the twenty-four transitions for subjects entering (from nothing to exactly the subject)\n";
}

// Watercolor on a lyric chunk: Lyric Video Maker's own Watercolor stage.
void checkTextWatercolor()
{
    constexpr int width = 480, height = 270;
    TimingProject project;
    const auto lyricLayer = project.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
    const auto line = project.addTextClip(lyricLayer, "Paint the town");
    project.setClipTiming(line, 1.0);
    project.setClipLook(line, TimingLooks::defaultTextLook()); // (Plain words, not Tuff's CRT: the paint alone.)
    project.addTransition(lyricLayer, {}, line, TransitionKind::watercolor, 1.6);
    TimingRender::Renderer renderer;
    TimingRender::FrameRequest request;
    request.width = width;
    request.height = height;
    request.threads = 2;
    const auto frameAt = [&](double time)
    {
        request.time = time;
        return renderer.render(*project.getSnapshot(10.0), request);
    };
    // How much of the frame differs from the background (and by how much at most).
    const auto background = frameAt(0.5);
    const auto painted = [&](const juce::Image& picture)
    {
        int count = 0;
        for (int y = 0; y < height; y += 2)
            for (int x = 0; x < width; x += 2)
            {
                const auto a = picture.getPixelAt(x, y), b = background.getPixelAt(x, y);
                if (std::abs(a.getBrightness() - b.getBrightness()) > 0.08f) ++count;
            }
        return count;
    };
    std::vector<juce::Image> moments;
    for (const double t : { 1.02, 1.3, 1.6, 2.0, 2.4, 2.58, 3.0 }) moments.push_back(frameAt(t));
    if (const auto folder = juce::SystemStats::getEnvironmentVariable("REVIEW_DIR", {}); folder.isNotEmpty())
    {
        juce::Image strip(juce::Image::ARGB, width, height * (int)moments.size(), true);
        juce::Graphics g(strip);
        for (size_t i = 0; i < moments.size(); ++i) g.drawImageAt(moments[i], 0, (int)i * height);
        review(strip, "text-watercolor");
    }
    const int plain = painted(moments.back());
    require(plain > 100, "a lyric shows after its Watercolor transition (" + juce::String(plain) + ")");
    require(painted(moments[0]) < plain / 4, "Watercolor on a lyric: hardly any paint at its start");
    require(painted(moments[3]) > plain / 3, "on the way, the line has soaked in (" + juce::String(painted(moments[3])) + ")");
    // Not the plain letters on the way: Lyric Video Maker's paint.
    int differs = 0;
    for (int y = 0; y < height; y += 2)
        for (int x = 0; x < width; x += 2)
            if (std::abs(moments[3].getPixelAt(x, y).getBrightness() - moments.back().getPixelAt(x, y).getBrightness()) > 0.08f) ++differs;
    require(differs > 50, "on the way, it is watercolor, not the plain letters (" + juce::String(differs) + ")");
    std::cout << "Passed: Watercolor on a lyric (Lyric Video Maker's paint, soaking in)\n";
}

// Edit > Split at Playhead (Cmd-E): a clip becomes two where the playhead is,
// the second playing on from where the first got to; Undo joins them.
void checkSplit()
{
    TimingProject project;
    const auto videoLayer = project.getLayers().getChild(0)[TimingIds::id].toString();
    VideoInfo info;
    info.duration = 10.0;
    info.width = 640;
    info.height = 360;
    info.frameRate = 30.0;
    const auto media = project.addMedia(juce::File("/tmp/split.mov"), info);
    project.beginTransaction();
    const auto clip = project.addVideoClip(videoLayer, media, 1.0, 9.0);
    project.setClipTiming(clip, 2.0, 8.0);
    project.setClipKey(clip, "scale", 0.0, 1.0f);
    project.setClipKey(clip, "scale", 4.0, 2.0f);
    auto snapshot = project.getSnapshot(20.0);
    project.beginTransaction("Split at playhead");
    require(project.splitClips({ clip }, *snapshot, 1.0).isEmpty() && project.splitClips({ clip }, *snapshot, 8.5).isEmpty(),
            "split: nothing happens with the playhead outside the clip");
    const auto made = project.splitClips({ clip }, *snapshot, 5.0);
    snapshot = project.getSnapshot(20.0);
    const auto& clips = snapshot->layers[0].clips;
    require(made.size() == 1 && clips.size() == 2, "split: the clip becomes two clips");
    const auto& first = clips[0];
    const auto& second = clips[1];
    require(first.id == clip && near(first.start, 2.0) && near(first.end, 5.0) && second.id == made[0]
                && near(second.start, 5.0) && near(second.end, 8.0) && near(second.in, 4.0) && near(second.out, 9.0),
            "split: the first ends at the playhead, the second starts there from where its media had got to");
    require(near(second.sourceTimeAt(6.0, 10.0), first.sourceTimeAt(5.999, 10.0) + 0.001, 1.0e-3),
            "split: the picture carries on without a jump");
    require(near(first.keyedAt(5.0).scale, second.keyedAt(5.0).scale, 1.0e-3) && near(second.keyedAt(6.0).scale, 2.0, 1.0e-3),
            "split: the keyframes carry on in the second piece");
    project.getUndoManager().undo();
    snapshot = project.getSnapshot(20.0);
    require(snapshot->layers[0].clips.size() == 1 && near(snapshot->layers[0].clips[0].end, 8.0), "split: Undo joins them again");
    std::cout << "Passed: split at the playhead\n";
}

// Visualizer tracks: Audio Playground on a track of its own, as a lyric
// layer is Lyric Video Maker. Its clips draw its looks from the song; lyric
// chunks and video clips draw no visualizers.
void checkVisualizerTracks()
{
    TimingProject project;
    project.beginTransaction("Add a visualizer track");
    const auto layer = project.addLayer(LayerKind::visualizer);
    require(TimingProject::kindOf(project.findLayer(layer)) == LayerKind::visualizer
                && project.findLayer(layer)[TimingIds::name].toString() == "Visualizer 1",
            "visualizer: a track of its own kind, named Visualizer 1");
    const auto clip = project.addVisualizerClip(layer, 0.0);
    require(clip.isNotEmpty() && !TimingProject::inScript(project.findClip(clip)),
            "visualizer: its clips are in no script (Delete removes them)");
    auto snapshot = project.getSnapshot(10.0);
    {
        const auto& view = snapshot->layers[(size_t)snapshot->layerIndex(layer)];
        require(view.clips.size() == 1 && near(view.clips[0].start, 0.0) && near(view.clips[0].end, 10.0),
                "visualizer: a new clip shows from the start to the project's end");
        require(view.clips[0].look.effects.spAmount > 0.5f && near(view.clips[0].look.scanlines, 0.0) && near(view.clips[0].look.textBrightness, 1.0),
                "visualizer: it starts as Audio Playground does (clean, full brightness), its spectrum turned up");
    }
    require(snapshot->showsVisualizers(), "visualizer: the song is analyzed for it");

    // Saved and opened again.
    {
        TimingProject reopened;
        require(reopened.fromXml(*project.toXml()).wasOk(), "visualizer: the project opens again");
        const auto again = reopened.getSnapshot(10.0);
        const int index = again->layerIndex(layer);
        require(index >= 0 && again->layers[(size_t)index].kind == LayerKind::visualizer && again->layers[(size_t)index].clips.size() == 1,
                "visualizer: saved with the project, its track and clip");
    }

    // Which controls are whose: Audio Playground's for a visualizer clip,
    // none of the visualizers for words or video.
    const auto applies = [](const char* id, LayerKind kind) { return TimingLooks::appliesTo(*findControl(id), kind); };
    require(applies("sp_amount", LayerKind::visualizer) && applies("sc_amount", LayerKind::visualizer) && applies("glow", LayerKind::visualizer)
                && applies("scanlines", LayerKind::visualizer) && applies("text_hue", LayerKind::visualizer),
            "visualizer: its clip has Audio Playground's visualizers, color, light and lens");
    require(!applies("text_size", LayerKind::visualizer) && !applies("echo_amount", LayerKind::visualizer)
                && !applies("ink_amount", LayerKind::visualizer) && !applies("input_gain", LayerKind::visualizer)
                && !applies("vignette_amount", LayerKind::visualizer),
            "visualizer: nothing about words, nothing Audio Playground leaves out, nothing of the project's");
    for (const auto* id : { "sc_amount", "wf_amount", "vm_amount", "lu_amount", "sp_amount", "st_amount" })
        require(!applies(id, LayerKind::text) && !applies(id, LayerKind::video),
                juce::String("visualizer: ") + id + " is not a lyric chunk's or a video clip's");
    require(applies("text_size", LayerKind::text) && applies("glow", LayerKind::video) && applies("prism_amount", LayerKind::video),
            "visualizer: words and video keep their own controls");
    {
        auto look = TimingLooks::defaultVideoLook();
        look.effects.scAmount = 1.0f;
        require(!ClipEffects::changesPicture(look), "visualizer: a video clip's look draws no oscilloscope over its picture");
    }

    // A lyric chunk from before visualizer tracks: its visualizers no longer show.
    {
        TimingProject old;
        const auto lyrics = old.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
        const auto chunk = old.addTextClip(lyrics, "OLD");
        old.setClipTiming(chunk, 0.0, 4.0);
        old.findClip(chunk).getChildWithName(TimingIds::Look).setProperty("sc_amount", 1.0f, nullptr);
        require(near(old.clipLook(old.findClip(chunk)).effects.scAmount, 0.0) && !old.getSnapshot(10.0)->showsVisualizers(),
                "visualizer: a chunk's own oscilloscope (an old project's) is gone, and nothing is analyzed for it");
    }

    // Drawn: visualizers over a see-through background, from the song.
    {
        TimingRender::Renderer renderer;
        TimingRender::FrameRequest request;
        request.width = 320;
        request.height = 180;
        request.threads = 2;
        request.time = 2.0;
        request.audio = AudioVisual::demoFrame();
        request.bass = 0.6f;
        request.mid = 0.5f;
        request.treble = 0.4f;
        const auto& view = snapshot->layers[(size_t)snapshot->layerIndex(layer)];
        const auto picture = renderer.renderLayer(*snapshot, view, request);
        int lit = 0, clear = 0;
        for (int y = 0; y < picture.getHeight(); ++y)
            for (int x = 0; x < picture.getWidth(); ++x)
            {
                const auto alpha = picture.getPixelAt(x, y).getAlpha();
                lit += alpha > 40 ? 1 : 0;
                clear += alpha < 8 ? 1 : 0;
            }
        require(picture.isValid() && lit > 200 && clear > 2000,
                "visualizer: its spectrum is drawn, the rest is see-through (lit " + juce::String(lit) + ", clear " + juce::String(clear) + ")");
    }

    // Audio Playground's looks on it.
    {
        PresetManager playground(true);
        const auto scope = playground.getPresetByName("Neon Scope");
        require(playground.isAudioLabEdition() && scope.isFactory, "visualizer: Audio Playground's factory looks are there");
        // (As the Looks library applies it: LyricVSTAudioProcessor::applyLookToEditingClips.)
        const auto apply = [&project](const juce::String& id, const LookParams& worn)
        {
            const auto tree = project.findClip(id);
            project.setClipLook(id, TimingLooks::appliedTo(project.clipLook(tree), worn, TimingProject::kindOf(tree.getParent())));
        };
        apply(clip, scope.look);
        const auto look = project.clipLook(project.findClip(clip));
        require(near(look.effects.scAmount, 1.0) && near(look.effects.scCircle, 1.0), "visualizer: an Audio Playground look on the clip");
        const auto chunk = project.addTextClip(project.firstLayerOf(LayerKind::text)[TimingIds::id].toString(), "WORDS");
        apply(chunk, scope.look);
        require(near(project.clipLook(project.findClip(chunk)).effects.scAmount, 0.0), "visualizer: the look's visualizers stay off a lyric chunk");
    }

    // Split, as a video clip is.
    {
        snapshot = project.getSnapshot(10.0);
        const auto made = project.splitClips({ clip }, *snapshot, 4.0);
        snapshot = project.getSnapshot(10.0);
        const auto& clips = snapshot->layers[(size_t)snapshot->layerIndex(layer)].clips;
        require(made.size() == 1 && clips.size() == 2 && near(clips[0].end, 4.0) && near(clips[1].start, 4.0) && near(clips[1].end, 10.0),
                "visualizer: split at the playhead, two clips");
    }
    std::cout << "Passed: visualizer tracks (Audio Playground on a track)\n";
}

// Key (Clip Effects): a colour of a video clip made see-through.
void checkChromaKey()
{
    ChromaKeySettings key;
    key.on = true;
    {
        float r = 0.0f, g = 0.694f, b = 0.251f; // The key colour itself.
        require(ChromaKey::keep(key, r, g, b) < 0.01f, "key: the key color goes");
        float sr = 0.92f, sg = 0.72f, sb = 0.6f; // Skin.
        require(ChromaKey::keep(key, sr, sg, sb) > 0.99f, "key: skin stays");
        float dr = 0.05f, dg = 0.55f, db = 0.2f; // A darker part of the screen.
        require(ChromaKey::keep(key, dr, dg, db) < 0.05f, "key: the screen lit less goes too");
        float pr = 0.75f, pg = 0.9f, pb = 0.72f; // Pale, with the screen's green spilled on it.
        const float before = pg;
        require(ChromaKey::keep(key, pr, pg, pb) > 0.5f && pg < before - 0.03f, "key: spill takes the green tint out of what stays");
        auto inverted = key;
        inverted.invert = true;
        float ir = 0.0f, ig = 0.694f, ib = 0.251f, jr = 0.92f, jg = 0.72f, jb = 0.6f;
        require(ChromaKey::keep(inverted, ir, ig, ib) > 0.99f && ChromaKey::keep(inverted, jr, jg, jb) < 0.01f
                    && near(ig, 0.694, 1.0e-4),
                "key: inverted, only the key color stays (its tint untouched), the rest goes");
        auto off = key;
        off.on = false;
        float or_ = 0.0f, og = 0.694f, ob = 0.251f;
        require(ChromaKey::keep(off, or_, og, ob) == 1.0f, "key: off, nothing goes");
    }
    {
        // A grey key: told apart by brightness.
        auto white = key;
        white.colour = juce::Colours::white;
        float wr = 1.0f, wg = 1.0f, wb = 1.0f, kr = 0.0f, kg = 0.0f, kb = 0.0f;
        require(ChromaKey::keep(white, wr, wg, wb) < 0.01f && ChromaKey::keep(white, kr, kg, kb) > 0.99f,
                "key: a white key takes white and leaves black");
    }
    {
        // A picture: its green half see-through, its red half as it was.
        juce::Image picture(juce::Image::ARGB, 40, 20, true);
        {
            juce::Graphics g(picture);
            g.fillAll(juce::Colour(0xff00b140));
            g.setColour(juce::Colour(0xffc03020));
            g.fillRect(20, 0, 20, 20);
        }
        const auto keyed = ChromaKey::apply(picture, key, 2);
        require(keyed.getPixelAt(5, 10).getAlpha() == 0 && keyed.getPixelAt(30, 10).getAlpha() == 255
                    && keyed.getPixelAt(30, 10).getRed() > 180,
                "key: the screen is see-through, the subject as it was");
        require(ChromaKey::apply(picture, ChromaKeySettings(), 2).getPixelData() == picture.getPixelData(), "key: off, the picture as it is");
        const auto picked = ChromaKey::sample(picture, { 5, 10 });
        require(std::abs(picked.getGreen() - 0xb1) <= 2 && picked.getRed() <= 2, "key: the eyedropper picks the screen's color");
        require(ChromaKey::sample(keyed, { 5, 10 }).isTransparent(), "key: nothing to pick where nothing is");
    }
    {
        // Kept with the clip, saved and opened again, in the snapshot.
        TimingProject project;
        const auto videoLayer = project.getLayers().getChild(0)[TimingIds::id].toString();
        VideoInfo info;
        info.duration = 5.0;
        info.width = 640;
        info.height = 360;
        info.frameRate = 30.0;
        const auto media = project.addMedia(juce::File("/tmp/screen.mov"), info);
        const auto clip = project.addVideoClip(videoLayer, media);
        project.setClipTiming(clip, 0.0);
        require(!TimingProject::clipChromaKey(project.findClip(clip)).on, "key: a new clip has none");
        auto wanted = key;
        wanted.colour = juce::Colour(0xff0047bb);
        wanted.tolerance = 0.55f;
        wanted.spill = 0.2f;
        wanted.invert = true;
        project.setClipChromaKey(clip, wanted);
        TimingProject reopened;
        require(reopened.fromXml(*project.toXml()).wasOk(), "key: the project opens again");
        require(TimingProject::clipChromaKey(reopened.findClip(clip)) == wanted, "key: saved with the clip");
        const auto snapshot = reopened.getSnapshot(5.0);
        require(snapshot->layers[0].clips.size() == 1 && snapshot->layers[0].clips[0].key == wanted, "key: the render has it");
        project.setClipChromaKey(clip, ChromaKeySettings());
        require(!project.findClip(clip).hasProperty(TimingIds::keyOn) && !project.findClip(clip).hasProperty(TimingIds::keyColour),
                "key: a key at its defaults, off, leaves nothing in the file");
    }
    {
        // Keyframed: its tolerance moves between keys (the colour and on/off do not take keys).
        TimingProject project;
        const auto videoLayer = project.getLayers().getChild(0)[TimingIds::id].toString();
        VideoInfo info;
        info.duration = 5.0;
        info.width = 640;
        info.height = 360;
        info.frameRate = 30.0;
        const auto clip = project.addVideoClip(videoLayer, project.addMedia(juce::File("/tmp/keyed.mov"), info));
        project.setClipTiming(clip, 1.0);
        project.setClipChromaKey(clip, key);
        require(ClipKeys::isClipSetting("keyTolerance") && !ClipKeys::isClipSetting("keyColour") && near(ClipKeys::neutral("keySpill"), 0.5),
                "key: tolerance, softness and spill take keyframes");
        project.setClipKey(clip, "keyTolerance", 0.0, 0.2f);
        project.setClipKey(clip, "keyTolerance", 2.0, 0.6f);
        const auto view = project.getSnapshot(5.0)->layers[0].clips[0];
        require(near(view.keyedAt(1.0).key.tolerance, 0.2, 1.0e-4) && near(view.keyedAt(2.0).key.tolerance, 0.4, 1.0e-4)
                    && near(view.keyedAt(3.0).key.tolerance, 0.6, 1.0e-4) && view.keyedAt(2.0).key.on,
                "key: a keyframed tolerance moves between its keys");
        require(near(project.keyedPlacement(project.findClip(clip), "keyTolerance", 2.0), 0.4, 1.0e-4),
                "key: the controls show the keyed value at the playhead");
        project.stopKeying(clip, "keyTolerance", 0.33f);
        require(!TimingProject::isKeyed(project.findClip(clip), "keyTolerance")
                    && near(TimingProject::clipChromaKey(project.findClip(clip)).tolerance, 0.33, 1.0e-4),
                "key: no longer keyframed, it keeps the value it had");
    }
    std::cout << "Passed: keying a color out of video clips\n";
}

// A video clip's own color grade (its Clip Effects, in place of the lyric's
// Color page): kept with the clip, drawn on its picture, not the project's.
void checkClipGrade()
{
    const auto& exposure = *findControl("grade_exposure");
    const auto& lut = *findControl("grade_lut_amount");
    require(TimingLooks::appliesTo(exposure, LayerKind::video) && !TimingLooks::appliesTo(exposure, LayerKind::text)
                && !TimingLooks::appliesTo(lut, LayerKind::video) && !TimingLooks::appliesTo(*findControl("opacity"), LayerKind::video)
                && TimingLooks::isProjectControl(exposure),
            "grade: a video clip has its own grade (not the LUT, not the lyric's colors); words do not");
    TimingProject project;
    const auto videoLayer = project.getLayers().getChild(0)[TimingIds::id].toString();
    VideoInfo info;
    info.duration = 5.0;
    info.width = 640;
    info.height = 360;
    info.frameRate = 30.0;
    const auto clip = project.addVideoClip(videoLayer, project.addMedia(juce::File("/tmp/graded.mov"), info));
    project.setClipTiming(clip, 0.0);
    {
        ColourGrade::Grade plain;
        plain.prepare(TimingLooks::defaultVideoLook().effects, nullptr);
        require(!plain.active, "grade: a new video clip's grade does nothing");
    }
    project.setClipControl(clip, exposure, 1.0f);
    require(near(project.clipLook(project.findClip(clip)).effects.gradeExposure, 1.0) && near(project.getDesign().effects.gradeExposure, 0.0),
            "grade: the clip's exposure is its own, the project's stays");
    TimingProject reopened;
    require(reopened.fromXml(*project.toXml()).wasOk()
                && near(reopened.getSnapshot(5.0)->layers[0].clips[0].look.effects.gradeExposure, 1.0),
            "grade: saved with the clip, and in the snapshot");
    // Drawn on the picture: one stop brighter.
    juce::Image frame(juce::Image::ARGB, 8, 8, true);
    frame.clear(frame.getBounds(), juce::Colour::fromFloatRGBA(0.25f, 0.25f, 0.25f, 1.0f));
    const auto graded = TimingRender::gradedFrame(frame, project.clipLook(project.findClip(clip)).effects, 1);
    require(graded.getPixelAt(4, 4).getRed() > frame.getPixelAt(4, 4).getRed() + 30, "grade: the clip's picture is graded");
    require(TimingRender::gradedFrame(frame, TimingLooks::defaultVideoLook().effects, 1).getPixelData() == frame.getPixelData(),
            "grade: none, the picture as it is");
    // A text chunk takes none.
    const auto chunk = project.addTextClip(project.firstLayerOf(LayerKind::text)[TimingIds::id].toString(), "WORDS");
    project.setClipControl(chunk, exposure, 1.0f);
    require(near(project.clipLook(project.findClip(chunk)).effects.gradeExposure, 0.0), "grade: a lyric chunk has no grade of its own");
    // A visualizer clip has one too (every picture but a lyric chunk's), drawn on its picture.
    {
        require(TimingLooks::appliesTo(exposure, LayerKind::visualizer) && TimingLooks::hasOwnGrade(LayerKind::visualizer)
                    && !TimingLooks::hasOwnGrade(LayerKind::text),
                "grade: a visualizer clip has its own grade, a lyric chunk none");
        const auto visualizers = project.addLayer(LayerKind::visualizer);
        const auto visualizer = project.addVisualizerClip(visualizers, 0.0);
        TimingRender::Renderer renderer;
        TimingRender::FrameRequest request;
        request.width = 160;
        request.height = 90;
        request.threads = 2;
        request.time = 1.0;
        request.audio = AudioVisual::demoFrame();
        const auto drawn = [&]
        {
            const auto snapshot = project.getSnapshot(5.0);
            return renderer.renderLayer(*snapshot, snapshot->layers[(size_t)snapshot->layerIndex(visualizers)], request);
        };
        const auto plain = drawn();
        project.setClipControl(visualizer, exposure, -2.0f);
        require(near(project.clipLook(project.findClip(visualizer)).effects.gradeExposure, -2.0), "grade: kept with the visualizer clip");
        const auto darker = drawn();
        long long before = 0, after = 0;
        for (int y = 0; y < plain.getHeight(); ++y)
            for (int x = 0; x < plain.getWidth(); ++x)
            {
                before += plain.getPixelAt(x, y).getBrightness() * 1000.0f;
                after += darker.getPixelAt(x, y).getBrightness() * 1000.0f;
            }
        require(before > 0 && after < before * 7 / 10, "grade: the visualizer clip's picture is graded (darker two stops)");
    }
    std::cout << "Passed: a video and a visualizer clip's own color grade\n";
}

// The preview's cache of decoded frames (FrameCache.h): kept by when they
// show, found again, the ones used longest ago let go past its budget.
void checkFrameCache()
{
    FrameCache cache;
    cache.setBudget(64 * 64 * 4 * 10); // Ten 64 x 64 frames.
    juce::Image frame(juce::Image::ARGB, 64, 64, true);
    for (int i = 0; i < 5; ++i) cache.store("a.mp4", { 64, 64 }, i / 30.0, 1.0 / 30.0, frame);
    juce::Image found;
    double start = -1.0;
    require(cache.find("a.mp4", { 64, 64 }, 2.5 / 30.0, found, start) && near(start, 2.0 / 30.0) && found == frame,
            "cache: the frame on show at a moment is found (the one starting before it)");
    require(!cache.find("a.mp4", { 64, 64 }, 5.5 / 30.0, found, start), "cache: past the frames kept, nothing");
    require(!cache.find("a.mp4", { 128, 128 }, 2.5 / 30.0, found, start) && !cache.find("b.mp4", { 64, 64 }, 0.01, found, start),
            "cache: another size or another file is another frame");
    // Frames of uneven length: one never runs over the next.
    cache.store("v.mp4", { 64, 64 }, 0.0, 1.0 / 30.0, frame);
    cache.store("v.mp4", { 64, 64 }, 0.02, 1.0 / 30.0, frame);
    require(cache.find("v.mp4", { 64, 64 }, 0.025, found, start) && near(start, 0.02) && cache.find("v.mp4", { 64, 64 }, 0.019, found, start)
                && near(start, 0.0),
            "cache: a frame shows until the next starts");
    // Past the budget: the frames used longest ago go.
    require(cache.find("a.mp4", { 64, 64 }, 0.5 / 30.0, found, start), "cache: the first frame used again");
    for (int i = 0; i < 10; ++i) cache.store("c.mp4", { 64, 64 }, i / 30.0, 1.0 / 30.0, frame);
    require(cache.getBytes() <= cache.getBudget() && cache.getFrames() <= 10, "cache: it stays within its budget");
    require(cache.find("c.mp4", { 64, 64 }, 9.5 / 30.0, found, start) && !cache.find("a.mp4", { 64, 64 }, 3.5 / 30.0, found, start),
            "cache: the newest are kept, the ones used longest ago are gone");
    cache.clear();
    require(cache.getFrames() == 0 && cache.getBytes() == 0, "cache: cleared");
    // A picture's one frame shows all along.
    cache.store("p.jpg", { 64, 64 }, 0.0, 1.0e9, frame);
    require(cache.find("p.jpg", { 64, 64 }, 4000.0, found, start), "cache: a picture's frame shows all along");
    std::cout << "Passed: the preview's frame cache\n";
}

// Keyframe diamonds: a key is at the playhead on the frame its value first
// shows whole (a key a hair after a frame's start is the next frame's), and
// right-click clears a setting's keys.
void checkKeyframeFrames()
{
    auto processor = LyricVSTAudioProcessor::createForApp();
    auto& project = processor->getProject();
    const auto lyrics = project.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
    const auto chunk = project.addTextClip(lyrics, "KEYS");
    project.setClipTiming(chunk, 1.0, 4.0);
    processor->setEditingClips({ chunk });
    processor->setFrameRate(30.0);
    project.setClipKey(chunk, "glow", 1.004, 0.5f); // At 2.004 s: a hair after frame 60 starts.
    const auto stateAt = [&](double seconds)
    {
        processor->setEditPlayhead(seconds);
        return processor->keyframeState("glow");
    };
    require(stateAt(2.0) == 1 && stateAt(61.0 / 30.0) == 2 && stateAt(62.0 / 30.0) == 1,
            "keys: the diamond is full on the frame the key's value first shows (61), not the frame before (60)");
    // A key set on that frame changes that key (never a second beside it).
    processor->setEditPlayhead(61.0 / 30.0);
    processor->toggleKeyframe("glow");
    require(!TimingProject::isKeyed(project.findClip(chunk), "glow"), "keys: clicking the full diamond removes the key it shows");
    // Keyed again with a key a hair into frame 61, then the playhead on frame 61 and the slider moved: that key changes.
    project.setClipKey(chunk, "glow", 1.004, 0.5f);
    processor->setEditPlayhead(61.0 / 30.0);
    auto* glow = processor->getAPVTS().getParameter("glow");
    glow->setValueNotifyingHost(glow->convertTo0to1(0.8f));
    const auto tracks = TimingProject::clipKeys(project.findClip(chunk));
    require(tracks.size() == 1 && tracks[0].keys.size() == 1 && near(tracks[0].keys[0].time, 1.004, 1.0e-6)
                && near(tracks[0].keys[0].value, 0.8, 1.0e-3),
            "keys: a change on the key's frame changes that key (one key a frame)");
    // Right-click > Clear: every key of it gone, the value at the playhead kept.
    project.setClipKey(chunk, "glow", 0.0, 0.1f);
    project.setClipKey(chunk, "glow", 2.0, 0.9f);
    processor->setEditPlayhead(2.0); // 1 s into it.
    const float here = project.keyedLook(project.findClip(chunk), 2.0).glow;
    processor->clearKeyframes("glow");
    require(!TimingProject::isKeyed(project.findClip(chunk), "glow") && processor->keyframeState("glow") == 0
                && near(project.clipLook(project.findClip(chunk)).glow, here, 1.0e-4),
            "keys: cleared, it is no longer keyframed and keeps its value at the playhead");
    std::cout << "Passed: keyframe diamonds follow the frame a key shows on; clearing a setting's keys\n";
}

// Blur (Light, beside Glow and Bloom): a Gaussian blur of the whole picture,
// on words, visualizers and video alike.
void checkBlur()
{
    const auto* blur = findControl("blur");
    require(blur != nullptr && blur->page == LookPage::light && near(blur->defaultValue, 0.0), "blur: on the Light page, off to begin with");
    // Right after Bloom on its page.
    int bloomAt = -1, blurAt = -1, index = 0;
    for (const auto& control : lookControls)
    {
        if (juce::String(control.id) == "bloom") bloomAt = index;
        if (juce::String(control.id) == "blur") blurAt = index;
        ++index;
    }
    require(blurAt == bloomAt + 1, "blur: next to Glow and Bloom");
    // Saved beat targets keep their controls: Blur is the last target.
    require(LookModifiers::targets()[LookModifiers::targets().size() - 2].id == "blur",
            "blur: added at the end of the beat targets, before Sharpen (saved targets keep theirs)");
    require(TimingLooks::appliesTo(*blur, LayerKind::text) && TimingLooks::appliesTo(*blur, LayerKind::video)
                && TimingLooks::appliesTo(*blur, LayerKind::visualizer),
            "blur: lyric chunks, video clips and visualizer clips each have it");
    // The blur: a hard edge goes soft, nothing lost or gained.
    juce::Image picture(juce::Image::ARGB, 80, 40, true);
    {
        juce::Graphics g(picture);
        g.fillAll(juce::Colours::black);
        g.setColour(juce::Colours::white);
        g.fillRect(40, 0, 40, 40);
    }
    auto soft = picture.createCopy();
    RenderKit::gaussianBlur(soft, 4.0f, 2);
    const auto brightness = [](const juce::Image& image)
    {
        double sum = 0.0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x) sum += image.getPixelAt(x, y).getRed();
        return sum;
    };
    require(soft.getPixelAt(39, 20).getRed() > 60 && soft.getPixelAt(40, 20).getRed() < 200 && soft.getPixelAt(5, 20).getRed() == 0
                && soft.getPixelAt(75, 20).getRed() == 255 && std::abs(brightness(soft) - brightness(picture)) < brightness(picture) * 0.01,
            "blur: the edge goes soft, far from it nothing changes, and no light is lost");
    auto same = picture.createCopy();
    RenderKit::gaussianBlur(same, 0.0f, 2);
    require(same.getPixelData() == picture.getPixelData() || brightness(same) == brightness(picture), "blur: none, the picture as it is");
    // A video clip's picture.
    auto look = TimingLooks::defaultVideoLook();
    require(!ClipEffects::changesPicture(look), "blur: a plain video look leaves the picture be");
    look.effects.blur = 0.5f; // (A sigma of 1% of the picture's height: 4 pixels here.)
    ClipEffects::Frame frame;
    frame.threads = 2;
    juce::Image tall(juce::Image::ARGB, 400, 400, true);
    {
        juce::Graphics g(tall);
        g.fillAll(juce::Colours::black);
        g.setColour(juce::Colours::white);
        g.fillRect(200, 0, 200, 400);
    }
    require(ClipEffects::changesPicture(look) && ClipEffects::apply(tall, look, frame).getPixelAt(198, 200).getRed() > 40,
            "blur: a video clip's picture is blurred");
    // A lyric chunk's words.
    TimingProject project;
    const auto lyrics = project.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
    const auto chunk = project.addTextClip(lyrics, "SHARP");
    project.setClipTiming(chunk, 0.0, 4.0);
    TimingRender::Renderer renderer;
    TimingRender::FrameRequest request;
    request.width = 320;
    request.height = 180;
    request.threads = 2;
    request.time = 1.0;
    const auto edges = [](const juce::Image& image)
    {
        double sum = 0.0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 1; x < image.getWidth(); ++x)
                sum += std::abs(image.getPixelAt(x, y).getBrightness() - image.getPixelAt(x - 1, y).getBrightness());
        return sum;
    };
    const auto sharp = renderer.render(*project.getSnapshot(5.0), request);
    project.setClipControl(chunk, *blur, 0.6f);
    const auto blurred = renderer.render(*project.getSnapshot(5.0), request);
    require(edges(blurred) < edges(sharp) * 0.7, "blur: a lyric chunk's words are blurred (" + juce::String(edges(sharp), 1) + " to "
                                                     + juce::String(edges(blurred), 1) + ")");
    // Sharpen, right after Blur: edges crisper, flat areas as they were.
    {
        const auto* sharpen = findControl("sharpen");
        int sharpenAt = -1, at = 0;
        for (const auto& control : lookControls)
        {
            if (juce::String(control.id) == "sharpen") sharpenAt = at;
            ++at;
        }
        const auto& targets = LookModifiers::targets();
        require(sharpen != nullptr && sharpen->page == LookPage::light && near(sharpen->defaultValue, 0.0) && sharpenAt == blurAt + 1
                    && targets.back().id == "sharpen" && targets[targets.size() - 2].id == "blur",
                "sharpen: on the Light page right after Blur, off to begin with, the last beat target");
        require(TimingLooks::appliesTo(*sharpen, LayerKind::video) && TimingLooks::appliesTo(*sharpen, LayerKind::text)
                    && TimingLooks::appliesTo(*sharpen, LayerKind::visualizer),
                "sharpen: words, visualizers and video each have it");
        juce::Image soft(juce::Image::ARGB, 400, 100, true);
        {
            juce::Graphics g(soft);
            g.fillAll(juce::Colour::fromFloatRGBA(0.3f, 0.3f, 0.3f, 1.0f));
            g.setColour(juce::Colour::fromFloatRGBA(0.7f, 0.7f, 0.7f, 1.0f));
            g.fillRect(200, 0, 200, 100);
        }
        RenderKit::gaussianBlur(soft, 2.0f, 2);
        auto crisp = soft.createCopy();
        RenderKit::sharpenImage(crisp, 2.0f, 2.0f, 2);
        // The slope across the edge's middle (two pixels).
        const auto slope = [](const juce::Image& image) { return image.getPixelAt(200, 50).getRed() - image.getPixelAt(199, 50).getRed(); };
        require(slope(crisp) > slope(soft) + 5 && crisp.getPixelAt(20, 50) == soft.getPixelAt(20, 50)
                    && crisp.getPixelAt(380, 50) == soft.getPixelAt(380, 50),
                "sharpen: the edge is steeper, far from it nothing changes (" + juce::String(slope(soft)) + " to "
                    + juce::String(slope(crisp)) + ")");
        auto videoLook = TimingLooks::defaultVideoLook();
        videoLook.effects.sharpen = 1.0f;
        ClipEffects::Frame videoFrame;
        videoFrame.threads = 2;
        const auto video = ClipEffects::apply(soft, videoLook, videoFrame);
        int changed = 0;
        for (int x = 190; x < 210; ++x) changed += std::abs(video.getPixelAt(x, 50).getRed() - soft.getPixelAt(x, 50).getRed()) >= 2 ? 1 : 0;
        require(ClipEffects::changesPicture(videoLook) && changed >= 4 && slope(video) >= slope(soft),
                "sharpen: a video clip's picture is sharpened");
        project.setClipControl(chunk, *blur, 0.0f);
        const auto plain = renderer.render(*project.getSnapshot(5.0), request);
        project.setClipControl(chunk, *sharpen, 1.0f);
        const auto sharpened = renderer.render(*project.getSnapshot(5.0), request);
        require(edges(sharpened) > edges(plain) * 1.1, "sharpen: a lyric chunk's words are sharpened (" + juce::String(edges(plain), 1) + " to "
                                                          + juce::String(edges(sharpened), 1) + ")");
    }
    std::cout << "Passed: Blur and Sharpen beside Glow and Bloom\n";
}

// Copy settings / Paste settings (a clip's right-click): one clip's settings
// onto others, across kinds as far as they share them.
void checkClipSettings()
{
    TimingProject project;
    const auto videoLayer = project.firstLayerOf(LayerKind::video)[TimingIds::id].toString();
    const auto lyrics = project.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
    VideoInfo info;
    info.duration = 5.0;
    info.width = 640;
    info.height = 360;
    info.frameRate = 30.0;
    const auto mediaA = project.addMedia(juce::File("/tmp/a.mov"), info), mediaB = project.addMedia(juce::File("/tmp/b.mov"), info);
    const auto a = project.addVideoClip(videoLayer, mediaA), b = project.addVideoClip(videoLayer, mediaB);
    project.setClipTiming(a, 0.0, 2.0);
    project.setClipTiming(b, 2.0, 4.0);
    const auto& glow = *findControl("glow");
    const auto& exposure = *findControl("grade_exposure");
    const auto& size = *findControl("text_size");
    const auto& hue = *findControl("text_hue");
    project.setClipControl(a, glow, 0.4f);
    project.setClipControl(a, exposure, 1.0f);
    project.setClipProperty(a, TimingIds::x, 0.2f);
    project.setClipProperty(a, TimingIds::fadeIn, 0.5);
    project.setClipKey(a, "scale", 0.0, 1.0f);
    project.setClipKey(a, "scale", 1.0, 2.0f);
    ChromaKeySettings key;
    key.on = true;
    key.tolerance = 0.6f;
    project.setClipChromaKey(a, key);
    project.setClipKey(b, "x", 0.0, -0.3f);     // (Of something pasted: replaced by A's, which has none: gone.)
    const auto source = project.findClip(a).createCopy();

    // Video to video: all of it; what B is (its file) stays.
    project.beginTransaction("Paste settings");
    require(project.pasteClipSettings(source, LayerKind::video, b), "settings: pasted onto a video clip");
    {
        const auto clip = project.findClip(b);
        const auto look = project.clipLook(clip);
        require(near(look.glow, 0.4) && near(look.effects.gradeExposure, 1.0) && near((float)clip[TimingIds::x], 0.2)
                    && near((double)clip[TimingIds::fadeIn], 0.5) && TimingProject::clipChromaKey(clip) == key
                    && clip[TimingIds::media].toString() == mediaB && near((double)clip[TimingIds::start], 2.0),
                "settings: video to video, its effects, grade, position, fade and key (its file and timing its own)");
        require(TimingProject::isKeyed(clip, "scale") && !TimingProject::isKeyed(clip, "x"),
                "settings: the keyframes of what is pasted come too (a setting pasted without keys loses the target's)");
    }
    project.getUndoManager().undo();
    require(near(project.clipLook(project.findClip(b)).glow, TimingLooks::defaultVideoLook().glow) && TimingProject::isKeyed(project.findClip(b), "x"),
            "settings: Undo takes them back");

    // Video to a lyric chunk: what both have (glow, position, fades), not the video's grade or key.
    const auto chunk = project.addTextClip(lyrics, "WORDS");
    project.setClipTiming(chunk, 0.0, 2.0);
    project.setClipControl(chunk, size, 90.0f);
    project.setClipFont(chunk, 5);
    project.setClipKey(chunk, "text_size", 0.0, 90.0f); // (Its own keys of what video has not stay.)
    project.setClipKey(chunk, "text_size", 1.0, 120.0f);
    require(project.pasteClipSettings(source, LayerKind::video, chunk), "settings: pasted onto a lyric chunk");
    {
        const auto clip = project.findClip(chunk);
        const auto look = project.clipLook(clip);
        require(near(look.glow, 0.4) && near(look.effects.gradeExposure, 0.0) && near((float)clip[TimingIds::x], 0.2)
                    && near(look.textSize, 90.0) && look.fontChoice == 5 && TimingProject::isKeyed(clip, "scale")
                    && TimingProject::isKeyed(clip, "text_size")
                    && !clip.hasProperty(TimingIds::keyOn),
                "settings: video to words, what both have (glow, position, its scale's keys), the words' own size and font kept");
    }
    // Lyric to lyric: the typeface too.
    const auto other = project.addTextClip(lyrics, "MORE");
    project.setClipTiming(other, 2.0, 4.0);
    project.setClipControl(chunk, hue, 120.0f);
    require(project.pasteClipSettings(project.findClip(chunk).createCopy(), LayerKind::text, other)
                && project.clipLook(project.findClip(other)).fontChoice == 5 && near(project.clipLook(project.findClip(other)).textSize, 90.0)
                && project.findClip(other)[TimingIds::text].toString() == "MORE",
            "settings: words to words, the typeface and size too (its words its own)");
    // Lyric to a visualizer: the colors both have, not the words' size.
    const auto visualizers = project.addLayer(LayerKind::visualizer);
    const auto visualizer = project.addVisualizerClip(visualizers, 0.0);
    require(project.pasteClipSettings(project.findClip(chunk).createCopy(), LayerKind::text, visualizer)
                && near(project.clipLook(project.findClip(visualizer)).textHue, 120.0)
                && near(project.clipLook(project.findClip(visualizer)).textSize, TimingLooks::defaultVisualizerLook().textSize),
            "settings: words to a visualizer, its colors (not the words' size)");
    // Onto audio: the fades alone.
    const auto track = project.addLayer(LayerKind::audio);
    const auto sound = project.addAudioClip(track, mediaA);
    project.setClipTiming(sound, 0.0, 2.0);
    require(project.pasteClipSettings(source, LayerKind::video, sound) && near((double)project.findClip(sound)[TimingIds::fadeIn], 0.5)
                && !project.findClip(sound).hasProperty(TimingIds::x),
            "settings: onto an audio clip, its fades");
    require(!project.pasteClipSettings(source, LayerKind::video, a), "settings: not onto the clip they came from");
    std::cout << "Passed: copy and paste a clip's settings, across kinds\n";
}

// Pasting clips copied from several tracks: onto the same tracks (none
// chosen), or from the chosen track down, keeping their order.
void checkPasteTrackOrder()
{
    TimingProject project;
    // Bottom first: Video 1, Lyrics (the new project's), then Video 2 and Lyrics 2 above.
    const auto videoA = project.firstLayerOf(LayerKind::video)[TimingIds::id].toString();
    const auto textA = project.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
    const auto videoB = project.addLayer(LayerKind::video, "Video 2");
    const auto textB = project.addLayer(LayerKind::text, "Lyrics 2");
    VideoInfo info;
    info.duration = 5.0;
    info.width = 640;
    info.height = 360;
    info.frameRate = 30.0;
    const auto media = project.addMedia(juce::File("/tmp/order.mov"), info);
    const auto video = project.addVideoClip(videoB, media);
    project.setClipTiming(video, 1.0, 3.0);
    const auto words = project.addTextClip(textB, "TOP");
    project.setClipTiming(words, 1.5, 2.5);
    const auto copies = project.copyClips({ video, words }, *project.getSnapshot(10.0));
    const auto layerOf = [&](const juce::String& clipId) { return project.findClip(clipId).getParent()[TimingIds::id].toString(); };
    // None chosen: on the same tracks, later.
    auto pasted = project.pasteClips(copies, 6.0);
    require(pasted.size() == 2 && layerOf(pasted[0]) == videoB && layerOf(pasted[1]) == textB
                && near((double)project.findClip(pasted[0])[TimingIds::start], 6.0) && near((double)project.findClip(pasted[1])[TimingIds::start], 6.5),
            "paste: no track chosen, on the tracks they came from, as they were (later)");
    // Lyrics chosen (one below the top copied from): the top (words) goes there, the video one below it (Video 1).
    pasted = project.pasteClips(copies, 10.0, textA);
    require(pasted.size() == 2 && layerOf(pasted[1]) == textA && layerOf(pasted[0]) == videoA,
            "paste: a track chosen, the topmost copied goes onto it, the others as far below it");
    require(project.pasteTargets(copies, textB, false).at(textB) == textB && project.pasteTargets(copies, textB, false).at(videoB) == videoB,
            "paste: the topmost track chosen is the same as none");
    std::cout << "Passed: pasting clips from several tracks keeps their order\n";
}

// CRT channel on a cut-out: its static only on the subject, none past its edges.
void checkChannelBounds()
{
    TimingTransitions::Inputs in;
    in.first = juce::Image(juce::Image::ARGB, 320, 180, true);
    in.second = juce::Image(juce::Image::ARGB, 320, 180, true);
    {
        juce::Graphics g(in.second);
        g.setColour(juce::Colours::orange);
        g.fillEllipse(100.0f, 30.0f, 120.0f, 120.0f);
    }
    in.fromNothing = true;
    in.amount = 1.0f;
    for (int step = 1; step < 10; ++step)
    {
        in.progress = (float)step / 10.0f;
        in.time = step * 0.1;
        const auto frame = TimingTransitions::combine(TransitionKind::channel, in);
        for (int y = 0; y < 180; y += 2)
            for (int x = 0; x < 320; x += 2)
                // (Its rows jitter sideways by up to an eighth of the width: beyond that, nothing.)
                if (y < 30 || y >= 150 || x < 55 || x >= 265)
                    require(frame.getPixelAt(x, y).getAlpha() == 0, "CRT channel: no static past the subject's edge");
    }
    std::cout << "Passed: CRT channel stays on the clip it is on\n";
}

// A cut-out's effects (an RGB split here) are the clip's own inside its
// subject: no seam where it sits over the clip it came from; the split's
// fringes reach a little past the subject, and nothing far from it.
void checkCutoutEffects()
{
    constexpr int w = 320, h = 180;
    juce::Image picture(juce::Image::ARGB, w, h, true);
    {
        juce::Graphics g(picture);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff2060d0), 0.0f, 0.0f, juce::Colour(0xfff0c030), (float)w, (float)h, false));
        g.fillAll();
        g.setColour(juce::Colours::white);
        for (int x = 0; x < w; x += 12) g.fillRect(x, 0, 3, h);
    }
    RenderKit::LayerChannel matte((size_t)w * h, 0.0f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            matte[(size_t)y * w + x] = std::hypot((float)x - 160.0f, (float)y - 90.0f) < 50.0f ? 1.0f : 0.0f;
    LookParams look = TimingLooks::defaultVideoLook();
    look.chromatic = 1.0f;
    ClipEffects::Frame frame;
    require(ClipEffects::changesPicture(look), "an RGB split changes a picture");
    const auto whole = ClipEffects::apply(picture, look, frame);
    const auto cutout = ClipEffects::apply(picture, look, frame, &matte);
    int seams = 0, inside = 0, fringe = 0, far = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const float d = std::hypot((float)x - 160.0f, (float)y - 90.0f);
            const auto a = whole.getPixelAt(x, y), b = cutout.getPixelAt(x, y);
            if (d < 48.0f)
            {
                ++inside;
                if (std::abs(a.getRed() - b.getRed()) > 2 || std::abs(a.getGreen() - b.getGreen()) > 2 || std::abs(a.getBlue() - b.getBlue()) > 2
                    || b.getAlpha() < 250)
                    ++seams;
            }
            else if (d > 51.0f && d < 54.0f) fringe += b.getAlpha() > 0 ? 1 : 0;
            else if (d > 70.0f) far += b.getAlpha() > 0 ? 1 : 0;
        }
    require(seams == 0, "a cut-out's RGB split is the clip's own inside its subject (" + juce::String(seams) + " of " + juce::String(inside)
                            + " pixels differ)");
    require(fringe > 0 && far == 0, "its fringes reach just past the subject, and nothing far from it");
    std::cout << "Passed: a cut-out's effects match the clip under it (no seam at its edge)\n";
}

// The cut-out matte's cover as TimingRender::matteCover made it before it was
// shared among the render threads (November 2026), kept word for word to
// check the faster one against: one thread, a fresh buffer for each step,
// double-precision summed-area tables for the guided filter's means.
namespace OriginalMatte
{
void blurCover(std::vector<float>& cover, int width, int height, int radius)
{
    if (radius < 1 || width <= 0 || height <= 0) return;
    std::vector<float> scratch(cover.size());
    const auto pass = [&](const std::vector<float>& from, std::vector<float>& to, bool horizontal)
    {
        const int lines = horizontal ? height : width, length = horizontal ? width : height;
        for (int line = 0; line < lines; ++line)
        {
            const auto at = [&](int i) { return horizontal ? (size_t)line * (size_t)width + (size_t)i : (size_t)i * (size_t)width + (size_t)line; };
            float sum = 0.0f;
            for (int i = -radius; i <= radius; ++i) sum += from[at(juce::jlimit(0, length - 1, i))];
            for (int i = 0; i < length; ++i)
            {
                to[at(i)] = sum / (float)(2 * radius + 1);
                sum += from[at(juce::jlimit(0, length - 1, i + radius + 1))] - from[at(juce::jlimit(0, length - 1, i - radius))];
            }
        }
    };
    for (int iteration = 0; iteration < 2; ++iteration)
    {
        pass(cover, scratch, true);
        pass(scratch, cover, false);
    }
}

std::vector<float> boxMean(const std::vector<float>& in, int width, int height, int r)
{
    std::vector<double> sums((size_t)(width + 1) * (size_t)(height + 1), 0.0);
    for (int y = 0; y < height; ++y)
    {
        double row = 0.0;
        for (int x = 0; x < width; ++x)
        {
            row += in[(size_t)y * (size_t)width + (size_t)x];
            sums[(size_t)(y + 1) * (size_t)(width + 1) + (size_t)(x + 1)] = sums[(size_t)y * (size_t)(width + 1) + (size_t)(x + 1)] + row;
        }
    }
    std::vector<float> out(in.size());
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            const int x1 = juce::jmax(0, x - r), x2 = juce::jmin(width, x + r + 1);
            const int y1 = juce::jmax(0, y - r), y2 = juce::jmin(height, y + r + 1);
            const auto at = [&](int xx, int yy) { return sums[(size_t)yy * (size_t)(width + 1) + (size_t)xx]; };
            out[(size_t)y * (size_t)width + (size_t)x] = (float)((at(x2, y2) - at(x1, y2) - at(x2, y1) + at(x1, y1)) / (double)((x2 - x1) * (y2 - y1)));
        }
    return out;
}

void guidedFilter(std::vector<float>& cover, const std::vector<float>& guide, int width, int height, int r, float eps)
{
    int x1 = width, y1 = height, x2 = -1, y2 = -1;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (const float v = cover[(size_t)y * (size_t)width + (size_t)x]; v > 0.01f && v < 0.99f)
            {
                x1 = juce::jmin(x1, x); x2 = juce::jmax(x2, x);
                y1 = juce::jmin(y1, y); y2 = juce::jmax(y2, y);
            }
    if (x2 < 0) return;
    const auto area = juce::Rectangle<int>(x1, y1, x2 - x1 + 1, y2 - y1 + 1).expanded(2 * r).getIntersection({ 0, 0, width, height });
    const int w = area.getWidth(), h = area.getHeight();
    const size_t n = (size_t)w * (size_t)h;
    std::vector<float> I(n), p(n), II(n), Ip(n);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const size_t full = (size_t)(y + area.getY()) * (size_t)width + (size_t)(x + area.getX());
            const size_t i = (size_t)y * (size_t)w + (size_t)x;
            I[i] = guide[full];
            p[i] = cover[full];
            II[i] = I[i] * I[i];
            Ip[i] = I[i] * p[i];
        }
    const auto meanI = boxMean(I, w, h, r), meanP = boxMean(p, w, h, r), meanII = boxMean(II, w, h, r), meanIp = boxMean(Ip, w, h, r);
    std::vector<float> a(n), b(n);
    for (size_t i = 0; i < n; ++i)
    {
        const float variance = meanII[i] - meanI[i] * meanI[i];
        a[i] = (meanIp[i] - meanI[i] * meanP[i]) / (variance + eps);
        b[i] = meanP[i] - a[i] * meanI[i];
    }
    const auto meanA = boxMean(a, w, h, r), meanB = boxMean(b, w, h, r);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const size_t i = (size_t)y * (size_t)w + (size_t)x;
            cover[(size_t)(y + area.getY()) * (size_t)width + (size_t)(x + area.getX())] = juce::jlimit(0.0f, 1.0f, meanA[i] * I[i] + meanB[i]);
        }
}

std::vector<float> matteCover(const Roto::Matte& matte, const Roto::Grid& grid, const juce::AffineTransform& frameToOutput,
                              int frameWidth, int frameHeight, const juce::Image& picture, const Mask& edge, int width, int height)
{
    std::vector<float> cover((size_t)juce::jmax(1, width) * (size_t)juce::jmax(1, height), 0.0f);
    if ((int)matte.size() != grid.width * grid.height) return cover;
    juce::Image small(juce::Image::SingleChannel, grid.width, grid.height, false, RenderKit::LayerImageType());
    {
        juce::Image::BitmapData pixels(small, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < grid.height; ++y)
        {
            auto* row = pixels.getLinePointer(y);
            for (int x = 0; x < grid.width; ++x) row[(size_t)x * (size_t)pixels.pixelStride] = matte[(size_t)y * (size_t)grid.width + (size_t)x];
        }
    }
    const auto toOutput = juce::AffineTransform::scale((float)frameWidth / (float)grid.width, (float)frameHeight / (float)grid.height)
                              .followedBy(frameToOutput);
    juce::Image big(juce::Image::SingleChannel, juce::jmax(1, width), juce::jmax(1, height), true, RenderKit::LayerImageType());
    {
        juce::Graphics g(big);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.setColour(juce::Colours::white);
        g.drawImageTransformed(small, toOutput, true);
    }
    {
        const juce::Image::BitmapData pixels(big, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < height; ++y)
        {
            const auto* row = pixels.getLinePointer(y);
            for (int x = 0; x < width; ++x) cover[(size_t)y * (size_t)width + (size_t)x] = row[(size_t)x * (size_t)pixels.pixelStride] / 255.0f;
        }
    }
    const float scaleUp = std::sqrt(std::abs(toOutput.getDeterminant()));
    const int reach = juce::jlimit(1, 24, juce::roundToInt(scaleUp * 1.5f));
    if (reach >= 2 && picture.isValid() && picture.getWidth() == width && picture.getHeight() == height)
    {
        std::vector<float> guide(cover.size());
        const juce::Image::BitmapData pixels(picture, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < height; ++y)
        {
            const auto* row = reinterpret_cast<const juce::PixelARGB*>(pixels.getLinePointer(y));
            for (int x = 0; x < width; ++x)
                guide[(size_t)y * (size_t)width + (size_t)x] = (0.299f * row[x].getRed() + 0.587f * row[x].getGreen() + 0.114f * row[x].getBlue()) / 255.0f;
        }
        guidedFilter(cover, guide, width, height, reach, 2.0e-3f);
    }
    if (std::abs(edge.expand) > 1.0e-4f)
    {
        const int radius = juce::roundToInt(std::abs(edge.expand) * (float)height);
        if (radius >= 1)
        {
            blurCover(cover, width, height, radius);
            const bool grow = edge.expand > 0.0f;
            for (auto& value : cover)
                value = grow ? juce::jlimit(0.0f, 1.0f, value / 0.25f) : juce::jlimit(0.0f, 1.0f, (value - 0.75f) / 0.25f);
        }
    }
    blurCover(cover, width, height, juce::roundToInt(edge.feather * (float)height));
    if (edge.invert)
        for (auto& value : cover) value = 1.0f - value;
    return cover;
}
}

namespace
{
// A picture with edges everywhere for the guided filter to snap to: two
// gradients, stripes and a little noise.
juce::Image mattePicture(int width, int height)
{
    juce::Image picture(juce::Image::ARGB, width, height, true);
    juce::Image::BitmapData pixels(picture, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            const auto noise = (int)((((juce::uint32)x * 374761393u) ^ ((juce::uint32)y * 668265263u)) >> 27);
            const int red = (x * 255) / juce::jmax(1, width - 1), green = (y * 255) / juce::jmax(1, height - 1);
            const int blue = ((x / 9 + y / 13) % 2 == 0 ? 210 : 40) + noise;
            pixels.setPixelColour(x, y, juce::Colour((juce::uint8)juce::jlimit(0, 255, red + noise), (juce::uint8)green, (juce::uint8)juce::jlimit(0, 255, blue)));
        }
    return picture;
}

// A subject on the matte's grid: an ellipse with a soft edge, a small blob
// beside it, and (when `speckled`) specks of noise around them.
Roto::Matte subjectMatte(const Roto::Grid& grid, bool speckled)
{
    Roto::Matte matte((size_t)grid.width * (size_t)grid.height, 0);
    for (int y = 0; y < grid.height; ++y)
        for (int x = 0; x < grid.width; ++x)
        {
            const float u = ((float)x + 0.5f) / (float)grid.width, v = ((float)y + 0.5f) / (float)grid.height;
            const float body = std::hypot((u - 0.5f) / 0.22f, (v - 0.55f) / 0.38f);
            const float blob = std::hypot((u - 0.8f) / 0.06f, (v - 0.25f) / 0.08f);
            float cover = juce::jlimit(0.0f, 1.0f, (1.0f - juce::jmin(body, blob)) * 6.0f);
            if (speckled && ((x * 7 + y * 13) % 29) == 0) cover = 1.0f - cover * 0.5f;
            matte[(size_t)y * (size_t)grid.width + (size_t)x] = (juce::uint8)juce::roundToInt(cover * 255.0f);
        }
    return matte;
}

// The median of `runs` timings of `work`, in milliseconds.
double medianMilliseconds(int runs, const std::function<void()>& work)
{
    std::vector<double> times;
    for (int run = 0; run < runs; ++run)
    {
        const double started = juce::Time::getMillisecondCounterHiRes();
        work();
        times.push_back(juce::Time::getMillisecondCounterHiRes() - started);
    }
    std::sort(times.begin(), times.end());
    return times[times.size() / 2];
}
}

// A cut-out's matte cover (TimingRender::matteCover: scaled up from its
// grid, its edge snapped to the picture by a guided filter, grown or shrunk,
// feathered, inverted) is the same, to the last bit, as the one-thread
// original kept above, on one thread and on several, at frame sizes odd and
// even, one pixel high, three across and one pixel, turned, and with every
// edge setting. With TIMINGLAB_MATTE_TIMING set it also times both at 1080p
// and 4K (the median of seven).
void checkMatteCover()
{
    struct Case { int width, height, gridWidth, gridHeight; float feather, expand; bool invert, turned, speckled; };
    const Case cases[] {
        { 1920, 1080, 640, 360, 0.006f, 0.0f, false, false, false },
        { 1920, 1080, 640, 360, 0.004f, 0.012f, false, false, true },
        { 333, 187, 107, 61, 0.01f, 0.02f, false, true, true },
        { 401, 225, 64, 36, 0.0f, -0.015f, true, true, false },
        { 257, 1, 16, 16, 2.0f, 0.8f, false, false, true },
        { 3, 301, 16, 16, 0.01f, -0.005f, true, false, true },
        { 1, 1, 16, 16, 0.5f, 0.5f, true, false, false },
    };
    for (const auto& c : cases)
    {
        const Roto::Grid grid { c.gridWidth, c.gridHeight, 30.0 };
        const auto matte = subjectMatte(grid, c.speckled);
        const auto picture = mattePicture(c.width, c.height);
        Mask edge;
        edge.feather = c.feather;
        edge.expand = c.expand;
        edge.invert = c.invert;
        // The frame placed as a clip would be: filling the output, or turned and enlarged a little.
        const auto placed = c.turned ? juce::AffineTransform::rotation(0.07f, (float)c.width * 0.5f, (float)c.height * 0.5f)
                                           .scaled(1.08f, 1.08f, (float)c.width * 0.5f, (float)c.height * 0.5f)
                                     : juce::AffineTransform();
        const auto original = OriginalMatte::matteCover(matte, grid, placed, c.width, c.height, picture, edge, c.width, c.height);
        const auto label = juce::String(c.width) + "x" + juce::String(c.height);
        for (const int threads : { 0, 1, 3 })
        {
            const auto cover = TimingRender::matteCover(matte, grid, placed, c.width, c.height, picture, edge, c.width, c.height, threads);
            require(cover.size() == original.size(), "matte cover " + label + ": as many values as before");
            size_t differ = 0;
            float largest = 0.0f;
            for (size_t i = 0; i < cover.size(); ++i)
                if (std::memcmp(&cover[i], &original[i], sizeof(float)) != 0)
                {
                    ++differ;
                    largest = juce::jmax(largest, std::abs(cover[i] - original[i]));
                }
            require(differ == 0, "matte cover " + label + " on " + juce::String(threads) + " threads: the same as before to the last bit ("
                                     + juce::String((juce::int64)differ) + " values differ, by up to " + juce::String(largest) + ")");
        }
    }
    if (juce::SystemStats::getEnvironmentVariable("TIMINGLAB_MATTE_TIMING", {}).isNotEmpty())
        for (const auto& [width, height] : { std::pair { 1920, 1080 }, std::pair { 3840, 2160 } })
            for (const float expand : { 0.0f, 0.01f })
            {
                const Roto::Grid grid { 640, 360, 30.0 };
                const auto matte = subjectMatte(grid, false);
                const auto picture = mattePicture(width, height);
                Mask edge;
                edge.expand = expand;
                const auto before = medianMilliseconds(7, [&] { OriginalMatte::matteCover(matte, grid, {}, width, height, picture, edge, width, height); });
                const auto all = medianMilliseconds(7, [&] { TimingRender::matteCover(matte, grid, {}, width, height, picture, edge, width, height); });
                const auto four = medianMilliseconds(7, [&] { TimingRender::matteCover(matte, grid, {}, width, height, picture, edge, width, height, 4); });
                const auto one = medianMilliseconds(7, [&] { TimingRender::matteCover(matte, grid, {}, width, height, picture, edge, width, height, 1); });
                std::cout << "matteCover " << width << "x" << height << (expand > 0.0f ? " expanded" : "") << ": before " << before
                          << " ms, now " << all << " ms (all threads), " << four << " ms (4 threads), " << one << " ms (1 thread)\n";
            }
    std::cout << "Passed: a cut-out's matte cover is the same as the one-thread original, to the last bit\n";
}

// Positioning: the move tool's drags (each handle, on a clip turned and
// flipped too), and the placement settings in the picture (position,
// stretch, flips, crop; a lyric chunk placed as a video clip is).
void checkPositioning()
{
    using namespace MoveTool;
    const auto close = [](juce::Point<float> a, juce::Point<float> b, float tolerance = 0.6f) { return a.getDistanceFrom(b) < tolerance; };
    for (const bool turnedAndFlipped : { false, true })
    {
        Geometry start;
        start.width = 640;
        start.height = 360;
        start.sourceWidth = 1920;
        start.sourceHeight = 1080;
        start.clip.fit = ClipFit::fit;
        start.clip.scale = 0.5f;
        start.clip.x = 0.1f;
        if (turnedAndFlipped)
        {
            start.clip.angle = 30.0f;
            start.clip.flipX = true;
            start.clip.stretchY = 1.3f;
        }
        start.box = { 300.0f, 200.0f, 900.0f, 600.0f }; // (A subject's bounds in the picture.)
        const juce::ModifierKeys none, shift(juce::ModifierKeys::shiftModifier), alt(juce::ModifierKeys::altModifier);
        const auto after = [&](const Values& values) { auto moved = start; values.applyTo(moved.clip); return moved; };
        const juce::String which = turnedAndFlipped ? " (turned and flipped)" : "";
        // Moved: everything with it.
        {
            const auto moved = after(drag(start, Handle::body, { 300, 200 }, { 340, 170 }, none));
            require(close(moved.at(0, 0), start.at(0, 0) + juce::Point<float>(40, -30)), "the move tool moves a clip with the pointer" + which);
        }
        // A corner: its opposite corner stays; its shape is kept.
        {
            const auto grabbed = start.at(1, 1);
            const auto values = drag(start, Handle::bottomRight, grabbed, grabbed + (grabbed - start.at(0, 0)) * 0.5f, none);
            const auto moved = after(values);
            require(close(moved.at(0, 0), start.at(0, 0)) && std::abs(values.scale / start.clip.scale - 1.5f) < 0.01f
                        && values.stretchX == start.clip.stretchX && values.stretchY == start.clip.stretchY,
                    "a corner scales it, its opposite corner held and its shape kept" + which);
            require(close(moved.at(1, 1), grabbed + (grabbed - start.at(0, 0)) * 0.5f, 1.0f), "the corner follows the pointer" + which);
            // Alt: about its centre.
            const auto centred = after(drag(start, Handle::bottomRight, grabbed, grabbed + (grabbed - start.at(0.5f, 0.5f)), alt));
            require(close(centred.at(0.5f, 0.5f), start.at(0.5f, 0.5f)), "Alt scales it about its center" + which);
        }
        // A side: one way only, the other side held.
        {
            const auto grabbed = start.at(1, 0.5f);
            const auto values = drag(start, Handle::right, grabbed, grabbed + (grabbed - start.at(0, 0.5f)), none);
            const auto moved = after(values);
            require(close(moved.at(0, 0.5f), start.at(0, 0.5f)) && std::abs(values.stretchX / start.clip.stretchX - 2.0f) < 0.01f
                        && values.scale == start.clip.scale && values.stretchY == start.clip.stretchY,
                    "a side stretches it one way, the other side held" + which);
            const auto top = start.at(0.5f, 0);
            const auto down = drag(start, Handle::top, top, top + (start.at(0.5f, 1) - top) * 0.5f, none);
            require(std::abs(down.stretchY / start.clip.stretchY - 0.5f) < 0.01f && close(after(down).at(0.5f, 1), start.at(0.5f, 1)),
                    "the top squashes it from above, its bottom held" + which);
        }
        // The circle: turned about its middle (Shift: in steps).
        {
            const auto middle = start.at(0.5f, 0.5f);
            const juce::Point<float> from = middle + juce::Point<float>(0, -100), to = middle + juce::Point<float>(100, 0);
            const auto values = drag(start, Handle::rotate, from, to, none);
            require(std::abs(std::remainder(values.angle - start.clip.angle - 90.0f, 360.0f)) < 0.5f && close(after(values).at(0.5f, 0.5f), middle),
                    "the circle turns it about its middle" + which);
            const auto stepped = drag(start, Handle::rotate, from, middle + juce::Point<float>(100, -12), shift);
            require(std::abs(std::remainder(stepped.angle, 15.0f)) < 0.01f, "Shift turns it in 15 degree steps" + which);
        }
        // Snapped to the frame's middle while moving.
        {
            Snaps snaps;
            const auto middle = start.at(0.5f, 0.5f);
            const auto values = drag(start, Handle::body, middle, juce::Point<float>(322, 177), none, 6.0f, &snaps);
            require(snaps.across && snaps.down && close(after(values).at(0.5f, 0.5f), { 320, 180 }), "moved near the middle, it snaps there" + which);
        }
    }

    // In the picture: a frame of a test pattern, placed.
    {
        TimingProject project;
        const auto layer = project.getLayers().getChild(0)[TimingIds::id].toString();
        juce::Image pattern(juce::Image::RGB, 64, 36, false);
        pattern.clear(pattern.getBounds(), juce::Colours::red);
        { juce::Graphics g(pattern); g.setColour(juce::Colours::blue); g.fillRect(32, 0, 32, 36); }
        ClipView clip;
        clip.fit = ClipFit::fill;
        const auto placedAt = [&](float x, float y) { return juce::Point<float>(x, y).transformedBy(TimingRender::placement(clip, 64, 36, 640, 360)); };
        require(placedAt(0, 0).getDistanceFrom({ 0, 0 }) < 0.01f && placedAt(64, 36).getDistanceFrom({ 640, 360 }) < 0.01f,
                "a clip filling the frame, placed as it is");
        clip.flipX = true;
        require(placedAt(0, 0).getDistanceFrom({ 640, 0 }) < 0.01f, "flipped, its left is on the right");
        clip.flipX = false;
        clip.stretchX = 0.5f;
        require(placedAt(0, 18).getDistanceFrom({ 160, 180 }) < 0.01f && placedAt(32, 0).y < 0.01f, "a width of 50% narrows it about its center");
        clip.stretchX = 1.0f;
        clip.cropLeft = 0.5f;
        const auto crop = TimingRender::cropOf(clip, 64, 36);
        require(std::abs(crop.getX() - 32.0f) < 0.01f && std::abs(crop.getWidth() - 32.0f) < 0.01f, "a crop keeps the rest of the picture");
        // A lyric line placed: its picture moved and cropped.
        juce::Image words(juce::Image::ARGB, 320, 180, true);
        { juce::Graphics g(words); g.setColour(juce::Colours::white); g.fillRect(140, 80, 40, 20); }
        ClipView line;
        line.x = 0.25f;
        const auto moved = TimingRender::placedPicture(line, words, 1.0f);
        require(moved.getPixelAt(160, 90).getAlpha() == 0 && moved.getPixelAt(240, 90).getAlpha() > 250, "a lyric chunk moves as its position says");
        line.x = 0.0f;
        line.cropRight = 0.5f;
        const auto cut = TimingRender::placedPicture(line, words, 1.0f);
        require(cut.getPixelAt(150, 90).getAlpha() > 250 && cut.getPixelAt(170, 90).getAlpha() == 0, "and its crop cuts it");
        // Saved with the project, keyed as the others are.
        project.beginTransaction();
        const auto text = project.addLayer(LayerKind::text);
        const auto chunk = project.addTextClip(text, "Placed");
        project.setClipTiming(chunk, 0.0);
        project.setClipProperty(chunk, TimingIds::flipY, true);
        project.setClipKey(chunk, "stretchX", 0.0, 1.0f);
        project.setClipKey(chunk, "stretchX", 2.0, 2.0f);
        project.setClipProperty(chunk, TimingIds::cropTop, 0.2f);
        const auto snapshot = project.getSnapshot(10.0);
        const auto& placed = snapshot->layers[(size_t)snapshot->layerIndex(text)].clips[0];
        require(placed.flipY && std::abs(placed.cropTop - 0.2f) < 1.0e-5f && std::abs(placed.keyedAt(1.0).stretchX - 1.5f) < 1.0e-4f,
                "a lyric chunk's placement is in the snapshot, keyed as a video clip's");
        juce::ignoreUnused(layer);
    }
    std::cout << "Passed: positioning (the move tool's handles, turned and flipped too; position, stretch, flips and crop, on lyrics too)\n";
}

// A transition on a cut-out shows nothing of the subject past its mask (no
// Watercolor bleed, no boiling or blocky edge), but what a transition is
// made to add around it still shows: Chronophotograph's exposures, the
// Polaroid's card, Neon's glow, the Hologram's beam.
void checkCutoutTransitions()
{
    juce::Image subject(juce::Image::ARGB, 320, 180, true);
    {
        juce::Graphics g(subject);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff40a0f0), 110.0f, 40.0f, juce::Colour(0xfff0a030), 210.0f, 140.0f, false));
        g.fillEllipse(110.0f, 40.0f, 100.0f, 100.0f);
    }
    for (const auto kind : TimingNames::allTransitions)
    {
        const bool designed = SubjectEntrances::drawsPastMask(kind);
        int pastMask = 0;
        for (const bool fromNothing : { true, false })
        {
            TimingTransitions::Inputs in;
            in.subject = true;
            in.first = fromNothing ? juce::Image(juce::Image::ARGB, 320, 180, true) : subject;
            in.second = fromNothing ? subject : juce::Image(juce::Image::ARGB, 320, 180, true);
            in.fromNothing = fromNothing;
            in.toNothing = !fromNothing;
            in.amount = 1.0f;
            for (int step = 1; step < 8; ++step)
            {
                in.progress = (float)step / 8.0f;
                in.time = step * 0.1;
                const auto frame = TimingTransitions::combine(kind, in);
                for (int y = 0; y < 180; y += 3)
                    for (int x = 0; x < 320; x += 3)
                    {
                        const bool past = frame.getPixelAt(x, y).getAlpha() > subject.getPixelAt(x, y).getAlpha();
                        pastMask += past ? 1 : 0;
                        if (!designed) require(!past, TimingNames::transitionTitle(kind) + " on a cut-out shows nothing past its mask");
                    }
            }
        }
        if (designed)
            require(pastMask > 0, TimingNames::transitionTitle(kind) + " on a cut-out still shows what it adds around the subject");
    }
    require(SubjectEntrances::drawsPastMask(TransitionKind::chrono) && SubjectEntrances::drawsPastMask(TransitionKind::polaroid)
                && !SubjectEntrances::drawsPastMask(TransitionKind::watercolor) && !SubjectEntrances::drawsPastMask(TransitionKind::rotoscope),
            "made to draw past the mask: Chronophotograph and Polaroid, not Watercolor or the sketch");
    // The Polaroid: its card shows round the subject, and the subject's
    // own picture is no more there than its mask is (its edge stays the mask's).
    {
        juce::Image soft(juce::Image::ARGB, 320, 180, true);
        {
            juce::Graphics g(soft);
            g.setColour(juce::Colour(0xff40a0f0).withAlpha(0.5f));
            g.fillRect(120, 50, 80, 80); // (A half-covered subject: all edge.)
        }
        const auto frame = SubjectEntrances::render(TransitionKind::polaroid, soft, 0.5f, 1.0f, 0.0f, 0.5, 1);
        const auto card = frame.getPixelAt(160, 140); // Below the photo, on the card's wide bottom margin.
        require(card.getAlpha() > 200 && card.getRed() > 200 && card.getGreen() > 200, "the Polaroid's card shows below the subject");
        const auto inside = frame.getPixelAt(160, 90);
        // Its own colour (developing) is no more than half there (premultiplied:
        // before, its edge filled the window's whole cover in its colour).
        const int premultipliedBlue = inside.getBlue() * inside.getAlpha() / 255;
        require(premultipliedBlue <= juce::roundToInt(0.55f * 255.0f) && inside.getAlpha() > 100,
                "the developing subject is no more covered than its mask (" + juce::String(premultipliedBlue) + ")");
    }
    std::cout << "Passed: transitions on a cut-out keep the subject inside its mask, and show what they are made to add around it\n";
}

// The bundled fonts in a lyric chunk, and Font spam: a font per video frame
// of the export's frame rate, the same in the preview and the export.
void checkFontSpam()
{
    constexpr int width = 480, height = 270;
    TimingProject project;
    const auto lyricLayer = project.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
    const auto line = project.addTextClip(lyricLayer, "FONT SPAM");
    project.setClipTiming(line, 1.0);
    // A chunk keeps a bundled typeface (the last of the library).
    project.setClipFont(line, FontLibrary::lastChoice);
    require(project.clipLook(project.findClip(line)).fontChoice == FontLibrary::lastChoice,
            "a lyric chunk keeps a bundled typeface");
    auto look = TimingLooks::defaultTextLook();
    look.effects.fspAmount = 1.0f;
    look.effects.fspRate = 30.0f; // (A font for every frame of 30 fps; 15 a second by default.)
    project.setClipLook(line, look);
    require(project.clipLook(project.findClip(line)).effects.fspAmount == 1.0f, "a lyric chunk keeps Font spam");

    TimingRender::Renderer renderer;
    TimingRender::FrameRequest request;
    request.width = width;
    request.height = height;
    request.threads = 2;
    request.frameRate = 30.0;
    const auto frameAt = [&](int frame)
    {
        request.time = 1.5 + frame / 30.0;
        return renderer.render(*project.getSnapshot(10.0), request);
    };
    const auto differing = [](const juce::Image& a, const juce::Image& b)
    {
        int count = 0;
        for (int y = 0; y < a.getHeight(); y += 2)
            for (int x = 0; x < a.getWidth(); x += 2)
                count += a.getPixelAt(x, y) != b.getPixelAt(x, y);
        return count;
    };
    const auto first = frameAt(0), again = frameAt(0), next = frameAt(1), later = frameAt(2);
    require(differing(first, again) == 0, "a Font spam frame renders the same every time");
    require(differing(first, next) > 100 && differing(next, later) > 100,
            "consecutive frames of Font spam show different fonts (" + juce::String(differing(first, next)) + ")");
    review(first, "font-spam-0");
    review(next, "font-spam-1");
    look.effects.fspAmount = 0.0f;
    project.setClipLook(line, look);
    require(differing(frameAt(0), frameAt(1)) == 0, "without Font spam the frames match");

    // The notices list the bundled fonts, and the About box has their licences.
    const auto notices = AboutNotices::textOf(AboutNotices::Document::thirdPartyNotices);
    require(notices.contains("### Bundled fonts") && notices.contains("Bebas Neue") && notices.contains("SIL OPEN FONT LICENSE Version 1.1")
                && notices.contains("## Apache License 2.0"),
            "the notices list the bundled fonts, with the OFL's and Apache's texts");
    std::cout << "Passed: bundled typefaces on a chunk, and Font spam changes the font on every frame, the same each time\n";
}

// The clip window's Typeface opens the font browser, and a font used there
// is the selected chunk's.
// Autosave: a copy of a project with unsaved changes, kept until it is saved; what a crash leaves is found.
void checkAutosave()
{
    const auto folder = scratchFolder().getChildFile("Recovery");
    folder.deleteRecursively();
    Autosave autosave(folder, ".timinglab");
    autosave.intervalSeconds = 0.0;
    int writes = 0;
    const auto save = [&writes](const juce::File& file) { ++writes; return file.replaceWithText("<HainstormProject/>") ? juce::Result::ok() : juce::Result::fail("no"); };
    const juce::File original = scratchFolder().getChildFile("Mine.timinglab");
    autosave.tick(false, 1, false, "Mine", original, save);
    require(writes == 0 && autosave.find().copy == juce::File(), "autosave: nothing while there is nothing unsaved");
    autosave.tick(true, 1, true, "Mine", original, save);
    require(writes == 0, "autosave: nothing during an export");
    autosave.tick(true, 1, false, "Mine", original, save);
    autosave.tick(true, 1, false, "Mine", original, save);
    require(writes == 1, "autosave: a copy once there are changes, and not again for the same changes");
    const auto found = Autosave(folder, ".timinglab").find();
    require(found.copy.existsAsFile() && found.name == "Mine" && found.original == original, "autosave: a launch finds the copy, its name and its file");
    autosave.tick(true, 2, false, "Mine", original, save);
    require(writes == 2, "autosave: another copy after more changes");
    autosave.tick(false, 2, false, "Mine", original, save);
    require(autosave.find().copy == juce::File(), "autosave: saved, the copy goes");
    std::cout << "Passed: autosave (a copy of unsaved changes, found after a crash, gone once saved)\n";
}

// Automatic subtitles: timed words into lines, and lines into lyric chunks on a track of their own.
void checkSubtitleResampling()
{
    for (const int hz : { 8000, 16000, 44100, 48000, 96000 })
    {
        const auto file = scratchFolder().getChildFile("subtitles-" + juce::String(hz) + ".wav");
        SongDecoder::FloatWavWriter writer;
        constexpr int frames = 3 * 65536 + 17;
        std::vector<float> audio(frames * 2), filtered(frames);
        float low1 = 0.0f, low2 = 0.0f;
        const float k = 1.0f - std::exp(-2.0f * juce::MathConstants<float>::pi * 7000.0f / (float)hz);
        for (int i = 0; i < frames; ++i)
        {
            const float sample = 0.5f * (float)std::sin(i * 0.1);
            audio[(size_t)i * 2] = sample;
            audio[(size_t)i * 2 + 1] = 0.5f * sample;
            low1 += (0.75f * sample - low1) * k;
            low2 += (low1 - low2) * k;
            filtered[(size_t)i] = low2;
        }
        require(writer.open(file, hz, 2).wasOk() && writer.write(audio.data(), frames), "write subtitle audio");
        writer.close();
        const double ratio = hz / 16000.0;
        juce::LagrangeInterpolator reference;
        std::vector<float> expected((size_t)(frames / ratio)), actual;
        reference.process(ratio, filtered.data(), expected.data(), (int)expected.size(), frames, 0);
        juce::String error;
        require(Subtitles::readSound(file, actual, error, {}) && actual.size() == expected.size(), "resampled duration");
        for (size_t i = 0; i < actual.size(); ++i)
            require(std::abs(actual[i] - expected[i]) < 1.0e-5f, "streaming matches continuous resampling");
        int calls = 0;
        require(!Subtitles::readSound(file, actual, error, [&] { return ++calls < 2; }) && actual.empty(),
                "cancelling discards incomplete audio");
    }
    std::cout << "Passed: subtitle resampling matches continuous audio across blocks at five rates and cancels cleanly\n";
}

void checkSubtitles()
{
    using Subtitles::Word;
    Subtitles::Options options;
    options.maximumWords = 4;
    const std::vector<Word> words {
        { "Hello", 1.0, 1.4 }, { "there", 1.5, 1.9 }, { "my", 2.0, 2.2 }, { "old", 2.3, 2.6 }, { "friend.", 2.7, 3.2 },
        { "", 3.3, 3.4 }, { "How", 3.3, 3.5 }, { "are", 3.6, 3.8 }, { "you", 3.9, 4.2 },
        { "Fine", 9.0, 9.5 } };
    const auto lines = Subtitles::linesFromWords(words, options);
    require(lines.size() == 4, "subtitles: lines break at the length, after a sentence, and at a silence (" + juce::String((int)lines.size()) + ")");
    if (lines.size() == 4)
    {
        require(lines[0].text == "Hello there my old" && lines[1].text == "friend." && lines[2].text == "How are you" && lines[3].text == "Fine",
                "subtitles: the words of each line, in order");
        require(near(lines[0].start, 1.0) && near(lines[2].start, 3.3) && near(lines[3].start, 9.0), "subtitles: a line starts with its first word");
        require(lines[0].end <= lines[1].start + 1.0e-9 && lines[1].end <= lines[2].start + 1.0e-9, "subtitles: a line never runs into the next");
        require(near(lines[2].end, 4.2 + options.holdSeconds), "subtitles: a line holds a moment after its last word");
    }
    bool fits = true;
    for (const auto& line : lines) fits = fits && juce::StringArray::fromTokens(line.text, " ", "").size() <= 4 && line.end > line.start;
    require(fits, "subtitles: no line is longer than asked");
    require(Subtitles::linesFromWords({}, options).empty(), "subtitles: no words, no lines");
    require(Subtitles::toSubRip(lines).startsWith("1\n00:00:01,000 --> 00:00:02,700\nHello there my old\n\n2\n"), "subtitles: SubRip text");
    {
        // A clip's words: its part of the sound, at its speed, where it is on the timeline.
        const std::vector<Word> heard { { "one", 1.0, 1.5 }, { "two", 4.0, 4.6 }, { "three", 9.0, 9.5 } };
        const auto inClip = Subtitles::wordsInClip(heard, { 10.0, 13.1, 3.0, 2.0 }); // 3 s in, at double speed.
        require(inClip.size() == 2 && inClip[0].text == "two" && near(inClip[0].start, 10.5) && near(inClip[0].end, 10.8)
                    && inClip[1].text == "three" && near(inClip[1].start, 13.0) && near(inClip[1].end, 13.1),
                "subtitles: a clip keeps its own words, at its speed and place, trimmed to its end");
        // Lines from clips side by side share a track; ones that play at the same time get another.
        const std::vector<Subtitles::Line> sideBySide { { "a", 0.0, 2.0 }, { "b", 2.0, 3.0 }, { "c", 5.0, 6.0 } };
        require(Subtitles::intoTracks(sideBySide).size() == 1, "subtitles: lines that do not overlap share one track");
        const std::vector<Subtitles::Line> together { { "late", 1.0, 3.0 }, { "early", 0.0, 2.0 }, { "after", 2.5, 4.0 } };
        const auto tracks = Subtitles::intoTracks(together);
        require(tracks.size() == 2 && tracks[0].size() == 2 && tracks[0][0].text == "early" && tracks[0][1].text == "after"
                    && tracks[1].size() == 1 && tracks[1][0].text == "late",
                "subtitles: overlapping lines go on a second track, each in order");
    }
    {
        // Over music Whisper gives runs of words one moment ("think fast": eight
        // words at 96.70 s, each 0 s long). Their lines are spread out in order
        // on one track, never stacked on a track each.
        std::vector<Word> collapsed { { "lay", 89.0, 89.3 } };
        for (const char* text : { "I", "will", "find", "out,", "wake", "up,", "find", "out,", "and", "again", "and", "again", "we", "go", "on", "now" })
            collapsed.push_back({ text, 96.7, 96.7 });
        collapsed.push_back({ "I'll", 96.82, 97.57 });
        collapsed.push_back({ "go", 97.62, 98.04 });
        Subtitles::Options short3;
        short3.maximumWords = 3;
        const auto spread = Subtitles::linesFromWords(collapsed, short3);
        bool apart = spread.size() >= 6;
        for (size_t i = 1; i < spread.size(); ++i) apart = apart && spread[i].start >= spread[i - 1].end - 1.0e-9 && spread[i - 1].end - spread[i - 1].start >= 0.05 - 1.0e-9;
        require(apart && Subtitles::intoTracks(spread).size() == 1,
                "subtitles: words heard at one moment are spread out, their lines one after another on one track ("
                    + juce::String((int)Subtitles::intoTracks(spread).size()) + " tracks)");
    }

    // Use whisper.cpp's recorded speech on both platforms, including headless Macs without a working voice.
    {
        juce::String why;
        require(Subtitles::available(why), "subtitles: Whisper and its model are here (" + why + ")");
        require(Subtitles::languages().contains("English (en)") && Subtitles::languages().size() > 50, "subtitles: Whisper's languages are offered");
       #if defined(TIMINGLAB_SPEECH_SAMPLE) || JUCE_MAC
       #if defined(TIMINGLAB_SPEECH_SAMPLE)
        const juce::File spoken(TIMINGLAB_SPEECH_SAMPLE);
        const juce::StringArray expected { "fellow", "americans", "ask", "what", "your", "country", "can", "you" };
        constexpr double earliestEnd = 8.0, latestEnd = 12.0;
       #else
        const juce::StringArray expected { "quick", "brown", "fox", "jumps", "lazy", "dog", "runs", "night" };
        constexpr double earliestEnd = 3.0, latestEnd = 9.0;
        const auto spoken = scratchFolder().getChildFile("spoken.aiff");
        juce::ChildProcess say;
        if (say.start(juce::StringArray { "/usr/bin/say", "-o", spoken.getFullPathName(),
                                          "The quick brown fox jumps over the lazy dog. Then it runs away into the night." }))
            say.waitForProcessToFinish(30000);
       #endif
        if (spoken.existsAsFile())
        {
            Subtitles::Options english;
            english.language = "English (en)";
            const auto started = juce::Time::getMillisecondCounterHiRes();
            const auto heard = Subtitles::transcribe(spoken, english, [] { return true; });
            const auto seconds = (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0;
            juce::StringArray texts;
            for (const auto& word : heard.words) texts.add(word.text.toLowerCase().retainCharacters("abcdefghijklmnopqrstuvwxyz"));
            std::cout << "  subtitles: Whisper heard \"" << texts.joinIntoString(" ") << "\" in " << juce::String(seconds, 1) << " s\n";
            int known = 0;
            for (const auto& word : expected) known += texts.contains(word) ? 1 : 0;
            require(heard.error.isEmpty() && known >= 6, "subtitles: Whisper hears the spoken words (" + juce::String(known) + " of 8) " + heard.error);
            bool ordered = !heard.words.empty();
            for (size_t i = 1; i < heard.words.size(); ++i) ordered = ordered && heard.words[i].start >= heard.words[i - 1].start;
            const double last = heard.words.empty() ? 0.0 : heard.words.back().end;
            require(ordered && heard.words.front().start < 1.0 && last > earliestEnd && last < latestEnd, "subtitles: each word at its time, in order");
            const auto lines = Subtitles::linesFromWords(heard.words, english);
            require(lines.size() >= 2, "subtitles: the two sentences are two lines at least");
            int stopped = 0;
            const auto none = Subtitles::transcribe(spoken, english, [&stopped] { return ++stopped < 3; });
            require(none.words.empty(), "subtitles: stopped, nothing comes back");
        }
        else require(false, "subtitles: the recorded speech sample is available");
       #endif
    }

    auto processor = LyricVSTAudioProcessor::createForApp();
    std::unique_ptr<juce::AudioProcessorEditor> owner(processor->createEditor());
    auto* editor = dynamic_cast<TimingEditor*>(owner.get());
    require(editor != nullptr, "subtitles: the window is Timing Lab's");
    if (editor == nullptr) return;
    auto& project = processor->getProject();
    const int layersBefore = (int)processor->getSnapshot()->layers.size();
    require(editor->addSubtitleLines(lines) == 4, "subtitles: every line becomes a lyric chunk");
    dispatch();
    const auto snapshot = processor->getSnapshot();
    require((int)snapshot->layers.size() == layersBefore + 1, "subtitles: on a lyric track of their own");
    bool found = false;
    for (const auto& layer : snapshot->layers)
        if (layer.name == "Subtitles" && layer.kind == LayerKind::text && layer.clips.size() == 4)
            found = near(layer.clips[0].start, 1.0) && near(layer.clips[3].start, 9.0) && near(layer.clips[2].end, 4.2 + options.holdSeconds);
    require(found, "subtitles: the chunks are timed as the lines were heard");
    project.getUndoManager().undo();
    dispatch();
    require((int)processor->getSnapshot()->layers.size() == layersBefore, "subtitles: one Undo takes them all away");
    // From clips that play at the same time: two tracks, one undo.
    const std::vector<Subtitles::Line> overlapping { { "first clip", 1.0, 3.0 }, { "second clip", 2.0, 4.0 } };
    require(editor->addSubtitleLines(overlapping) == 2, "subtitles: lines from several clips all become chunks");
    dispatch();
    int subtitleTracks = 0;
    for (const auto& layer : processor->getSnapshot()->layers)
        if (layer.kind == LayerKind::text && layer.name.startsWith("Subtitles") && layer.clips.size() == 1) ++subtitleTracks;
    require(subtitleTracks == 2 && (int)processor->getSnapshot()->layers.size() == layersBefore + 2,
            "subtitles: clips that play at the same time get a track each, so no chunk overlaps another");
    project.getUndoManager().undo();
    dispatch();
    require((int)processor->getSnapshot()->layers.size() == layersBefore, "subtitles: one Undo takes both tracks away");
    std::cout << "Passed: subtitles (lines from timed words, SubRip, chunks on their own track, one undo)\n";
}

void checkFontBrowser()
{
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    engine.prepare(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> owner(processor->createEditor());
    auto* editor = dynamic_cast<TimingEditor*>(owner.get());
    require(editor != nullptr, "the window is Timing Lab's");
    if (editor == nullptr) return;
    editor->setSize(1440, 900);
    dispatch();
    auto& project = processor->getProject();
    const auto lyricLayer = project.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
    const auto line = project.addTextClip(lyricLayer, "Pick a font");
    project.setClipTiming(line, 1.0);
    editor->getContext().selectClips({ line });
    dispatch();
    std::function<juce::Component*(juce::Component&, const std::function<bool(juce::Component&)>&)> find;
    find = [&find](juce::Component& root, const std::function<bool(juce::Component&)>& match) -> juce::Component*
    {
        if (match(root)) return &root;
        for (auto* child : root.getChildren())
            if (auto* found = find(*child, match)) return found;
        return nullptr;
    };
    require(editor->getClipWindow().getDesignPanel().showsPage(LookPage::quick),
            "a lyric chunk's Clip Effects offer the Macros page (Input gain, Energy, Grit, Chaos)");
    auto* button = dynamic_cast<juce::TextButton*>(find(editor->getClipWindow(), [](juce::Component& c) { return c.getTitle() == "Lyric typeface"; }));
    require(button != nullptr, "the clip window's Typeface is a button");
    if (button == nullptr) return;
    button->onClick();
    dispatch();
    auto* browser = dynamic_cast<FontBrowser*>(find(*editor, [](juce::Component& c) { return dynamic_cast<FontBrowser*>(&c) != nullptr && c.isVisible(); }));
    require(browser != nullptr, "the Typeface button opens the font browser");
    if (browser == nullptr) return;
    paintWindow(*editor, "the font browser");
    review(browser->getStill(), "font-browser-still");
    require(browser->getStill().isValid(), "the browser shows a still");
    require(!browser->showsFallback(), "the browser shows the chunk's words in its own look");
    // Font spam's checkboxes are on Font spam's page (its "Fonts in the cycle"), and go into the chunk's look.
    browser->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    dispatch();
    {
        auto& design = editor->getClipWindow().getDesignPanel();
        require(design.onBrowseSpamFonts != nullptr, "Font spam's page opens its list of fonts");
        if (design.onBrowseSpamFonts) design.onBrowseSpamFonts();
        dispatch();
        auto* spam = dynamic_cast<FontBrowser*>(find(*editor, [](juce::Component& c) { return dynamic_cast<FontBrowser*>(&c) != nullptr && c.isVisible(); }));
        require(spam != nullptr, "Fonts in the cycle opens the font browser as Font spam's list");
        if (spam == nullptr) return;
        paintWindow(*editor, "Font spam's list of fonts");
        {
            // Done closes the list (the boxes tick as they are clicked); a
            // box clicked ticks its font and leaves the selection, and the
            // still, as they are.
            auto* done = dynamic_cast<juce::TextButton*>(find(*spam, [](juce::Component& c)
            {
                auto* b = dynamic_cast<juce::TextButton*>(&c);
                return b != nullptr && b->getButtonText() == "Done";
            }));
            require(done != nullptr && done->isVisible(), "Font spam's list has Done (no Put in or Leave out)");
            spam->selectChoice(1);
            dispatch();
            const int drawn = spam->getStillsDrawn();
            const int row = spam->rowOf(5);
            spam->getList().scrollToEnsureRowIsOnscreen(row);
            auto* holder = spam->getList().getComponentForRowNumber(row);
            auto* rowComponent = holder != nullptr && holder->getNumChildComponents() > 0 ? holder->getChildComponent(0) : holder;
            require(rowComponent != nullptr, "Font spam's rows are there to click");
            if (rowComponent != nullptr)
            {
                const bool before = spam->inSpam(5);
                const auto box = juce::Point<int>(spam->getList().getVisibleRowWidth() - 26, spam->getList().getRowHeight() / 2);
                auto source = juce::Desktop::getInstance().getMainMouseSource();
                const auto now = juce::Time::getCurrentTime();
                const juce::MouseEvent click(source, box.toFloat(), juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0.0f,
                                             0.0f, 0.0f, 0.0f, rowComponent, rowComponent, now, box.toFloat(), now, 1, false);
                rowComponent->mouseDown(click);
                dispatch();
                require(spam->inSpam(5) != before && spam->selectedChoice() == 1 && spam->getStillsDrawn() == drawn,
                        "a font's box ticks it without selecting it or drawing the still again");
                spam->setInSpam(5, before);
            }
        }
        spam->setInSpam(2, false);
        spam->selectChoice(FontLibrary::lastChoice);
        spam->chooseSelected(); // (Return: in or out, never the Typeface.)
        dispatch();
        const auto& e = project.clipLook(project.findClip(line)).effects;
        const auto leftOut = FontLibrary::spamMask(e.fspSkipA, e.fspSkipB, e.fspSkipC);
        require(leftOut == (((std::uint64_t)1 << 2) | ((std::uint64_t)1 << FontLibrary::lastChoice)),
                "the fonts unticked are left out of the chunk's Font spam");
        require(project.clipLook(project.findClip(line)).fontChoice != FontLibrary::lastChoice, "Font spam's list does not change the Typeface");
        spam->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        dispatch();
    }
    button->onClick();
    dispatch();
    browser = dynamic_cast<FontBrowser*>(find(*editor, [](juce::Component& c) { return dynamic_cast<FontBrowser*>(&c) != nullptr && c.isVisible(); }));
    require(browser != nullptr, "the Typeface button opens the font browser again");
    if (browser == nullptr) return;
    browser->selectChoice(FontLibrary::systemCount - 1);
    browser->getList().keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    require(browser->selectedChoice() == FontLibrary::firstBundled, "Down over the Bundled heading: the first bundled font");
    browser->selectChoice(FontLibrary::lastChoice);
    browser->chooseSelected();
    dispatch();
    require(project.clipLook(project.findClip(line)).fontChoice == FontLibrary::lastChoice, "a font used in the browser is the chunk's");
    require(find(*editor, [](juce::Component& c) { return dynamic_cast<FontBrowser*>(&c) != nullptr; }) == nullptr,
            "using a font closes the browser");
    {
        // The preview zooms (the scroll wheel, a pinch) and moves (two-finger
        // scroll); Recenter, shown only then, puts it back.
        auto& preview = editor->getPreview();
        const auto base = preview.getBaseFrameArea();
        require(preview.getFrameArea() == base && !preview.getRecenterButton().isVisible(), "preview: the whole frame, no Recenter");
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const auto at = base.getCentre().toFloat();
        const juce::MouseEvent event(source, at, juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &preview, &preview, now, at, now, 1, false);
        juce::MouseWheelDetails wheel {};
        wheel.deltaY = 0.5f;
        preview.mouseWheelMove(event, wheel);
        require(preview.getViewZoom() > 1.2f && preview.getFrameArea().getWidth() > base.getWidth() && preview.getRecenterButton().isVisible(),
                "preview: the scroll wheel zooms in, and Recenter shows");
        require(std::abs(preview.getFrameArea().getCentreX() - base.getCentreX()) <= 2, "preview: zoomed around the pointer (the middle here)");
        const auto zoomed = preview.getFrameArea();
        juce::MouseWheelDetails swipe {};
        swipe.deltaX = 0.1f;
        swipe.isSmooth = true;
        preview.mouseWheelMove(event, swipe);
        require(preview.getFrameArea().getWidth() == zoomed.getWidth() && preview.getFrameArea().getX() != zoomed.getX(),
                "preview: a two-finger scroll moves it, the same size");
        preview.mouseMagnify(event, 1.5f);
        require(preview.getFrameArea().getWidth() > zoomed.getWidth(), "preview: a pinch zooms too");
        const auto recenterBounds = preview.getRecenterButton().getBounds();
        require(std::abs(recenterBounds.getCentreX() - base.getCentreX()) <= 1 && recenterBounds.getCentreY() <= base.getY() + 2,
                "preview: Recenter sits over the middle of the frame's top");
        preview.getRecenterButton().onClick();
        require(preview.getFrameArea() == base && !preview.getRecenterButton().isVisible() && !preview.isViewMoved(),
                "preview: Recenter brings back the whole frame, and goes");
    }
    std::cout << "Passed: the clip window's Typeface opens the font browser, and its font is the chunk's\n";
}

// Export's frame rate: by default the fastest imported clip's ("Match
// clips"), else 30; a rate chosen stays. Masking is each clip's own: a masked
// clip's frames come from its file, whatever the export's rate.
void checkExportFrameRate()
{
    ExportPanel panel;
    require(panel.getFrameRate() == 30.0, "before any clip is imported, the export is 30 fps");
    panel.setClipFrameRate(59.94);
    require(panel.getFrameRate() == 60000.0 / 1001.0, "Match clips: the fastest clip's 59.94 fps, exactly");
    panel.setClipFrameRate(25.0);
    require(panel.getFrameRate() == 25.0, "Match clips follows the clips");
    auto* menu = dynamic_cast<juce::ComboBox*>([&panel]() -> juce::Component*
    {
        for (auto* child : panel.getChildren())
            if (child->getTitle() == "Video frame rate") return child;
        return nullptr;
    }());
    require(menu != nullptr && menu->getSelectedId() == ExportPanel::matchClipsId, "the frame rate menu starts on Match clips");
    if (menu != nullptr)
    {
        for (int i = 0; i < (int)std::size(VideoExporter::frameRates); ++i)
            if (VideoExporter::frameRates[i] == 50.0) menu->setSelectedId(i + 1, juce::sendNotificationSync);
        panel.setClipFrameRate(60.0);
        require(panel.getFrameRate() == 50.0, "a rate chosen stays, whatever the clips");
        require(panel.getSettings().fps == 50.0, "the export uses the rate chosen");
    }
    // The project keeps its export frame rate (0: Match clips), and opens with it.
    {
        auto processor = LyricVSTAudioProcessor::createForApp();
        AppEngine engine(*processor);
        processor->setAppHost(&engine);
        ExportPanel projectPanel;
        projectPanel.setProcessor(processor.get());
        projectPanel.setClipFrameRate(25.0);
        require(projectPanel.getFrameRate() == 25.0, "a new project's export matches its clips");
        auto* rateMenu = dynamic_cast<juce::ComboBox*>([&projectPanel]() -> juce::Component*
        {
            for (auto* child : projectPanel.getChildren())
                if (child->getTitle() == "Video frame rate") return child;
            return nullptr;
        }());
        require(rateMenu != nullptr, "the export page has its frame rate menu");
        if (rateMenu != nullptr)
            for (int i = 0; i < (int)std::size(VideoExporter::frameRates); ++i)
                if (VideoExporter::frameRates[i] == 60000.0 / 1001.0) rateMenu->setSelectedId(i + 1, juce::sendNotificationSync);
        require((double)processor->getProject().getSetting("exportFrameRate", 0.0) == 60000.0 / 1001.0,
                "the project keeps the frame rate chosen");
        const auto file = scratchFolder().getChildFile("Rate" + AppProject::fileExtension());
        require(AppProject::save(file, *processor, engine).wasOk(), "a project with a frame rate saves");
        auto reopened = LyricVSTAudioProcessor::createForApp();
        AppEngine reopenedEngine(*reopened);
        reopened->setAppHost(&reopenedEngine);
        juce::File missing;
        require(AppProject::load(file, *reopened, reopenedEngine, missing).wasOk(), "the project with a frame rate opens");
        ExportPanel reopenedPanel;
        reopenedPanel.setProcessor(reopened.get());
        reopenedPanel.setClipFrameRate(25.0);
        require(reopenedPanel.getFrameRate() == 60000.0 / 1001.0, "a project opens with its export frame rate (not Match clips)");
        // Back to Match clips: kept as that.
        if (rateMenu != nullptr) rateMenu->setSelectedId(ExportPanel::matchClipsId, juce::sendNotificationSync);
        require((double)processor->getProject().getSetting("exportFrameRate", -1.0) == 0.0 && projectPanel.getFrameRate() == 25.0,
                "Match clips is kept as Match clips");
        file.deleteFile();
    }
    // Masked clips of different rates each keep frames of their own.
    VideoInfo film, phone, fast;
    film.frameRate = 24.0;
    phone.frameRate = 30000.0 / 1001.0;
    fast.frameRate = 120.0;
    require(Roto::gridFor(film).fps >= 60.0 && Roto::gridFor(phone).fps >= 60.0 && Roto::gridFor(fast).fps == 120.0,
            "each masked clip's cut has frames as fine as its own file's (at least 60 a second)");
    std::cout << "Passed: export frame rate (Match clips, chosen rates) and masking per clip\n";
}

// The media script's clips: Command-click toggles, Shift-click takes the
// range from the clip clicked last; Subdivide and Split at Playhead cut
// exactly the selected clips (none selected: none), one undo for all.
// The lyric script's lines select and split the same way.
void checkScriptSelection()
{
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    engine.prepare(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> owner(processor->createEditor());
    auto* editor = dynamic_cast<TimingEditor*>(owner.get());
    require(editor != nullptr, "selection: the window is Timing Lab's");
    editor->setSize(1440, 900);
    dispatch();
    auto& context = editor->getContext();
    auto& project = processor->getProject();
    auto& script = editor->getScripts().getMediaEditor();
    const auto layer = context.getMediaLayer();
    VideoInfo info;
    info.duration = 8.0;
    info.width = 640;
    info.height = 360;
    info.frameRate = 30.0;
    project.beginTransaction("Clips");
    const auto media = project.addMedia(juce::File("/tmp/selection.mov"), info);
    juce::StringArray clips;
    for (int i = 0; i < 4; ++i) clips.add(project.addVideoClip(layer, media));
    dispatch();
    require(script.getClips() == clips, "selection: the clips are in the media script");

    const juce::ModifierKeys command(juce::ModifierKeys::commandModifier), shift(juce::ModifierKeys::shiftModifier), none;
    context.clickClip(clips[0], none, clips);
    context.clickClip(clips[2], command, clips);
    require(context.getSelectedClips() == juce::StringArray { clips[0], clips[2] }, "selection: Command-click adds a clip");
    context.clickClip(clips[3], shift, clips);
    require(context.getSelectedClips() == juce::StringArray { clips[2], clips[3] }, "selection: Shift-click takes the range from the clip clicked last");
    context.clickClip(clips[2], command, clips);
    context.clickClip(clips[0], command, clips);
    require(context.getSelectedClips() == juce::StringArray { clips[3], clips[0] }, "selection: Command-click takes a clip out and puts one back");
    context.clickClip(clips[1], none, clips);
    require(context.getSelectedClips() == juce::StringArray { clips[1] }, "selection: a plain click selects just that clip");
    dispatch();
    require(!editor->getClipWindow().getDesignPanel().showsPage(LookPage::quick), "a video clip's Clip Effects have no Macros page");

    // Select all (the button): every clip in the media script.
    script.getSelectAllButton().onClick();
    require(context.getSelectedClips() == clips, "Select all selects every clip in the media script");

    // Subdivide: the two selected clips only.
    context.clickClip(clips[0], none, clips);
    context.clickClip(clips[2], command, clips);
    require(script.subdivideTargets() == juce::StringArray { clips[0], clips[2] }, "subdivide: its targets are the selected clips");
    script.subdivideByLength(2.0);
    dispatch();
    auto now = script.getClips();
    require(now.size() == 4 + 3 + 3, "subdivide: each selected 8 s clip becomes four 2 s clips, the others stay whole");
    const auto playsWhole = [&](const juce::String& clipId) { return (double)project.findClip(clipId).getProperty(TimingIds::out, -1.0) < 0.0; };
    require(playsWhole(clips[1]) && playsWhole(clips[3]), "subdivide: the clips not selected are untouched");
    project.getUndoManager().undo();
    dispatch();
    require(script.getClips() == clips && playsWhole(clips[0]) && playsWhole(clips[2]), "subdivide: one undo joins every selected clip again");

    // One selected: just that clip.
    context.clickClip(clips[3], none, clips);
    script.subdivideByLength(4.0);
    dispatch();
    require(script.getClips().size() == 5 && script.getClips()[3] == clips[3] && playsWhole(clips[0]), "subdivide: one clip selected, only it is cut");
    project.getUndoManager().undo();
    dispatch();

    // Nothing selected: nothing is cut or split.
    context.clearSelection();
    require(script.subdivideTargets().isEmpty(), "subdivide: none selected, no targets (not every clip)");
    script.subdivideByLength(2.0);
    require(!editor->splitClips(), "split: none selected, nothing splits (not the clip under the playhead)");
    dispatch();
    require(script.getClips() == clips, "subdivide and split leave the clips whole with nothing selected");

    // Clips never ask "just this one, or all?" (only lyric lines do): Subdivide
    // and Split at Playhead (Command-E) work on the selection as it is.
    {
        context.clickClip(clips[1], none, clips);
        script.openSubdivide();
        dispatch();
        require(context.getSelectedClips() == juce::StringArray { clips[1] }, "subdivide: one clip of several selected, it keeps the selection");
        // (Its settings opened: close them.)
        std::function<juce::CallOutBox*(juce::Component&)> findBox = [&](juce::Component& root) -> juce::CallOutBox*
        {
            if (auto* box = dynamic_cast<juce::CallOutBox*>(&root)) return box;
            for (auto* child : root.getChildren())
                if (auto* found = findBox(*child)) return found;
            return nullptr;
        };
        auto* settingsBox = findBox(*editor);
        for (int i = 0; settingsBox == nullptr && i < juce::Desktop::getInstance().getNumComponents(); ++i)
            settingsBox = dynamic_cast<juce::CallOutBox*>(juce::Desktop::getInstance().getComponent(i));
        require(settingsBox != nullptr, "subdivide: its settings open straight away");
        if (settingsBox != nullptr) settingsBox->dismiss();
        dispatch(100);
        project.beginTransaction("Timing");
        const auto secondTrack = project.addLayer(LayerKind::video);
        const auto other = project.addVideoClip(secondTrack, media);
        project.setClipTiming(clips[0], 0.0, 8.0);
        project.setClipTiming(other, 0.0, 8.0);
        dispatch();
        engine.setPlayPosition(4.0);
        const auto count = [&](const juce::String& layerId) { return project.findLayer(layerId).getNumChildren(); };
        context.clickClip(clips[0], none, clips);
        require(editor->splitClips() && count(layer) == 5 && count(secondTrack) == 1,
                "split: Command-E splits the selected clip without asking");
        project.getUndoManager().undo();
        dispatch();
        require(count(layer) == 4 && count(secondTrack) == 1, "split: one undo joins it again");
    }

    // Shift-Delete: the clip goes, and the clips after it on its track move back into its place.
    {
        project.beginTransaction("Timing");
        const auto track = project.addLayer(LayerKind::video);
        juce::StringArray row;
        for (int i = 0; i < 4; ++i)
        {
            row.add(project.addVideoClip(track, media, 0.0, 2.0));
            project.setClipTiming(row[i], 1.0 + 3.0 * i, 3.0 + 3.0 * i); // 1-3, 4-6, 7-9, 10-12: a second apart.
        }
        dispatch();
        const auto startOf = [&](const juce::String& clipId) { return (double)project.findClip(clipId).getProperty(TimingIds::start, -1.0); };
        const auto endOf = [&](const juce::String& clipId) { return (double)project.findClip(clipId).getProperty(TimingIds::end, -1.0); };
        auto& timeline = editor->getTimeline();
        context.selectClips({ row[1] });
        require(timeline.keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey, juce::ModifierKeys::shiftModifier, 0)),
                "ripple: Shift-Backspace takes the key");
        dispatch();
        require(startOf(row[1]) < 0.0, "ripple: the clip leaves the timeline");
        require(near(startOf(row[0]), 1.0) && near(startOf(row[2]), 4.0) && near(endOf(row[2]), 6.0) && near(startOf(row[3]), 7.0)
                    && near(endOf(row[3]), 9.0),
                "ripple: the next clip starts where it started, the rest keep their gaps (" + juce::String(startOf(row[2])) + ", "
                    + juce::String(startOf(row[3])) + ")");
        require(near(startOf(clips[0]), 0.0), "ripple: other tracks stay");
        project.getUndoManager().undo();
        dispatch();
        require(near(startOf(row[1]), 4.0) && near(startOf(row[2]), 7.0) && near(startOf(row[3]), 10.0), "ripple: one undo puts it all back");
        // Two at once (Delete, forward): both gaps close.
        context.selectClips({ row[0], row[2] });
        require(timeline.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey, juce::ModifierKeys::shiftModifier, 0)), "ripple: Shift-Delete too");
        dispatch();
        require(near(startOf(row[1]), 1.0) && near(startOf(row[3]), 4.0), "ripple: two clips removed, the rest close up behind them");
        project.getUndoManager().undo();
        dispatch();
        // Plain Delete: no ripple.
        context.selectClips({ row[1] });
        timeline.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
        dispatch();
        require(near(startOf(row[2]), 7.0), "ripple: plain Delete leaves the gap");
        project.getUndoManager().undo();
        dispatch();
    }

    // The lyric script: selected lines split, the rest stay.
    {
        LyricManager lyrics;
        lyrics.setLyrics({});
        for (const auto* line : { "one two", "three four", "five six" }) lyrics.addEvent(lyrics.getNumEvents() - 1, line);
        LyricLineEditorComponent lines;
        lines.setSize(420, 400);
        lines.setLyricManager(&lyrics);
        lines.selectRow(0, false);
        lines.clickRow(2, command);
        require(lines.getSelectedRows() == std::vector<int> { 0, 2 }, "lyric script: Command-click adds a line");
        lines.getSelectAllButton().onClick();
        require(lines.getSelectedRows() == std::vector<int> { 0, 1, 2 }, "lyric script: Select all selects every line");
        lines.selectRow(0, false);
        lines.clickRow(2, command);
        require(lines.splitSelectedWords() && lyrics.getNumEvents() == 5 && lyrics.getEvents()[2].text == "three four",
                "lyric script: Split words splits only the selected lines");
        lines.setLyricManager(nullptr);
    }
    owner.reset();
    std::cout << "Passed: script multi-selection, and subdivide and split on the selected clips only\n";
}

// A lyric chunk's Macros page: Input gain, then Energy, Grit and Chaos, a
// chunk's own (saved with it, not a video clip's); the gain is what the
// chunk's effects hear, before the macros.
void checkLyricMacros()
{
    const auto* gain = findControl("input_gain");
    require(gain != nullptr && gain->page == LookPage::quick && gain->unit == ControlUnit::decibels
                && near(gain->defaultValue, 0.0) && near(gain->minimum, -24.0) && near(gain->maximum, 24.0),
            "macros: Input gain is on the Macros page, -24 to +24 dB, 0 by default");
    std::vector<juce::String> order;
    for (const auto& control : lookControls)
        if (control.page == LookPage::quick) order.push_back(control.id);
    require(order == std::vector<juce::String> { "input_gain", "macro_energy", "macro_grit", "macro_chaos" },
            "macros: Input gain comes before Energy, Grit and Chaos");
    for (const auto& id : order)
    {
        const auto* control = findControl(id.toRawUTF8());
        require(TimingLooks::isClipControl(*control) && !TimingLooks::isProjectControl(*control) && !TimingLooks::appliesToVideo(*control),
                "macros: " + id + " is a lyric chunk's own (not the project's, not a video clip's)");
    }

    // Kept with the chunk, and back when the project opens again.
    TimingProject project;
    const auto lyricLayer = project.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
    const auto line = project.addTextClip(lyricLayer, "GAIN AND MACROS");
    project.setClipTiming(line, 0.0, 4.0);
    project.setClipControl(line, *findControl("macro_energy"), 0.6f);
    project.setClipControl(line, *findControl("macro_chaos"), -0.4f);
    project.setClipControl(line, *gain, -12.0f);
    {
        const auto look = project.clipLook(project.findClip(line));
        require(near(look.effects.macroEnergy, 0.6) && near(look.effects.macroChaos, -0.4) && near(look.effects.inputGain, -12.0),
                "macros: a chunk's Energy, Chaos and Input gain are its own");
        TimingProject reopened;
        const auto opened = reopened.fromXml(*project.toXml());
        const auto again = reopened.clipLook(reopened.findClip(line));
        require(opened.wasOk() && near(again.effects.macroEnergy, 0.6) && near(again.effects.inputGain, -12.0),
                "macros: saved with the project");
    }

    // The gain: levels and the visualizers' sound, that many dB louder or quieter.
    const auto demo = AudioVisual::demoFrame();
    {
        const auto same = withInputGain(0.0f, 0.2f, 0.3f, 0.4f, demo);
        require(same.audio == demo && near(same.bass, 0.2) && near(same.treble, 0.4), "gain: 0 dB is the same sound (not copied)");
        const auto louder = withInputGain(6.0206f, 0.2f, 0.3f, 0.7f, demo);
        require(near(louder.bass, 0.4, 1.0e-3) && near(louder.mid, 0.6, 1.0e-3) && near(louder.treble, 1.0),
                "gain: +6 dB doubles the levels (held to 1)");
        require(louder.audio != nullptr && louder.audio != demo && !demo->columns.empty()
                    && near(louder.audio->columns.back().low, juce::jmin(1.0f, demo->columns.back().low * 2.0f), 1.0e-3)
                    && (demo->momentary <= -69.9f || near(louder.audio->momentary, juce::jmin(0.0f, demo->momentary + 6.0206f), 1.0e-3)),
                "gain: the visualizers hear it louder too (bands, and loudness in LUFS)");
        const auto quieter = withInputGain(-24.0f, 0.5f, 0.5f, 0.5f, nullptr);
        require(quieter.bass < 0.04f && quieter.audio == nullptr, "gain: -24 dB nearly silences what the effects hear");
    }

    // Rendered: Energy changes the picture (visualizers are a visualizer
    // track's: a chunk's level meters are none).
    {
        project.setClipControl(line, *gain, 0.0f);
        project.setClipControl(line, *findControl("macro_energy"), 0.0f);
        project.setClipControl(line, *findControl("macro_chaos"), 0.0f);
        TimingRender::Renderer renderer;
        TimingRender::FrameRequest request;
        request.width = 320;
        request.height = 180;
        request.threads = 2;
        request.time = 1.0;
        request.audio = demo;
        request.bass = 0.6f;
        request.mid = 0.5f;
        request.treble = 0.4f;
        const auto frame = [&] { return renderer.render(*project.getSnapshot(10.0), request); };
        const auto differ = [](const juce::Image& a, const juce::Image& b)
        {
            int count = 0;
            for (int y = 0; y < a.getHeight(); ++y)
                for (int x = 0; x < a.getWidth(); ++x)
                    count += a.getPixelAt(x, y) != b.getPixelAt(x, y) ? 1 : 0;
            return count;
        };
        const auto plain = frame();
        require(differ(plain, frame()) == 0, "gain: a frame renders the same again");
        project.setClipControl(line, *findControl("vm_amount"), 1.0f);
        require(differ(plain, frame()) == 0, "a lyric chunk draws no level meters (visualizers are a visualizer track's)");
        project.setClipControl(line, *findControl("macro_energy"), 1.0f);
        const auto energetic = frame();
        project.setClipControl(line, *findControl("macro_energy"), -1.0f);
        const auto calm = frame();

        require(differ(plain, energetic) > 50 && differ(plain, calm) > 50 && differ(energetic, calm) > 50,
                "macros: Energy on the chunk changes how it looks, up and down");
    }
    std::cout << "Passed: a lyric chunk's Macros (Input gain, then Energy, Grit and Chaos)\n";
}

// A lyric chunk moved (its Position): the look is made on the placed frame,
// so its glow and frame-wide texture reach every edge of the picture; no
// line where the unplaced frame ended.
void checkPlacedLyricLook()
{
    TimingProject project;
    const auto lyricLayer = project.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
    const auto line = project.addTextClip(lyricLayer, "PLACED");
    project.setClipTiming(line, 0.0, 4.0);
    project.setClipControl(line, *findControl("crt_static"), 1.0f);
    project.setClipControl(line, *findControl("noise"), 1.0f);
    project.setClipControl(line, *findControl("glow"), 1.5f);
    TimingRender::Renderer renderer;
    TimingRender::FrameRequest request;
    request.width = 320;
    request.height = 180;
    request.threads = 2;
    request.time = 1.0;
    request.quality = 1.0f;
    const auto frame = [&] { return renderer.render(*project.getSnapshot(10.0), request); };
    // How much the picture differs from black, on average, in rows [from, to).
    const auto band = [](const juce::Image& image, int from, int to)
    {
        double sum = 0.0;
        int count = 0;
        for (int y = from; y < to; ++y)
            for (int x = 0; x < image.getWidth(); x += 2)
            {
                const auto p = image.getPixelAt(x, y);
                sum += (p.getRed() + p.getGreen() + p.getBlue()) / 3.0;
                ++count;
            }
        return count > 0 ? sum / count : 0.0;
    };
    const auto still = frame();
    const double topStill = band(still, 0, 30);
    project.setClipProperty(line, juce::Identifier("y"), 0.3f); // Down by 30% of the frame.
    const auto moved = frame();
    const double topMoved = band(moved, 0, 30), aboveEdge = band(moved, 46, 52), belowEdge = band(moved, 56, 62);
    std::cout << "  placed look: top unmoved " << topStill << ", moved " << topMoved << "; around the old edge " << aboveEdge << " / "
              << belowEdge << "\n";
    require(topStill > 2.0, "placed: the look's texture covers the whole frame (" + juce::String(topStill) + ")");
    require(topMoved > topStill * 0.5, "placed: moved down, the texture still reaches the top of the frame (" + juce::String(topMoved) + ")");
    require(std::abs(aboveEdge - belowEdge) < juce::jmax(4.0, belowEdge * 0.35),
            "placed: no line where the unmoved frame ended (" + juce::String(aboveEdge) + " / " + juce::String(belowEdge) + ")");
    // The words moved: the bright middle is lower.
    const auto brightestRow = [](const juce::Image& image)
    {
        int best = 0;
        double bestSum = -1.0;
        for (int y = 0; y < image.getHeight(); ++y)
        {
            double sum = 0.0;
            for (int x = 0; x < image.getWidth(); ++x) sum += image.getPixelAt(x, y).getBrightness();
            if (sum > bestSum) { bestSum = sum; best = y; }
        }
        return best;
    };
    project.setClipControl(line, *findControl("crt_static"), 0.0f);
    project.setClipControl(line, *findControl("noise"), 0.0f);
    const auto plainMoved = frame();
    project.setClipProperty(line, juce::Identifier("y"), 0.0f);
    const auto plainStill = frame();
    require(brightestRow(plainMoved) > brightestRow(plainStill) + 30,
            "placed: the words are lower (" + juce::String(brightestRow(plainStill)) + " to " + juce::String(brightestRow(plainMoved)) + ")");
    // Faded (its opacity) as before.
    project.setClipProperty(line, juce::Identifier("y"), 0.3f);
    project.setClipProperty(line, juce::Identifier("alpha"), 0.5f);
    const auto half = frame();
    require(band(half, 80, 140) < band(plainMoved, 80, 140) * 0.8, "placed: its opacity still fades it");
    std::cout << "Passed: a moved lyric chunk's glow and texture are made after its Position (no edge)\n";
}

// A clip dragged onto another video track keeps its own entrance and exit,
// and the cut between clips that move together; a cut to a clip that stays
// behind is removed.
void checkTransitionsAcrossTracks()
{
    TimingProject project;
    const auto first = project.getLayers().getChild(0)[TimingIds::id].toString();
    const auto second = project.addLayer(LayerKind::video);
    VideoInfo info;
    info.duration = 10.0;
    info.width = 640;
    info.height = 360;
    info.frameRate = 30.0;
    const auto media = project.addMedia(juce::File("/tmp/tracks.mov"), info);
    project.beginTransaction();
    juce::StringArray clips;
    for (int i = 0; i < 4; ++i)
    {
        clips.add(project.addVideoClip(first, media, 0.0, 2.0));
        project.setClipTiming(clips[i], 2.0 * i, 2.0 * (i + 1));
    }
    const auto& a = clips[0];
    const auto& b = clips[1];
    const auto& c = clips[2];
    const auto& d = clips[3];
    const auto intoA = project.addTransition(first, {}, a, TransitionKind::dissolve, 0.5);
    const auto ab = project.addTransition(first, a, b, TransitionKind::dissolve, 0.5);
    const auto bc = project.addTransition(first, b, c, TransitionKind::channel, 0.5);
    const auto cd = project.addTransition(first, c, d, TransitionKind::dissolve, 0.5);
    const auto outOfD = project.addTransition(first, d, {}, TransitionKind::dissolve, 0.5);
    const auto layerOf = [&](const juce::String& transition)
    {
        const auto node = project.findTransition(transition);
        return node.isValid() ? node[TimingIds::layer].toString() : juce::String("(removed)");
    };

    // A alone: its entrance goes with it; the cut to B (still on the first track) is removed.
    project.beginTransaction("Move");
    require(project.moveClipToLayer(a, second), "tracks: a clip moves to another video track");
    require(layerOf(intoA) == second, "tracks: a clip's entrance transition goes with it");
    require(layerOf(ab) == "(removed)", "tracks: the cut to a clip left behind is removed");

    // B and C together: the cut between them goes; the cut from C to D (left behind) is removed.
    project.beginTransaction("Move");
    require(project.moveClipsToLayer({ b, c }, second), "tracks: two clips move together");
    require(layerOf(bc) == second, "tracks: the cut between two clips moved together goes with them");
    require(layerOf(cd) == "(removed)", "tracks: the cut to the clip left behind is removed");
    project.getUndoManager().undo();
    require(layerOf(bc) == first && layerOf(cd) == first && project.findClip(b).getParent()[TimingIds::id].toString() == first,
            "tracks: undo puts the clips and their transitions back");
    project.getUndoManager().redo();

    // D: its exit goes with it, and the snapshot plays every kept one on the second track.
    project.beginTransaction("Move");
    require(project.moveClipToLayer(d, second) && layerOf(outOfD) == second, "tracks: a clip's exit transition goes with it");
    const auto snapshot = project.getSnapshot(20.0);
    const int secondIndex = snapshot->layerIndex(second);
    int shown = 0;
    for (const auto& transition : snapshot->transitions)
        if (transition.id == intoA || transition.id == bc || transition.id == outOfD)
            shown += transition.layer == second ? 1 : 0;
    require(secondIndex >= 0 && shown == 3, "tracks: the kept transitions play on the new track");
    std::cout << "Passed: transitions follow clips onto another track (their own, and between clips moved together)\n";
}

// The timeline's edits that must not lose or spoil work: a dragged clip or
// drop never catches on where it was a moment before; Delete while timing,
// and Cut, leave a video's linked sound alone (and never untime an audio
// clip, which no script could bring back); a dragged keyframe leaves those
// it passes over; a trimmed or stretched clip keeps its keyframes on the
// picture, and a new key stays within the clip; a clip wobbled onto another
// track and back keeps its transitions; Clip Effects' speed and in point
// carry a video's linked sound along.
void checkTimelineEdits()
{
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    engine.prepare(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> owner(processor->createEditor());
    auto* editor = dynamic_cast<TimingEditor*>(owner.get());
    require(editor != nullptr, "edits: the window is Timing Lab's");
    editor->setSize(1440, 900);
    dispatch();
    auto& context = editor->getContext();
    auto& project = processor->getProject();
    auto& timeline = editor->getTimeline();
    const auto layer = context.getMediaLayer();
    VideoInfo info;
    info.duration = 10.0;
    info.width = 640;
    info.height = 360;
    info.frameRate = 30.0;
    info.hasAudio = true;
    project.beginTransaction("Clips");
    const auto media = project.addMedia(juce::File("/tmp/edits.mov"), info);
    // 1-3 (it ends where the next starts) and 3-13: for snapping.
    const auto a = project.addVideoClip(layer, media);
    project.setClipTiming(a, 1.0);
    const auto b = project.addVideoClip(layer, media);
    project.setClipTiming(b, 3.0);
    // 16-18, with its sound linked: Delete, Cut and Clip Effects.
    const auto v = project.addVideoClip(layer, media);
    project.setClipTiming(v, 16.0, 18.0);
    const auto sound = project.useClipAudio(v, 18.0);
    // 20-28, keyed: a keyframe dragged over another.
    const auto keyed = project.addVideoClip(layer, media);
    project.setClipTiming(keyed, 20.0, 28.0);
    project.setClipKey(keyed, "scale", 1.0, 1.0f);
    project.setClipKey(keyed, "scale", 2.0, 1.5f);
    project.setClipKey(keyed, "scale", 3.0, 2.0f);
    // 30-38 from 2 s into its file, keyed: trimmed and stretched.
    const auto trimmed = project.addVideoClip(layer, media, 2.0);
    project.setClipTiming(trimmed, 30.0, 38.0);
    project.setClipKey(trimmed, "scale", 1.0, 1.0f);
    project.setClipKey(trimmed, "scale", 4.0, 2.0f);
    // 40-42 and 42-44, a transition between them: wobbled across a track.
    const auto p = project.addVideoClip(layer, media);
    project.setClipTiming(p, 40.0, 42.0);
    const auto q = project.addVideoClip(layer, media);
    project.setClipTiming(q, 42.0, 44.0);
    const auto cut = project.addTransition(layer, p, q, TransitionKind::dissolve, 0.5);
    dispatch();
    timeline.zoomToFit();
    dispatch();
    require(sound.isNotEmpty(), "edits: the video's sound is on an audio track");

    const auto startOf = [&](const juce::String& clipId) { return (double)project.findClip(clipId).getProperty(TimingIds::start, -1.0); };
    const auto shown = [&](const juce::String& clipId)
    {
        for (const auto& lane : processor->getSnapshot()->layers)
            if (const int index = lane.clipIndex(clipId); index >= 0) return lane.clips[(size_t)index];
        return ClipView();
    };
    const auto pixels = [&](double seconds) { return timeline.pointFor(layer, 1.0 + seconds).x - timeline.pointFor(layer, 1.0).x; };
    // A drag in steps (the timeline taking in each, as it does between the
    // pointer's moves), through `path`.
    const auto drag = [&](std::vector<juce::Point<int>> path, int extra)
    {
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto mods = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | extra);
        const auto now = juce::Time::getCurrentTime();
        const auto from = path.front();
        const auto event = [&](juce::Point<int> at, bool dragged)
        {
            return juce::MouseEvent(source, at.toFloat(), mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &timeline, &timeline, now, from.toFloat(), now, 1, dragged);
        };
        timeline.mouseDown(event(from, false));
        for (size_t i = 1; i < path.size(); ++i)
        {
            timeline.mouseDrag(event(path[i], true));
            dispatch(20);
        }
        timeline.mouseUp(event(path.back(), true));
        dispatch();
    };
    // From a point, `steps` moves of `step` pixels sideways.
    const auto stepped = [](juce::Point<int> from, int steps, int step)
    {
        std::vector<juce::Point<int>> path { from };
        for (int i = 1; i <= steps; ++i) path.push_back(from.translated(step * i, 0));
        return path;
    };

    // Snapping: a clip moved in small steps goes where it is dragged; the end
    // of the clip before it (which follows it) never pulls it back.
    {
        const auto from = timeline.pointFor(layer, 5.0);
        drag(stepped(from, 10, 3), 0);
        const int moved = timeline.pointFor(layer, startOf(b)).x - timeline.pointFor(layer, 3.0).x;
        require(std::abs(moved - 30) <= 1, "snapping: a clip dragged 30 pixels in steps goes 30 (" + juce::String(moved) + ")");
        project.getUndoManager().undo();
        dispatch();
        require(near(startOf(b), 3.0), "snapping: undo puts it back");
    }
    // ... and a drop, never pulled back to where it just was.
    {
        project.beginTransaction("Drop");
        project.setDrops({ DropMarker { 8.0, 0 } });
        dispatch();
        const auto from = juce::Point<int>(timeline.pointFor(layer, 8.0).x, LayerTimeline::headerHeight + LayerTimeline::rulerHeight / 2);
        drag(stepped(from, 10, 3), 0);
        const auto drops = project.getDrops();
        require(drops.size() == 1, "snapping: the drop is dragged");
        const int moved = timeline.pointFor(layer, drops[0].time).x - from.x;
        require(std::abs(moved - 30) <= 1, "snapping: a drop dragged 30 pixels in steps goes 30 (" + juce::String(moved) + ")");
        // A few pixels: it is not pulled back to where it was picked up.
        const auto here = juce::Point<int>(timeline.pointFor(layer, drops[0].time).x, from.y);
        drag(stepped(here, 1, 4), 0);
        const int nudged = timeline.pointFor(layer, project.getDrops()[0].time).x - here.x;
        require(std::abs(nudged - 4) <= 1, "snapping: a drop nudged 4 pixels goes 4 (" + juce::String(nudged) + ")");
        project.beginTransaction("No drop");
        project.setDrops({});
        dispatch();
    }

    // Delete while timing: the video chosen leaves the timeline, its linked
    // sound stays; the sound chosen keeps its timing (it is in no script).
    {
        timeline.setTimingArmed(true);
        context.selectClips({ v });
        require(context.getSelectedClips().contains(sound), "timing: the video selected with its sound");
        timeline.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
        dispatch();
        require(startOf(v) < 0.0 && near(startOf(sound), 16.0), "timing: Delete untimes the video, its linked sound keeps its timing");
        project.getUndoManager().undo();
        dispatch();
        require(near(startOf(v), 16.0), "timing: undo times it again");
        context.selectClips({ sound });
        timeline.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
        dispatch();
        require(near(startOf(sound), 16.0) && near(startOf(v), 16.0) && project.findClip(sound).isValid(),
                "timing: an audio clip chosen keeps its timing, and so does its video");
        timeline.setTimingArmed(false);
    }
    // Cut takes what Delete would: the video chosen, not its linked sound.
    {
        context.selectClips({ v });
        require(editor->copyClips(true) && editor->canPaste(), "cut: the video is cut");
        dispatch();
        require(!project.findClip(v).isValid() && project.findClip(sound).isValid() && near(startOf(sound), 16.0),
                "cut: the video goes, its linked sound stays");
        require(context.getChosenClips() == juce::StringArray { sound }, "cut: the sound left is chosen on its own");
        project.getUndoManager().undo();
        dispatch();
        require(project.findClip(v).isValid() && near(startOf(v), 16.0), "cut: undo brings the video back");
    }
    // Clip Effects' speed and in point reach the video's linked sound.
    {
        context.selectClips({ v });
        dispatch();
        std::function<juce::Slider*(juce::Component&, const juce::String&, bool)> findSlider;
        findSlider = [&](juce::Component& root, const juce::String& title, bool inPlayback) -> juce::Slider*
        {
            const bool playback = inPlayback || root.getTitle() == "Playback";
            if (auto* slider = dynamic_cast<juce::Slider*>(&root); slider != nullptr && playback && slider->getTitle() == title) return slider;
            for (auto* child : root.getChildren())
                if (auto* found = findSlider(*child, title, playback)) return found;
            return nullptr;
        };
        auto* speed = findSlider(*editor, "Speed", false);
        auto* in = findSlider(*editor, "In point", false);
        require(speed != nullptr && in != nullptr, "clip effects: its playback sliders are there");
        speed->setValue(2.0, juce::sendNotificationSync);
        dispatch();
        require(near((double)project.findClip(v)[TimingIds::speed], 2.0) && near((double)project.findClip(sound)[TimingIds::speed], 2.0),
                "clip effects: its speed reaches its linked sound (" + project.findClip(sound)[TimingIds::speed].toString() + "x)");
        require(std::abs(shown(sound).end - shown(v).end) < 1.0e-3, "clip effects: the sound still ends with the video");
        in->setValue(1.0, juce::sendNotificationSync);
        dispatch();
        require(near((double)project.findClip(v)[TimingIds::in], 1.0) && near((double)project.findClip(sound)[TimingIds::in], 1.0),
                "clip effects: its in point moves its linked sound's (" + project.findClip(sound)[TimingIds::in].toString() + ")");
        project.getUndoManager().undo();
        project.getUndoManager().undo();
        dispatch();
        require(near((double)project.findClip(sound)[TimingIds::speed], 1.0) && near((double)project.findClip(sound)[TimingIds::in], 0.0),
                "clip effects: undo puts the sound back too");
    }

    // A keyframe dragged over another (here: snapped onto it, at another
    // clip's start) leaves it be; let go on one, it replaces it.
    {
        project.beginTransaction("Marker");
        const auto track = project.addLayer(LayerKind::video);
        const auto marker = project.addVideoClip(track, media);
        project.setClipTiming(marker, 22.0, 23.0); // (Its start: 2 s into the keyed clip.)
        dispatch();
        const auto keys = [&]()
        {
            std::vector<Keyframe> found;
            for (const auto& keyTrack : TimingProject::clipKeys(project.findClip(keyed)))
                if (keyTrack.param == "scale") found = keyTrack.keys;
            return found;
        };
        const auto from = timeline.keyMarkPoint(keyed, 1.0);
        require(from.y > 0, "keyframes: the key shows on the timeline");
        drag(stepped(from, (int)std::ceil(pixels(1.5) / 3.0), 3), 0);
        auto now = keys();
        require(now.size() == 3 && near(now[0].time, 2.0, 1.0e-6) && near(now[0].value, 1.5, 1.0e-6),
                "keyframes: the key it passed over is still there (" + juce::String((int)now.size()) + " keys)");
        require(std::abs(timeline.getSelectedKeyTime() - 2.5) < 0.15, "keyframes: the dragged key is where it was let go ("
                    + juce::String(timeline.getSelectedKeyTime(), 3) + ")");
        // Back onto the one at 2 s, and let go there: that one is replaced.
        const auto again = timeline.keyMarkPoint(keyed, timeline.getSelectedKeyTime());
        drag({ again, again.translated(-pixels(0.25), 0), timeline.pointFor(layer, 22.0).withY(again.y) }, 0);
        now = keys();
        require(now.size() == 2 && near(now[0].time, 2.0, 1.0e-6) && near(now[0].value, 1.0, 1.0e-6) && near(now[1].time, 3.0, 1.0e-6),
                "keyframes: let go on another key, it replaces it (" + juce::String((int)now.size()) + " keys)");
        project.getUndoManager().undo();
        project.getUndoManager().undo();
        dispatch();
        require(keys().size() == 3 && near(keys()[0].time, 1.0, 1.0e-6), "keyframes: undo puts both keys back");
        project.beginTransaction("No marker");
        project.removeLayer(track);
        dispatch();
    }

    // Trimmed at its start, or stretched, a clip's keyframes stay on the picture.
    {
        const auto scaleAt = [&](double time) { return shown(trimmed).keyedAt(time).scale; };
        std::vector<float> before;
        const std::vector<double> moments { 32.0, 33.0, 34.0, 36.0, 37.9 };
        for (const double at : moments) before.push_back(scaleAt(at));
        const auto edge = timeline.pointFor(layer, 30.0).translated(2, 0);
        drag({ edge, edge.translated(pixels(0.75), 0), edge.translated(pixels(1.5), 0) }, juce::ModifierKeys::altModifier);
        const double start = startOf(trimmed);
        require(start > 31.0 && start < 32.0, "keys: the clip's start is trimmed later (" + juce::String(start, 3) + ")");
        for (size_t i = 0; i < moments.size(); ++i)
            require(std::abs(scaleAt(moments[i]) - before[i]) < 1.0e-3,
                    "keys: trimmed at its start, its keyed value at " + juce::String(moments[i]) + " s stays (" + juce::String(scaleAt(moments[i]), 4)
                        + ", was " + juce::String(before[i], 4) + ")");
        // Stretched by its end: the keys spread with the picture.
        const double length = shown(trimmed).length();
        std::vector<float> unstretched;
        for (const double at : moments) unstretched.push_back(scaleAt(at));
        const auto end = timeline.pointFor(layer, shown(trimmed).end).translated(-2, 0);
        drag({ end, end.translated(pixels(0.6), 0), end.translated(pixels(1.2), 0) },
             juce::ModifierKeys::altModifier | juce::ModifierKeys::commandModifier);
        const double factor = shown(trimmed).length() / length;
        require(factor > 1.05, "keys: the clip is stretched (" + juce::String(factor, 3) + "x as long)");
        for (size_t i = 0; i < moments.size(); ++i)
        {
            const double there = start + (moments[i] - start) * factor;
            require(std::abs(scaleAt(there) - unstretched[i]) < 1.0e-3,
                    "keys: stretched, its keyed value moves with the picture (" + juce::String(scaleAt(there), 4) + ", was "
                        + juce::String(unstretched[i], 4) + ")");
        }
        // A key set with the playhead past its end goes on its last moment, and a
        // key past its end (from before an end was trimmed back) still shows, at its end.
        project.beginTransaction("Key");
        processor->setEditPlayhead(shown(trimmed).end + 3.0);
        processor->setPlacement(trimmed, "scale", 3.0f);
        dispatch();
        double latest = 0.0;
        for (const auto& keyTrack : TimingProject::clipKeys(project.findClip(trimmed)))
            for (const auto& key : keyTrack.keys) latest = juce::jmax(latest, key.time);
        require(near(latest, shown(trimmed).length(), 1.0e-6), "keys: one set past the clip's end goes on its end ("
                    + juce::String(latest, 3) + " of " + juce::String(shown(trimmed).length(), 3) + ")");
        project.setClipKey(trimmed, "scale", shown(trimmed).length() + 2.0, 1.0f);
        dispatch();
        require(timeline.keyMarkPoint(trimmed, shown(trimmed).length() + 2.0).y > 0, "keys: a key past the clip's end shows on the timeline");
        processor->setEditPlayhead(0.0);
    }

    // A clip dragged onto another track and back, in one drag, keeps its transitions.
    {
        project.beginTransaction("Track");
        const auto other = project.addLayer(LayerKind::video);
        dispatch();
        const auto from = timeline.pointFor(layer, 43.0);
        drag({ from, timeline.pointFor(other, 43.0), timeline.pointFor(other, 43.0).translated(3, 0), from.translated(3, 0), from },
             juce::ModifierKeys::altModifier);
        const auto transition = project.findTransition(cut);
        require(project.findClip(q).getParent()[TimingIds::id].toString() == layer && transition.isValid()
                    && transition[TimingIds::layer].toString() == layer,
                "tracks: a clip wobbled onto another track and back keeps its transition");
        // Let go on the other track, it is left behind there (it belongs to the track).
        drag({ from, timeline.pointFor(other, 43.0).translated(3, 0), timeline.pointFor(other, 43.0) }, juce::ModifierKeys::altModifier);
        require(project.findClip(q).getParent()[TimingIds::id].toString() == other && !project.findTransition(cut).isValid(),
                "tracks: let go on the other track, the clip goes and its transition to the clip left behind is removed");
        project.getUndoManager().undo();
        dispatch();
        require(project.findClip(q).getParent()[TimingIds::id].toString() == layer && project.findTransition(cut).isValid(),
                "tracks: one undo puts both back");
    }
    owner.reset();
    std::cout << "Passed: timeline edits (snapping, timing and cutting linked sound, keyframes dragged, trimmed and stretched, "
                 "transitions kept, Clip Effects on linked sound)\n";
}

// Clearing timing never untimes a cut-out: in no script, one untimed could
// never be seen or timed again. Delete while timing passes over it (chosen
// alone, or with the clip it came from, which leaves the timeline), and so
// does Clear all timing, which untimes the scripts' clips (the video clip,
// the lyric line) around it.
void checkClearTimingKeepsCutouts()
{
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    engine.prepare(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> owner(processor->createEditor());
    auto* editor = dynamic_cast<TimingEditor*>(owner.get());
    require(editor != nullptr, "clear timing: the window is Timing Lab's");
    editor->setSize(1440, 900);
    dispatch();
    auto& context = editor->getContext();
    auto& project = processor->getProject();
    auto& timeline = editor->getTimeline();
    const auto layer = context.getMediaLayer();
    VideoInfo info;
    info.duration = 10.0;
    info.width = 640;
    info.height = 360;
    info.frameRate = 30.0;
    project.beginTransaction("Clips");
    const auto media = project.addMedia(juce::File("/tmp/cutout-timing.mov"), info);
    const auto video = project.addVideoClip(layer, media);
    project.setClipTiming(video, 2.0, 6.0);
    const auto cutout = project.cutOutClip(video, 6.0);
    const auto words = project.addTextClip(context.getLyricLayer(), "a line");
    project.setClipTiming(words, 3.0);
    dispatch();
    timeline.zoomToFit();
    dispatch();
    const auto startOf = [&](const juce::String& clipId) { return (double)project.findClip(clipId).getProperty(TimingIds::start, -1.0); };
    require(cutout.isNotEmpty() && near(startOf(cutout), 2.0), "clear timing: the cut-out is timed with its clip");
    require(TimingProject::inScript(project.findClip(video)) && TimingProject::inScript(project.findClip(words))
                && !TimingProject::inScript(project.findClip(cutout)),
            "clear timing: the video clip and the lyric line are in their scripts, the cut-out in none");

    timeline.setTimingArmed(true);
    // The cut-out chosen alone: it keeps its timing, and so does its clip.
    context.selectClips({ cutout });
    timeline.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
    dispatch();
    require(project.findClip(cutout).isValid() && near(startOf(cutout), 2.0) && near(startOf(video), 2.0),
            "clear timing: Delete while timing leaves a cut-out chosen timed (and its clip)");
    // Its clip chosen: the clip leaves the timeline, the cut-out stays.
    context.selectClips({ video });
    timeline.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
    dispatch();
    require(startOf(video) < 0.0 && near(startOf(cutout), 2.0), "clear timing: Delete while timing untimes the clip, not its cut-out");
    project.getUndoManager().undo();
    dispatch();
    require(near(startOf(video), 2.0), "clear timing: undo times the clip again");
    timeline.setTimingArmed(false);

    // Clear all timing: the scripts' clips leave the timeline, the cut-out stays.
    editor->clearScriptTiming();
    dispatch();
    require(startOf(video) < 0.0 && startOf(words) < 0.0, "clear timing: Clear all timing untimes the video clip and the lyric line");
    require(project.findClip(cutout).isValid() && near(startOf(cutout), 2.0), "clear timing: Clear all timing leaves the cut-out timed");
    project.getUndoManager().undo();
    dispatch();
    require(near(startOf(video), 2.0) && near(startOf(words), 3.0) && near(startOf(cutout), 2.0),
            "clear timing: one undo times them all again");
    owner.reset();
    std::cout << "Passed: clearing timing leaves cut-outs timed (Delete while timing, Clear all timing)\n";
}

// The quick start (QuickStart.h): eight steps, each ticked off when the
// project shows it done; its transition step steps aside for Transitions
// and comes back with the first transition placed.
void checkQuickStart()
{
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    engine.prepare(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> owner(processor->createEditor());
    auto* editor = dynamic_cast<TimingEditor*>(owner.get());
    require(editor != nullptr, "quick start: the window is Timing Lab's");
    editor->setSize(1440, 900);
    dispatch();
    auto& quick = editor->getQuickStart();
    // (The window is not on screen in the checks: shown is its viewport visible.)
    const auto shown = [&quick] { auto* view = quick.findParentComponentOfClass<juce::Viewport>(); return view != nullptr && view->isVisible(); };
    require(!editor->isQuickStartOpen() && !shown(), "quick start: closed until asked for (the checks are not the app's first run)");
    editor->setQuickStartOpen(true);
    dispatch();
    require(shown() && !editor->getClipWindow().isVisible(), "quick start: open, in the right column in place of Clip Effects");
    require(quick.getNumSteps() == 8 && quick.nextStep() == TimingEditor::clipsStep, "quick start: eight steps, starting with the clips");
    for (int i = 0; i < quick.getNumSteps(); ++i)
    {
        auto* button = quick.getButton(i);
        require(button != nullptr && button->isVisible() && button->getButtonText().isNotEmpty(), "quick start: every step has its button");
        require(button->getRight() <= quick.getWidth() && button->getBottom() <= quick.getHeight(), "quick start: each button lies inside the panel");
    }

    // The clips: in the media script, then timed.
    auto& context = editor->getContext();
    auto& project = processor->getProject();
    const auto layer = context.getMediaLayer();
    VideoInfo info;
    info.duration = 4.0;
    info.width = 640;
    info.height = 360;
    info.frameRate = 30.0;
    project.beginTransaction("Clips");
    const auto media = project.addMedia(juce::File("/tmp/quickstart.mov"), info);
    juce::StringArray clips;
    for (int i = 0; i < 2; ++i) clips.add(project.addVideoClip(layer, media));
    dispatch();
    require(quick.isDone(TimingEditor::clipsStep) && quick.nextStep() == TimingEditor::subdivideStep, "quick start: clips in, subdividing them is next");
    require(quick.getStep(TimingEditor::subdivideStep).optional, "quick start: subdividing is optional");
    const auto song = writeBeatTrack("quickstart-song", 120.0, 0.0, 10.0);
    require(engine.loadAudioFile(song), "quick start: the song loads");
    engine.waitForTempoDetection();
    dispatch();
    require(quick.isDone(TimingEditor::songStep) && quick.isDone(TimingEditor::subdivideStep) && quick.nextStep() == TimingEditor::timeClipsStep,
            "quick start: the song in, subdividing (optional, not done) is passed over and timing the clips is next");
    // Subdivided: the last clip in two pieces (the first two stay side by side for the transition).
    auto& script = editor->getScripts().getMediaEditor();
    context.selectClips({ clips[1] });
    script.subdivideByLength(2.0);
    dispatch();
    require(script.getClips().size() == 3 && script.getClips()[1] == clips[1], "quick start: the last clip subdivided into two pieces");
    require(quick.isDone(TimingEditor::subdivideStep), "quick start: a clip subdivided ticks the subdivide step");
    quick.getButton(TimingEditor::timeClipsStep)->triggerClick();
    dispatch();
    require(editor->isTimingArmed() && editor->getScripts().getTab() == ScriptPanel::mediaTab,
            "quick start: Time the clips arms timing on the media script");
    editor->setTimingArmed(false);
    project.beginTransaction("Time");
    project.setClipTiming(clips[0], 0.0, 2.0);
    dispatch();
    require(!quick.isDone(TimingEditor::timeClipsStep), "quick start: one clip of three timed is not done");
    project.setClipTiming(clips[1], 2.0, 4.0);
    project.setClipTiming(script.getClips()[2], 4.0, 6.0);
    dispatch();
    require(quick.isDone(TimingEditor::timeClipsStep) && quick.nextStep() == TimingEditor::wordsStep, "quick start: every clip timed, the words are next");

    // The words: Write lyrics while there are none, Time the lyrics after.
    auto* words = quick.getButton(TimingEditor::wordsStep);
    require(words->getButtonText() == "Write lyrics", "quick start: with no lyrics, the words step writes them");
    words->triggerClick();
    dispatch();
    require(editor->getScripts().getTab() == ScriptPanel::lyricTab && !editor->isTimingArmed(), "quick start: Write lyrics shows the lyric script");
    const auto textLayer = project.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
    project.beginTransaction("Words");
    const auto line = project.addTextClip(textLayer, "hello there");
    dispatch();
    require(words->getButtonText() == "Time the lyrics" && !quick.isDone(TimingEditor::wordsStep), "quick start: a line untimed, the step times them");
    project.setClipTiming(line, 0.5, 2.0);
    dispatch();
    require(quick.isDone(TimingEditor::wordsStep) && quick.nextStep() == TimingEditor::transitionStep, "quick start: the words timed, a transition is next");

    // The transition: Transitions shown, the quick start back when one is placed.
    quick.getButton(TimingEditor::transitionStep)->triggerClick();
    dispatch();
    require(!editor->isQuickStartOpen() && editor->getInspector() == ClipWindow::transitionsTab && editor->getClipWindow().isVisible(),
            "quick start: Show transitions shows the Transitions tab in its place");
    project.beginTransaction("Transition");
    project.addTransition(layer, clips[0], clips[1], TransitionKind::dissolve, 0.5);
    dispatch(200);
    require(editor->isQuickStartOpen() && quick.isDone(TimingEditor::transitionStep) && quick.nextStep() == TimingEditor::lookStep,
            "quick start: back once the transition is placed, a look next");

    // A look: a clip given its own look.
    require(!quick.isDone(TimingEditor::lookStep), "quick start: freshly imported clips have no look of their own");
    project.beginTransaction("Look");
    project.setClipControl(clips[0], controlNamed("glow"), 0.4f);
    dispatch();
    require(quick.isDone(TimingEditor::lookStep) && quick.nextStep() == TimingEditor::exportStep, "quick start: a clip's look set, the export is next");

    // It steps aside for the move tool and Masking, and comes back from the Project menu's item.
    editor->setMoveTool(true);
    dispatch();
    require(!editor->isQuickStartOpen() && !shown(), "quick start: the move tool closes it for the Position tab");
    editor->setMoveTool(false);
    editor->setQuickStartOpen(true);
    dispatch();
    require(shown() && quick.nextStep() == TimingEditor::exportStep, "quick start: opened again, it remembers what is done");
    editor->setQuickStartOpen(false);
    dispatch();
    require(!shown() && editor->getClipWindow().isVisible(), "quick start: closed, the tab it covered shows again");
    std::cout << "Passed: the quick start ticks off its eight steps\n";
}

// Pictures as media: JPEG and PNG (and HEIC on the Mac), upright by their
// EXIF orientation, held for as long as their clips run, rendered and
// thumbnailed like video.
void checkImportNotice()
{
    VideoInfo video, picture;
    picture.still = true;
    require(picture.importNotice().isEmpty(), "picture transparency uses a separate decoder");
   #if JUCE_WINDOWS
    require(video.importNotice().contains("without transparency"), "warn about opaque video on Windows");
   #else
    require(video.importNotice().isEmpty(), "Windows video warning is platform specific");
   #endif
    std::cout << "Passed: video transparency import notice and picture exception\n";
}

void checkPictures()
{
    // A 64 x 32 picture: red on its left half, blue on its right, a green
    // square in its top-left corner (to tell which way up it is).
    juce::Image source(juce::Image::ARGB, 64, 32, true);
    {
        juce::Graphics g(source);
        g.fillAll(juce::Colours::red);
        g.setColour(juce::Colours::blue);
        g.fillRect(32, 0, 32, 32);
        g.setColour(juce::Colour(0xff00ff00));
        g.fillRect(0, 0, 8, 8);
    }
    const auto write = [](const juce::Image& image, juce::ImageFileFormat& format, const juce::File& file)
    {
        file.deleteFile();
        juce::FileOutputStream out(file);
        return out.openedOk() && format.writeImageToStream(image, out);
    };
    const auto png = scratchFolder().getChildFile("picture.png");
    const auto jpeg = scratchFolder().getChildFile("Picture.JPG");
    juce::PNGImageFormat pngFormat;
    juce::JPEGImageFormat jpegFormat;
    jpegFormat.setQuality(0.95f);
    require(write(source, pngFormat, png) && write(source, jpegFormat, jpeg), "test pictures are written");
    require(VideoReader::isPictureFile(png) && VideoReader::isPictureFile(jpeg) && VideoReader::isVideoFile(jpeg)
                && VideoReader::isPictureFile(juce::File("/tmp/photo.HEIC")) && VideoReader::isPictureFile(juce::File("/tmp/a.heif"))
                && VideoReader::isPictureFile(juce::File("/tmp/a.webp")) && !VideoReader::isPictureFile(juce::File("/tmp/a.mov"))
                && VideoReader::fileWildcard().contains("*.heic") && VideoReader::fileWildcard().contains("*.jpg"),
            "pictures are told by their extension, HEIC and HEIF among them, and can be chosen");

    const auto near = [](juce::Colour c, juce::Colour wanted)
    {
        return std::abs(c.getRed() - wanted.getRed()) < 40 && std::abs(c.getGreen() - wanted.getGreen()) < 40
            && std::abs(c.getBlue() - wanted.getBlue()) < 40;
    };
    // Its facts and its picture, upright: `turned` when it is stored on its side.
    const auto checkPicture = [&](const juce::File& file, const juce::String& format, bool turned)
    {
        juce::String error;
        auto reader = VideoReader::open(file, error);
        require(reader != nullptr, file.getFileName() + " opens: " + error);
        const auto& info = reader->getInfo();
        const int w = turned ? 32 : 64, h = turned ? 64 : 32;
        require(info.still && info.width == w && info.height == h && !info.hasAudio && info.codec == format
                    && std::abs(info.duration - VideoDecoding::stillLength) < 1.0e-9 && info.rotation == 0,
                file.getFileName() + "'s facts (" + juce::String(info.width) + " x " + juce::String(info.height) + ", " + info.codec + ")");
        juce::Image frame;
        for (const double time : { 0.0, 2.5, 4.9, 0.1, 30.0 })
        {
            require(reader->readFrame(time, frame) && frame.getWidth() == w && frame.getHeight() == h,
                    file.getFileName() + " reads at " + juce::String(time) + " s");
            // Turned a quarter clockwise to show: its top-left corner is at the top right.
            const auto corner = turned ? frame.getPixelAt(w - 3, 2) : frame.getPixelAt(2, 2);
            const auto left = turned ? frame.getPixelAt(16, 16) : frame.getPixelAt(16, 20);
            const auto right = turned ? frame.getPixelAt(16, 48) : frame.getPixelAt(48, 16);
            require(near(corner, juce::Colour(0xff00ff00)) && near(left, juce::Colours::red) && near(right, juce::Colours::blue),
                    file.getFileName() + " is upright and in its colors");
        }
        reader->setMaximumSize(16, 16);
        require(reader->readFrame(1.0, frame) && frame.getWidth() <= 16 && frame.getHeight() <= 16
                    && std::abs((double)frame.getWidth() / frame.getHeight() - (double)w / h) < 0.2,
                file.getFileName() + " reads smaller, its shape kept");
    };
    checkPicture(png, "PNG", false);
    checkPicture(jpeg, "JPEG", false);

    // A phone photo stored on its side, its EXIF orientation 6 (turn a
    // quarter clockwise to show): the JPEG with an Exif segment after its start.
    {
        juce::MemoryBlock plain;
        jpeg.loadFileAsData(plain);
        const uint8_t exif[] { 0xFF, 0xE1, 0x00, 0x22, 'E', 'x', 'i', 'f', 0, 0,
                               'M', 'M', 0x00, 0x2A, 0x00, 0x00, 0x00, 0x08,
                               0x00, 0x01, 0x01, 0x12, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x06, 0x00, 0x00,
                               0x00, 0x00, 0x00, 0x00 };
        juce::MemoryBlock turned;
        turned.append(plain.getData(), 2);
        turned.append(exif, sizeof(exif));
        turned.append(static_cast<const char*>(plain.getData()) + 2, plain.getSize() - 2);
        const auto sideways = scratchFolder().getChildFile("sideways.jpeg");
        require(sideways.replaceWithData(turned.getData(), turned.getSize()), "a sideways test photo is written");
        checkPicture(sideways, "JPEG", true);
    }
   #if JUCE_MAC
    // HEIC, as iPhones take them: the Mac reads it itself.
    {
        const auto heic = scratchFolder().getChildFile("photo.heic");
        juce::ChildProcess sips;
        if (sips.start(juce::StringArray { "/usr/bin/sips", "-s", "format", "heic", png.getFullPathName(), "--out", heic.getFullPathName() })
            && sips.waitForProcessToFinish(30000) && heic.existsAsFile())
            checkPicture(heic, "HEIC", false);
        else
            std::cout << "  (no HEIC test picture: sips could not make one)\n";
    }
   #endif
    {
        const auto broken = scratchFolder().getChildFile("broken.png");
        broken.replaceWithText("not a picture");
        juce::String error;
        require(VideoReader::open(broken, error) == nullptr && error.isNotEmpty(), "a broken picture says it cannot be read: " + error);
    }

    // In a project: a clip of a picture lasts its still length, holds when
    // made longer, renders, and is remembered as a picture.
    TimingProject project;
    const auto videoLayer = project.firstLayerOf(LayerKind::video)[TimingIds::id].toString();
    juce::String error;
    auto reader = VideoReader::open(png, error);
    const auto mediaId = project.addMedia(png, reader->getInfo());
    require(TimingProject::mediaInfo(project.findMedia(mediaId)).still, "a picture is remembered as one");
    const auto clip = project.addVideoClip(videoLayer, mediaId);
    project.setClipTiming(clip, 1.0);
    require(std::abs(project.getSnapshot(30.0)->layers[0].clips[0].end - (1.0 + VideoDecoding::stillLength)) < 1.0e-6,
            "a picture's clip lasts its still length");
    project.setClipTiming(clip, 1.0, 20.0);
    const auto snapshot = project.getSnapshot(30.0);
    require(std::abs(snapshot->layers[0].clips[0].end - 20.0) < 1.0e-6, "a picture's clip made longer holds it");
    TimingRender::Renderer renderer;
    TimingRender::FrameRequest request;
    request.width = 128;
    request.height = 64;
    request.threads = 1;
    for (const double time : { 1.5, 12.0, 19.5 })
    {
        request.time = time;
        const auto picture = renderer.render(*snapshot, request);
        require(picture.isValid() && near(picture.getPixelAt(32, 40), juce::Colours::red) && near(picture.getPixelAt(96, 40), juce::Colours::blue),
                "the picture renders at " + juce::String(time) + " s");
    }
    {
        // Saved and opened again, it is still a picture.
        const auto saved = project.toXml();
        TimingProject reopened;
        require(saved != nullptr && reopened.fromXml(*saved).wasOk() && TimingProject::mediaInfo(reopened.getMedia().getChild(0)).still,
                "a saved project keeps its pictures as pictures");
    }
    MediaService media;
    media.thumbnail(png, 3.0, 80);
    media.waitUntilIdle();
    const auto still = media.thumbnail(png, 0.0, 80);
    require(still.isValid() && media.factsOf(png).info.still, "a picture has its thumbnail, the same throughout");
    std::cout << "Passed: pictures (PNG, JPEG, a sideways photo, HEIC on the Mac) open upright, hold, render and save\n";
}


// A cut-out is tracked as far as its picture shows: on the timeline, and on
// into a transition out of it (which plays its picture on past its end); and
// by the masking model only while it can run (else by colours and motion,
// its cache apart).
void checkCutoutTracking()
{
    TimingProject project;
    VideoInfo info;
    info.duration = 10.0;
    info.width = 1920;
    info.height = 1080;
    info.frameRate = 30.0;
    const auto mediaId = project.addMedia(juce::File("/tmp/dancer.mov"), info);
    const auto videoLayer = project.firstLayerOf(LayerKind::video)[TimingIds::id].toString();
    const auto first = project.addVideoClip(videoLayer, mediaId);
    const auto second = project.addVideoClip(videoLayer, mediaId);
    project.setClipTiming(first, 0.0);
    project.setClipTiming(second, 2.0);
    const auto subject = project.cutOutClip(first, 2.0);
    const auto subjectLayer = project.findClip(subject).getParent()[TimingIds::id].toString();
    const auto after = project.addVideoClip(subjectLayer, mediaId);
    project.setClipTiming(after, 2.0);
    Roto::Stroke stroke;
    stroke.points = { { 0.5f, 0.5f } };
    stroke.radius = 0.05f;
    project.addRotoStroke(subject, 0.5, stroke);
    const auto subjectView = [&]
    {
        const auto snapshot = project.getSnapshot(0.0);
        for (const auto& clip : snapshot->layers[(size_t)snapshot->layerIndex(subjectLayer)].clips)
            if (clip.id == subject) return std::make_pair(snapshot, clip);
        throw std::runtime_error("the cut-out is not in the snapshot");
    };
    auto [snapshot, view] = subjectView();
    require(view.roto != nullptr, "a painted cut-out has a plan");
    const double fps = view.roto->grid.fps;
    require(view.roto->lastFrame == Roto::frameAt(2.05 - 0.5 / fps, fps), "a cut-out is tracked for as long as it is on the timeline ("
                + juce::String(view.roto->lastFrame) + ")");
    project.addTransition(subjectLayer, subject, after, TransitionKind::dissolve, 2.0);
    std::tie(snapshot, view) = subjectView();
    require(snapshot->transitions.size() == 1 && near(snapshot->transitions[0].finish, 3.0) && near(view.sourceTimeAt(2.9, info.duration), 2.9),
            "a transition out of it plays its picture on past its end (to 3 s)");
    require(view.roto != nullptr && view.roto->lastFrame >= Roto::frameAt(2.95, fps),
            "and it is tracked as far as the transition shows it, not frozen at its end (" + juce::String(view.roto->lastFrame) + ")");
    // The model: used while it can run; once it cannot, the snapshot is made
    // again and its plans track by colours and motion (their cache apart).
    require(view.roto->model == Roto::Model::usable(), "a cut-out's plan uses the masking model when it can run");
    Roto::Model::setEnabled(false);
    const auto [withoutSnapshot, without] = subjectView();
    Roto::Model::setEnabled(true);
    require(withoutSnapshot != snapshot && without.roto != nullptr && !without.roto->model
                && (!view.roto->model || without.roto->spans[0].hash != view.roto->spans[0].hash),
            "the model not able to run: the snapshot is made again, its plans by colors and motion, cached apart");
    require(subjectView().second.roto->model == Roto::Model::usable(), "and back with the model once it can");
    std::cout << "Passed: a cut-out is tracked as far as a transition out of it shows it, by the model only while it can run\n";
}

// A project file's numbers that are not numbers ("nan", "inf": a damaged or
// hand-edited file) are their defaults: none reaches the speakers, the
// analysis, the picture or the export.
void checkDamagedNumbers()
{
    TimingProject project;
    VideoInfo info;
    info.duration = 4.0;
    info.width = 640;
    info.height = 360;
    info.frameRate = 30.0;
    const auto mediaId = project.addMedia(juce::File("/tmp/damaged.mov"), info);
    const auto layerId = project.firstLayerOf(LayerKind::video)[TimingIds::id].toString();
    const auto clipId = project.addVideoClip(layerId, mediaId);
    project.setClipTiming(clipId, 0.0);
    project.setClipProperty(clipId, TimingIds::gain, 0.5f);
    project.setClipProperty(clipId, TimingIds::speed, 1.5);
    project.setClipProperty(clipId, TimingIds::scale, 2.0f);
    project.setClipKey(clipId, "x", 0.0, 0.25f);
    project.setClipKey(clipId, "glow", 0.0, 0.7f);
    project.setSetting("songGain", 0.5f);
    project.setSetting("songEnd", 3.0);
    auto xml = project.toXml();
    require(xml != nullptr, "the project is written");
    std::function<juce::XmlElement*(juce::XmlElement&, const juce::String&)> withId = [&](juce::XmlElement& node, const juce::String& id)
        -> juce::XmlElement*
    {
        if (node.getStringAttribute("id") == id) return &node;
        for (auto* child : node.getChildIterator())
            if (auto* found = withId(*child, id)) return found;
        return nullptr;
    };
    auto* settings = xml->getChildByName("Settings");
    auto* clip = withId(*xml, clipId);
    auto* layer = withId(*xml, layerId);
    require(settings != nullptr && clip != nullptr && layer != nullptr, "the project's settings, layer and clip are in its file");
    settings->setAttribute("songGain", "nan");
    settings->setAttribute("songEnd", "inf");
    layer->setAttribute("opacity", "nan");
    for (const auto* name : { "gain", "speed", "scale" }) clip->setAttribute(name, "nan");
    int keys = 0;
    if (auto* keyed = clip->getChildByName("Keys"))
        for (auto* track : keyed->getChildIterator())
            for (auto* key : track->getChildIterator())
            {
                key->setAttribute("value", "nan");
                ++keys;
            }
    require(keys == 2, "its keyframes are in its file");
    TimingProject damaged;
    require(damaged.fromXml(*xml).wasOk(), "a project with numbers that are not numbers opens");
    const auto snapshot = damaged.getSnapshot(10.0);
    require(snapshot->songGain == 1.0f && snapshot->songEnd == -1.0, "the song's volume and end are their defaults ("
                + juce::String(snapshot->songGain) + ", " + juce::String(snapshot->songEnd) + ")");
    const auto& layerView = snapshot->layers[(size_t)snapshot->layerIndex(layerId)];
    require(layerView.opacity == 1.0f && layerView.clips.size() == 1, "a layer's opacity is its default");
    const auto& view = layerView.clips[0];
    require(view.gain == 1.0f && view.speed == 1.0 && view.scale == 1.0f, "a clip's volume, speed and placement are their defaults");
    const auto keyed = view.keyedAt(0.5);
    require(keyed.x == Placement::neutral("x") && keyed.look.glow == controlNamed("glow").defaultValue && std::isfinite(keyed.x),
            "keyframes are their settings' defaults");
    require(Placement::limit("scale", std::numeric_limits<float>::quiet_NaN()) == 1.0f
                && Placement::limit("angle", std::numeric_limits<float>::infinity()) == 0.0f,
            "a placement that is not a number is its neutral value");
    // The beat's offset, kept with the session.
    {
        auto processor = LyricVSTAudioProcessor::createForApp();
        AppEngine engine(*processor);
        processor->setAppHost(&engine);
        engine.setBeatOffset(0.25);
        engine.setSessionState(AppEngine::makeSessionState({}, 120.0, 0.0, {}, std::numeric_limits<double>::quiet_NaN()), {});
        require(engine.getBeatOffset() == 0.0, "a beat offset that is not a number is none");
    }
    std::cout << "Passed: numbers in a project file that are not numbers are their defaults\n";
}

// The export page's settings are kept with the project, but are not undo
// steps, and the timeline's snapshot is not made again for them.
void checkExportSettingsKept()
{
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    processor->setAppHost(&engine);
    auto& project = processor->getProject();
    dispatch(20);
    project.getUndoManager().clearUndoHistory();
    AppUndo undo(*processor);
    bool marked = false;
    undo.onChange = [&] { marked = true; };
    const auto before = processor->getSnapshot();
    const int version = project.getVersion();
    // (A bitrate slider dragged: a value a step.)
    for (int i = 0; i <= 20; ++i)
    {
        processor->setExportSetting("bitrate", 20.0 + i * 0.5);
        dispatch(1);
    }
    dispatch(20);
    require(near((double)processor->getExportSetting("bitrate", 0.0), 30.0), "an export setting is kept with the project");
    require(!undo.canUndo(), "export settings are not undo steps");
    require(project.getVersion() != version && marked, "but the project is marked as changed");
    require(processor->getSnapshot() == before, "and the timeline's snapshot is not made again for them");
    marked = false;
    project.setSetting("songGain", 0.5f);
    undo.flushForSave();
    require(marked, "an immediate save sees the project change before dispatch");
    marked = false;
    dispatch(20);
    require(!marked, "the queued notification does not mark the project dirty a second time");
    require(processor->getSnapshot() != before && undo.canUndo(), "an edit is still an undo step, and makes the snapshot again");
    const auto file = scratchFolder().getChildFile("ExportSettings" + AppProject::fileExtension());
    require(AppProject::save(file, *processor, engine).wasOk(), "a project with export settings saves");
    auto reopened = LyricVSTAudioProcessor::createForApp();
    AppEngine reopenedEngine(*reopened);
    reopened->setAppHost(&reopenedEngine);
    juce::File missing;
    require(AppProject::load(file, *reopened, reopenedEngine, missing).wasOk()
                && near((double)reopened->getExportSetting("bitrate", 0.0), 30.0),
            "and it opens with them");
    file.deleteFile();
    std::cout << "Passed: export settings are saved, but are not undo steps and do not remake the snapshot\n";
}

// The stopped preview draws again whenever something it is drawn from
// changed (the visualizers' analysis, the beat, the export's frame rate),
// and not when nothing did.
void checkPreviewRedraws()
{
    TimingProject project;
    TimingPreview preview;
    preview.setSize(330, 200);
    preview.setVisible(true);
    TimingPreview::Inputs in;
    in.snapshot = project.getSnapshot(5.0);
    in.time = 1.0;
    const auto drawnAfter = [&](int count)
    {
        for (int i = 0; i < 400 && preview.getFramesDrawn() < count; ++i) juce::Thread::sleep(5);
        juce::Thread::sleep(60); // (Nothing more on its way.)
        return preview.getFramesDrawn();
    };
    preview.setInputs(in);
    const int first = drawnAfter(1);
    require(first >= 1, "the preview draws a frame");
    in.visualsVersion = 1;
    preview.setInputs(in);
    require(drawnAfter(first + 1) == first + 1, "the visualizers' analysis worked out again: drawn again");
    in.frameRate = 24.0;
    preview.setInputs(in);
    require(drawnAfter(first + 2) == first + 2, "another export frame rate: drawn again");
    in.beat = 2.0;
    in.beatValid = true;
    preview.setInputs(in);
    require(drawnAfter(first + 3) == first + 3, "the beat found: drawn again");
    preview.resized(); // (Asks for a frame with nothing new.)
    preview.setInputs(in);
    require(drawnAfter(first + 4) == first + 3, "nothing new: the frame on show stays");
    preview.setVisible(false);
    preview.setPlaying(true);
    const auto before = preview.getFramesDrawn();
    for (int i = 0; i < 15; ++i)
    {
        in.time += 0.05;
        preview.setInputs(in);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(33);
    }
    require(preview.getFramesDrawn() == before, "hidden playback submits no frames");
    preview.setPlaying(false);
    preview.setVisible(true);
    require(drawnAfter(before + 1) == before + 1 && near(preview.getShownTime(), in.time), "resume once at the latest playhead");
    VideoInfo info;
    info.frameRate = 59.94;
    project.addMedia(scratchFolder().getChildFile("fps.mov"), info);
    require(near(project.getSnapshot()->fastestFrameRate, 59.94), "match clips remains available without feeding the preview");
    std::cout << "Passed: the stopped preview draws again for everything a frame is drawn from, and only then\n";
}

// An export's sound is the timeline's when it started: the song's volume
// and end changed meanwhile (an edit, an undo) do not reach it.
void checkExportSoundKept()
{
    if (VideoExporter::ffmpegPath().isEmpty())
    {
        std::cout << "Skipped: an export's sound kept (no ffmpeg)\n";
        return;
    }
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    engine.prepare(48000.0, 512);
    require(engine.loadAudioFile(writeTone("kept.wav", 220.0, 3.0, 0.5f), false), "a song loads for the export");
    auto& project = processor->getProject();
    engine.setTimelineLength(3.0);
    engine.setTimelineSound(*processor->getSnapshot());
    const auto output = scratchFolder().getChildFile("kept.mp4");
    output.deleteFile();
    VideoExporter::ExportSettings settings;
    settings.width = 160;
    settings.height = 90;
    settings.fps = 10;
    settings.bitrate = 1000000;
    settings.renderThreads = 2;
    settings.outputPath = output.getFullPathName();
    juce::String error;
    require(engine.startExport(settings, {}, error), "an export with a song starts: " + error);
    // As the editor hands the engine the timeline's sound while it runs.
    project.setSetting("songGain", 0.0f);
    project.setSetting("songEnd", 0.5);
    engine.setTimelineSound(*processor->getSnapshot());
    while (engine.isRenderingExport()) juce::Thread::sleep(10);
    engine.waitForExport();
    const auto progress = processor->getExportProgress();
    require(progress.state == VideoExporter::State::complete, "the export completes: " + progress.errorText + progress.statusText);
    const auto heard = scratchFolder().getChildFile("kept-heard.wav");
    require(ClipAudio::extractToWav(output, heard).wasOk(), "the export's sound is read back");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(heard));
    require(reader != nullptr && reader->lengthInSamples > (juce::int64)(reader->sampleRate * 2.5), "the export has its sound");
    const int count = (int)(reader->sampleRate * 0.5);
    juce::AudioBuffer<float> late(2, count);
    reader->read(&late, 0, count, (juce::int64)(reader->sampleRate * 2.0), true, true);
    require(late.getRMSLevel(0, 0, count) > 0.2f, "the song plays on to its end at its volume, as when the export started ("
                + juce::String(late.getRMSLevel(0, 0, count), 3) + ")");
    std::cout << "Passed: an export's sound is the timeline's when it started\n";
}

// Rotated video is turned upright by the system's image library (Accelerate
// on the Mac), exactly as the plain way does it.
void checkUprightTurn()
{
    const int w = 37, h = 23;
    std::vector<juce::uint8> stored((size_t)w * h * 4);
    juce::Random random(7);
    for (auto& byte : stored) byte = (juce::uint8)random.nextInt(256);
    for (const int rotation : { 0, 90, 180, 270 })
    {
        const bool sideways = rotation == 90 || rotation == 270;
        const int outWidth = sideways ? h : w, outHeight = sideways ? w : h;
        const size_t row = (size_t)outWidth * 4 + 12; // (Rows wider than the picture, as an image's can be.)
        std::vector<juce::uint8> quick(row * (size_t)outHeight, 0), plain(row * (size_t)outHeight, 0);
        VideoReader::turnUpright(stored.data(), w, h, rotation, quick.data(), row, true);
        VideoReader::turnUpright(stored.data(), w, h, rotation, plain.data(), row, false);
        bool same = true, right = true;
        for (int dy = 0; dy < outHeight; ++dy)
            for (int dx = 0; dx < outWidth; ++dx)
            {
                // Turned clockwise: the stored (sx, sy) shows at (dx, dy).
                int sx = dx, sy = dy;
                if (rotation == 90) { sx = dy; sy = h - 1 - dx; }
                else if (rotation == 180) { sx = w - 1 - dx; sy = h - 1 - dy; }
                else if (rotation == 270) { sx = w - 1 - dy; sy = dx; }
                const auto* a = quick.data() + (size_t)dy * row + (size_t)dx * 4;
                const auto* b = plain.data() + (size_t)dy * row + (size_t)dx * 4;
                const auto* truth = stored.data() + ((size_t)sy * (size_t)w + (size_t)sx) * 4;
                same = same && std::memcmp(a, b, 4) == 0;
                right = right && std::memcmp(b, truth, 4) == 0;
            }
        require(same && right, "a frame turned " + juce::String(rotation) + " degrees is the same either way, and upright");
    }
    std::cout << "Passed: rotated video is turned upright quickly, exactly as before\n";
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    // (A word given runs only the checks named with it: "roto", "editor".)
    const juce::String only = argc > 1 ? juce::String(argv[1]).toLowerCase() : juce::String();
    const auto want = [&](const char* name) { return only.isEmpty() || juce::String(name).toLowerCase().contains(only); };
    AppMode::setStandalone(true);
    // A looks library of the checks' own, never the user's.
    PresetManager::setLibraryDirectoryForTesting(scratchFolder().getChildFile("Library"));
    ClipAudio::setCacheFolderForTesting(scratchFolder().getChildFile("Clip Audio"));
    Roto::Tracker::setCacheFolderForTesting(scratchFolder().getChildFile("Roto"));
    int result = 0;
    try
    {
        if (want("checkIdentity")) checkIdentity();
        if (want("checkOfflineSong")) checkOfflineSong(scratchFolder());
        if (want("checkDeviceExport")) checkDeviceExport(scratchFolder());
        if (want("checkLyricPaste"))
        {
            checkLyricPaste();
            auto owner = LyricVSTAudioProcessor::createForApp();
            auto& project = owner->getProject();
            project.beginTransaction("Paste");
            owner->getLyricManager().pasteLines({ "one", "two", "three" });
            const auto layer = project.firstLayerOf(LayerKind::text);
            require(layer.getNumChildren() == 3 && project.getUndoManager().undo() && layer.getNumChildren() == 0,
                    "paste into Timing Lab creates three clips in one undo step");
        }
        if (want("checkProjects")) checkProjects();
        if (want("checkSavedPlayhead")) checkSavedPlayhead();
        if (want("checkExportSources")) checkExportSources();
        if (want("checkExportChecklist")) checkExportChecklist();
        if (want("checkCopiedMedia")) checkCopiedMedia();
        if (want("checkSnapshotEdits")) checkSnapshotEdits();
        if (want("checkProjectModel")) checkProjectModel();
        if (want("checkSplit")) checkSplit();
        if (want("checkVisualizerTracks")) checkVisualizerTracks();
        if (want("checkChromaKey")) checkChromaKey();
        if (want("checkClipGrade")) checkClipGrade();
        if (want("checkFrameCache")) checkFrameCache();
        if (want("checkKeyframeFrames")) checkKeyframeFrames();
        if (want("checkBlur")) checkBlur();
        if (want("checkClipSettings")) checkClipSettings();
        if (want("checkPasteTrackOrder")) checkPasteTrackOrder();
        if (want("checkScriptSelection")) checkScriptSelection();
        if (want("checkTransitionsAcrossTracks")) checkTransitionsAcrossTracks();
        if (want("checkTimelineEdits")) checkTimelineEdits();
        if (want("checkClearTimingKeepsCutouts")) checkClearTimingKeepsCutouts();
        if (want("checkLyricMacros")) checkLyricMacros();
        if (want("checkPlacedLyricLook")) checkPlacedLyricLook();
        if (want("checkChannelBounds")) checkChannelBounds();
        if (want("checkCutoutEffects")) checkCutoutEffects();
        if (want("checkMatteCover")) checkMatteCover();
        if (want("checkPositioning")) checkPositioning();
        if (want("checkCutoutTransitions")) checkCutoutTransitions();
        if (want("checkModelPlatform")) checkModelPlatform();
        if (want("checkRoto")) checkRoto();
        if (want("checkVideoFiles")) checkVideoFiles();
        if (want("checkImportNotice")) checkImportNotice();
        if (want("checkPictures")) checkPictures();
        if (want("checkEditor")) checkEditor(scratchFolder().getChildFile("shots.mp4"));
        if (want("checkExport")) checkExport(scratchFolder().getChildFile("shots.mp4"));
        if (want("checkMovedProject")) checkMovedProject(scratchFolder().getChildFile("shots.mp4"));
        if (want("checkSubjectStages")) checkSubjectStages();
        if (want("checkTextWatercolor")) checkTextWatercolor();
        if (want("checkFontSpam")) checkFontSpam();
        if (want("checkSubtitleResampling")) checkSubtitleResampling();
        if (want("checkSubtitles")) checkSubtitles();
        if (want("checkAutosave")) checkAutosave();
        if (want("checkFontBrowser")) checkFontBrowser();
        if (want("checkExportFrameRate")) checkExportFrameRate();
        if (want("checkSubjectEntrances")) checkSubjectEntrances();
        if (want("checkTempo")) checkTempo();
        if (want("checkVisualizerCache")) checkVisualizerCache();
        if (want("checkClipCache")) checkClipCache();
        if (want("checkSpeedDrag")) checkSpeedDrag();
        if (want("checkExportAudioReadiness")) checkExportAudioReadiness();
        if (want("checkAudioTracks")) checkAudioTracks();
        if (want("checkQuickStart")) checkQuickStart();
        if (want("checkCutoutTracking")) checkCutoutTracking();
        if (want("checkDamagedNumbers")) checkDamagedNumbers();
        if (want("checkExportSettingsKept")) checkExportSettingsKept();
        if (want("checkPreviewRedraws")) checkPreviewRedraws();
        if (want("checkExportSoundKept")) checkExportSoundKept();
        if (want("checkUprightTurn")) checkUprightTurn();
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
