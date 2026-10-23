#include "../Source/PluginEditor.h"
#include <iostream>
#include <stdexcept>

// Templates, preset references, preset banks and the newcomer demo. Runs
// against a scratch library folder, never the user's real one.
namespace
{
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
void require(bool ok, const juce::String& message) { if (!ok) throw std::runtime_error(message.toStdString()); }

bool sameLooks(const PresetBlendBank& a, const PresetBlendBank& b)
{
    if (a.slots.size() != b.slots.size()) return false;
    for (size_t i = 0; i < a.slots.size(); ++i)
        if (!PresetBlend::toState(a).getChild((int)i).isEquivalentTo(PresetBlend::toState(b).getChild((int)i)))
            return false;
    return true;
}
}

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
        TemplateManager templates(presets);

        // The newcomer demo: three factory looks, referenced rather than stored.
        const auto demo = TemplateManager::newcomerDemo();
        for (const auto& slot : demo.getChildWithName("PresetBlend"))
            require(slot.hasProperty("preset") && !slot.hasProperty("glow"), "demo snapshots should be preset references");
        LyricVSTAudioProcessor processor;
        const auto message = templates.loadTemplate(processor, TemplateManager::newcomerDemoName);
        const auto bank = processor.getBlendBank();
        require(bank->slots.size() == 3 && bank->slots[0].name == "Tuff" && bank->slots[1].name == "CRT 1"
                    && bank->slots[2].name == "Night Signal" && !message.contains("missing"),
                "the newcomer demo loads Tuff, CRT 1 and Night Signal");
        require(bank->slots[0].look.textSize == presets.getPresetByName("Tuff").look.textSize
                    && processor.getRawLook().textSize == presets.getPresetByName("Tuff").look.textSize,
                "the entered demo snapshot is loaded into the edited look");

        // Unmodified snapshots are stored as references; edited ones in full.
        auto captured = templates.capture(processor, "Check");
        require(captured.getChildWithName("PresetBlend").getChild(1).hasProperty("preset"), "unmodified snapshots are references");
        processor.enterBlendSlot(1);
        processor.getAPVTS().getParameter("glow")->setValueNotifyingHost(0.77f);
        captured = templates.capture(processor, "Check");
        const auto edited = captured.getChildWithName("PresetBlend").getChild(1);
        require(!edited.hasProperty("preset") && edited.hasProperty("glow"), "an edited snapshot is stored in full");
        require(captured.getChildWithName("PresetBlend").getChild(0).hasProperty("preset"), "other snapshots stay references");

        // A template's Blend that is not a number (a template from someone
        // else) is 0, not NaN.
        {
            auto broken = templates.capture(processor, "Broken");
            broken.setProperty("blend", "nan", nullptr);
            LyricVSTAudioProcessor fresh;
            templates.applyTemplate(fresh, broken);
            const float blend = fresh.getAPVTS().getParameter("preset_blend")->getValue();
            require(blend == 0.0f, "a template's Blend that is not a number loads as 0 (" + juce::String(blend) + ")");
        }

        // Save and load in another instance.
        require(templates.saveTemplate(processor, "My set"), "saving a template");
        LyricVSTAudioProcessor other;
        templates.loadTemplate(other, "My set");
        auto expected = *processor.getBlendBank();
        expected.slots[(size_t)expected.activeSlot].look = processor.getRawLook();
        expected.slots[(size_t)expected.activeSlot].look.customFont.reset();
        require(sameLooks(*other.getBlendBank(), expected), "a saved template restores every snapshot");

        // A user-preset reference follows the preset; a missing one is flagged.
        VisualPreset mine = presets.getPresetByName("Simple Impact");
        mine.name = "Mine"; mine.isFactory = false; mine.look.glow = 0.42f;
        presets.savePreset(mine);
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
            // A file with the factory look's name, put in the user's folder.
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
        PresetBlendBank referenceBank;
        referenceBank.slots.resize(2);
        referenceBank.slots[0].look = PresetBlend::fromPreset(mine, 0);
        referenceBank.slots[0].name = "Mine";
        referenceBank.slots[1].look = processor.getDefaultLook();
        for (auto& slot : referenceBank.slots) slot.pendingDefault = false;
        LyricVSTAudioProcessor third;
        third.applyTemplateBank(referenceBank, 0.0f);
        auto withReference = templates.capture(third, "Linked");
        require(withReference.getChildWithName("PresetBlend").getChild(0).getProperty("preset").toString() == "Mine",
                "a snapshot matching a user preset references it");
        require(templates.saveTemplate(third, "Linked"), "saving the linked template");

        // Preset bank: export, then import into an empty library.
        const auto bankFile = scratch.getChildFile("shared.lyricbank");
        require(templates.exportBank(bankFile), "exporting a preset bank");
        {
            juce::FileInputStream in(bankFile);
            char magic[12] {};
            in.read(magic, 12);
            require(std::memcmp(magic, "LYRICVSTBANK", 12) == 0, "preset banks carry the Lyric Video Maker header");
        }
        PresetManager::setLibraryDirectoryForTesting(otherLibrary);
        PresetManager freshPresets;
        TemplateManager freshTemplates(freshPresets);
        // A clashing preset with different values forces a rename.
        VisualPreset clash = mine; clash.look.glow = 0.1f;
        freshPresets.savePreset(clash);
        const auto summary = freshTemplates.importBank(bankFile);
        require(summary.contains("Imported 1 preset") && summary.contains("2 templates") && summary.contains("renamed"),
                "importing adds presets and templates and reports renames");
        bool hasRenamed = false;
        for (const auto& preset : freshPresets.getPresets()) hasRenamed = hasRenamed || preset.name == "Mine (2)";
        require(hasRenamed, "a clashing preset is imported under a new name");
        const auto linked = freshTemplates.findTemplate("Linked");
        require(linked.getChildWithName("PresetBlend").getChild(0).getProperty("preset").toString() == "Mine (2)",
                "imported templates follow renamed presets");
        LyricVSTAudioProcessor fourth;
        const auto loaded = freshTemplates.loadTemplate(fourth, "Linked");
        require(!loaded.contains("missing") && std::abs(fourth.getBlendBank()->slots[0].look.glow - 0.42f) < 1e-6f,
                "an imported template resolves its presets");
        require(freshTemplates.importBank(scratch.getChildFile("missing.lyricbank")).contains("Could not"),
                "a missing bank file is reported");

        // A bank carries both products' libraries, and an import puts each
        // product's looks and templates into that product's library.
        {
            const auto audioLabLibrary = PresetManager::getLibraryDirectory(true);
            require(audioLabLibrary != PresetManager::getLibraryDirectory() && otherLibrary.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory))
                        && audioLabLibrary.isAChildOf(otherLibrary), "tests keep both libraries in the scratch folder");
            // What Audio Playground saves: no type controls.
            juce::XmlElement scope("VisualPreset");
            scope.setAttribute("name", "Lab Scope");
            scope.setAttribute("sc_amount", 1.0);
            scope.setAttribute("glow", 0.3);
            audioLabLibrary.getChildFile("Presets").createDirectory();
            require(scope.writeTo(audioLabLibrary.getChildFile("Presets").getChildFile("Lab Scope.xml")), "an Audio Playground look");
            juce::XmlElement labSet("LyricVSTTemplate");
            labSet.setAttribute("name", "Lab set");
            auto* labBlend = labSet.createNewChildElement("PresetBlend");
            labBlend->setAttribute("active", 0);
            auto* labSlot = labBlend->createNewChildElement("Slot");
            labSlot->setAttribute("name", "Lab Scope");
            labSlot->setAttribute("preset", "Lab Scope");
            labSlot->setAttribute("preset_factory", false);
            labSet.createNewChildElement("Session")->setAttribute("audio", "/Users/someone/song.wav");
            audioLabLibrary.getChildFile("Templates").createDirectory();
            require(labSet.writeTo(audioLabLibrary.getChildFile("Templates").getChildFile("Lab set.lyrictemplate")), "an Audio Playground template");

            const auto bothFile = scratch.getChildFile("both.lyricbank");
            require(freshTemplates.exportBank(bothFile), "exporting both products' libraries");
            const auto thirdLibrary = juce::File::createTempFile("lyricvst-library-3");
            PresetManager::setLibraryDirectoryForTesting(thirdLibrary);
            PresetManager thirdPresets;
            TemplateManager thirdTemplates(thirdPresets);
            const auto both = thirdTemplates.importBank(bothFile);
            require(both.contains("2 presets and 2 templates for Lyric Video Maker") && both.contains("1 preset and 1 template for Audio Playground"),
                    "the import says what went to each product: " + both);
            bool hasLabLook = false, hasMine = false;
            for (const auto& preset : thirdPresets.getPresets())
            {
                hasLabLook = hasLabLook || preset.name == "Lab Scope";
                hasMine = hasMine || preset.name == "Mine (2)";
            }
            require(hasMine && !hasLabLook, "Lyric Video Maker takes its own looks and none of Audio Playground's");
            const auto thirdLab = PresetManager::getLibraryDirectory(true);
            require(thirdLab.getChildFile("Presets").getChildFile("Lab Scope.xml").existsAsFile()
                        && !thirdLab.getChildFile("Presets").getChildFile("Mine.xml").existsAsFile()
                        && !thirdTemplates.findTemplate("Lab set").isValid(),
                    "Audio Playground's looks go to Audio Playground's library");
            const auto importedLabSet = thirdLab.getChildFile("Templates").getChildFile("Lab set.lyrictemplate").loadFileAsString();
            require(importedLabSet.contains("Lab Scope") && !importedLabSet.contains("someone"),
                    "Audio Playground's templates go there too, without the exporter's song");
            require(thirdTemplates.importBank(bothFile).startsWith("Imported 0 presets and 2 templates")
                        && thirdLab.getChildFile("Presets").getNumberOfChildFiles(juce::File::findFiles) == 1,
                    "looks already in either library are not imported again");

            // An older bank does not say which product it is from: its looks tell.
            juce::XmlElement older("LyricVSTBank");
            auto* olderPresets = older.createNewChildElement("Presets");
            auto* labLook = new juce::XmlElement(scope);
            labLook->setAttribute("name", "Older Lab Look");
            olderPresets->addChildElement(labLook);
            VisualPreset words = mine;
            words.name = "Older Words";
            olderPresets->addChildElement(PresetManager::toXml(words).release());
            auto* olderTemplates = older.createNewChildElement("Templates");
            auto* olderSet = new juce::XmlElement(labSet);
            olderSet->setAttribute("name", "Older lab set");
            olderSet->getChildByName("PresetBlend")->getFirstChildElement()->setAttribute("preset", "Older Lab Look");
            olderTemplates->addChildElement(olderSet);
            const auto olderFile = scratch.getChildFile("older.lyricbank");
            writeOlderBank(olderFile, older);
            const auto olderSummary = thirdTemplates.importBank(olderFile);
            require(olderSummary.contains("1 preset and 0 templates for Lyric Video Maker")
                        && olderSummary.contains("1 preset and 1 template for Audio Playground")
                        && thirdLab.getChildFile("Presets").getChildFile("Older Lab Look.xml").existsAsFile()
                        && thirdLab.getChildFile("Templates").getChildFile("Older lab set.lyrictemplate").existsAsFile()
                        && thirdLibrary.getChildFile("Presets").getChildFile("Older Words.xml").existsAsFile()
                        && !thirdLibrary.getChildFile("Presets").getChildFile("Older Lab Look.xml").existsAsFile(),
                    "an older bank's looks are sorted by product: " + olderSummary);
            thirdLibrary.deleteRecursively();
            PresetManager::setLibraryDirectoryForTesting(otherLibrary);
        }

        // Templates load as one undo step.
        const float before = fourth.getAPVTS().getParameter("content_revision")->getValue();
        freshTemplates.loadTemplate(fourth, TemplateManager::newcomerDemoName);
        require(fourth.getAPVTS().getParameter("content_revision")->getValue() != before, "loading a template is undoable");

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
            require(fresh.getLyricManager().getNumEvents() == (int)TemplateManager::newcomerDemoLyrics().size()
                        && fresh.getBlendBank()->slots[1].name == "CRT 1",
                    "the demo loads its looks and fills an empty script");
            for (int i = 1; i < tour->getNumSteps(); ++i)
                button("Next")->onClick();
            require(tour->getStepIndex() == 10 && button("Open the quick start") != nullptr
                        && button("Skip to quick start") == nullptr,
                    "the tour ends by handing over to the quick start");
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
                require(first.getLyricManager().getNumEvents() == (int)TemplateManager::newcomerDemoLyrics().size()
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
                    if (!file.isAChildOf(presetFolder) && !file.isAChildOf(safeLibrary.getChildFile("Templates"))) ++count;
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

            // A bank is shared: it says nothing about this computer's folders.
            PresetManager safePresets;
            TemplateManager safeTemplates(safePresets);
            const auto bankText = [](const juce::File& file)
            {
                juce::FileInputStream in(file);
                in.setPosition(16);
                juce::GZIPDecompressorInputStream decompressed(&in, false);
                return decompressed.readEntireStreamAsString();
            };
            const auto writeBank = [](const juce::File& file, const void* data, size_t size)
            {
                file.deleteFile();
                juce::FileOutputStream out(file);
                out.write("LYRICVSTBANK", 12);
                out.writeInt(2);
                juce::GZIPCompressorOutputStream compressed(out, 9);
                compressed.write(data, size);
                compressed.flush();
            };
            {
                LyricVSTAudioProcessor fontProject;
                fontProject.setCustomFontPath("/Users/somebody/Fonts/Private Font.ttf");
                require(safeTemplates.saveTemplate(fontProject, "With a font"), "the template with a font is saved");
            }
            const auto sharedBank = outside.getChildFile("shared.lyricbank");
            require(safeTemplates.exportBank(sharedBank), "the bank is exported");
            const auto shared = bankText(sharedBank);
            require(shared.contains("With a font") && !shared.contains("somebody") && !shared.contains("custom_font_path"),
                    "an exported bank carries no font path of this computer");
            // A bank made elsewhere (or by an older version) that names a font
            // file: the imported template opens no file of its choosing.
            const auto withPath = shared.replace("name=\"With a font\"",
                                                 "name=\"With a path\" custom_font_path=\"/etc/hosts\"");
            require(withPath != shared, "the test bank names a file");
            const auto pathBank = outside.getChildFile("path.lyricbank");
            writeBank(pathBank, withPath.toRawUTF8(), withPath.getNumBytesAsUTF8());
            require(safeTemplates.importBank(pathBank).startsWith("Imported"), "the bank with a path is imported");
            const auto imported = safeTemplates.findTemplate("With a path");
            require(imported.isValid() && !imported.hasProperty("custom_font_path"),
                    "an imported template names no font file");

            // A few kilobytes that unpack to more than any bank holds.
            const auto bombBank = outside.getChildFile("bomb.lyricbank");
            {
                const juce::MemoryBlock zeros((size_t)80 * 1024 * 1024, true);
                writeBank(bombBank, zeros.getData(), zeros.getSize());
            }
            require(bombBank.getSize() < 1024 * 1024, "the oversized bank is small on disk");
            require(safeTemplates.importBank(bombBank).contains("too large"), "an oversized bank is refused, not unpacked whole");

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
        std::cout << "Templates, preset references, preset banks, the newcomer demo and tour passed\n";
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
