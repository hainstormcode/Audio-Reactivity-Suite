// Damaged and hostile projects: a full project (the demo's snapshots, a timed
// script, a Blend lane, a song) saved, then loaded (and its snapshots
// imported into another project, as a DAW's plug-in does) with random damage
// to its plug-in state and session: numbers that are not numbers or are
// absurd, parts removed, repeated or renamed, junk text, paths to anything,
// and flipped or cut bytes. Each must load (or be refused) without a crash,
// play, paint its editor, render frames, and save and load again to the same
// state. Built with the sanitizers it finds reads and writes out of bounds;
// in the ordinary test run it is a short check.
//
//   LyricVSTProjectFuzz [iterations] [seed] [project file to start from]
//   PROJECT_FUZZ_VERBOSE=1 prints each iteration's damage;
//   PROJECT_FUZZ_KEEP=<iteration> copies that damaged project to the
//   current folder (kept-<iteration>.lyricvideo) for a closer look.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/AppEngine.h"
#include "../Source/AppProject.h"
#include "../Source/FrameRenderer.h"
#include "../Source/LookLibrary.h"
#include <iostream>
#include <stdexcept>

namespace
{
void require(bool condition, const juce::String& description)
{
    if (!condition) throw std::runtime_error(description.toStdString());
}

juce::File writeSong(const juce::File& file, double seconds)
{
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(new juce::FileOutputStream(file), 44100.0, 2, 16, {}, 0));
    require(writer != nullptr, "could not write the test song");
    const int length = (int)(seconds * 44100.0);
    juce::AudioBuffer<float> audio(2, length);
    for (int i = 0; i < length; ++i)
    {
        const double t = i / 44100.0;
        const float value = 0.3f * (float)std::sin(juce::MathConstants<double>::twoPi * 220.0 * t) * (std::fmod(t, 0.5) < 0.1 ? 1.0f : 0.4f);
        audio.setSample(0, i, value);
        audio.setSample(1, i, -value);
    }
    writer->writeFromAudioSampleBuffer(audio, 0, length);
    return file;
}

juce::String hostileValue(juce::Random& random, const juce::StringArray& paths)
{
    static const char* const values[] {
        "nan", "NaN", "-nan", "inf", "-inf", "1e308", "-1e308", "1e39", "1e9", "-1e9", "-1", "0", "-0", "1", "2", "0.5", "64", "65",
        "2147483647", "-2147483648", "4294967296", "99999999999999999999999", "", " ", "abc", "0x7fffffff", "1,5", "1e", "--3",
        "true", "\xef\xbf\xbd", "\xe6\x97\xa5\xe6\x9c\xac", "%s%s%n", "<b>", "&amp;" };
    const int kind = random.nextInt(20);
    if (kind == 0) return juce::String::repeatedString("A", 1 + random.nextInt(70000));
    if (kind == 1 && !paths.isEmpty()) return paths[random.nextInt(paths.size())];
    if (kind == 2) return juce::String(random.nextDouble() * 2000.0 - 1000.0);
    if (kind == 3) return juce::String(random.nextInt());
    return juce::String::fromUTF8(values[random.nextInt((int)std::size(values))]);
}

void collect(juce::XmlElement& element, juce::Array<juce::XmlElement*>& all)
{
    all.add(&element);
    for (auto* child : element.getChildIterator()) collect(*child, all);
}

juce::XmlElement* parentOf(juce::XmlElement& root, juce::XmlElement* target) { return root.findParentElementOf(target); }

// One random change to the XML; says what it did.
juce::String damage(juce::XmlElement& root, juce::Random& random, const juce::StringArray& paths)
{
    juce::Array<juce::XmlElement*> all;
    collect(root, all);
    auto* element = all[random.nextInt(all.size())];
    const int kind = random.nextInt(10);
    if (kind <= 4 && element->getNumAttributes() > 0)
    {
        const int index = random.nextInt(element->getNumAttributes());
        const auto name = element->getAttributeName(index);
        const auto value = hostileValue(random, paths);
        element->setAttribute(name, value);
        return element->getTagName() + "@" + name + " = " + value.substring(0, 40) + (value.length() > 40 ? "..." : "");
    }
    if (kind == 5 && element != &root)
    {
        if (auto* parent = parentOf(root, element))
        {
            const auto tag = element->getTagName();
            parent->removeChildElement(element, true);
            return "removed " + tag;
        }
    }
    if (kind == 6 && element != &root)
    {
        if (auto* parent = parentOf(root, element))
        {
            const int copies = random.nextInt(3) == 0 ? 1 + random.nextInt(400) : 1 + random.nextInt(4);
            for (int i = 0; i < copies; ++i) parent->addChildElement(new juce::XmlElement(*element));
            return "repeated " + element->getTagName() + " x" + juce::String(copies);
        }
    }
    if (kind == 7 && element != &root)
    {
        static const char* const tags[] { "Event", "Slot", "PARAM", "PresetBlend", "LyricVSTWrapper", "Look", "x", "Lyrics" };
        const auto from = element->getTagName();
        element->setTagName(tags[random.nextInt((int)std::size(tags))]);
        return "renamed " + from + " to " + element->getTagName();
    }
    if (kind == 8)
    {
        // An attribute it never had, with a name some element has.
        const auto* other = all[random.nextInt(all.size())];
        if (other->getNumAttributes() > 0)
        {
            const auto name = other->getAttributeName(random.nextInt(other->getNumAttributes()));
            element->setAttribute(name, hostileValue(random, paths));
            return element->getTagName() + " given @" + name;
        }
    }
    // Text in an element, or a child moved somewhere else.
    if (random.nextBool())
    {
        element->addTextElement(hostileValue(random, paths));
        return "text in " + element->getTagName();
    }
    if (element != &root && element->getNumChildElements() == 0)
    {
        auto* target = all[random.nextInt(all.size())];
        if (target != element && element->findParentElementOf(target) == nullptr)
            if (auto* parent = parentOf(root, element))
            {
                parent->removeChildElement(element, false);
                target->addChildElement(element);
                return "moved " + element->getTagName() + " into " + target->getTagName();
            }
    }
    return "nothing";
}

// The renderer on the loaded look, as an export draws a frame.
void renderFrames(LyricVSTAudioProcessor& processor, juce::Random& random)
{
    const auto look = processor.getCurrentLook();
    const auto& events = processor.getLyricManager().getEvents();
    for (int i = 0; i < 2; ++i)
    {
        const int width = 32 + random.nextInt(400), height = 18 + random.nextInt(300);
        const double time = random.nextDouble() * 20.0;
        int active = -1;
        for (int e = 0; e < (int)events.size(); ++e)
            if (events[(size_t)e].startTime >= 0.0 && events[(size_t)e].startTime <= time) active = e;
        const auto context = LyricRenderContext::atTime(events, time, active);
        const auto text = active >= 0 ? events[(size_t)active].text : juce::String();
        juce::Image image(juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
        juce::Graphics g(image);
        FrameRenderer::render(g, width, height, time, text, look, random.nextFloat(), random.nextFloat(), random.nextFloat(), 1.0f, 2,
                              false, context);
    }
}
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    AppMode::setStandalone(true);
    const int iterations = argc > 1 ? juce::jmax(1, juce::String(argv[1]).getIntValue()) : 40;
    const juce::int64 seed = argc > 2 ? juce::String(argv[2]).getLargeIntValue() : 1;
    const bool verbose = juce::SystemStats::getEnvironmentVariable("PROJECT_FUZZ_VERBOSE", {}).isNotEmpty();
    const auto scratch = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile(juce::String("project-fuzz-") + Edition::productName + "-" + juce::Uuid().toString().substring(0, 8));
    scratch.createDirectory();
    PresetManager::setLibraryDirectoryForTesting(scratch.getChildFile("library"));
    LyricVSTAudioProcessorEditor::setFirstLaunchDemoForTesting(0);
    int refused = 0, loaded = 0;
    try
    {
        const auto song = writeSong(scratch.getChildFile("song.wav"), 4.0);
        const auto junk = scratch.getChildFile("junk.wav");
        junk.replaceWithText("RIFF not really a song");
        const juce::StringArray paths { song.getFullPathName(), junk.getFullPathName(), scratch.getFullPathName(), "/dev/zero", "/dev/null",
                                        "", "relative/song.wav", "../../../../../../etc/hosts", scratch.getChildFile("missing.wav").getFullPathName(),
                                        juce::String::repeatedString("/x", 3000) };

        // The project the damage starts from: a file given, or the demo with
        // a timed script, a Blend lane and the song.
        const auto original = scratch.getChildFile("original" + AppProject::fileExtension());
        {
            auto processor = LyricVSTAudioProcessor::createForApp();
            processor->prepareToPlay(48000.0, 512);
            AppEngine engine(*processor);
            if (argc > 3)
            {
                juce::File missing;
                const auto result = AppProject::load(juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[3])),
                                                     *processor, engine, missing);
                require(result.wasOk(), "the project to start from loads: " + result.getErrorMessage());
                if (!engine.hasAudio()) engine.loadAudioFile(song);
            }
            else
            {
                PresetManager presets;
                LookLibrary::loadNewcomerDemo(*processor, presets);
                auto& manager = processor->getLyricManager();
                {
                    LyricManager::ScopedEdit edit(manager);
                    for (const auto& line : LookLibrary::newcomerDemoLyrics()) manager.addEvent(manager.getNumEvents() - 1, line);
                }
                std::vector<double> starts;
                for (int i = 0; i < manager.getNumEvents(); ++i) starts.push_back(0.4 * i);
                manager.setTimings(starts);
                manager.setBlendLane({ { 0.0, 0.0 }, { 2.0, 1.0 }, { 3.5, 0.3 } });
                processor->applyPendingContentEdit();
                engine.loadAudioFile(song);
                engine.setTempo(120.0);
                engine.setPlayPosition(1.25);
            }
            require(AppProject::save(original, *processor, engine).wasOk(), "the starting project saves");
        }
        const auto originalXml = juce::XmlDocument::parse(original);
        require(originalXml != nullptr && originalXml->getChildByName("PluginState") != nullptr, "the starting project is a project");
        juce::MemoryBlock originalState;
        originalState.fromBase64Encoding(originalXml->getChildByName("PluginState")->getAllSubText().trim());
        const auto originalWrapper = juce::AudioProcessor::getXmlFromBinary(originalState.getData(), (int)originalState.getSize());
        require(originalWrapper != nullptr, "the starting project has its plug-in state");

        juce::Random random(seed);
        const auto damaged = scratch.getChildFile("damaged" + AppProject::fileExtension());
        const auto resaved = scratch.getChildFile("resaved" + AppProject::fileExtension());
        for (int iteration = -1; iteration < iterations; ++iteration)
        {
            // Damage: to the plug-in state's XML (most), its bytes, or the
            // session. The first round has none: the project as saved.
            juce::XmlElement project(*originalXml);
            juce::StringArray what;
            juce::MemoryBlock state;
            const int mode = iteration < 0 ? -1 : random.nextInt(10);
            if (mode < 0)
            {
                state = originalState;
                what.add("none");
            }
            else if (mode < 7)
            {
                juce::XmlElement wrapper(*originalWrapper);
                const int changes = 1 + random.nextInt(random.nextInt(4) == 0 ? 30 : 6);
                for (int c = 0; c < changes; ++c) what.add(damage(wrapper, random, paths));
                juce::AudioProcessor::copyXmlToBinary(wrapper, state);
            }
            else if (mode < 9)
            {
                state = originalState;
                auto* bytes = static_cast<juce::uint8*>(state.getData());
                const int flips = 1 + random.nextInt(40);
                for (int f = 0; f < flips; ++f)
                    bytes[random.nextInt((int)state.getSize())] ^= (juce::uint8)(1 << random.nextInt(8));
                what.add("flipped " + juce::String(flips) + " bits");
                if (random.nextBool())
                {
                    const auto size = (size_t)random.nextInt((int)state.getSize());
                    state.setSize(size);
                    what.add("cut to " + juce::String((int)size) + " bytes");
                }
            }
            else
            {
                state = originalState;
                if (auto* session = project.getChildByName("Session"))
                    for (int c = 0; c < 1 + random.nextInt(4); ++c)
                        what.add(damage(*session, random, paths));
            }
            if (auto* stateXml = project.getChildByName("PluginState"))
            {
                stateXml->deleteAllTextElements();
                stateXml->addTextElement(state.toBase64Encoding());
            }
            require(project.writeTo(damaged), "the damaged project is written");
            // PROJECT_FUZZ_KEEP=<iteration>: that damaged project is kept.
            if (juce::SystemStats::getEnvironmentVariable("PROJECT_FUZZ_KEEP", "-2").getIntValue() == iteration)
                damaged.copyFileTo(juce::File::getCurrentWorkingDirectory().getChildFile("kept-" + juce::String(iteration) + AppProject::fileExtension()));
            if (verbose) std::cout << "#" << iteration << ": " << what.joinIntoString("; ") << std::endl;

            // Its snapshots imported into another project, in a DAW (no app):
            // what a plug-in does with a project someone sent.
            {
                juce::String error;
                if (const auto snapshots = AppProject::readSnapshots(damaged, error); snapshots.isValid())
                {
                    LyricVSTAudioProcessor plugin;
                    plugin.prepareToPlay(48000.0, 512);
                    AppProject::importSnapshots(plugin, snapshots);
                    for (auto* parameter : plugin.getParameters())
                        require(std::isfinite(parameter->getValue()), "an imported parameter " + parameter->getName(40) + " is a number (#"
                                                                          + juce::String(iteration) + ": " + what.joinIntoString("; ") + ")");
                    renderFrames(plugin, random);
                    juce::MemoryBlock saved;
                    plugin.getStateInformation(saved);
                    LyricVSTAudioProcessor reloaded;
                    reloaded.setStateInformation(saved.getData(), (int)saved.getSize());
                }
            }

            auto processor = LyricVSTAudioProcessor::createForApp();
            processor->prepareToPlay(48000.0, 512);
            AppEngine engine(*processor);
            juce::File missing;
            const auto result = AppProject::load(damaged, *processor, engine, missing);
            if (result.failed())
            {
                ++refused;
                continue;
            }
            ++loaded;

            // Every parameter is a number (the host is shown them all).
            for (auto* parameter : processor->getParameters())
                require(std::isfinite(parameter->getValue()), "parameter " + parameter->getName(40) + " is a number (#" + juce::String(iteration) + ": "
                                                                  + what.joinIntoString("; ") + ")");

            // Played: the song through the plug-in, as the audio device does.
            engine.prepare(48000.0, 512);
            std::vector<float> left(512), right(512);
            float* outputs[] = { left.data(), right.data() };
            engine.setPlaying(true);
            for (int block = 0; block < 6; ++block) engine.renderBlock(outputs, 2, 512);
            engine.setPlaying(false);
            for (size_t i = 0; i < 512; ++i)
                require(std::isfinite(left[i]) && std::isfinite(right[i]), "the sound stays a number (#" + juce::String(iteration) + ")");

            renderFrames(*processor, random);
            if (iteration % 3 == 0)
            {
                LyricVSTAudioProcessorEditor editor(*processor);
                editor.setSize(760 + random.nextInt(700), 620 + random.nextInt(300));
                editor.setVisible(true);
                editor.timerCallback();
                juce::Image window(juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true, juce::SoftwareImageType());
                juce::Graphics g(window);
                editor.paintEntireComponent(g, true);
            }

            // Saved and loaded again, it is the same project: what loads is
            // what is kept, nothing drifts on each save. (The undo history's
            // copy of the current revision is rebuilt from the project on
            // load, with the entered snapshot and transitions as they are
            // now, which undo never takes from it: only its revisions count.)
            require(AppProject::save(resaved, *processor, engine).wasOk(), "a damaged project saves (#" + juce::String(iteration) + ")");
            juce::MemoryBlock first;
            processor->getStateInformation(first);
            auto again = LyricVSTAudioProcessor::createForApp();
            AppEngine againEngine(*again);
            juce::File missingAgain;
            require(AppProject::load(resaved, *again, againEngine, missingAgain).wasOk(), "the resaved project loads (#" + juce::String(iteration) + ")");
            juce::MemoryBlock second;
            again->getStateInformation(second);
            const auto comparable = [](const juce::MemoryBlock& block, juce::String& revisions)
            {
                auto xml = juce::AudioProcessor::getXmlFromBinary(block.getData(), (int)block.getSize());
                if (xml == nullptr) return juce::String();
                if (auto* history = xml->getChildByName("ContentHistory"))
                {
                    for (const auto* entry : history->getChildWithTagNameIterator("Content"))
                        revisions << entry->getStringAttribute("revision") << " ";
                    xml->removeChildElement(history, true);
                }
                return xml->toString();
            };
            juce::String revisionsA, revisionsB;
            const auto textA = comparable(first, revisionsA), textB = comparable(second, revisionsB);
            require(revisionsA == revisionsB, "a resaved project keeps its undo history (#" + juce::String(iteration) + ": " + revisionsA
                                                  + "vs " + revisionsB + ")");
            if (textA != textB)
            {
                scratch.getChildFile("first-state.xml").replaceWithText(textA);
                scratch.getChildFile("second-state.xml").replaceWithText(textB);
                int at = 0;
                while (at < textA.length() && at < textB.length() && textA[at] == textB[at]) ++at;
                throw std::runtime_error(("a resaved project loads differently (#" + juce::String(iteration) + ": "
                                          + what.joinIntoString("; ") + "), first difference: ..." + textA.substring(juce::jmax(0, at - 160), at + 80)
                                          + "\n  vs ..." + textB.substring(juce::jmax(0, at - 160), at + 80)).toStdString());
            }
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << "\n(the projects are in " << scratch.getFullPathName() << ")\n";
        return 1;
    }
    scratch.deleteRecursively();
    std::cout << Edition::productName << " project fuzz: " << iterations << " damaged projects (" << loaded << " loaded, " << refused
              << " refused), seed " << seed << ": passed\n";
    return 0;
}
