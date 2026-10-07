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
        require(bank->slots.size() == 3 && bank->slots[0].name == "Tuff" && bank->slots[1].name == "Minimalist CRT"
                    && bank->slots[2].name == "Night Signal" && !message.contains("missing"),
                "the newcomer demo loads Tuff, Minimalist CRT and Night Signal");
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

        // Save and load in another instance.
        require(templates.saveTemplate(processor, "My set"), "saving a template");
        LyricVSTAudioProcessor other;
        templates.loadTemplate(other, "My set");
        auto expected = *processor.getBlendBank();
        expected.slots[(size_t)expected.activeSlot].look = processor.getRawLook();
        expected.slots[(size_t)expected.activeSlot].look.customFont.reset();
        require(sameLooks(*other.getBlendBank(), expected), "a saved template restores every snapshot");

        // A user-preset reference follows the preset; a missing one is flagged.
        VisualPreset mine = presets.getPresetByName("Soft Minimal");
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

        // The welcome panel's demo button loads the demo, adds demo lines to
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
                    return b != nullptr && b->isVisible() && b->getButtonText() == text;
                }));
            };
            auto* demo = button("Newcomer Demo");
            require(demo != nullptr, "the empty-project welcome offers the demo");
            require(button("Quick start") == nullptr && button("Take the tour") == nullptr,
                    "the quick start and the tour are only part of the Newcomer Demo");
            demo->onClick();
            auto* tour = dynamic_cast<NewcomerTour*>(find(editor, [](juce::Component& c) { return dynamic_cast<NewcomerTour*>(&c) != nullptr; }));
            require(tour != nullptr && tour->getNumSteps() == 11 && tour->getStepIndex() == 0, "the demo starts the tour");
            require(fresh.getLyricManager().getNumEvents() == (int)TemplateManager::newcomerDemoLyrics().size()
                        && fresh.getBlendBank()->slots[1].name == "Minimalist CRT",
                    "the demo loads its looks and fills an empty script");
            for (int i = 1; i < tour->getNumSteps(); ++i)
                button("Next")->onClick();
            require(tour->getStepIndex() == 10 && button("Open the quick start") != nullptr
                        && button("Skip to quick start") == nullptr,
                    "the tour ends by handing over to the quick start");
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
