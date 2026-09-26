#include "../Source/PluginEditor.h"

#include <iostream>

namespace
{
constexpr int defaultWidth = 1280;
constexpr int defaultHeight = 820;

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
    const juce::StringArray designPages { "Typography", "Audio response", "Motion",
                                          "CRT texture", "Scene & light", "Colour grade", "Prism & echo", "Atmosphere", "Watercolor", "Background / Foreground", "Cut-Paper Stage", "Style mix" };
    // Scenario -> inspector page ID (see PropertyInspector::showPage).
    const juce::StringArray pageScenarios { "design", "react", "motion", "crt", "scene", "grade", "prism", "atmosphere", "ink", "palette", "paper",
                                            "mix", "repetition", "melisma", "beat", "decode", "ransom", "living", "audioviz" };
    const int designPage = scenario == "creative" ? 99 : pageScenarios.indexOf(scenario);

    if (!output.getParentDirectory().createDirectory())
    {
        std::cerr << "Could not create output directory: "
                  << output.getParentDirectory().getFullPathName() << "\n";
        return 1;
    }

    LyricVSTAudioProcessor processor;
    processor.prepareToPlay(48000.0, 512);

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

    if (scenario.startsWith("blend"))
    {
        PresetBlendBank bank;
        const auto factory = PresetManager::getBuiltInPresets();
        const juce::StringArray names { "Soft Minimal", "Neon Pulse", "Watercolor" };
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

    // "tour", "tour-3", ...: start the newcomer demo from the empty-project
    // welcome and advance the tour that many steps.
    if (scenario.startsWith("tour"))
    {
        const std::function<juce::Button*(juce::Component&, const juce::String&)> findButton =
            [&](juce::Component& root, const juce::String& text) -> juce::Button*
        {
            if (auto* button = dynamic_cast<juce::TextButton*>(&root); button != nullptr && button->getButtonText() == text && button->isVisible())
                return button;
            for (auto* child : root.getChildren())
                if (auto* found = findButton(*child, text)) return found;
            return nullptr;
        };
        if (auto* demo = findButton(editor, "Try the demo")) demo->onClick();
        const int steps = scenario.fromFirstOccurrenceOf("-", false, false).getIntValue();
        for (int i = 0; i < steps; ++i)
            if (auto* next = findButton(editor, "Next")) next->onClick();
        editor.timerCallback();
    }

    const juce::StringArray styleScenarios { "minimal", "afterhours", "neon", "silver", "golden", "ink", "paper", "palette" };
    const juce::StringArray styleNames { "Soft Minimal", "Afterhours", "Neon Pulse", "Silver Screen", "Golden Hour", "Watercolor", "Cut-Paper Stage", "Cut-Paper Stage" };
    const int style = styleScenarios.indexOf(scenario);
    if (style >= 0)
    {
        for (auto* child : editor.getChildren())
            if (auto* combo = dynamic_cast<juce::ComboBox*>(child))
                for (int index = 0; index < combo->getNumItems(); ++index)
                    if (combo->getItemText(index) == styleNames[style])
                        combo->setSelectedItemIndex(index, juce::sendNotificationSync);
        editor.timerCallback();
    }

    if (scenario.startsWith("export") || scenario == "focus" || scenario == "presets"
        || scenario == "save" || scenario == "timing-armed" || designPage >= 0)
    {
        const auto target = scenario.startsWith("export") ? "Export video"
                          : scenario == "focus" ? "Focus"
                          : scenario == "timing-armed" ? "Start timing"
                          : designPage >= 0 ? "Design"
                          : scenario == "save" ? "Save as" : "Library";
        const auto children = editor.getChildren();
        for (auto* child : children)
            if (auto* button = dynamic_cast<juce::TextButton*>(child))
                if (button->getButtonText() == target && button->onClick)
                {
                    if (scenario == "timing-armed")
                        button->setToggleState(true, juce::dontSendNotification);
                    button->onClick();
                    break;
                }
    }
    if (designPage >= 0)
    {
        for (auto* child : editor.getChildren())
            if (auto* viewport = dynamic_cast<juce::Viewport*>(child))
                if (auto* inspector = dynamic_cast<PropertyInspector*>(viewport->getViewedComponent()))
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
