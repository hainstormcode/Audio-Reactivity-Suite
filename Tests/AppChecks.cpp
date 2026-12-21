// Checks for the Lyric Video Maker / Audio Playground app (the Standalone target): the song's
// audio track, playback through the plug-in, the whole-song export (also on
// a GPU encoder), project files, undo, and the editor's app features.
// Built for both editions (LyricVSTAppChecks, AudioLabAppChecks).
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Core/LyricLineEditor.h"
#include "../Core/ExportPanel.h"
#include "../Source/AppEngine.h"
#include "../Source/AppProject.h"
#include "../Source/AppUndo.h"
#include "../Source/AboutNotices.h"
#include "../Source/PresetBlendBar.h"
#include "../Core/SongDecoder.h"
#include "../Core/SafeFiles.h"
#include "../Core/Autosave.h"
#include <atomic>
#include <cmath>
#include <iostream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>

#include "VideoProbe.h"
#include "OfflineSongChecks.h"
#include "DeviceExportChecks.h"
#include "LyricPasteChecks.h"

namespace
{
void require(bool condition, const juce::String& description)
{
    if (!condition) throw std::runtime_error(description.toStdString());
}

template <typename Type>
Type* find(juce::Component& root, std::function<bool(Type&)> matches = {})
{
    if (auto* found = dynamic_cast<Type*>(&root); found != nullptr && (!matches || matches(*found))) return found;
    for (auto* child : root.getChildren())
        if (auto* found = find<Type>(*child, matches)) return found;
    return nullptr;
}

// A stereo song: a chord with a beat, `seconds` long.
juce::File writeSong(const juce::File& file, double seconds, double sampleRate = 44100.0)
{
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(new juce::FileOutputStream(file), sampleRate, 2, 16, {}, 0));
    require(writer != nullptr, "could not write the test song");
    const int length = (int)(seconds * sampleRate);
    juce::AudioBuffer<float> audio(2, length);
    for (int i = 0; i < length; ++i)
    {
        const double t = i / sampleRate;
        const float beat = std::fmod(t, 0.5) < 0.08 ? 0.5f : 0.0f;
        const float tone = 0.2f * (float)(std::sin(juce::MathConstants<double>::twoPi * 110.0 * t)
                                          + std::sin(juce::MathConstants<double>::twoPi * 440.0 * t));
        audio.setSample(0, i, tone + beat * (float)std::sin(juce::MathConstants<double>::twoPi * 60.0 * t));
        audio.setSample(1, i, tone * 0.8f + beat * (float)std::sin(juce::MathConstants<double>::twoPi * 60.0 * t));
    }
    writer->writeFromAudioSampleBuffer(audio, 0, length);
    return file;
}

// An output device for the checks that opens nothing: a thread of the
// checks' own calls the engine back, as Core Audio's does.
struct StandInDevice final : juce::AudioIODevice
{
    StandInDevice() : juce::AudioIODevice("Stand-in output", "Checks") {}
    juce::StringArray getOutputChannelNames() override { return { "Left", "Right" }; }
    juce::StringArray getInputChannelNames() override { return {}; }
    juce::Array<double> getAvailableSampleRates() override { return { 48000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override { return { 512 }; }
    int getDefaultBufferSize() override { return 512; }
    juce::String open(const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
    void close() override {}
    bool isOpen() override { return true; }
    void start(juce::AudioIODeviceCallback*) override {}
    void stop() override {}
    bool isPlaying() override { return true; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return 512; }
    double getCurrentSampleRate() override { return 48000.0; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override { return 3; } // Left and right.
    juce::BigInteger getActiveInputChannels() const override { return {}; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
};

// Renders and waits for the export to finish.
VideoExporter::ExportProgress exportSong(LyricVSTAudioProcessor& processor, AppEngine& engine, const juce::File& output,
                                         bool hardware)
{
    VideoExporter::ExportSettings settings;
    settings.width = 320;
    settings.height = 180;
    settings.fps = 24;
    settings.bitrate = 2000000;
    settings.renderThreads = 2;
    settings.outputPath = output.getFullPathName();
    settings.hardwareEncoding = hardware;
    juce::String error;
    require(engine.startExport(settings, processor.getCurrentLook(), error), "the app starts an export: " + error);
    require(engine.isRenderingExport(), "the engine reports the export");
    bool sawProgress = false;
    VideoExporter::ExportProgress lastRendering;
    while (engine.isRenderingExport())
    {
        const auto progress = processor.getExportProgress();
        if (progress.state == VideoExporter::State::capturing && progress.progress > 0.05f)
        {
            sawProgress = true;
            lastRendering = progress;
        }
        juce::Thread::sleep(10);
    }
    engine.waitForExport();
    auto progress = processor.getExportProgress();
    require(progress.state == VideoExporter::State::complete, "the export completes: " + progress.errorText + progress.statusText);
    require(sawProgress, "the app's export shows real progress while rendering");
    progress.encoder = lastRendering.encoder;
    return progress;
}

// A drum loop (Timing Lab's tempo checks' own): kick on 1 and 3 (the
// downbeat strongest), snare on 2 and 4, hats on the eighths.
juce::File writeBeatTrack(const juce::File& file, double bpm, double firstDownbeat, double seconds)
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
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(new juce::FileOutputStream(file), rate, 2, 16, {}, 0));
    require(writer != nullptr, "a WAV for the tempo checks");
    writer->writeFromAudioSampleBuffer(song, 0, total);
    return file;
}

// A DAW's play head: a steady tempo and time signature, at a moment.
struct FixedPlayHead final : juce::AudioPlayHead
{
    double bpm = 120.0, seconds = 0.0, ppq = 0.0, barStart = 0.0;
    int numerator = 4, denominator = 4;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm(bpm);
        info.setTimeInSeconds(seconds);
        info.setPpqPosition(ppq);
        info.setPpqPositionOfLastBarStart(barStart);
        info.setTimeSignature(TimeSignature { numerator, denominator });
        return info;
    }
};

// The beat grid, its quantize, the tempo found in the app and a DAW's
// project tempo in a plug-in (Lyric Video Maker).
void checkBeatGrid(const juce::File& scratch)
{
    const auto near = [](double a, double b, double within = 1.0e-6) { return std::abs(a - b) <= within; };
    {
        BeatGrid grid;
        require(!grid.isValid() && grid.snap(1.23) == 1.23, "no tempo: no grid, nothing snaps");
        grid.bpm = 120.0;
        grid.offset = 0.1;
        require(near(grid.beatLength(), 0.5) && near(grid.barLength(), 2.0), "a beat and a bar at 120 BPM");
        require(near(grid.snap(0.34), 0.1) && near(grid.snap(0.36), 0.6) && near(grid.snap(0.0), 0.1), "times snap to the nearest beat");
        require(grid.isBarLine(2.1) && !grid.isBarLine(2.6), "bar lines every four beats from bar 1");
        require(near(grid.stepFor(100.0, 7.0), 0.5) && near(grid.stepFor(2.0, 7.0), 4.0), "zoomed out, the grid draws bars");
    }
    {
        // A DAW at 90 BPM in 3/4, the playhead in bar 5 (ppq 13.5, the bar from 12): bars of three beats from 0.25 s.
        FixedPlayHead host;
        host.bpm = 90.0;
        host.numerator = 3;
        host.ppq = 13.5;
        host.barStart = 12.0;
        host.seconds = 0.25 + 13.5 * 60.0 / 90.0;
        auto grid = BeatGrid::fromHost(*host.getPosition());
        require(grid.isValid() && grid.bpm == 90.0 && grid.beatsPerBar == 3 && near(grid.offset, 0.25, 1.0e-9),
                "the DAW's tempo, time signature and bars give the grid (offset " + juce::String(grid.offset, 6) + ")");
        host.numerator = 6;
        host.denominator = 8;
        grid = BeatGrid::fromHost(*host.getPosition());
        require(near(grid.beatLength(), 60.0 / 90.0 / 2.0) && grid.beatsPerBar == 6, "in 6/8 a beat is an eighth note");

        // The plug-in hears it as it plays, and its editor's Command-U quantizes to it.
        host.numerator = 4;
        host.denominator = 4;
        host.bpm = 120.0;
        host.ppq = 8.0;
        host.barStart = 8.0;
        host.seconds = 4.0;
        LyricVSTAudioProcessor plugin;
        plugin.setPlayHead(&host);
        plugin.prepareToPlay(48000.0, 512);
        require(!plugin.getBeatGrid().isValid(), "before the DAW plays, no grid");
        juce::AudioBuffer<float> block(2, 512);
        block.clear();
        juce::MidiBuffer midi;
        plugin.processBlock(block, midi);
        grid = plugin.getBeatGrid();
        require(plugin.getAppHost() == nullptr && grid.isValid() && grid.bpm == 120.0 && near(grid.offset, 0.0, 1.0e-9),
                "a DAW's plug-in takes the project's tempo and bars");
        host.seconds += 1.0e-5; // A block's jitter: the grid holds still.
        plugin.processBlock(block, midi);
        require(plugin.getBeatGrid() == grid, "the DAW's grid holds still through a block's jitter");

        auto& lyrics = plugin.getLyricManager();
        lyrics.setLyrics("One\nTwo\nThree\nFour");
        lyrics.setTimings({ 0.12, 1.07, 2.2, -1.0 });
        LyricVSTAudioProcessorEditor editor(plugin);
        editor.setSize(1280, 820);
        auto* script = find<LyricLineEditorComponent>(editor);
        require(script != nullptr, "the editor has its script");
        script->selectRow(1, false);
        require(editor.keyPressed(juce::KeyPress('u', juce::ModifierKeys::commandModifier, 0)), "Command-U is the editor's");
        const auto& events = lyrics.getEvents();
        require(near(events[0].startTime, 0.12) && near(events[1].startTime, 1.0) && near(events[2].startTime, 2.2),
                "Command-U quantizes the selected line only (" + juce::String(events[1].startTime, 3) + ")");
        require(near(events[0].duration, 1.0 - 0.12) && near(events[1].duration, 2.2 - 1.0),
                "the lines either side still touch it (" + juce::String(events[0].duration, 3) + ", " + juce::String(events[1].duration, 3) + ")");
        script->selectAllRows();
        require(editor.quantizeCues(), "every line quantizes");
        require(near(events[0].startTime, 0.0) && near(events[2].startTime, 2.0) && events[3].startTime < 0.0,
                "the timed lines land on the beats; an untimed one stays untimed");
        require(!editor.quantizeCues(), "on the beat already: nothing moves");
        {
            // Word cues closer than a beat: none lands on another (the
            // earlier would never show); the grid is halved until none does.
            LyricManager words;
            words.setLyrics("a b c d");
            words.setTimings({ 1.02, 1.14, 1.26, 1.38 }); // 0.12 s apart; a beat is 0.5 s at 120 BPM.
            BeatGrid beats;
            beats.bpm = 120.0;
            double step = 0.0;
            int kept = -1;
            require(words.quantize({ 0, 1, 2, 3 }, beats, &step, &kept) == 4, "close word cues quantize");
            const auto& w = words.getEvents();
            bool apart = true;
            for (size_t i = 1; i < w.size(); ++i) apart = apart && w[i].startTime > w[i - 1].startTime + 1.0e-6;
            require(apart && near(step, 0.25) && kept == 0 && near(w[0].startTime, 1.0) && near(w[3].startTime, 1.375),
                    "close word cues go to the quarter beat, none on another (step " + juce::String(step) + ")");
        }
        if (auto dump = juce::SystemStats::getEnvironmentVariable("APP_DUMP", {}); dump.isNotEmpty())
        {
            editor.resized();
            const auto picture = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
            juce::File file(dump + "/beat-grid.png");
            file.deleteFile();
            juce::FileOutputStream out(file);
            juce::PNGImageFormat().writeImageToStream(picture, out);
        }
        plugin.setPlayHead(nullptr);
        plugin.releaseResources();
    }
    {
        // The app: a song imported has its tempo and bar 1 found.
        auto processor = LyricVSTAudioProcessor::createForApp();
        AppEngine engine(*processor);
        engine.prepare(48000.0, 512);
        const auto song = writeBeatTrack(scratch.getChildFile("beats.wav"), 128.0, 0.37, 30.0);
        require(engine.loadAudioFile(song), "the beat track loads");
        require(engine.isDetectingTempo(), "its tempo is being found");
        engine.waitForTempoDetection();
        require(engine.getTempoDetections() == 1 && engine.lastTempoDetectionFound(), "its tempo is found");
        require(near(engine.getTempo(), 128.0, 0.01), "the tempo found is the song's (" + juce::String(engine.getTempo(), 2) + ")");
        require(near(engine.getBeatOffset(), 0.37, 0.03), "bar 1 is where the song's first downbeat is");
        const auto grid = processor->getBeatGrid();
        require(grid.isValid() && grid.bpm == engine.getTempo() && grid.offset == engine.getBeatOffset(), "the app's grid is the song's");
        engine.setPlayPosition(engine.getBeatOffset());
        require(near(*processor->getPlayHead()->getPosition()->getPpqPosition(), 0.0, 1.0e-6), "beat 0 is bar 1's downbeat");
        // Saved and reopened: the project's tempo and bar 1, not found again.
        engine.setTempo(100.0);
        engine.setBeatOffset(0.5);
        const auto session = engine.getSessionState({});
        auto other = LyricVSTAudioProcessor::createForApp();
        AppEngine reopened(*other);
        reopened.setSessionState(session, {});
        require(reopened.getTempo() == 100.0 && reopened.getBeatOffset() == 0.5 && !reopened.isDetectingTempo(),
                "a project's song keeps the project's tempo and bar 1");
        reopened.release();
        engine.release();
    }
}

}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    AppMode::setStandalone(true);
    // The About box carries both legal texts, compiled in from the repository files.
    require(AboutNotices::textOf(AboutNotices::Document::thirdPartyNotices).contains("JUCE")
                && AboutNotices::textOf(AboutNotices::Document::thirdPartyNotices).contains("FFmpeg"),
            "the third-party notices are in the app");
    {
        // The licences of the libraries inside JUCE, with the IJG credit, follow the notices.
        const auto notices = AboutNotices::textOf(AboutNotices::Document::thirdPartyNotices);
        require(notices.contains("based in part on the work of the Independent JPEG Group")
                    && notices.contains("HarfBuzz is licensed") && notices.contains("Xiph.Org Foundation")
                    && notices.contains("PNG Reference Library License") && notices.contains("Steinberg Media Technologies GmbH"),
                "the notices carry the licenses of the libraries inside JUCE");
    }
    require(AboutNotices::textOf(AboutNotices::Document::licence).contains("LICENSE AGREEMENT"), "the license agreement is in the app");
    {
        AboutNotices::AboutContent about;
        juce::Image picture(juce::Image::ARGB, about.getWidth(), about.getHeight(), true);
        juce::Graphics g(picture);
        about.paintEntireComponent(g, true);
        if (auto dump = juce::SystemStats::getEnvironmentVariable("APP_DUMP", {}); dump.isNotEmpty())
        {
            juce::File file(dump + "/about.png");
            file.deleteFile();
            juce::FileOutputStream out(file);
            juce::PNGImageFormat().writeImageToStream(picture, out);
        }
    }
    // A GPU encoder this Mac has, standing in for NVENC / AMF (Windows).
    VideoExporter::setHardwareEncoderCandidatesForTesting({ "h264_videotoolbox" });
    // Each run's own folder: a sanitizer build's run beside the normal one
    // deleted the other's songs when they shared it.
    const auto scratch = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile(juce::String("app-checks-") + Edition::productName + "-" + juce::Uuid().toString().substring(0, 8));
    scratch.deleteRecursively();
    scratch.createDirectory();
    PresetManager::setLibraryDirectoryForTesting(scratch.getChildFile("library"));
    // These checks open editors on empty projects as the app: never the
    // first-launch demo (TemplateChecks checks it).
    LyricVSTAudioProcessorEditor::setFirstLaunchDemoForTesting(0);
    try
    {
        juce::PluginHostType::jucePlugInClientCurrentWrapperType = juce::AudioProcessor::wrapperType_Standalone;
        if (argc > 1 && juce::String(argv[1]) == "--paste-lines")
        {
            checkLyricPaste();
            auto owner = LyricVSTAudioProcessor::createForApp();
            AppUndo undo(*owner);
            auto& lyrics = owner->getLyricManager();
            lyrics.pasteLines({ "one", "two", "three" });
            undo.flush();
            require(undo.undo(), "undo the entire paste");
            owner->applyPendingContentEdit();
            require(lyrics.getNumEvents() == 0 && !undo.canUndo(), "paste is one undo step");
            scratch.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--device-export")
        {
            checkDeviceExport(scratch);
            scratch.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--background-save")
        {
            auto owner = LyricVSTAudioProcessor::createForApp();
            AppEngine engine(*owner);
            auto& lyrics = owner->getLyricManager();
            lyrics.pasteLines({ "first", "second" });
            engine.setTempo(120);
            owner->setExportSetting("fps", 30);
            juce::WaitableEvent started, proceed;
            Autosave recovery(scratch.getChildFile("Recovery"), AppProject::fileExtension());
            recovery.intervalSeconds = 0;
            int captures = 0;
            const auto mainThread = std::this_thread::get_id();
            const auto tick = [&](int edits)
            {
                recovery.tickAsync(true, edits, false, "Song", {}, [&](const juce::File& file) -> Autosave::Writer
                {
                    require(std::this_thread::get_id() == mainThread, "snapshot captured on message thread");
                    ++captures;
                    return [&, write = AppProject::prepareSave(file, *owner, engine), index = captures]
                    {
                        if (std::this_thread::get_id() == mainThread) return juce::Result::fail("writer on message thread");
                        if (index == 1)
                        {
                            started.signal();
                            if (!proceed.wait(5000)) return juce::Result::fail("timed out waiting for edit");
                        }
                        if (index == 2) return juce::Result::fail("simulated disk error");
                        return write();
                    };
                });
            };
            tick(1);
            require(started.wait(5000), "writer started independently");
            lyrics.updateEventText(0, "new");
            owner->setExportSetting("fps", 60);
            engine.setTempo(150);
            tick(2);
            proceed.signal();
            recovery.waitForPending();
            require(captures == 1, "one writer at a time");
            const auto check = [&](const juce::String& text, int fps, double tempo)
            {
                auto reader = LyricVSTAudioProcessor::createForApp();
                AppEngine player(*reader);
                juce::File missing;
                require(AppProject::load(recovery.find().copy, *reader, player, missing).wasOk()
                        && reader->getLyricManager().getNumEvents() == 2
                        && reader->getLyricManager().getEvents()[0].text == text
                        && (int)reader->getExportSetting("fps", 0) == fps && player.getTempo() == tempo,
                        "recovery copy contains one consistent edit");
            };
            check("first", 30, 120);
            tick(2);
            recovery.waitForPending();
            check("first", 30, 120);
            tick(2);
            recovery.waitForPending();
            check("new", 60, 150);
            tick(2);
            require(captures == 3, "failed edit retried and successful edit skipped");
            tick(3);
            recovery.clear();
            require(captures == 4 && !recovery.recoveryFile().exists() && recovery.find().copy == juce::File(),
                    "a late writer cannot recreate a cleared recovery");
            scratch.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--pending-edits")
        {
            auto owner = LyricVSTAudioProcessor::createForApp();
            AppUndo undo(*owner);
            int changes = 0;
            undo.onChange = [&] { ++changes; };
            auto* glow = owner->getAPVTS().getParameter("glow");
            glow->beginChangeGesture();
            glow->setValueNotifyingHost(glow->getValue() > 0.5f ? 0.2f : 0.8f);
            undo.flushForSave();
            require(changes == 1 && undo.canUndo(), "save sees an in-progress parameter gesture before any tick");
            glow->endChangeGesture();
            undo.flushForSave();
            require(changes == 1, "the same edit is not reported again after saving");
            scratch.deleteRecursively();
            return 0;
        }
        if (argc > 1 && juce::String(argv[1]) == "--share-copy")
        {
            const auto privateFolder = scratch.getChildFile("private-location");
            const auto shared = scratch.getChildFile("Shared" + AppProject::fileExtension());
            const auto normal = scratch.getChildFile("Working" + AppProject::fileExtension());
            auto owner = LyricVSTAudioProcessor::createForApp();
            AppEngine engine(*owner);
            owner->getLyricManager().addEvent(-1, "deleted-marker");
            owner->setCustomFontPath(privateFolder.getChildFile("old-font.ttf").getFullPathName());
            owner->getLyricManager().clear();
            owner->setCustomFontPath(privateFolder.getChildFile("current-font.ttf").getFullPathName());
            owner->getLyricManager().addEvent(-1, "current-marker");
            engine.setSessionState(AppEngine::makeSessionState(privateFolder.getChildFile("mix.wav"), 125.0, 0.0, normal), normal);
            const auto decode = [](const juce::File& file)
            {
                const auto root = juce::XmlDocument::parse(file);
                juce::MemoryBlock block;
                require(root && root->getChildByName("PluginState") != nullptr
                            && SafeFiles::decodeProjectState(root->getChildByName("PluginState")->getAllSubText().trim(), block), "decode state");
                const auto state = juce::AudioProcessor::getXmlFromBinary(block.getData(), (int)block.getSize());
                require(state != nullptr, "read saved wrapper");
                return state->toString();
            };
            require(AppProject::saveShareableCopy(shared, *owner, &engine).wasOk(), "save a standalone shareable copy");
            const auto xml = decode(shared);
            require(!xml.contains("ContentHistory") && !xml.contains("deleted-marker") && !xml.contains("old-font")
                        && xml.contains("current-marker") && xml.contains("current-font.ttf") && !xml.contains("private-location")
                        && !shared.loadFileAsString().contains("private-location"), "only current content and project-relative assets");
            require(AppProject::save(normal, *owner, engine).wasOk(), "save regular session after sharing");
            const auto working = decode(normal);
            require(working.contains("deleted-marker") && working.contains("ContentHistory") && working.contains("old-font"),
                    "sharing does not change working history");
            auto loaded = LyricVSTAudioProcessor::createForApp();
            AppEngine player(*loaded);
            juce::File missing;
            require(AppProject::load(shared, *loaded, player, missing).wasOk()
                        && missing == scratch.getChildFile("mix.wav") && player.getTempo() == 125.0
                        && loaded->getAPVTS().state["custom_font_path"].toString() == scratch.getChildFile("current-font.ttf").getFullPathName()
                        && loaded->getLyricManager().getNumEvents() == 1, "shared copy resolves assets beside itself");
            const auto plugin = scratch.getChildFile("Plugin" + AppProject::fileExtension());
            require(AppProject::saveShareableCopy(plugin, *owner).wasOk() && !decode(plugin).contains("deleted-marker")
                        && !plugin.loadFileAsString().contains("<Session"), "share from a host without including session audio");
            scratch.deleteRecursively();
            std::cout << "Passed: current-only sharing, relative assets, standalone and host copies, retained undo history\n";
            return 0;
        }
        checkOfflineSong(scratch);
        if (argc > 1 && juce::String(argv[1]) == "--offline-song")
        {
            scratch.deleteRecursively();
            return 0;
        }
        auto processor = std::make_unique<LyricVSTAudioProcessor>();
        auto engine = std::make_unique<AppEngine>(*processor);
        juce::StringArray errors;
        engine->onError = [&](const juce::String& title, const juce::String&) { errors.add(title); };
        require(processor->getAppHost() == engine.get() && processor->getPlayHead() != nullptr, "the engine hosts the plug-in");
        require(processor->getLyricManager().isFollowingBlendLane(), "the app's Blend follows the lane (no DAW automation)");

        // The audio track.
        const auto songFolder = scratch.getChildFile("Song folder");
        songFolder.createDirectory();
        const auto song = writeSong(songFolder.getChildFile("My Song.wav"), 3.0);
        require(engine->canLoadAudioFile(song.getFullPathName()), "WAV songs load");
        require(!engine->canLoadAudioFile(scratch.getChildFile("notes.txt").getFullPathName()), "text files are not songs");
        const auto notAudio = scratch.getChildFile("fake.wav");
        notAudio.replaceWithText("not audio");
        require(!engine->loadAudioFile(notAudio) && errors.size() == 1 && !engine->hasAudio(), "a broken file is refused, with an explanation");
        int changes = 0;
        engine->onSessionChanged = [&] { ++changes; };
        const int version = engine->getAudioVersion();
        require(engine->loadAudioFile(song), "the song loads");
        require(engine->hasAudio() && std::abs(engine->getAudioLength() - 3.0) < 0.01 && engine->getAudioVersion() != version
                    && changes == 1, "the audio track knows the song and its length");
        require(engine->isProjectFile("/x/y" + AppProject::fileExtension()) && !engine->isProjectFile("/x/y.wav"), "project files are recognized");

        // Playback: the song plays through the plug-in, which follows its time.
        engine->prepare(48000.0, 512);
        std::vector<float> left(512), right(512);
        float* outputs[] = { left.data(), right.data() };
        engine->renderBlock(outputs, 2, 512);
        require(!engine->isPlaying() && juce::FloatVectorOperations::findMaximum(left.data(), 512) == 0.0f, "stopped: silence");
        engine->setPlaying(true);
        float loudest = 0.0f;
        for (int block = 0; block < 60; ++block)
        {
            // At the pace an audio device asks for blocks (512 samples at
            // 48 kHz): asked for faster, the song's read-ahead thread can fall
            // behind, and the transport then waits (a test of the machine's
            // load, not of the play head).
            juce::Thread::sleep(10);
            engine->renderBlock(outputs, 2, 512);
            loudest = juce::jmax(loudest, juce::FloatVectorOperations::findMaximum(left.data(), 512));
        }
        require(engine->isPlaying() && loudest > 0.1f, "playing: the song is heard");
        const auto position = processor->getPlayHead()->getPosition();
        require(position.hasValue() && position->getIsPlaying() && *position->getTimeInSeconds() > 0.4
                    && *position->getTimeInSeconds() < 0.8, "the plug-in's play head follows the song (at "
                    + juce::String(position.hasValue() ? position->getTimeInSeconds().orFallback(-1.0) : -1.0, 3) + " s)");
        {
            // With no audio device running (as here: the checks render the
            // blocks themselves, on the thread that pauses) a pause is at
            // once, and the song stops where it is. JUCE's transport waited a
            // second for a device to play its last block, faded out, and
            // tens of seconds when macOS throttled the wait.
            const double started = juce::Time::getMillisecondCounterHiRes();
            engine->setPlaying(false);
            const double took = juce::Time::getMillisecondCounterHiRes() - started;
            const double paused = engine->getPlayPosition();
            require(!engine->isPlaying() && took < 500.0, "without an audio device a pause is at once (" + juce::String(took, 1) + " ms)");
            engine->renderBlock(outputs, 2, 512);
            const auto afterPause = juce::FloatVectorOperations::findMinAndMax(left.data(), 512);
            engine->setPlaying(true);
            engine->renderBlock(outputs, 2, 512);
            require(afterPause.getStart() == 0.0f && afterPause.getEnd() == 0.0f && std::abs(engine->getPlayPosition() - paused) < 1.0e-9,
                    "and the song stops where it is: no last block plays after the pause");
        }
        {
            // With an audio device running, a pause waits for its next block,
            // the song's last, faded out (no click), and the play head is
            // where that block ended.
            StandInDevice device;
            engine->audioDeviceAboutToStart(&device);
            std::mutex heardLock;
            std::string heard; // A letter a block: 'p'layed, 'f'aded out, 's'ilent.
            std::atomic<bool> deviceOn { true };
            std::thread deviceThread([&]
            {
                std::vector<float> l(512), r(512);
                float* outs[] = { l.data(), r.data() };
                while (deviceOn.load())
                {
                    engine->audioDeviceIOCallbackWithContext(nullptr, 0, outs, 2, 512, {});
                    const auto head = juce::FloatVectorOperations::findMinAndMax(l.data(), 256);
                    const auto tail = juce::FloatVectorOperations::findMinAndMax(l.data() + 256, 256);
                    {
                        const std::scoped_lock lock(heardLock);
                        heard += tail.getStart() != 0.0f || tail.getEnd() != 0.0f ? 'p'
                               : head.getStart() != 0.0f || head.getEnd() != 0.0f ? 'f'
                                                                                    : 's';
                    }
                    juce::Thread::sleep(10); // About a block's time.
                }
            });
            const auto blocksHeard = [&] { const std::scoped_lock lock(heardLock); return heard.size(); };
            const auto waitForBlocks = [&](size_t count) { while (blocksHeard() < count) juce::Thread::sleep(1); };
            waitForBlocks(2); // The device is calling back.
            engine->setPlaying(true);
            waitForBlocks(blocksHeard() + 8);
            const size_t pausedAt = blocksHeard();
            engine->setPlaying(false);
            const double paused = engine->getPlayPosition();
            waitForBlocks(blocksHeard() + 3);
            deviceOn.store(false);
            deviceThread.join();
            engine->audioDeviceStopped();
            const auto fromPause = heard.substr(pausedAt);
            const auto fade = fromPause.find_first_not_of('p');
            require(fade != std::string::npos && fromPause[fade] == 'f' && fade + 1 < fromPause.size()
                        && fromPause.find_first_not_of('s', fade + 1) == std::string::npos,
                    "with an audio device a pause lets it play the last block, faded out (blocks from the pause: " + juce::String(fromPause) + ")");
            engine->prepare(48000.0, 512); // As before the stand-in device, which released the engine when it stopped.
            engine->setPlaying(true);
            engine->renderBlock(outputs, 2, 512);
            require(std::abs(engine->getPlayPosition() - paused) < 1.0e-9, "and the play head is where that block ended");
        }
        {
            // The monitor volume sets how loud the speakers play the song and
            // nothing else: the plug-in (the lyrics' audio response, the
            // visualizers) takes the song as it is.
            require(AppEngine::monitorGainFor(1.0f) == 1.0f && AppEngine::monitorGainFor(0.5f) == 0.25f
                        && AppEngine::monitorGainFor(0.0f) == 0.0f && AppEngine::monitorGainFor(3.0f) == 1.0f,
                    "the monitor volume's gain is the slider's position squared");
            float announced = -1.0f;
            engine->onMonitorVolumeChanged = [&](float volume) { announced = volume; };
            engine->setMonitorVolume(std::numeric_limits<float>::quiet_NaN());
            require(engine->getMonitorVolume() == 1.0f, "a broken volume plays at full volume");
            const auto playSection = [&](float volume, float& analysed)
            {
                engine->setPlaying(false);
                engine->setMonitorVolume(volume);
                engine->setPlayPosition(1.0);
                engine->renderBlock(outputs, 2, 512); // Stopped: the gain settles on the new volume.
                juce::Thread::sleep(80);              // The read-ahead fetches the section.
                engine->setPlaying(true);
                double level = 0.0;
                analysed = 0.0f;
                for (int block = 0; block < 30; ++block)
                {
                    juce::Thread::sleep(10);
                    engine->renderBlock(outputs, 2, 512);
                    for (size_t i = 0; i < 512; ++i) level += std::abs(left[i]) + std::abs(right[i]);
                    analysed = juce::jmax(analysed, processor->getAnalyzer().getRMS());
                }
                engine->setPlaying(false);
                return level;
            };
            float analysedFull = 0.0f, analysedHalf = 0.0f, analysedMuted = 0.0f;
            const double full = playSection(1.0f, analysedFull);
            const double half = playSection(0.5f, analysedHalf);
            const double muted = playSection(0.0f, analysedMuted);
            require(announced == 0.0f && engine->getMonitorVolume() == 0.0f, "volume changes are announced, for the app to remember");
            require(full > 100.0 && std::abs(half / full - 0.25) < 0.01 && muted == 0.0,
                    "the speakers play the song at the volume (half: " + juce::String(half / full, 4) + " of full; muted: "
                        + juce::String(muted) + ")");
            require(analysedFull > 0.01f && std::abs(analysedHalf - analysedFull) <= 0.03f * analysedFull
                        && std::abs(analysedMuted - analysedFull) <= 0.03f * analysedFull,
                    "the plug-in hears the song as it is at any volume (" + juce::String(analysedFull, 4) + ", "
                        + juce::String(analysedHalf, 4) + ", " + juce::String(analysedMuted, 4) + ")");

            // A change while playing glides over one block, without a click.
            engine->setMonitorVolume(1.0f);
            engine->setPlayPosition(1.0);
            engine->renderBlock(outputs, 2, 512);
            juce::Thread::sleep(80);
            engine->setPlaying(true);
            for (int block = 0; block < 4; ++block)
            {
                juce::Thread::sleep(10);
                engine->renderBlock(outputs, 2, 512);
            }
            engine->setMonitorVolume(0.0f);
            juce::Thread::sleep(10);
            engine->renderBlock(outputs, 2, 512);
            const auto glide = juce::FloatVectorOperations::findMinAndMax(left.data(), 512);
            require(left[511] == 0.0f && juce::jmax(-glide.getStart(), glide.getEnd()) > 0.01f, "a volume change glides over a block");
            juce::Thread::sleep(10);
            engine->renderBlock(outputs, 2, 512);
            const auto held = juce::FloatVectorOperations::findMinAndMax(left.data(), 512);
            require(held.getStart() == 0.0f && held.getEnd() == 0.0f, "and then holds the new volume");
            engine->onMonitorVolumeChanged = nullptr;
            // Left muted for the exports below: they still have the song at full level.
        }
        engine->setPlaying(false);
        engine->setPlayPosition(2.0);
        require(std::abs(*processor->getPlayHead()->getPosition()->getTimeInSeconds() - 2.0) < 1.0e-6, "seeking moves the play head");
        engine->setPlayPosition(99.0);
        require(std::abs(engine->getPlayPosition() - 3.0) < 1.0e-6, "the play head stays inside the song");
        engine->setPlayPosition(0.0);
        require(!processor->getPlayHead()->getPosition()->getBpm().hasValue(), "no tempo until one is set");
        engine->setTempo(128.0);
        engine->setPlayPosition(1.5);
        require(std::abs(*processor->getPlayHead()->getPosition()->getPpqPosition() - 3.2) < 1.0e-6, "the tempo gives the beat position");

        // Export: the whole song, without a DAW, on the CPU and on the GPU.
        const auto cpuVideo = scratch.getChildFile("cpu.mp4");
        const auto cpu = exportSong(*processor, *engine, cpuVideo, false);
        auto info = VideoProbe::read(cpuVideo);
        require(engine->getMonitorVolume() == 0.0f && VideoProbe::peakDecibels(cpuVideo) > -6.0,
                "the monitor volume never reaches an export (muted, the video has the song at "
                    + juce::String(VideoProbe::peakDecibels(cpuVideo), 1) + " dB)");
        engine->setMonitorVolume(1.0f);
        require(info.video && info.audio && info.width == 320 && std::abs(info.seconds - 3.0) < 0.15,
                "the exported video has the whole song, with its audio (" + juce::String(info.seconds) + " s)");
        // Its colours are Rec. 709's and say so (unlabelled, players guess; Rec. 601's matrix shifts an HD video's colours).
        require(info.colourMatrix == "bt709" && info.colourPrimaries == "bt709" && info.colourTransfer == "bt709" && info.colourRange == "tv",
                "the exported video is labeled Rec. 709, video range (" + info.colourMatrix + " " + info.colourPrimaries + " "
                    + info.colourTransfer + " " + info.colourRange + ")");
        require(cpu.encoder.isEmpty() || cpu.encoder == VideoExporter::describeEncoder(VideoExporter::systemEncoderName()),
                "without hardware acceleration the system's encoder is used: " + cpu.encoder);
        require(info.codec == "h264" && info.audioCodec == "aac", "the video is H.264 with AAC audio: " + info.codec + ", " + info.audioCodec);
        require(!engine->isRenderingExport() && !processor->isNonRealtime(), "after the export, playback resumes normally");
        engine->renderBlock(outputs, 2, 512);
        const auto gpuVideo = scratch.getChildFile("gpu.mp4");
        const auto gpu = exportSong(*processor, *engine, gpuVideo, true);
        info = VideoProbe::read(gpuVideo);
        require(info.video && info.audio && std::abs(info.seconds - 3.0) < 0.15, "the GPU export has the whole song too");
        require(VideoExporter::findHardwareEncoder() == "h264_videotoolbox" && gpu.encoder.contains("VideoToolbox"),
                "hardware acceleration encodes with the probed encoder: " + gpu.encoder);
        {
            // Transparent background: asked for an MP4 on the GPU, the app
            // writes a MOV with alpha (ProRes 4444 by Apple's encoder), with the song.
            auto* transparent = processor->getAPVTS().getParameter("bg_transparent");
            require(transparent != nullptr, "the look has Transparent background");
            transparent->setValueNotifyingHost(1.0f);
            const auto alphaVideo = scratch.getChildFile("alpha.mp4");
            const auto alpha = exportSong(*processor, *engine, alphaVideo, true);
            const juce::File written(alpha.outputPath);
            info = VideoProbe::read(written);
            require(written.getFileExtension() == ".mov" && !alphaVideo.existsAsFile(), "a transparent export is a MOV, never an MP4");
            const auto alphaEncoder = VideoExporter::findAlphaEncoder();
            require(info.video && info.audio && std::abs(info.seconds - 3.0) < 0.15 && info.alpha
                        && info.codec == (alphaEncoder == "prores_videotoolbox" ? "prores" : "qtrle"),
                    "the transparent export has alpha (" + info.codec + "), with the whole song");
            require(alpha.encoder == VideoExporter::describeEncoder(alphaEncoder), "the alpha encoder writes the transparent export: " + alpha.encoder);
            transparent->setValueNotifyingHost(0.0f);
        }
        juce::String refused;
        engine->removeAudio();
        require(!engine->startExport({}, processor->getCurrentLook(), refused) && refused.contains("song"), "no song: no export");
        require(engine->loadAudioFile(song), "the song loads again");

        // Undo, as a DAW would: one step per gesture, content edits included.
        {
            AppUndo undo(*processor);
            int undoChanges = 0;
            undo.onChange = [&] { ++undoChanges; };
            auto* glow = processor->getAPVTS().getParameter("glow");
            const float before = glow->getValue();
            glow->beginChangeGesture();
            glow->setValueNotifyingHost(0.2f);
            glow->setValueNotifyingHost(0.3f);
            glow->endChangeGesture();
            undo.flush();
            require(undo.canUndo() && undoChanges == 1, "a slider drag is one undo step, and the project is edited");
            // A look applied at once (many parameters) is one step too.
            auto* bloom = processor->getAPVTS().getParameter("bloom");
            auto* scanlines = processor->getAPVTS().getParameter("scanlines");
            const float bloomBefore = bloom->getValue(), scanlinesBefore = scanlines->getValue();
            bloom->setValueNotifyingHost(0.9f);
            scanlines->setValueNotifyingHost(0.1f);
            undo.flush();
            require(undo.undo() && std::abs(bloom->getValue() - bloomBefore) < 1.0e-6
                        && std::abs(scanlines->getValue() - scanlinesBefore) < 1.0e-6
                        && std::abs(glow->getValue() - 0.3f) < 1.0e-6, "undo takes back a whole look at once");
            require(undo.undo() && std::abs(glow->getValue() - before) < 1.0e-6, "undo takes back the drag");
            require(undo.redo() && std::abs(glow->getValue() - 0.3f) < 1.0e-6, "redo puts it back");
            if constexpr (Edition::lyrics)
            {
                auto& manager = processor->getLyricManager();
                {
                    LyricManager::ScopedEdit edit(manager); // As the Script editor commits.
                    manager.setLyrics("first second");
                }
                processor->applyPendingContentEdit();
                undo.flush();
                require(manager.getNumEvents() == 2, "the script is edited");
                require(undo.undo(), "the script edit is undoable");
                processor->applyPendingContentEdit();
                require(manager.getNumEvents() == 0, "undo restores the script");
                require(undo.redo(), "and redoable");
                processor->applyPendingContentEdit();
                require(manager.getNumEvents() == 2, "redo brings the lines back");
                // Split words on two selected lines: one undo takes it all back.
                {
                    {
                        LyricManager::ScopedEdit edit(manager);
                        manager.setLyrics({});
                        for (const auto* line : { "a b", "c d", "e f" }) manager.addEvent(manager.getNumEvents() - 1, line);
                    }
                    processor->applyPendingContentEdit();
                    undo.flush();
                    LyricLineEditorComponent script;
                    script.setSize(420, 400);
                    script.setLyricManager(&manager);
                    script.selectRow(0, false);
                    script.clickRow(2, juce::ModifierKeys(juce::ModifierKeys::commandModifier));
                    require(script.splitSelectedWords(), "the selected lines split into words");
                    processor->applyPendingContentEdit();
                    undo.flush();
                    require(manager.getNumEvents() == 5 && manager.getEvents()[2].text == "c d", "only the selected lines split");
                    require(undo.undo(), "the split is undoable");
                    processor->applyPendingContentEdit();
                    require(manager.getNumEvents() == 3 && manager.getEvents()[0].text == "a b" && manager.getEvents()[2].text == "e f",
                            "one undo takes back the split of every selected line");
                    script.setLyricManager(nullptr);
                    require(undo.undo(), "and the script set for it");
                    processor->applyPendingContentEdit();
                    require(manager.getNumEvents() == 2, "the script is as it was before the split check");
                }
            }
            // Playing the song is not an edit.
            undo.flush();
            const int editsBefore = undoChanges;
            engine->setPlayPosition(0.0);
            engine->setPlaying(true);
            for (int block = 0; block < 40; ++block)
            {
                engine->renderBlock(outputs, 2, 512);
                juce::Thread::sleep(2);
            }
            engine->setPlaying(false);
            undo.flush();
            require(undoChanges == editsBefore, "playing the song does not mark the project edited");
        }

        // Projects: saved beside the song, reopened, moved, and misplaced.
        processor->getAPVTS().getParameter("glow")->setValueNotifyingHost(0.42f);
        const auto projectFile = songFolder.getChildFile("Project" + AppProject::fileExtension());
        require(AppProject::save(projectFile, *processor, *engine).wasOk() && projectFile.existsAsFile(), "the project saves");
        {
            auto reopened = std::make_unique<LyricVSTAudioProcessor>();
            AppEngine reopenedEngine(*reopened);
            juce::File missing;
            require(AppProject::load(projectFile, *reopened, reopenedEngine, missing).wasOk() && missing == juce::File(),
                    "the project opens");
            require(std::abs(reopened->getAPVTS().getParameter("glow")->getValue() - 0.42f) < 1.0e-4, "its look comes back");
            require(reopenedEngine.getAudioFile() == song && std::abs(reopenedEngine.getTempo() - 128.0) < 1.0e-9,
                    "its song and tempo come back");
            if constexpr (Edition::lyrics)
                require(reopened->getLyricManager().getNumEvents() == 2, "its script comes back");
        }
        {
            // A moved folder still finds its song (the path relative to the project).
            const auto moved = scratch.getChildFile("Moved folder");
            require(songFolder.moveFileTo(moved), "move the project folder");
            auto reopened = std::make_unique<LyricVSTAudioProcessor>();
            AppEngine reopenedEngine(*reopened);
            juce::File missing;
            require(AppProject::load(moved.getChildFile(projectFile.getFileName()), *reopened, reopenedEngine, missing).wasOk()
                        && reopenedEngine.getAudioFile() == moved.getChildFile("My Song.wav"), "a moved project finds its song");
            moved.getChildFile("My Song.wav").deleteFile();
            auto again = std::make_unique<LyricVSTAudioProcessor>();
            AppEngine againEngine(*again);
            require(AppProject::load(moved.getChildFile(projectFile.getFileName()), *again, againEngine, missing).wasOk()
                        && missing.getFileName() == "My Song.wav" && !againEngine.hasAudio(),
                    "a missing song is reported so the app can ask for it");
        }
        {
            const auto other = scratch.getChildFile("Other" + AppProject::fileExtension());
            other.replaceWithText(juce::String("<HainstormProject product=\"") + (Edition::lyrics ? "Audio Playground" : "Lyric Video Maker")
                                  + "\" version=\"1\"/>");
            juce::File missing;
            auto fresh = std::make_unique<LyricVSTAudioProcessor>();
            AppEngine freshEngine(*fresh);
            require(AppProject::load(other, *fresh, freshEngine, missing).failed(), "the other product's projects are refused");
            // Projects saved before the products were renamed: this product's
            // are still its own (this one has no data, so it is "damaged", not
            // refused), and the other product's are named as it is called now.
            other.replaceWithText(juce::String("<HainstormProject product=\"") + Edition::formerProductNameOf(Edition::audioLab)
                                  + "\" version=\"1\"/>");
            require(AppProject::load(other, *fresh, freshEngine, missing).getErrorMessage().contains("damaged"),
                    "a project saved under the product's former name is still this product's");
            other.replaceWithText(juce::String("<HainstormProject product=\"") + Edition::formerProductNameOf(!Edition::audioLab)
                                  + "\" version=\"1\"/>");
            require(AppProject::load(other, *fresh, freshEngine, missing).getErrorMessage().contains(Edition::productNameOf(!Edition::audioLab)),
                    "the other product's former projects are refused, naming the product as it is called now");
            require(engine->isProjectFile("/x/y" + AppProject::formerFileExtension()), "projects with the former extension are recognized");
            other.replaceWithText("junk");
            require(AppProject::load(other, *fresh, freshEngine, missing).failed(), "junk is refused");
            // Project data that is there but cannot be read is refused, not
            // opened as an empty project (which a save then wrote over it).
            auto damagedXml = juce::XmlDocument::parse(scratch.getChildFile("Moved folder").getChildFile(projectFile.getFileName()));
            require(damagedXml != nullptr && damagedXml->getChildByName("PluginState") != nullptr, "the saved project is XML");
            juce::MemoryBlock garbage;
            garbage.append("VC2!\x10\x00\x00\x00not xml at all, honest", 26);
            damagedXml->getChildByName("PluginState")->deleteAllTextElements();
            damagedXml->getChildByName("PluginState")->addTextElement(garbage.toBase64Encoding());
            require(damagedXml->writeTo(other), "the damaged project is written");
            const auto damagedLoad = AppProject::load(other, *fresh, freshEngine, missing);
            require(damagedLoad.failed() && damagedLoad.getErrorMessage().contains("damaged"), "unreadable project data is refused as damaged");
        }

        // The editor in the app: the audio track, the transport, the export.
        songFolder.createDirectory();
        const auto song2 = writeSong(songFolder.getChildFile("Second.wav"), 2.0);
        {
            LyricVSTAudioProcessorEditor editor(*processor);
            editor.setSize(1400, 900);
            editor.setVisible(true);
            editor.resized();
            auto* timeline = find<TimelineComponent>(editor);
            require(timeline != nullptr && timeline->isVisible() && timeline->getHeight() > 120,
                    "the app shows the timeline (also Audio Playground, for Blend and the song)");
            auto* play = find<juce::TextButton>(editor, [](juce::TextButton& b) { return b.getButtonText() == "Play" || b.getButtonText() == "Add song"; });
            require(play != nullptr && play->isVisible(), "the transport's Play button is shown");
            {
                // The monitor volume, in the stage bar under the preview after
                // the playhead time: its slider and the speaker that mutes and unmutes.
                auto* volume = find<MonitorVolume>(editor);
                const auto* time = find<juce::Label>(editor, [](juce::Label& l) { return l.getTitle() == "Playhead time"; });
                const auto* preview = find<LyricPreview>(editor);
                require(volume != nullptr && time != nullptr && preview != nullptr, "the transport and the preview are there");
                require(volume->isVisible() && volume->getWidth() >= 80 && volume->getX() >= time->getRight()
                            && volume->getY() >= preview->getBottom(),
                        "the monitor volume is in the stage bar, after the time (" + volume->getBounds().toString() + ", visible "
                            + juce::String((int)volume->isVisible()) + "; time " + time->getBounds().toString() + ")");
                require(volume->getSlider().getValue() == engine->getMonitorVolume(), "it shows the volume");
                volume->getSlider().setValue(0.6, juce::sendNotificationSync);
                require(std::abs(engine->getMonitorVolume() - 0.6f) < 1.0e-6f, "the slider sets the volume");
                volume->getMuteButton().onClick();
                require(engine->getMonitorVolume() == 0.0f && volume->getSlider().getValue() == 0.0, "the speaker mutes");
                volume->getMuteButton().onClick();
                require(std::abs(engine->getMonitorVolume() - 0.6f) < 1.0e-6f && std::abs(volume->getSlider().getValue() - 0.6) < 1.0e-6,
                        "and unmutes to the volume before");
                engine->setMonitorVolume(0.3f);
                editor.timerCallback();
                require(std::abs(volume->getSlider().getValue() - 0.3) < 1.0e-6, "the slider follows the volume");
                engine->setMonitorVolume(1.0f);
                // The narrowest window the app allows keeps it, clear of the
                // stage bar's view options.
                editor.setSize(760, 620);
                const auto* format = find<juce::TextButton>(editor, [](juce::TextButton& b) { return b.getTooltip().startsWith("Frame:"); });
                require(volume->isVisible() && format != nullptr && volume->getRight() < format->getX()
                            && time->getRight() <= volume->getX(),
                        "a narrow window keeps the volume clear of the view options (" + volume->getBounds().toString() + ")");
                editor.setSize(1400, 900);
            }
            require(editor.isInterestedInFileDrag({ song2.getFullPathName() }) && editor.isInterestedInFileDrag({ projectFile.getFullPathName() })
                        && !editor.isInterestedInFileDrag({ scratch.getChildFile("notes.txt").getFullPathName() }),
                    "songs and projects can be dropped on the window");
            {
                // While the timeline's Blend lane has points it commands Blend: the
                // slider is greyed out, with a note, until the lane is cleared.
                auto* bar = find<PresetBlendBar>(editor);
                auto* blendSlider = find<juce::Slider>(editor, [](juce::Slider& s) { return s.getTitle() == "Blend"; });
                require(bar != nullptr && blendSlider != nullptr && processor->getBlendBank()->slots.size() >= 2, "the Blend bar is shown");
                auto* note = find<juce::Label>(*bar, [](juce::Label& l) { return l.getText() == "Blend Automation Active"; });
                require(note != nullptr, "the bar has its note about the Blend lane");
                auto& manager = processor->getLyricManager();
                manager.setBlendLane({});
                bar->refresh();
                require(blendSlider->isEnabled() && !note->isVisible(), "no lane points: Blend moves by hand");
                manager.setBlendLane({ { 0.0, 0.0 }, { 2.0, 1.0 } });
                bar->refresh();
                require(!blendSlider->isEnabled() && note->isVisible()
                            && note->getText() == "Blend Automation Active",
                        "lane points command Blend: the slider is grayed out, with the note");
                manager.setBlendLane({});
                bar->refresh();
                require(blendSlider->isEnabled() && !note->isVisible(), "clearing the lane frees the slider again");
            }
            editor.filesDropped({ song2.getFullPathName() }, 10, 10);
            require(engine->getAudioFile() == song2 && std::abs(engine->getAudioLength() - 2.0) < 0.01, "a dropped song replaces the audio");
            {
                // Zoomed in and scrolled along, the waveform still fills the
                // audio track from its left edge (it used to shift right by the
                // scroll and leave the left empty).
                timeline->fitToEvents();
                timeline->zoomBy(4.0, 0.0);
                auto* scrollBar = find<juce::ScrollBar>(*timeline);
                require(scrollBar != nullptr, "the timeline scrolls");
                timeline->scrollBarMoved(scrollBar, 0.6);
                require(timeline->getTimeAtX(40) > 0.5, "the view is scrolled along the song");
                juce::Image lane(juce::Image::ARGB, timeline->getWidth(), timeline->getHeight(), true);
                juce::Graphics lg(lane);
                timeline->paintEntireComponent(lg, true);
                const int top = timeline->getHeight() - 14 - 40, bottom = timeline->getHeight() - 16;
                int wave = 0;
                for (int y = top; y < bottom; ++y)
                    for (int x = 130; x < 230; ++x)
                        wave += lane.getPixelAt(x, y).getBrightness() > 0.55f && lane.getPixelAt(x, y).getSaturation() > 0.3f ? 1 : 0;
                require(wave > 200, "the waveform fills the left of a scrolled audio track (" + juce::String(wave) + " px)");
            }
            play->onClick();
            require(engine->isPlaying(), "Play plays");
            play->onClick();
            require(!engine->isPlaying(), "and pauses");
            // Left and Right step one video frame at the export's frame rate
            // (30 by default), from the frame the playhead is on; playing,
            // a step pauses first. The song's ends hold the playhead.
            engine->setPlayPosition(1.01);
            require(editor.stepFrames(1) && std::abs(engine->getPlayPosition() - 31.0 / 30.0) < 1.0e-6,
                    "Right steps to the next frame");
            require(editor.stepFrames(-1) && editor.stepFrames(-1) && std::abs(engine->getPlayPosition() - 29.0 / 30.0) < 1.0e-6,
                    "Left steps back a frame at a time");
            require(editor.stepFrames(10) && std::abs(engine->getPlayPosition() - 39.0 / 30.0) < 1.0e-6, "Shift steps ten frames");
            play->onClick();
            require(engine->isPlaying() && editor.stepFrames(1) && !engine->isPlaying(), "a step while playing pauses");
            engine->setPlayPosition(0.0);
            require(editor.stepFrames(-1) && engine->getPlayPosition() == 0.0, "the start holds the playhead");
            engine->setPlayPosition(engine->getAudioLength());
            require(editor.stepFrames(1) && std::abs(engine->getPlayPosition() - engine->getAudioLength()) < 1.0e-6,
                    "the end holds the playhead");
            engine->setPlayPosition(0.0);
            {
                // Stepping goes on through the whole song, frame after frame,
                // with the audio device running between the steps: a 44.1 kHz
                // song on a 48 kHz output, at 30 and at 24 frames a second.
                // (The transport keeps positions in whole samples: a frame's
                // start read back from it could fall a fraction of a sample
                // early, inside the frame before, and the next step went to
                // the same frame again. At 30 fps that stopped stepping at
                // 2.3 s; at 24 fps at the first frame.)
                const auto stepped = writeSong(songFolder.getChildFile("Stepped.wav"), 6.0, 44100.0);
                require(engine->loadAudioFile(stepped), "the song for stepping loads");
                std::vector<float> l(512), r(512);
                float* outs[] = { l.data(), r.data() };
                auto* fpsMenu = find<juce::ComboBox>(editor, [](juce::ComboBox& c) { return c.getTitle() == "Video frame rate"; });
                require(fpsMenu != nullptr, "the export page has its frame rate menu");
                // (Menu ids: VideoExporter::frameRates, from 1: 24 fps is 2, 30 fps is 5.)
                require(VideoExporter::frameRates[1] == 24.0 && VideoExporter::frameRates[4] == 30.0, "the frame rate menu's order");
                require(fpsMenu != nullptr && fpsMenu->getSelectedId() == 5, "30 fps is the default frame rate");
                for (const auto& [menuId, fps] : { std::pair { 5, 30 }, std::pair { 2, 24 } })
                {
                    fpsMenu->setSelectedId(menuId, juce::sendNotificationSync);
                    engine->setPlaying(true); // Played a little first, then stepped from there.
                    for (int b = 0; b < 20; ++b) engine->renderBlock(outs, 2, 512);
                    engine->setPlaying(false);
                    engine->renderBlock(outs, 2, 512);
                    engine->setPlayPosition(0.0);
                    engine->renderBlock(outs, 2, 512);
                    int reached = 0;
                    for (int frame = 1; frame <= 6 * fps; ++frame)
                    {
                        editor.stepFrames(1);
                        for (int b = 0; b < 2; ++b) engine->renderBlock(outs, 2, 512);
                        if (juce::roundToInt(engine->getPlayPosition() * fps) != frame) break;
                        reached = frame;
                    }
                    require(reached == 6 * fps, "Right steps through the whole song at " + juce::String(fps) + " fps (stopped at frame "
                                                    + juce::String(reached) + ")");
                    for (int frame = 6 * fps - 1; frame >= 0; --frame)
                    {
                        editor.stepFrames(-1);
                        engine->renderBlock(outs, 2, 512);
                        if (juce::roundToInt(engine->getPlayPosition() * fps) != frame) break;
                        reached = frame;
                    }
                    require(reached == 0, "Left steps back through the whole song at " + juce::String(fps) + " fps (stopped at frame "
                                              + juce::String(reached) + ")");
                    // The plug-in sees the frame's own time, not a sample before it.
                    const auto shown = processor->getPlayHead()->getPosition()->getTimeInSeconds();
                    editor.stepFrames(69);
                    engine->renderBlock(outs, 2, 512);
                    require(std::abs(*processor->getPlayHead()->getPosition()->getTimeInSeconds() - 69.0 / fps) < 1.0e-9
                                && shown.hasValue(),
                            "the plug-in's play head is at the stepped frame's exact time");
                }
                fpsMenu->setSelectedId(2, juce::sendNotificationSync);
                // The project keeps its export frame rate: in its file, and in a DAW's session.
                require((double)processor->getAPVTS().state.getProperty("export_fps", 0.0) == 24.0,
                        "the project keeps the frame rate chosen");
                {
                    const auto rateProject = scratch.getChildFile("Rate" + AppProject::fileExtension());
                    require(AppProject::save(rateProject, *processor, *engine).wasOk(), "a project with a frame rate saves");
                    auto reopened = std::make_unique<LyricVSTAudioProcessor>();
                    AppEngine reopenedEngine(*reopened);
                    juce::File missing;
                    require(AppProject::load(rateProject, *reopened, reopenedEngine, missing).wasOk(), "the project with a frame rate opens");
                    ExportPanel reopenedPanel;
                    reopenedPanel.setProcessor(reopened.get());
                    require(reopenedPanel.getFrameRate() == 24.0 && reopenedPanel.getSettings().fps == 24.0,
                            "a project opens with its export frame rate");
                    auto* reopenedMenu = find<juce::ComboBox>(reopenedPanel, [](juce::ComboBox& c) { return c.getTitle() == "Video frame rate"; });
                    require(reopenedMenu != nullptr && reopenedMenu->getSelectedId() == 2, "and its export page shows it");
                    juce::MemoryBlock session;
                    processor->getStateInformation(session);
                    LyricVSTAudioProcessor inDaw;
                    inDaw.setStateInformation(session.getData(), (int)session.getSize());
                    ExportPanel dawPanel;
                    dawPanel.setProcessor(&inDaw);
                    require(dawPanel.getFrameRate() == 24.0, "a DAW session keeps the export frame rate");
                    LyricVSTAudioProcessor fresh;
                    ExportPanel freshPanel;
                    freshPanel.setProcessor(&fresh);
                    require(freshPanel.getFrameRate() == 30.0, "a new project exports at 30 fps");
                    rateProject.deleteFile();
                }
                require(engine->loadAudioFile(song2), "the second song loads again");
            }
            editor.openExportPanel();
            auto* exportPage = find<ExportPanel>(editor);
            require(exportPage != nullptr && exportPage->isVisible()
                        && find<juce::TextButton>(*exportPage, [](juce::TextButton& b)
                                                  { return b.getButtonText() == "Export" || b.getButtonText() == "Export another"; }) != nullptr
                        && find<juce::TextButton>(*exportPage, [](juce::TextButton& b) { return b.getButtonText().contains("Arm"); }) == nullptr,
                    "the app's export page renders straight away (no arming for a DAW)");
            if (exportPage != nullptr)
            {
                // Transparent background leaves only MOV with alpha to choose.
                auto* transparent = processor->getAPVTS().getParameter("bg_transparent");
                transparent->setValueNotifyingHost(1.0f);
                exportPage->updateLook(processor->getCurrentLook());
                auto settings = exportPage->getSettings();
                auto* format = find<juce::ComboBox>(*exportPage, [](juce::ComboBox& box) { return box.getTitle() == "Video format"; });
                require(settings.alpha && settings.outputPath.endsWith(".mov") && !settings.hardwareEncoding,
                        "with a transparent look the export page asks for a MOV with alpha");
                require(format != nullptr && format->getSelectedId() == 2 && !format->isItemEnabled(1)
                            && format->getItemText(1).contains("alpha"),
                        "MP4 cannot be chosen while the look is transparent");
                transparent->setValueNotifyingHost(0.0f);
                exportPage->updateLook(processor->getCurrentLook());
                settings = exportPage->getSettings();
                require(!settings.alpha && format != nullptr && format->isItemEnabled(1), "opaque looks may export MP4 again");
            }
            // Paint everything once (the audio lane's waveform included).
            juce::Image snapshot(juce::Image::ARGB, 1400, 900, true);
            juce::Graphics g(snapshot);
            timeline->paintEntireComponent(g, true);
            if (auto dump = juce::SystemStats::getEnvironmentVariable("APP_DUMP", {}); dump.isNotEmpty())
            {
                auto back = find<juce::TextButton>(editor, [](juce::TextButton& b) { return b.getButtonText() == "Back to editor"; });
                if (back != nullptr) back->onClick();
                juce::Image window(juce::Image::RGB, 1400, 900, true);
                juce::Graphics wg(window);
                editor.paintEntireComponent(wg, true);
                juce::File file(dump + "/" + Edition::productName + "-app.png");
                file.deleteFile();
                juce::FileOutputStream out(file);
                juce::PNGImageFormat().writeImageToStream(window, out);
            }
        }

        // Another project's snapshots and settings, imported (Project > Import
        // snapshots): every snapshot, the entered one with its edits, Blend,
        // the custom font, the frame, safe areas and preview quality; not its
        // script, Blend lane, song or playhead. Also in a DAW.
        {
            engine->setTempo(96.0);
            engine->setPlayPosition(1.25);
            processor->setLayerValue("glow", 0.61f); // As the look stack edits it.
            auto& state = processor->getAPVTS().state;
            state.setProperty("frame_format", 1, nullptr);
            state.setProperty("safe_areas", true, nullptr);
            processor->getAPVTS().getParameter("render_scale")->setValueNotifyingHost(
                processor->getAPVTS().getParameter("render_scale")->convertTo0to1(0.8f));
            processor->getAPVTS().getParameter("preset_blend")->setValueNotifyingHost(0.25f);
            const auto fontFile = scratch.getChildFile("Project Font.ttf");
            require(fontFile.replaceWithData("not really a font", 17), "a font file is written");
            processor->setCustomFontPath(fontFile.getFullPathName());
            processor->getLyricManager().setBlendLane({ { 0.0, 0.0 }, { 1.0, 1.0 } });
            const int snapshots = (int)processor->getBlendBank()->slots.size();
            const auto project = songFolder.getChildFile("Saved on quit" + AppProject::fileExtension());
            require(AppProject::save(project, *processor, *engine).wasOk(), "the project saves");
            juce::String error;
            const auto read = AppProject::readSnapshots(project, error);
            require(read.isValid() && read.getProperty("name").toString() == "Saved on quit", "a saved project's snapshots read: " + error);

            const auto checkImported = [&](LyricVSTAudioProcessor& into, const juce::String& message, const juce::String& where)
            {
                require(message == "Imported " + juce::String(snapshots) + " snapshots from \"Saved on quit\"",
                        where + ": the import says what it did: " + message);
                require((int)into.getBlendBank()->slots.size() == snapshots && std::abs(into.getLayerValue("glow") - 0.61f) < 1.0e-4,
                        where + ": every snapshot comes, the entered one with its edits");
                require(std::abs(into.getAPVTS().getParameter("preset_blend")->getValue() - 0.25f) < 1.0e-4, where + ": with Blend");
                require(into.getAPVTS().state.getProperty("custom_font_path").toString() == fontFile.getFullPathName(),
                        where + ": with the custom font");
                require((int)into.getAPVTS().state.getProperty("frame_format") == 1 && (bool)into.getAPVTS().state.getProperty("safe_areas")
                            && std::abs(into.getAPVTS().getParameter("render_scale")->convertFrom0to1(
                                   into.getAPVTS().getParameter("render_scale")->getValue()) - 0.8f) < 1.0e-3,
                        where + ": with the frame, safe areas and preview quality");
                require(into.getLyricManager().getNumEvents() == 1 && into.getLyricManager().getEvents()[0].text == "Mine stays"
                            && into.getLyricManager().getBlendLane().empty(),
                        where + ": not the project's script or Blend lane");
            };
            {
                // In the app: the song and playhead stay this project's.
                auto other = std::make_unique<LyricVSTAudioProcessor>();
                AppEngine otherEngine(*other);
                other->getLyricManager().addEvent(-1, "Mine stays");
                const float revision = other->getAPVTS().getParameter("content_revision")->getValue();
                checkImported(*other, AppProject::importSnapshots(*other, read), "in the app");
                require(!otherEngine.hasAudio() && otherEngine.getTempo() == 0.0, "in the app: not the project's song or tempo");
                require(other->getAPVTS().getParameter("content_revision")->getValue() != revision, "the import is undoable");
            }
            {
                // In a DAW, through the editor: Project > Import snapshots, and a dropped project.
                auto plugin = std::make_unique<LyricVSTAudioProcessor>();
                plugin->getLyricManager().addEvent(-1, "Mine stays");
                LyricVSTAudioProcessorEditor pluginEditor(*plugin);
                pluginEditor.setSize(1280, 820);
                require(plugin->getAppHost() == nullptr && pluginEditor.isInterestedInFileDrag({ project.getFullPathName() }),
                        "a DAW's plug-in takes a dropped project");
                pluginEditor.filesDropped({ project.getFullPathName() }, 10, 10);
                require((int)plugin->getBlendBank()->slots.size() == snapshots && std::abs(plugin->getLayerValue("glow") - 0.61f) < 1.0e-4,
                        "a project dropped on a DAW's plug-in brings its snapshots");
                checkImported(*plugin, AppProject::importSnapshots(*plugin, read), "in a DAW");

                // Saved there as a project file: no song, and the app opens it.
                const auto fromDaw = songFolder.getChildFile("From the DAW" + AppProject::fileExtension());
                require(AppProject::save(fromDaw, *plugin).wasOk(), "a DAW's plug-in saves a project file");
                require(!juce::XmlDocument::parse(fromDaw)->getChildByName("Session"), "a project saved in a DAW has no song");
                auto opened = std::make_unique<LyricVSTAudioProcessor>();
                AppEngine openedEngine(*opened);
                juce::File missing;
                require(AppProject::load(fromDaw, *opened, openedEngine, missing).wasOk() && missing == juce::File()
                            && !openedEngine.hasAudio() && opened->getLyricManager().getNumEvents() == 1
                            && (int)opened->getBlendBank()->slots.size() == snapshots,
                        "the app opens a project saved in a DAW: its script and snapshots, no song");
            }
            {
                // A project from someone else can say anything: a Blend that
                // is not a number imports as 0, not NaN.
                auto broken = read.createCopy();
                broken.setProperty("blend", "nan", nullptr);
                broken.setProperty("render_scale", "inf", nullptr);
                auto fresh = std::make_unique<LyricVSTAudioProcessor>();
                AppProject::importSnapshots(*fresh, broken);
                for (auto* parameter : fresh->getParameters())
                    require(std::isfinite(parameter->getValue()), "an imported parameter is a number: " + parameter->getName(40));
                require(fresh->getAPVTS().getParameter("preset_blend")->getValue() == 0.0f, "an imported Blend that is not a number is 0");
            }
            {
                // A custom font that is not on this computer is said; the snapshots still come.
                require(fontFile.deleteFile(), "the font goes");
                auto fresh = std::make_unique<LyricVSTAudioProcessor>();
                const auto message = AppProject::importSnapshots(*fresh, read);
                require(message.contains("custom font was not found (Project Font.ttf)") && (int)fresh->getBlendBank()->slots.size() == snapshots
                            && fresh->getAPVTS().state.getProperty("custom_font_path").toString().isEmpty(),
                        "a missing custom font is said, and the snapshots still come: " + message);
            }
            processor->getLyricManager().setBlendLane({});
            processor->setCustomFontPath({});
            state.setProperty("frame_format", 0, nullptr);
            state.setProperty("safe_areas", false, nullptr);
            // The app offers its recent projects to open and to import from.
            engine->recentProjects = [project] { return juce::Array<juce::File> { project }; };
            require(engine->getRecentProjects().contains(project), "the app's recent projects are offered");
            const auto notAProject = scratch.getChildFile("junk" + AppProject::fileExtension());
            notAProject.replaceWithText("junk");
            require(!AppProject::readSnapshots(notAProject, error).isValid() && error.isNotEmpty(),
                    "anything but a project is refused, with a reason");
        }

        // Cancel export: the button appears while rendering and stops it.
        {
            const auto longSong = writeSong(scratch.getChildFile("long.wav"), 40.0);
            require(engine->loadAudioFile(longSong), "a long song loads");
            const auto cancelled = scratch.getChildFile("canceled.mp4");
            LyricVSTAudioProcessorEditor editor(*processor);
            editor.setSize(1400, 900);
            editor.setVisible(true);
            editor.openExportPanel();
            VideoExporter::ExportSettings settings;
            settings.width = 640;
            settings.height = 360;
            settings.fps = 30;
            settings.bitrate = 2000000;
            settings.renderThreads = 1;
            settings.outputPath = cancelled.getFullPathName();
            juce::String error;
            require(engine->startExport(settings, processor->getCurrentLook(), error), "a long export starts: " + error);
            auto* page = find<ExportPanel>(editor);
            require(page != nullptr, "the export page exists");
            juce::Component* cancelButton = nullptr;
            for (int i = 0; i < 300 && cancelButton == nullptr; ++i)
            {
                juce::Thread::sleep(20);
                page->refresh();
                if (processor->getExportProgress().state == VideoExporter::State::capturing)
                    cancelButton = find<juce::TextButton>(editor, [](juce::TextButton& b)
                                                          { return b.getButtonText() == "Cancel export" && b.isVisible(); });
            }
            require(cancelButton != nullptr, "Cancel export is offered while rendering");
            static_cast<juce::TextButton*>(cancelButton)->onClick();
            for (int i = 0; i < 500 && engine->isRenderingExport(); ++i)
                juce::Thread::sleep(20);
            engine->waitForExport();
            require(!engine->isRenderingExport() && !processor->isExporting(), "canceling stops the export");
            require(processor->getExportProgress().state == VideoExporter::State::idle && !cancelled.existsAsFile(),
                    "and leaves no unfinished video");
            page->refresh();
            auto* again = find<juce::TextButton>(editor, [](juce::TextButton& b) { return b.getButtonText() == "Export" && b.isVisible(); });
            require(again != nullptr, "the page is ready to export again");
            require(engine->loadAudioFile(song2), "the short song loads again");
        }

        // Songs in M4A (AAC and Apple Lossless): read by Core Audio on the
        // Mac, decoded by Media Foundation on Windows. Both play, draw their
        // waveform and export.
        {
            const auto wavSong = writeSong(scratch.getChildFile("For M4A.wav"), 2.0);
            for (const auto& [name, codec] : { std::pair<const char*, juce::StringArray> { "AAC.m4a", { "-c:a", "aac", "-b:a", "192k" } },
                                               std::pair<const char*, juce::StringArray> { "Lossless.m4a", { "-c:a", "alac" } } })
            {
                const auto m4a = scratch.getChildFile(name);
                require(VideoProbe::convertSong(wavSong, m4a, codec), juce::String("ffmpeg writes the test song as ") + name);
                require(engine->canLoadAudioFile(m4a.getFullPathName()), juce::String(name) + " songs can be added");
                errors.clear();
                require(engine->loadAudioFile(m4a), juce::String("an ") + name + " song loads: " + errors.joinIntoString(", "));
                require(engine->getAudioFile() == m4a && std::abs(engine->getAudioLength() - 2.0) < 0.1,
                        juce::String("the ") + name + " song keeps its file and length (" + juce::String(engine->getAudioLength(), 3) + " s)");
                for (int i = 0; i < 200 && !engine->getThumbnail().isFullyLoaded(); ++i)
                    juce::Thread::sleep(10);
                require(engine->getThumbnail().getTotalLength() > 1.9, juce::String("the ") + name + " song draws its waveform");
                const auto video = scratch.getChildFile(juce::File(name).getFileNameWithoutExtension() + ".mp4");
                exportSong(*processor, *engine, video, false);
                const auto m4aInfo = VideoProbe::read(video);
                require(m4aInfo.audio && std::abs(m4aInfo.seconds - 2.0) < 0.15 && VideoProbe::peakDecibels(video) > -6.0,
                        juce::String("the ") + name + " song exports with its audio");
            }
            {
                // The decoder's WAV: interleaved float in, every sample kept
                // (also past full scale, as decoded AAC can be).
                SongDecoder::FloatWavWriter writer;
                const auto decoded = SongDecoder::newTemporaryFile();
                require(decoded.getParentDirectory() == juce::File::getSpecialLocation(juce::File::tempDirectory)
                            && !decoded.existsAsFile() && decoded.hasFileExtension(".wav"),
                        "a decoded song goes to a new temporary WAV");
                require(writer.open(decoded, 44100.0, 0).failed() && writer.open(decoded, 1000.0, 2).failed()
                            && !writer.isOpen() && !writer.write(nullptr, 4),
                        "the decoder's WAV refuses layouts it cannot use");
                require(writer.open(decoded, 44100.0, 2).wasOk(), "the decoder's WAV opens");
                std::vector<float> interleaved(2 * 1000);
                for (size_t i = 0; i < 1000; ++i)
                {
                    interleaved[2 * i] = 1.5f * std::sin((float)i * 0.05f);
                    interleaved[2 * i + 1] = -0.25f;
                }
                require(writer.write(interleaved.data(), 600) && writer.write(interleaved.data() + 1200, 400) && writer.write(interleaved.data(), 0)
                            && writer.getFramesWritten() == 1000, "the decoder's WAV takes the audio");
                writer.close();
                std::unique_ptr<juce::AudioFormatReader> back(juce::WavAudioFormat().createReaderFor(new juce::FileInputStream(decoded), true));
                require(back != nullptr && back->lengthInSamples == 1000 && back->numChannels == 2 && back->usesFloatingPointData,
                        "the decoder's WAV is a float WAV of the song");
                juce::AudioBuffer<float> read(2, 1000);
                back->read(&read, 0, 1000, 0, true, true);
                bool same = true;
                for (int i = 0; i < 1000; ++i)
                    same = same && read.getSample(0, i) == interleaved[2 * (size_t)i] && read.getSample(1, i) == -0.25f;
                require(same && read.getMagnitude(0, 0, 1000) > 1.4f, "every decoded sample is kept, past full scale too");
                back.reset();
                decoded.deleteFile();
            }
           #if JUCE_WINDOWS
            require(SongDecoder::canDecode(juce::File("a.m4a")), "Windows decodes M4A songs itself");
           #else
            require(SongDecoder::extensions().isEmpty(), "only Windows decodes songs itself");
           #endif
            require(engine->loadAudioFile(song2), "a WAV song loads after them");
        }

        engine->release();
        engine.reset();
        require(processor->getAppHost() == nullptr, "the engine lets go of the plug-in");
        processor.reset();

        // The app's own processor is a Standalone plug-in (JUCE 8 takes the
        // type from setTypeOfNextNewPlugin): with nothing forced, a first
        // launch on an empty project starts the Newcomer Demo, once (Lyric
        // Video Maker; Audio Playground has none).
        {
            LyricVSTAudioProcessorEditor::setFirstLaunchDemoForTesting(-1);
            const auto firstLibrary = scratch.getChildFile("first launch library");
            PresetManager::setLibraryDirectoryForTesting(firstLibrary);
            auto app = LyricVSTAudioProcessor::createForApp();
            require(app->wrapperType == juce::AudioProcessor::wrapperType_Standalone, "the app's processor is the Standalone plug-in");
            {
                LyricVSTAudioProcessor plain;
                require(plain.wrapperType == juce::AudioProcessor::wrapperType_Undefined,
                        "a processor made after the app's is not marked Standalone");
            }
            AppEngine firstEngine(*app);
            {
                LyricVSTAudioProcessorEditor editor(*app);
                editor.setSize(1280, 820);
                const bool started = editor.runFirstLaunchDemoIfDue();
                require(started == Edition::lyrics, "the app's first launch starts the Newcomer Demo (Lyric Video Maker only)");
                require(LyricVSTAudioProcessorEditor::firstLaunchMarker().existsAsFile() == Edition::lyrics,
                        "the first launch is remembered in the library");
                require(!editor.runFirstLaunchDemoIfDue(), "and the demo starts once");
            }
            LyricVSTAudioProcessorEditor::setFirstLaunchDemoForTesting(0);
        }
        if (Edition::lyrics) checkBeatGrid(scratch);
        scratch.deleteRecursively();
        std::cout << Edition::productName << " app: audio track, playback, export (CPU and GPU), projects, snapshot imports, undo and editor passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
