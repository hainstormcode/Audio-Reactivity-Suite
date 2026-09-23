#include "../Source/PluginEditor.h"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
template <typename ComponentType, typename Predicate>
ComponentType* findComponent(juce::Component& root, Predicate matches)
{
    if (auto* component = dynamic_cast<ComponentType*>(&root))
        if (matches(*component))
            return component;

    for (auto* child : root.getChildren())
        if (auto* result = findComponent<ComponentType>(*child, matches))
            return result;

    return nullptr;
}

void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void requireCleanUiText(const juce::String& text, const char* field)
{
    // These are the characteristic bytes-as-Unicode artifacts from passing
    // UTF-8 literals to JUCE's ASCII String constructor. User-entered content
    // is deliberately not fed to this assertion.
    for (const auto marker : { 0x00c2, 0x00c3, 0x00e2, 0xfffd })
        if (text.containsChar((juce::juce_wchar)marker))
            throw std::runtime_error(std::string("Mojibake in ") + field + ": "
                                     + text.toStdString());

    if (text.contains("LyricVSTv2"))
        throw std::runtime_error(std::string("Old display branding in ") + field + ": "
                                 + text.toStdString());
}

void checkComponentUiText(juce::Component& component)
{
    requireCleanUiText(component.getTitle(), "component title");

    auto* textEditor = dynamic_cast<juce::TextEditor*>(&component);
    const bool isDestination = textEditor != nullptr
                               && textEditor->getTitle() == "Video destination";
    if (!isDestination)
        if (auto* tooltip = dynamic_cast<juce::TooltipClient*>(&component))
            requireCleanUiText(tooltip->getTooltip(), "tooltip");

    if (auto* combo = dynamic_cast<juce::ComboBox*>(&component))
    {
        // Preset names are user data, including the ComboBox's child Label.
        if (combo->getTextWhenNothingSelected() == "Custom look")
            return;

        for (int index = 0; index < combo->getNumItems(); ++index)
            requireCleanUiText(combo->getItemText(index), "dropdown choice");
    }

    if (auto* label = dynamic_cast<juce::Label*>(&component))
        requireCleanUiText(label->getText(), "label");
    if (auto* button = dynamic_cast<juce::Button*>(&component))
        requireCleanUiText(button->getButtonText(), "button caption");

    // Never inspect TextEditor content or accessibility descriptions: they
    // can legitimately contain arbitrary lyric text, preset names, or paths.
    if (textEditor == nullptr)
        for (auto* child : component.getChildren())
            checkComponentUiText(*child);
}

bool haveIdenticalPixels(const juce::Image& first, const juce::Image& second)
{
    if (first.getBounds() != second.getBounds())
        return false;

    for (int y = 0; y < first.getHeight(); ++y)
        for (int x = 0; x < first.getWidth(); ++x)
            if (first.getPixelAt(x, y) != second.getPixelAt(x, y))
                return false;

    return true;
}

void checkStaticExportProgress()
{
    LyricLookAndFeel lookAndFeel;
    double progress = 0.25;
    ExportProgressBar bar(progress);
    bar.setLookAndFeel(&lookAndFeel);
    bar.setSize(240, 12);
    bar.setColour(juce::ProgressBar::backgroundColourId, juce::Colours::black);
    bar.setColour(juce::ProgressBar::foregroundColourId, juce::Colours::white);
    bar.setVisible(true);

    const auto render = [&bar]
    {
        return bar.createComponentSnapshot(bar.getLocalBounds());
    };

    const auto first = render();
    require(first.getPixelAt(30, 6) == juce::Colours::white
                && first.getPixelAt(120, 6) == juce::Colours::black,
            "Export progress did not paint the reported value immediately");

    // Deliberately withhold the message loop, as an offline DAW bounce can.
    // A later repaint must not advance a sweep or depend on interpolation.
    juce::Thread::sleep(170);
    require(haveIdenticalPixels(first, render()),
            "Export progress changed with elapsed time but no new progress");

    progress = 0.75;
    const auto updated = render();
    require(updated.getPixelAt(120, 6) == juce::Colours::white
                && updated.getPixelAt(210, 6) == juce::Colours::black,
            "Export progress waited for a timer instead of painting the new value");
    require(!haveIdenticalPixels(first, updated),
            "Changing export progress did not change its fill");

    progress = -1.0;
    const auto unknownDuration = render();
    juce::Thread::sleep(170);
    require(haveIdenticalPixels(unknownDuration, render()),
            "Unknown-duration export progress still has a time-driven animation");

    progress = 1.0;
    require(render().getPixelAt(230, 6) == juce::Colours::white,
            "Completed export progress did not fill the bar immediately");
    bar.setLookAndFeel(nullptr);
    std::cout << "Passed: static export progress and timer-independent updates\n";
}

class EditorInteractionChecks final : private juce::Timer
{
public:
    void start()
    {
        startTimer(10000);
        schedule([this] { checkRestoredFontValues(); });
    }

    int getExitCode() const { return exitCode; }

private:
    LyricVSTAudioProcessor processor;
    std::unique_ptr<LyricVSTAudioProcessorEditor> editor;
    juce::ComboBox* fontCombo = nullptr;
    std::function<void()> fontUserChange;
    int restorationNotifications = 0;
    int exitCode = 1;

    void schedule(std::function<void()> step)
    {
        juce::MessageManager::callAsync([this, step = std::move(step)]
        {
            try
            {
                step();
            }
            catch (const std::exception& error)
            {
                std::cerr << "Editor interaction check failed: " << error.what() << "\n";
                finish(1);
            }
        });
    }

    void finish(int result)
    {
        exitCode = result;
        stopTimer();
        juce::MessageManager::getInstance()->stopDispatchLoop();
    }

    void timerCallback() override
    {
        std::cerr << "Editor interaction checks timed out\n";
        finish(1);
    }

    void createEditor()
    {
        editor = std::make_unique<LyricVSTAudioProcessorEditor>(processor);
        editor->setSize(1280, 820);
        editor->setVisible(true);
    }

    void checkRestoredFontValues()
    {
        checkStaticExportProgress();
        processor.prepareToPlay(48000.0, 512);
        auto* previewQuality = processor.getAPVTS().getParameter("render_scale");
        require(previewQuality != nullptr, "Preview quality parameter was not found");
        previewQuality->setValueNotifyingHost(previewQuality->convertTo0to1(0.75f));
        createEditor();

        auto* qualitySlider = findComponent<juce::Slider>(*editor, [](auto& slider)
        {
            return slider.getTooltip().startsWith("Preview quality:");
        });
        require(qualitySlider != nullptr && std::abs(qualitySlider->getValue() - 0.75) < 0.001,
                "Opening the editor did not display saved preview quality");
        require(std::abs(processor.getAPVTS().getRawParameterValue("render_scale")->load()
                         - 0.75f) < 0.001f,
                "Opening the editor overwrote saved preview quality");

        checkComponentUiText(*editor);
        checkExportView();

        fontCombo = findComponent<juce::ComboBox>(*editor, [](auto& combo)
        {
            return combo.getNumItems() == 8 && combo.getItemText(0) == "Default Sans";
        });
        require(fontCombo != nullptr, "Typeface dropdown was not found");

        // Observe notifications without launching an actual file chooser if this
        // regression returns. Parameter-originated changes must remain silent.
        fontUserChange = fontCombo->onChange;
        fontCombo->onChange = [this] { ++restorationNotifications; };

        auto* parameter = processor.getAPVTS().getParameter("font_choice");
        require(parameter != nullptr, "Published font parameter was not found");
        require(parameter->getNormalisableRange().start == 0.0f
                    && parameter->getNormalisableRange().end == 7.0f,
                "Published font range changed; existing normalized automation would shift");

        for (int rawValue = 0; rawValue <= 7; ++rawValue)
        {
            parameter->setValueNotifyingHost((float)rawValue / 7.0f);
            const int expectedItem = rawValue < 6 ? rawValue + 1 : 7;
            require(fontCombo->getSelectedId() == expectedItem,
                    "Host font value maps to the wrong visible typeface");
            require(juce::roundToInt(processor.getAPVTS().getRawParameterValue("font_choice")->load())
                        == rawValue,
                    "Displaying a font changed the host parameter");
        }

        auto* inspector = findComponent<PropertyInspector>(*editor, [](auto&) { return true; });
        require(inspector != nullptr, "Property inspector was not found");
        inspector->detachFromParameters();
        inspector->attachToParameters(processor.getAPVTS());
        require(fontCombo->getSelectedId() == 7,
                "Reattaching the editor did not restore legacy custom font 7");

        // Let any accidentally queued ComboBox notifications arrive before checking.
        schedule([this] { checkFontSelectionAndPaste(); });
    }

    void checkExportView()
    {
        auto* exportButton = findComponent<juce::TextButton>(*editor, [](auto& button)
        {
            return button.getButtonText() == "Export video";
        });
        require(exportButton != nullptr && (bool)exportButton->onClick,
                "Export view button was not found");
        exportButton->onClick();

        auto* panel = findComponent<ExportPanel>(*editor, [](auto&) { return true; });
        require(panel != nullptr && panel->isVisible(), "Export view did not open");
        checkComponentUiText(*panel);

        auto* resolution = findComponent<juce::ComboBox>(*panel, [](auto& combo)
        {
            return combo.getTitle() == "Video resolution";
        });
        require(resolution != nullptr && resolution->getNumItems() == 5,
                "Export resolution choices were not found");
        resolution->setSelectedId(5, juce::sendNotificationSync);
        auto* customWidth = findComponent<juce::TextEditor>(*panel, [](auto& field)
        {
            return field.getTitle() == "Custom video width in pixels";
        });
        require(customWidth != nullptr && customWidth->isVisible(),
                "Custom resolution controls did not open");
        checkComponentUiText(*panel);
        resolution->setSelectedId(2, juce::sendNotificationSync);

        auto* destination = findComponent<juce::TextEditor>(*panel, [](auto& field)
        {
            return field.getTitle() == "Video destination";
        });
        require(destination != nullptr, "Video destination field was not found");
        // Check only the generated basename; the user's directory is not UI copy.
        const auto filename = juce::File(destination->getText()).getFileName();
        require(filename.startsWith("LyricVST_"), "Generated video uses old display branding");
        requireCleanUiText(filename, "generated video filename");

        auto* backButton = findComponent<juce::TextButton>(*panel, [](auto& button)
        {
            return button.getButtonText() == "Back to editor";
        });
        require(backButton != nullptr && (bool)backButton->onClick,
                "Export view back button was not found");
        backButton->onClick();
        require(!panel->isVisible(), "Export view did not close");
        std::cout << "Passed: clean UI text, export controls, and display branding\n";
    }

    void checkFontSelectionAndPaste()
    {
        require(restorationNotifications == 0,
                "Font restoration invoked a user-change callback and could open a chooser");
        fontCombo->onChange = fontUserChange;

        auto* parameter = processor.getAPVTS().getParameter("font_choice");
        for (int rawValue = 0; rawValue < 6; ++rawValue)
        {
            fontCombo->setSelectedId(rawValue + 1, juce::sendNotificationSync);
            require(juce::roundToInt(processor.getAPVTS().getRawParameterValue("font_choice")->load())
                        == rawValue,
                    "Selecting a built-in typeface wrote the wrong raw font value");
            require(std::abs(parameter->getValue() - (float)rawValue / 7.0f) < 0.0001f,
                    "Selecting a built-in typeface changed its published automation mapping");
        }
        std::cout << "Passed: legacy font mapping, silent restoration, and built-in selection\n";

        auto* addRow = findComponent<juce::TextEditor>(*editor, [](auto& textEditor)
        {
            return textEditor.getTitle() == "New lyric lines";
        });
        require(addRow != nullptr, "New-lyric field was not found");
        // Exercise TextEditor's actual paste insertion and asynchronous change callback.
        addRow->insertTextAtCaret("First lyric\r\nSecond lyric\n\nThird lyric");
        schedule([this] { checkPasteAndSelection(); });
    }

    void checkPasteAndSelection()
    {
        const auto& events = processor.getLyricManager().getEvents();
        require(events.size() == 3, "Multiline paste did not create three distinct lyric events");
        require(events[0].text == "First lyric" && events[1].text == "Second lyric"
                    && events[2].text == "Third lyric",
                "Multiline paste changed the lyric order or retained blank lines");

        auto* lyricEditor = findComponent<LyricLineEditorComponent>(*editor,
                                                                   [](auto&) { return true; });
        auto* timeline = findComponent<TimelineComponent>(*editor, [](auto&) { return true; });
        require(lyricEditor != nullptr && timeline != nullptr,
                "Lyric editor or timeline was not found");
        require(lyricEditor->getNumEventRows() == 3, "Pasted lyrics did not appear as editable rows");

        for (int index = 0; index < 3; ++index)
        {
            lyricEditor->selectRow(index, false);
            require(timeline->getSelectedEventIndex() == index,
                    "Selecting a lyric row did not select the corresponding timeline event");
        }
        lyricEditor->selectRow(3, false);
        require(timeline->getSelectedEventIndex() == -1,
                "Selecting the add-lyric row retained a stale timeline selection");
        std::cout << "Passed: multiline paste and lyric-to-timeline selection\n";

        processor.getLyricManager().updateTiming(2, 55.0);
        timeline->fitToEvents();
        const double fitEnd = timeline->getTimeAtX(timeline->getWidth());
        editor->setSize(760, 620);
        require(std::abs(timeline->getTimeAtX(timeline->getWidth()) - fitEnd) < 0.01,
                "Resizing a fitted timeline hid the end of the project");
        timeline->zoomBy(1.25);
        const int zoomedPosition = timeline->getXAtTime(1.0);
        editor->setSize(1280, 820);
        require(timeline->getXAtTime(1.0) == zoomedPosition,
                "Resizing the editor replaced manual timeline zoom");
        std::cout << "Passed: restored preview quality and responsive timeline fit\n";

        closeEditorWithOverlay("Library", false);
        createEditor();
        closeEditorWithOverlay("Save as", true);
        // The Save overlay dismissal queues work. Drain it after its editor has gone.
        schedule([this]
        {
            std::cout << "Passed: editor shutdown with open and dismissing preset overlays\n";
            finish(0);
        });
    }

    void closeEditorWithOverlay(const juce::String& buttonText, bool queueDismissal)
    {
        auto* button = findComponent<juce::TextButton>(*editor, [&buttonText](auto& candidate)
        {
            return candidate.getButtonText() == buttonText;
        });
        require(button != nullptr && (bool)button->onClick, "Preset overlay button was not found");
        const int previousChildren = editor->getNumChildComponents();
        button->onClick();
        require(editor->getNumChildComponents() == previousChildren + 1,
                "Preset overlay did not open inside the editor");

        auto* presetList = findComponent<juce::ListBox>(*editor, [](auto&) { return true; });
        require(presetList != nullptr,
                "Opened overlay does not contain the preset library");
        // The always-on-top resize corner can remain last in child order.
        juce::Component::SafePointer<juce::Component> overlay(presetList->getParentComponent());
        require(overlay != nullptr && overlay->getParentComponent() == editor.get(),
                "Preset library is not owned by an editor overlay");
        checkComponentUiText(*overlay);
        if (queueDismissal)
            require(overlay->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)),
                    "Preset overlay did not handle Escape");

        editor.reset();
        require(overlay == nullptr, "Preset overlay survived its editor's destruction");
    }
};
}

class EditorChecksApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "LyricVST UI checks"; }
    const juce::String getApplicationVersion() override { return "1.0"; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String&) override
    {
        checks = std::make_unique<EditorInteractionChecks>();
        checks->start();
    }

    void shutdown() override
    {
        setApplicationReturnValue(checks != nullptr ? checks->getExitCode() : 1);
        checks.reset();
    }

private:
    std::unique_ptr<EditorInteractionChecks> checks;
};

// The native macOS application must exist before pumping its message loop;
// ScopedJuceInitialiser_GUI alone only initialises JUCE's shared GUI resources.
START_JUCE_APPLICATION(EditorChecksApplication)
