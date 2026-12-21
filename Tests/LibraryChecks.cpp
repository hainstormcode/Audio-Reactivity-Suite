#include "../Source/PluginEditor.h"
#include <iostream>
#include <stdexcept>

// The look library: factory looks, look files (import, Show Look in Finder),
// preset banks (looks only), the Newcomer Demo and its first launch. Runs
// against scratch library folders, never the user's real one.
namespace
{
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
void require(bool ok, const juce::String& message) { if (!ok) throw std::runtime_error(message.toStdString()); }

// An older preset bank (version 1): one unnamed list of looks and templates.
void writeOlderBank(const juce::File& file, const juce::XmlElement& root)
{
    juce::MemoryOutputStream text;
    root.writeTo(text);
    file.deleteFile();
    juce::FileOutputStream out(file);
    out.write("LYRICVSTBANK", 12);
    out.writeInt(1);
    juce::GZIPCompressorOutputStream compressed(out, 9);
    compressed.write(text.getData(), text.getDataSize());
    compressed.flush();
}

void writeBank(const juce::File& file, const void* data, size_t size)
{
    file.deleteFile();
    juce::FileOutputStream out(file);
    out.write("LYRICVSTBANK", 12);
    out.writeInt(2);
    juce::GZIPCompressorOutputStream compressed(out, 9);
    compressed.write(data, size);
    compressed.flush();
}

juce::String bankText(const juce::File& file)
{
    juce::FileInputStream in(file);
    in.setPosition(16);
    juce::GZIPDecompressorInputStream decompressed(&in, false);
    return decompressed.readEntireStreamAsString();
}

bool hasLook(const PresetManager& presets, const juce::String& name)
{
    for (const auto& preset : presets.getPresets())
        if (preset.name == name) return true;
    return false;
}

// What Audio Playground saves: no type controls.
juce::XmlElement audioLabLook(const juce::String& name)
{
    juce::XmlElement look("VisualPreset");
    look.setAttribute("name", name);
    look.setAttribute("sc_amount", 1.0);
    look.setAttribute("glow", 0.3);
    return look;
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    // Factory looks (those written in the code and the files of FactoryLooks/):
    // every one has a name of its own.
    for (const bool audioLabEdition : { false, true })
    {
        const auto names = PresetManager::getFactoryPresetNames(audioLabEdition);
        auto unique = names;
        unique.removeDuplicates(false);
        unique.removeEmptyStrings();
        if (unique.size() != names.size() || names.isEmpty())
        {
            std::cerr << "Factory looks must have names of their own: " << names.joinIntoString(", ") << '\n';
            return 1;
        }
        if (juce::SystemStats::getEnvironmentVariable("LIST_FACTORY_LOOKS", {}).isNotEmpty())
            std::cout << (audioLabEdition ? "Audio Playground: " : "Lyric Video Maker: ") << names.joinIntoString(", ") << '\n';
    }
    const auto scratch = juce::File::createTempFile("lyricvst-library");
    const auto otherLibrary = juce::File::createTempFile("lyricvst-library-2");
    try
    {
        PresetManager::setLibraryDirectoryForTesting(scratch);
        PresetManager presets;

        // The Newcomer Demo: three factory looks as snapshots, the first entered.
        {
            LyricVSTAudioProcessor processor;
            const float revision = processor.getAPVTS().getParameter("content_revision")->getValue();
            const auto message = LookLibrary::loadNewcomerDemo(processor, presets);
            const auto bank = processor.getBlendBank();
            require(bank->slots.size() == 3 && bank->slots[0].name == "Tuff" && bank->slots[1].name == "CRT 1"
                        && bank->slots[2].name == "Night Signal" && !message.contains("missing"),
                    "the Newcomer Demo loads Tuff, CRT 1 and Night Signal: " + message + " (" + [&]
                    {
                        juce::StringArray names;
                        for (const auto& slot : bank->slots) names.add(slot.name);
                        return names.joinIntoString(", ");
                    }() + ")");
            require(bank->slots[0].look.textSize == presets.getPresetByName("Tuff").look.textSize
                        && processor.getRawLook().textSize == presets.getPresetByName("Tuff").look.textSize,
                    "the entered demo snapshot is loaded into the edited look");
            require(bank->slots[0].transition == PresetTransition::crt, "the demo's first transition is the CRT one");
            require(processor.getAPVTS().getParameter("content_revision")->getValue() != revision, "loading the demo is undoable");
        }

        // Factory looks cannot be changed from the app: saving under one's
        // name saves beside it, deleting one does nothing, and a file of the
        // user's with its name becomes a look of their own.
        {
            const auto factory = presets.getPresets().front();
            require(factory.isFactory, "the library starts with the factory looks");
            VisualPreset changed = factory;
            changed.isFactory = false;
            changed.look.glow = factory.look.glow > 0.5f ? 0.0f : 1.0f;
            const auto savedAs = presets.savePreset(changed);
            require(savedAs == factory.name + " (2)", "a look saved with a factory look's name is saved beside it: " + savedAs);
            require(presets.getPresetByName(factory.name).look == factory.look && presets.getPresets().front().isFactory,
                    "saving does not change the factory look");
            require(presets.getPresetByName(savedAs).look.glow == changed.look.glow, "the saved look is the user's");
            presets.deletePreset(factory.name);
            require(presets.getPresetByName(factory.name).look == factory.look && presets.isFactoryName(factory.name),
                    "a factory look cannot be deleted");
            presets.deletePreset(savedAs);
            changed.name = factory.name;
            const auto folder = PresetManager::getLibraryDirectory().getChildFile("Presets");
            require(PresetManager::toXml(changed)->writeTo(folder.getChildFile(factory.name + ".xml")), "a file is written");
            PresetManager reloaded;
            require(reloaded.getPresetByName(factory.name).look == factory.look, "a user's file never replaces a factory look");
            require(reloaded.getPresetByName(factory.name + " (2)").look.glow == changed.look.glow
                        && !folder.getChildFile(factory.name + ".xml").existsAsFile(),
                    "the user's file with a factory name becomes a look of their own");
            reloaded.deletePreset(factory.name + " (2)");
        }

        // A look of yours, to share.
        VisualPreset mine = presets.getPresetByName("Simple Impact");
        mine.name = "Mine";
        mine.isFactory = false;
        mine.look.glow = 0.42f;
        require(presets.savePreset(mine) == "Mine", "a look of yours is saved");
        presets.loadPresets();

        // Show Look in Finder: your look is its own file; a factory look is
        // written out to "Factory looks", which the library does not read.
        const auto mineFile = LookLibrary::fileToShow(presets.getPresetByName("Mine"), presets);
        require(mineFile == presets.getPresetFile("Mine") && mineFile.existsAsFile(), "your look is shown as its own file");
        const auto factoryFile = LookLibrary::fileToShow(presets.getPresetByName("TV City"), presets);
        require(factoryFile.existsAsFile() && factoryFile.getParentDirectory().getFileName() == "Factory looks"
                    && factoryFile.getFileName() == "TV City.xml",
                "a factory look is written out to show: " + factoryFile.getFullPathName());
        {
            const auto written = juce::XmlDocument::parse(factoryFile);
            require(written != nullptr && PresetManager::fromXml(*written).look == presets.getPresetByName("TV City").look,
                    "the written factory look is the look");
            const auto before = presets.getPresets().size();
            PresetManager reloaded;
            require(reloaded.getPresets().size() == before, "the written factory look does not join the library");
        }

        // Look files: imported into the library, once.
        {
            PresetManager::setLibraryDirectoryForTesting(otherLibrary);
            PresetManager fresh;
            const auto looksBefore = fresh.getPresets().size();
            auto message = LookLibrary::importLookFiles({ mineFile }, fresh);
            require(message == "Imported the look \"Mine\"" && hasLook(fresh, "Mine")
                        && std::abs(fresh.getPresetByName("Mine").look.glow - 0.42f) < 1.0e-6f,
                    "a look file is imported: " + message);
            message = LookLibrary::importLookFiles({ mineFile }, fresh);
            require(message == "That look is already in your library" && fresh.getPresets().size() == looksBefore + 1,
                    "the same look again is not imported twice: " + message);
            message = LookLibrary::importLookFiles({ factoryFile }, fresh);
            require(message.contains("already in your library") && !hasLook(fresh, "TV City (2)"),
                    "a factory look shared back is already there: " + message);
            // A look with a name of yours and other values: renamed.
            auto clash = mine;
            clash.look.glow = 0.1f;
            const auto clashFile = scratch.getChildFile("clash.xml");
            require(PresetManager::toXml(clash)->writeTo(clashFile), "the clashing look is written");
            message = LookLibrary::importLookFiles({ clashFile }, fresh);
            require(hasLook(fresh, "Mine (2)") && std::abs(fresh.getPresetByName("Mine (2)").look.glow - 0.1f) < 1.0e-6f,
                    "a look whose name is taken is imported under a new name: " + message);
            // Several at once, one of them not a look.
            const auto notLook = scratch.getChildFile("notes.xml");
            notLook.replaceWithText("<Notes/>");
            auto unnamed = PresetManager::toXml(clash);
            unnamed->removeAttribute("name");
            unnamed->setAttribute("glow", 0.77);
            const auto unnamedFile = scratch.getChildFile("Named by its file.xml");
            require(unnamed->writeTo(unnamedFile), "the unnamed look is written");
            message = LookLibrary::importLookFiles({ unnamedFile, notLook, scratch.getChildFile("gone.xml") }, fresh);
            require(hasLook(fresh, "Named by its file") && message.contains("2 files are not look files"),
                    "a look without a name takes its file's, and files that are not looks are said: " + message);
            // Audio Playground's look goes to Audio Playground's library.
            const auto labFile = scratch.getChildFile("Lab Look.xml");
            require(audioLabLook("Lab Look").writeTo(labFile), "the Audio Playground look is written");
            message = LookLibrary::importLookFiles({ labFile }, fresh);
            require(!hasLook(fresh, "Lab Look")
                        && PresetManager::getLibraryDirectory(true).getChildFile("Presets").getChildFile("Lab Look.xml").existsAsFile()
                        && message.contains(Edition::productNameOf(true)),
                    "an Audio Playground look goes to Audio Playground's library: " + message);
            // Too large to be one look.
            const auto huge = scratch.getChildFile("huge.xml");
            {
                juce::FileOutputStream out(huge);
                out << "<VisualPreset name=\"huge\" note=\"" << juce::String::repeatedString("x", 5 * 1024 * 1024) << "\"/>";
            }
            require(LookLibrary::importLookFiles({ huge }, fresh).contains("is not a look file") && !hasLook(fresh, "huge"),
                    "a file too large to be a look is refused");
            PresetManager::setLibraryDirectoryForTesting(scratch);
            otherLibrary.deleteRecursively();
        }

        // Preset bank: export, then import into an empty library.
        const auto bankFile = scratch.getChildFile("shared.lyricbank");
        // A template folder from before templates were removed: not exported.
        PresetManager::getLibraryDirectory().getChildFile("Templates").createDirectory();
        require(PresetManager::getLibraryDirectory().getChildFile("Templates").getChildFile("Old set.lyrictemplate")
                    .replaceWithText("<LyricVSTTemplate name=\"Old set\"/>"), "an old template is written");
        require(LookLibrary::exportBank(bankFile), "exporting a preset bank");
        {
            juce::FileInputStream in(bankFile);
            char magic[12] {};
            in.read(magic, 12);
            require(std::memcmp(magic, "LYRICVSTBANK", 12) == 0, "preset banks carry the bank header");
            const auto text = bankText(bankFile);
            require(text.contains("name=\"Mine\"") && !text.contains("Templates") && !text.contains("Old set"),
                    "a bank carries looks only");
        }
        PresetManager::setLibraryDirectoryForTesting(otherLibrary);
        {
            PresetManager freshPresets;
            // A clashing look with different values forces a rename.
            VisualPreset clash = mine;
            clash.look.glow = 0.1f;
            freshPresets.savePreset(clash);
            const auto summary = LookLibrary::importBank(bankFile, freshPresets);
            require(summary.startsWith("Imported 1 look for Lyric Video Maker") && summary.contains("1 renamed look"),
                    "importing adds looks and reports renames: " + summary);
            require(hasLook(freshPresets, "Mine (2)"), "a clashing look is imported under a new name");
            require(LookLibrary::importBank(bankFile, freshPresets).startsWith("Imported 0 looks for Lyric Video Maker"),
                    "looks already in the library are not imported again");
            require(LookLibrary::importBank(scratch.getChildFile("missing.lyricbank"), freshPresets).contains("Could not"),
                    "a missing bank file is reported");
        }

        // A bank carries both products' looks, and an import puts each
        // product's looks into that product's library.
        {
            const auto audioLabLibrary = PresetManager::getLibraryDirectory(true);
            require(audioLabLibrary != PresetManager::getLibraryDirectory() && audioLabLibrary.isAChildOf(otherLibrary),
                    "tests keep both libraries in the scratch folder");
            audioLabLibrary.getChildFile("Presets").createDirectory();
            require(audioLabLook("Lab Scope").writeTo(audioLabLibrary.getChildFile("Presets").getChildFile("Lab Scope.xml")),
                    "an Audio Playground look");
            const auto bothFile = scratch.getChildFile("both.lyricbank");
            require(LookLibrary::exportBank(bothFile), "exporting both products' looks");
            const auto thirdLibrary = juce::File::createTempFile("lyricvst-library-3");
            PresetManager::setLibraryDirectoryForTesting(thirdLibrary);
            PresetManager thirdPresets;
            const auto both = LookLibrary::importBank(bothFile, thirdPresets);
            require(both.contains("2 looks for Lyric Video Maker") && both.contains("1 look for Audio Playground"),
                    "the import says what went to each product: " + both);
            require(hasLook(thirdPresets, "Mine (2)") && !hasLook(thirdPresets, "Lab Scope"),
                    "Lyric Video Maker takes its own looks and none of Audio Playground's");
            const auto thirdLab = PresetManager::getLibraryDirectory(true);
            require(thirdLab.getChildFile("Presets").getChildFile("Lab Scope.xml").existsAsFile()
                        && !thirdLab.getChildFile("Presets").getChildFile("Mine.xml").existsAsFile(),
                    "Audio Playground's looks go to Audio Playground's library");

            // An older bank does not say which product it is from: its looks
            // tell. Its templates are left out, and said so.
            juce::XmlElement older("LyricVSTBank");
            auto* olderLooks = older.createNewChildElement("Presets");
            olderLooks->addChildElement(new juce::XmlElement(audioLabLook("Older Lab Look")));
            VisualPreset words = mine;
            words.name = "Older Words";
            olderLooks->addChildElement(PresetManager::toXml(words).release());
            auto* olderTemplates = older.createNewChildElement("Templates");
            olderTemplates->createNewChildElement("LyricVSTTemplate")->setAttribute("name", "Older set");
            olderTemplates->createNewChildElement("LyricVSTTemplate")->setAttribute("name", "Older set 2");
            const auto olderFile = scratch.getChildFile("older.lyricbank");
            writeOlderBank(olderFile, older);
            const auto olderSummary = LookLibrary::importBank(olderFile, thirdPresets);
            require(olderSummary.contains("1 look for Lyric Video Maker") && olderSummary.contains("1 look for Audio Playground")
                        && olderSummary.contains("left out 2 templates")
                        && thirdLab.getChildFile("Presets").getChildFile("Older Lab Look.xml").existsAsFile()
                        && thirdLibrary.getChildFile("Presets").getChildFile("Older Words.xml").existsAsFile()
                        && !thirdLibrary.getChildFile("Presets").getChildFile("Older Lab Look.xml").existsAsFile()
                        && !thirdLibrary.getChildFile("Templates").exists() && !thirdLab.getChildFile("Templates").exists(),
                    "an older bank's looks are sorted by product and its templates left out: " + olderSummary);
            thirdLibrary.deleteRecursively();
            PresetManager::setLibraryDirectoryForTesting(otherLibrary);
        }

        // A few kilobytes that unpack to more than any bank holds.
        {
            const auto bombBank = scratch.getChildFile("bomb.lyricbank");
            const juce::MemoryBlock zeros((size_t)80 * 1024 * 1024, true);
            writeBank(bombBank, zeros.getData(), zeros.getSize());
            require(bombBank.getSize() < 1024 * 1024, "the oversized bank is small on disk");
            PresetManager bombPresets;
            require(LookLibrary::importBank(bombBank, bombPresets).contains("too large"), "an oversized bank is refused, not unpacked whole");
        }
        PresetManager::setLibraryDirectoryForTesting(scratch);

        // Project > Newcomer Demo loads the demo, adds demo lines to
        // an empty script and starts the 11-step tour.
        {
            LyricVSTAudioProcessor fresh;
            LyricVSTAudioProcessorEditor editor(fresh);
            editor.setSize(1280, 820);
            const std::function<juce::Component*(juce::Component&, const std::function<bool(juce::Component&)>&)> find =
                [&](juce::Component& root, const std::function<bool(juce::Component&)>& match) -> juce::Component*
            {
                if (match(root)) return &root;
                for (auto* child : root.getChildren())
                    if (auto* found = find(*child, match)) return found;
                return nullptr;
            };
            const auto button = [&](const juce::String& text)
            {
                return dynamic_cast<juce::TextButton*>(find(editor, [&](juce::Component& c)
                {
                    auto* b = dynamic_cast<juce::TextButton*>(&c);
                    bool shown = true; // (Its own flag and every parent's, up to the editor.)
                    for (juce::Component* p = &c; p != nullptr && p != &editor; p = p->getParentComponent())
                        shown = shown && p->isVisible();
                    return b != nullptr && shown && b->getButtonText() == text;
                }));
            };
            require(button("Newcomer Demo") == nullptr && button("Add lyrics") == nullptr,
                    "an empty project shows no welcome panel (the demo is in the Project menu)");
            require(button("Quick start") == nullptr && button("Take the tour") == nullptr,
                    "the quick start and the tour are only part of the Newcomer Demo");
            editor.startNewcomerDemo();
            auto* tour = dynamic_cast<NewcomerTour*>(find(editor, [](juce::Component& c) { return dynamic_cast<NewcomerTour*>(&c) != nullptr; }));
            require(tour != nullptr && tour->getNumSteps() == 11 && tour->getStepIndex() == 0, "the demo starts the tour");
            require(fresh.getLyricManager().getNumEvents() == (int)LookLibrary::newcomerDemoLyrics().size()
                        && fresh.getBlendBank()->slots[1].name == "CRT 1",
                    "the demo loads its looks and fills an empty script");
            for (int i = 1; i < tour->getNumSteps(); ++i)
                button("Next")->onClick();
            require(tour->getStepIndex() == 10 && button("Open the quick start") != nullptr
                        && button("Skip to quick start") == nullptr,
                    "the tour ends by handing over to the quick start");
        }

        // The Looks window shows every look's file (a factory look's too).
        {
            LyricVSTAudioProcessor fresh;
            LyricVSTAudioProcessorEditor editor(fresh);
            editor.setSize(1280, 820);
            const std::function<juce::TextButton*(juce::Component&, const std::function<bool(const juce::String&)>&)> findButton =
                [&](juce::Component& root, const std::function<bool(const juce::String&)>& matches) -> juce::TextButton*
            {
                if (auto* b = dynamic_cast<juce::TextButton*>(&root); b != nullptr && matches(b->getButtonText())) return b;
                for (auto* child : root.getChildren())
                    if (auto* found = findButton(*child, matches)) return found;
                return nullptr;
            };
            auto* looks = findButton(editor, [](const juce::String& text) { return text == "Looks"; });
            require(looks != nullptr, "the toolbar has Looks");
            looks->onClick();
            auto* show = findButton(editor, [](const juce::String& text) { return text.startsWith("Show Look in"); });
           #if JUCE_WINDOWS
            const juce::String label = "Show Look in File Explorer";
           #else
            const juce::String label = "Show Look in Finder";
           #endif
            require(show != nullptr && show->getButtonText() == label && show->isVisible() && show->getWidth() > 100,
                    "the Looks window has " + label + " for the selected look (a factory look)");
        }

        // The first time Lyric Video Maker opens (an empty project), the
        // Newcomer Demo starts by itself, once per library; never on a
        // project with lyrics, and never in a test program unless allowed.
        {
            const auto firstLibrary = juce::File::createTempFile("lyricvst-first-launch");
            PresetManager::setLibraryDirectoryForTesting(firstLibrary);
            {
                LyricVSTAudioProcessor untested;
                LyricVSTAudioProcessorEditor editor(untested);
                require(!editor.runFirstLaunchDemoIfDue(), "a test program never starts the first-launch demo by itself");
            }
            LyricVSTAudioProcessorEditor::setFirstLaunchDemoForTesting(1);
            {
                LyricVSTAudioProcessor edited;
                auto bank = *edited.getBlendBank();
                bank.slots.front().name = "Original working look";
                edited.setBlendBank(std::move(bank), false);
                LyricVSTAudioProcessorEditor editor(edited);
                require(!editor.runFirstLaunchDemoIfDue() && edited.getLyricManager().getEvents().empty()
                            && edited.getBlendBank()->slots.front().name == "Original working look",
                        "never replace a custom bank without lyrics");
                juce::MemoryBlock saved;
                edited.getStateInformation(saved);
                LyricVSTAudioProcessor restored;
                restored.setStateInformation(saved.getData(), (int)saved.getSize());
                LyricVSTAudioProcessorEditor reopened(restored);
                require(!reopened.runFirstLaunchDemoIfDue() && !LyricVSTAudioProcessorEditor::firstLaunchMarker().exists()
                            && restored.getBlendBank()->slots.front().name == "Original working look",
                        "restoring a lyric-free session leaves the bank and first-launch marker intact");
            }
            {
                LyricVSTAudioProcessor withLyrics;
                withLyrics.getLyricManager().addEvent(-1, "already here");
                LyricVSTAudioProcessorEditor editor(withLyrics);
                require(!editor.runFirstLaunchDemoIfDue() && !LyricVSTAudioProcessorEditor::firstLaunchMarker().exists(),
                        "a project with lyrics never gets the first-launch demo");
            }
            {
                LyricVSTAudioProcessor first;
                LyricVSTAudioProcessorEditor editor(first);
                editor.setSize(1280, 820);
                require(editor.runFirstLaunchDemoIfDue(), "the first launch starts the Newcomer Demo");
                require(first.getLyricManager().getNumEvents() == (int)LookLibrary::newcomerDemoLyrics().size()
                            && first.getBlendBank()->slots.size() == 3
                            && LyricVSTAudioProcessorEditor::firstLaunchMarker().existsAsFile(),
                        "the first-launch demo loads its looks and lines, and is remembered");
                require(!editor.runFirstLaunchDemoIfDue(), "the first-launch demo starts once");
            }
            {
                LyricVSTAudioProcessor second;
                LyricVSTAudioProcessorEditor editor(second);
                require(!editor.runFirstLaunchDemoIfDue() && second.getLyricManager().getNumEvents() == 0,
                        "later launches open an empty project as it is");
            }
            LyricVSTAudioProcessorEditor::setFirstLaunchDemoForTesting(-1);
            PresetManager::setLibraryDirectoryForTesting(scratch);
            firstLibrary.deleteRecursively();
        }

        // What a name or a file from somewhere else can ask for: nothing
        // outside the library, and nothing without end.
        {
            const auto outside = juce::File::createTempFile("lyricvst-outside");
            outside.createDirectory();
            const auto safeLibrary = outside.getChildFile("deep").getChildFile("library");
            PresetManager::setLibraryDirectoryForTesting(safeLibrary);
            const auto presetFolder = PresetManager::getPresetDirectory();
            const auto filesOutside = [&]
            {
                int count = 0;
                for (const auto& file : outside.findChildFiles(juce::File::findFiles, true))
                    if (!file.isAChildOf(presetFolder)) ++count;
                return count;
            };
            {
                PresetManager safePresets;
                // A look's name is its file's name: never a path, never a
                // name Windows cannot store.
                const std::pair<const char*, const char*> names[] {
                    { "../../escape", "escape" }, { "a/b:c*d", "abcd" }, { "  .hidden. ", "hidden" }, { "CON", "CON_" },
                    { "Verse #2, warm", "Verse #2, warm" } };
                for (const auto& [typed, expected] : names)
                {
                    const auto saved = safePresets.savePreset(PresetBlend::toPreset(LookParams {}, typed));
                    require(saved == expected && PresetManager::legalName(typed) == expected,
                            juce::String("a look named \"") + typed + "\" is saved as \"" + expected + "\", not \"" + saved + "\"");
                    require(presetFolder.getChildFile(saved + ".xml").existsAsFile(), "a look's file is in the Presets folder");
                }
                require(safePresets.savePreset(PresetBlend::toPreset(LookParams {}, "///")).isEmpty()
                            && safePresets.savePreset(PresetBlend::toPreset(LookParams {}, " .. ")).isEmpty(),
                        "a name with nothing in it saves nothing");
                require(filesOutside() == 0, "no look name writes a file outside the Presets folder");
                // An imported look file says a name that is a path: it stays in the folder.
                const auto escaping = outside.getChildFile("escaping.xml");
                require(PresetManager::toXml(PresetBlend::toPreset(LookParams {}, "../../../escaped"))->writeTo(escaping),
                        "the escaping look file is written");
                const auto message = LookLibrary::importLookFiles({ escaping }, safePresets);
                require(presetFolder.getChildFile("escaped.xml").existsAsFile() && !outside.getChildFile("escaped.xml").exists(),
                        "an imported look named like a path is stored in the Presets folder: " + message);
                escaping.deleteFile();
            }
            // A look file whose name says it is somewhere else (a file from
            // someone else, copied into the folder): deleting the look
            // deletes that file, and nothing where its name points.
            const auto victim = outside.getChildFile("victim.xml");
            victim.replaceWithText("keep me");
            auto hostile = PresetManager::toXml(PresetBlend::toPreset(LookParams {}, "../../../victim"));
            require(hostile->writeTo(presetFolder.getChildFile("innocent.xml")), "the hostile look file is written");
            // Two files that say the same name (a copy made in the folder).
            auto twin = PresetManager::toXml(PresetBlend::toPreset(LookParams {}, "escape"));
            require(twin->writeTo(presetFolder.getChildFile("escape copy.xml")), "the copied look file is written");
            {
                PresetManager safePresets;
                require(safePresets.getPresetFile("victim") == presetFolder.getChildFile("innocent.xml"),
                        "a look is stored in the file it was read from, whatever name is inside it");
                require(safePresets.getPresetFile("escape copy") == presetFolder.getChildFile("escape copy.xml")
                            && safePresets.getPresetFile("escape") == presetFolder.getChildFile("escape.xml"),
                        "two files with one look name are two looks, the second named after its file");
                safePresets.deletePreset("victim");
                require(victim.loadFileAsString() == "keep me" && !presetFolder.getChildFile("innocent.xml").existsAsFile(),
                        "deleting a look deletes its own file only");
                safePresets.deletePreset("escape");
                require(!presetFolder.getChildFile("escape.xml").existsAsFile()
                            && presetFolder.getChildFile("escape copy.xml").existsAsFile(),
                        "deleting one of two looks with the same name leaves the other's file");
            }
            PresetManager::setLibraryDirectoryForTesting(scratch);
            outside.deleteRecursively();
        }

        // Lyric Video Maker's factory looks: Tuff and Night Signal, then the
        // files of FactoryLooks/LyricVideoMaker/ in name order.
        require(PresetManager::getFactoryPresetNames(false)
                    == juce::StringArray { "Tuff", "Night Signal", "CRT 1", "Driven Sound", "Falling Paper", "Future Caligraphy",
                                           "Ransom CRT", "Simple Impact", "TV City", "Watercolor 1", "Watercolor Garden" },
                "Lyric Video Maker's factory looks are Tuff, Night Signal and the nine from FactoryLooks/: "
                    + PresetManager::getFactoryPresetNames(false).joinIntoString(", "));
        // A look of the user's that became a factory look as it was (copied
        // into FactoryLooks/) is listed once, as the factory look; its file
        // stays. A copy that differs is still the user's, under a name of its own.
        {
            const auto ownLibrary = juce::File::createTempFile("lyricvst-own-looks");
            PresetManager::setLibraryDirectoryForTesting(ownLibrary);
            const auto folder = PresetManager::getPresetDirectory();
            folder.createDirectory();
            const auto factoryCopy = PresetManager().getPresetByName("CRT 1");
            require(factoryCopy.isFactory, "CRT 1 is a factory look");
            require(PresetManager::toXml(factoryCopy)->writeTo(folder.getChildFile("CRT 1.xml")), "the user's copy is written");
            auto changed = PresetManager().getPresetByName("TV City");
            changed.look.glow += 0.25f;
            require(PresetManager::toXml(changed)->writeTo(folder.getChildFile("TV City.xml")), "the user's changed copy is written");
            PresetManager own;
            int crtLooks = 0;
            for (const auto& preset : own.getPresets()) crtLooks += preset.name.startsWith("CRT 1") ? 1 : 0;
            require(crtLooks == 1 && own.getPresetByName("CRT 1").isFactory && folder.getChildFile("CRT 1.xml").existsAsFile(),
                    "the user's identical copy of a factory look is not listed twice, and its file stays");
            require(own.getPresetByName("TV City (2)").look.glow == changed.look.glow && !own.getPresetByName("TV City (2)").isFactory,
                    "a changed copy of a factory look stays the user's, under a name of its own");
            PresetManager::setLibraryDirectoryForTesting(scratch);
            ownLibrary.deleteRecursively();
        }

        scratch.deleteRecursively();
        otherLibrary.deleteRecursively();
        std::cout << "Look library: factory looks, look files, preset banks, the newcomer demo and tour passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        scratch.deleteRecursively();
        otherLibrary.deleteRecursively();
        std::cerr << error.what() << '\n';
        return 1;
    }
}
