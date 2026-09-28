#include "../Source/PluginEditor.h"
#include <iostream>
#include <stdexcept>

// Templates, preset references, preset banks and the newcomer demo. Runs
// against a scratch library folder, never the user's real one.
namespace
{
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }

bool sameLooks(const PresetBlendBank& a, const PresetBlendBank& b)
{
    if (a.slots.size() != b.slots.size()) return false;
    for (size_t i = 0; i < a.slots.size(); ++i)
        if (!PresetBlend::toState(a).getChild((int)i).isEquivalentTo(PresetBlend::toState(b).getChild((int)i)))
            return false;
    return true;
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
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
            require(std::memcmp(magic, "LYRICVSTBANK", 12) == 0, "preset banks carry the lyricVST header");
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
