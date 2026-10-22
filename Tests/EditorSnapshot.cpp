#include "../Source/PluginEditor.h"
#include "../Source/AppEngine.h"
#include "../Source/AppProject.h"

#include <iostream>

namespace
{
constexpr int defaultWidth = 1280;
constexpr int defaultHeight = 820;

juce::Button* findButton(juce::Component& root, const juce::String& text)
{
    if (auto* button = dynamic_cast<juce::TextButton*>(&root); button != nullptr && button->getButtonText() == text && button->isVisible())
        return button;
    for (auto* child : root.getChildren())
        if (auto* found = findButton(*child, text)) return found;
    return nullptr;
}

template <typename Type>
Type* findChild(juce::Component& root)
{
    if (auto* match = dynamic_cast<Type*>(&root)) return match;
    for (auto* child : root.getChildren())
        if (auto* found = findChild<Type>(*child)) return found;
    return nullptr;
}

int parseDimension(const char* value, int fallback)
{
    if (value == nullptr)
        return fallback;

    return juce::jmax(320, juce::String(value).getIntValue());
}
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    const auto output = argc > 1
        ? juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]))
        : juce::File("/private/tmp/LyricVSTEditor.png");
    const int width = parseDimension(argc > 2 ? argv[2] : nullptr, defaultWidth);
    const int height = parseDimension(argc > 3 ? argv[3] : nullptr, defaultHeight);
    const juce::String scenario = argc > 4 ? juce::String::fromUTF8(argv[4]) : "editor";
    // Scenario -> Design page, in LookPage order; "stack" (or "creative") is the look stack.
    const juce::StringArray pageScenarios { "quick", "design", "melisma", "decode", "ransom", "living", "palette",
                                            "ink", "paper", "audioviz", "meters", "loudness", "spectrum", "stereo", "light", "crt", "prism", "scene", "camera",
                                            "frame", "grade", "react", "beat", "repetition" };
    const int designPage = scenario == "creative" || scenario == "stack" ? DesignPanel::stackPageId - 1
                                                                         : pageScenarios.indexOf(scenario);

    if (!output.getParentDirectory().createDirectory())
    {
        std::cerr << "Could not create output directory: "
                  << output.getParentDirectory().getFullPathName() << "\n";
        return 1;
    }

    // SNAPSHOT_PROJECT=<saved project>: the app's editor on that project (its
    // script, looks, song and playhead). SNAPSHOT_SONG=<audio file>: the
    // app's editor on a new project with that song.
    const auto projectPath = juce::SystemStats::getEnvironmentVariable("SNAPSHOT_PROJECT", {});
    const auto songPath = juce::SystemStats::getEnvironmentVariable("SNAPSHOT_SONG", {});
    if (projectPath.isNotEmpty() || songPath.isNotEmpty()) AppMode::setStandalone(true);
    LyricVSTAudioProcessor processor;
    processor.prepareToPlay(48000.0, 512);
    std::unique_ptr<AppEngine> engine;
    if (projectPath.isEmpty() && songPath.isNotEmpty())
    {
        engine = std::make_unique<AppEngine>(processor);
        engine->loadAudioFile(juce::File::getCurrentWorkingDirectory().getChildFile(songPath));
        std::cout << (engine->hasAudio() ? "Loaded " : "Could not load ") << songPath << '\n';
    }
    if (projectPath.isNotEmpty())
    {
        engine = std::make_unique<AppEngine>(processor);
        juce::File missingAudio;
        const auto loaded = AppProject::load(juce::File::getCurrentWorkingDirectory().getChildFile(projectPath), processor,
                                             *engine, missingAudio);
        if (loaded.failed())
        {
            std::cerr << "Could not load the project: " << loaded.getErrorMessage() << '\n';
            return 5;
        }
        std::cout << "Loaded " << projectPath << ": " << processor.getLyricManager().getNumEvents() << " lines, "
                  << processor.getBlendBank()->slots.size() << " snapshots"
                  << (missingAudio != juce::File() ? ", song missing" : engine->hasAudio() ? ", with its song" : ", no song") << '\n';
    }

    auto& lyrics = processor.getLyricManager();
    if (scenario.startsWith("quality-"))
    {
        lyrics.addEvent(-1, "test");
        const float quality = scenario == "quality-low" ? 0.2f
                            : scenario == "quality-medium" ? 0.5f : 1.0f;
        auto* parameter = processor.getAPVTS().getParameter("render_scale");
        parameter->setValueNotifyingHost(parameter->convertTo0to1(quality));
    }
    else if (scenario != "empty" && !scenario.startsWith("tour"))
    {
        const juce::StringArray lines {
            "We turn the static", "into something golden", "Let the city disappear",
            "when the night comes alive", "All the light we carry", "finds a way back home",
            "We turn the static", "into something golden"
        };
        for (int i = 0; i < lines.size(); ++i)
        {
            lyrics.addEvent(i - 1, lines[i]);
            if (i < 6)
                lyrics.updateTiming(i, 1.25 + (double)i * 4.5);
        }
    }

    // A factory look by name (any case), or by one of these short names.
    const juce::StringArray styleScenarios { "minimal", "ink", "garden", "paper", "palette", "city", "ransom", "driven" };
    const juce::StringArray styleNames { "Simple Impact", "Watercolor 1", "Watercolor Garden", "Falling Paper", "Falling Paper",
                                         "TV City", "Ransom CRT", "Driven Sound" };
    juce::String styleName = styleNames[styleScenarios.indexOf(scenario)];
    for (const auto& name : PresetManager::getFactoryPresetNames(Edition::audioLab))
        if (name.equalsIgnoreCase(scenario)) styleName = name;
    if (styleName.isNotEmpty())
    {
        PresetManager presets;
        const auto preset = presets.getPresetByName(styleName);
        for (const auto& control : lookControls)
            if (auto* parameter = processor.getAPVTS().getParameter(control.id))
                parameter->setValueNotifyingHost(parameter->convertTo0to1(control.get(preset.look)));
    }

    if (scenario == "script-tools")
    {
        // Sections from the repeated lines, a marked word, a line too long to
        // read in its time, and timing armed.
        lyrics.setSections(suggestSections(lyrics.getEvents()));
        lyrics.setMarks(1, withWordMark({}, 2, 'e'));
        lyrics.updateEventText(3, "when the night comes alive and every window burns like a signal fire");
    }

    if (scenario.startsWith("blend"))
    {
        PresetBlendBank bank;
        const auto factory = PresetManager::getBuiltInPresets();
        const juce::StringArray names { "Simple Impact", "Driven Sound", "Watercolor 1" };
        for (size_t i = 0; i < bank.slots.size(); ++i)
            for (const auto& preset : factory)
                if (preset.name == names[(int)i])
                {
                    bank.slots[i].pendingDefault = false;
                    bank.slots[i].name = preset.name;
                    bank.slots[i].look = PresetBlend::fromPreset(preset, 0);
                }
        bank.slots[0].transition = PresetTransition::swipe;
        bank.slots[1].transition = PresetTransition::crt;
        if (scenario == "blend-warning") bank.slots.resize(6);
        if (scenario == "blend-entered") bank.activeSlot = 1;
        processor.setBlendBank(std::move(bank));
        processor.getAPVTS().getParameter("preset_blend")->setValueNotifyingHost(0.35f);
    }

    LyricVSTAudioProcessorEditor editor(processor);
    editor.setSize(width, height);
    editor.resized();
    editor.timerCallback();

    // "tour", "tour-3", ...: start the newcomer demo (Project > Newcomer
    // Demo) and advance the tour that many steps.
    if (scenario.startsWith("tour"))
    {
        editor.startNewcomerDemo();
        const int steps = scenario.fromFirstOccurrenceOf("-", false, false).getIntValue();
        for (int i = 0; i < steps; ++i)
            if (auto* next = findButton(editor, "Next")) next->onClick();
        editor.timerCallback();
    }

    if (scenario == "blend-compare" || scenario == "blend-transition")
        if (auto* bar = findChild<PresetBlendBar>(editor))
        {
            if (scenario == "blend-transition" && bar->onTransitionHover) bar->onTransitionHover(1);
            editor.timerCallback();
        }
    if (scenario.startsWith("vertical"))
    {
        processor.getAPVTS().state.setProperty("frame_format", 1, nullptr);
        processor.getAPVTS().state.setProperty("safe_areas", true, nullptr);
        editor.resized();
        if (scenario == "vertical-export")
            if (auto* button = findButton(editor, "Export video")) button->onClick();
        editor.timerCallback();
    }
    if (scenario == "picker" || scenario == "picker-mix")
        if (auto* inspector = findChild<DesignPanel>(editor); inspector != nullptr && inspector->onPickColour)
        {
            inspector->showPage(DesignPanel::pageId(scenario == "picker" ? LookPage::colour : LookPage::spectrum));
            inspector->onPickColour(colourSpecFor(*findControl(scenario == "picker" ? "text_hue" : "sp_hue")));
            editor.timerCallback();
        }
    if (scenario == "arrangement")
    {
        // Sections from repeats, a snapshot per section on the Blend lane, two drops.
        lyrics.setSections(suggestSections(lyrics.getEvents()));
        lyrics.setDrops({ { 10.2, 1 }, { 19.5, 0 } });
        if (auto* timeline = findChild<TimelineComponent>(editor); timeline != nullptr && timeline->onSnapshotPerSection)
            timeline->onSnapshotPerSection();
        editor.timerCallback();
    }
    if (scenario == "looks")
        if (auto* looks = findButton(editor, "Looks")) looks->onClick(); // The Looks library window.
    if (scenario.startsWith("export") || scenario == "focus"
        || scenario == "timing-armed" || scenario == "script-tools" || designPage >= 0)
    {
        const auto target = scenario.startsWith("export") ? "Export video"
                          : scenario == "focus" ? "Focus"
                          : scenario == "timing-armed" || scenario == "script-tools" ? "Start timing"
                          : "Design";
        const auto children = editor.getChildren();
        for (auto* child : children)
            if (auto* button = dynamic_cast<juce::TextButton*>(child))
                if (button->getButtonText() == target && button->onClick)
                {
                    if (scenario == "timing-armed" || scenario == "script-tools")
                        button->setToggleState(true, juce::dontSendNotification);
                    button->onClick();
                    break;
                }
    }
    if (designPage >= 0)
    {
        for (auto* child : editor.getChildren())
            if (auto* viewport = dynamic_cast<juce::Viewport*>(child))
                if (auto* inspector = dynamic_cast<DesignPanel*>(viewport->getViewedComponent()))
                    inspector->showPage(designPage + 1);
    }
    if (scenario == "export-custom")
    {
        for (auto* child : editor.getChildren())
            if (auto* panel = dynamic_cast<ExportPanel*>(child))
                for (auto* field : panel->getChildren())
                    if (auto* combo = dynamic_cast<juce::ComboBox*>(field))
                        if (combo->getNumItems() >= 5 && combo->getItemText(4) == "Custom")
                            combo->setSelectedId(5, juce::sendNotificationSync);
    }
    if (scenario == "export-armed")
    {
        for (auto* child : editor.getChildren())
            if (auto* panel = dynamic_cast<ExportPanel*>(child))
            {
                for (auto* control : panel->getChildren())
                    if (auto* button = dynamic_cast<juce::TextButton*>(control))
                        if (button->getButtonText() == "Arm export" && button->onClick)
                        {
                            button->onClick();
                            break;
                        }
                panel->setProcessor(&processor);
            }
        // No offline audio is supplied: this demonstrates the armed UI without
        // creating a video. Processor teardown safely disarms the waiting worker.
    }

    // The CRT preview renders on its own worker. The first paint requests a
    // frame; the second paint collects it after a short bounded wait.
    editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
    juce::Thread::sleep(500);
    editor.timerCallback();
    if (scenario == "hover")
        for (auto* child : editor.getChildren())
            if (auto* help = dynamic_cast<HoverHelp*>(child))
                help->setDefaultText("Choose which part of the look to edit. All sections affect the same preview.");
    const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);

    auto stream = output.createOutputStream();
    if (stream == nullptr)
    {
        std::cerr << "Could not open snapshot output: " << output.getFullPathName() << "\n";
        return 2;
    }

    if (!stream->setPosition(0) || stream->truncate().failed())
    {
        std::cerr << "Could not replace snapshot output: " << output.getFullPathName() << "\n";
        return 3;
    }

    juce::PNGImageFormat png;
    if (!png.writeImageToStream(image, *stream))
    {
        std::cerr << "Could not encode snapshot PNG\n";
        return 4;
    }

    stream->flush();
    std::cout << "Wrote " << image.getWidth() << "x" << image.getHeight()
              << " editor snapshot to " << output.getFullPathName() << "\n";
    return 0;
}
