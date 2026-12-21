#include "../Core/FontBrowser.h"
#include "../Core/FontLibrary.h"
#include "../Source/PluginEditor.h"
#include "../Core/LookRenderer.h"
#include "../Source/PresetBlendBar.h"
#include "../Source/NewcomerTour.h"
#include "../Source/QuickStart.h"
#include "../Core/StartupDefaults.h"

#include <array>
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

void require(bool condition, const juce::String& message)
{
    require(condition, message.toRawUTF8());
}

void requireCleanUiText(const juce::String& text, const char* field)
{
    require(!text.contains("Click the value to type; double-click the slider to reset."),
            "A hover hint still includes the redundant value/reset instructions");
    // These are the characteristic bytes-as-Unicode artifacts from passing
    // UTF-8 literals to JUCE's ASCII String constructor. User-entered content
    // is deliberately not fed to this assertion.
    for (const auto marker : { 0x00c2, 0x00c3, 0x00e2, 0xfffd })
        if (text.containsChar((juce::juce_wchar)marker))
            throw std::runtime_error(std::string("Mojibake in ") + field + ": "
                                     + text.toStdString());

    if (text.contains("LyricVST") || text.contains("LYRIC//VST"))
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

juce::MouseEvent mouseDownOn(juce::Component& target)
{
    const juce::Point<float> position(4.0f, 4.0f);
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), position,
             juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
             &target, &target, now, position, now, 1, false };
}

// The script's lines: Command-click toggles a line, Shift-click takes the
// range from the line clicked last, a plain click one line; Split words and
// Split line > In two act on exactly the selected lines.
void checkScriptMultiSelection()
{
    const juce::ModifierKeys command(juce::ModifierKeys::commandModifier), shift(juce::ModifierKeys::shiftModifier), none;
    LyricManager manager;
    manager.setLyrics({});
    for (const auto* line : { "one two", "three four", "five six", "seven eight" }) manager.addEvent(manager.getNumEvents() - 1, line);
    LyricLineEditorComponent script;
    script.setSize(420, 480);
    script.setLyricManager(&manager);
    const auto selected = [&] { return script.getSelectedRows(); };
    script.selectRow(0, false);
    require(selected() == std::vector<int> { 0 }, "a plain selection is one line");
    script.clickRow(2, command);
    require(selected() == std::vector<int> { 0, 2 } && script.getSelectedRow() == 2, "Command-click adds a line");
    script.clickRow(3, shift);
    require(selected() == std::vector<int> { 2, 3 }, "Shift-click selects from the line clicked last");
    script.clickRow(0, command);
    script.clickRow(2, command);
    require(selected() == std::vector<int> { 0, 3 }, "Command-click takes a selected line out");
    require(script.isRowSelected(0) && !script.isRowSelected(1) && !script.isRowSelected(2) && script.isRowSelected(3),
            "each selected line shows as selected");
    script.clickRow(1, none);
    require(selected() == std::vector<int> { 1 } && script.getSelectedRow() == 1, "a plain click selects just that line");
    script.clickRow(2, shift);
    require(selected() == std::vector<int> { 1, 2 }, "Shift-click from a plain click's line");
    script.rebuild();
    require(selected() == std::vector<int> { 1, 2 }, "the selection stays through a rebuild");

    // Split words: the two selected lines only.
    require(script.splitSelectedWords(), "Split words splits the selected lines");
    const auto& events = manager.getEvents();
    juce::StringArray texts;
    for (const auto& event : events) texts.add(event.text);
    require(texts == juce::StringArray { "one two", "three", "four", "five", "six", "seven eight" },
            "Split words leaves the lines not selected alone: " + texts.joinIntoString(" | "));
    require(selected() == std::vector<int> { 1, 2, 3, 4 }, "the words made are selected");

    // One line selected: just that line, never a question.
    script.selectRow(0, false);
    require(script.splitSelectedWords() && manager.getNumEvents() == 7 && events[0].text == "one" && events[1].text == "two"
                && events[6].text == "seven eight",
            "Split words with one line selected splits just that line (no question)");
    // Select all (the button): every line, then Split words splits them all.
    script.getSelectAllButton().onClick();
    require(selected().size() == 7, "Select all selects every line");
    require(script.splitSelectedWords() && manager.getNumEvents() == 8 && events[6].text == "seven" && events[7].text == "eight",
            "Split words after Select all: every line");

    // In two, evenly, on several lines.
    manager.setLyrics({});
    for (const auto* line : { "a b c d", "e f g h", "i j k l" }) manager.addEvent(manager.getNumEvents() - 1, line);
    script.rebuild();
    script.selectRow(0, false);
    script.clickRow(2, command);
    require(script.splitSelectedInTwo(), "Split line in two splits the selected lines");
    texts.clear();
    for (const auto& event : events) texts.add(event.text);
    require(texts == juce::StringArray { "a b", "c d", "e f g h", "i j", "k l" },
            "each selected line splits in two, the others stay: " + texts.joinIntoString(" | "));
    require(selected() == std::vector<int> { 0, 1, 3, 4 }, "the halves are selected");
    script.selectRow(2, false);
    require(script.splitSelectedInTwo() && manager.getNumEvents() == 6 && events[2].text == "e f" && events[3].text == "g h"
                && events[5].text == "k l",
            "Split line in two, one selected: that line only (no question)");
    manager.setLyrics({});
    for (const auto* line : { "a b c d", "e f g h", "i j", "k l" }) manager.addEvent(manager.getNumEvents() - 1, line);
    script.rebuild();
    script.selectRow(0, false);
    script.clickRow(1, command);
    script.clickRow(3, command);
    require(selected() == std::vector<int> { 0, 1, 3 }, "a fresh selection for the last check");
    require(script.splitSelectedInTwo(), "three lines in two");
    texts.clear();
    for (const auto& event : events) texts.add(event.text);
    require(texts == juce::StringArray { "a b", "c d", "e f", "g h", "i j", "k", "l" },
            "the halves: " + texts.joinIntoString(" | "));
    require(selected() == std::vector<int> { 0, 1, 2, 3, 5, 6 }, "the halves are selected");
    script.selectAllRows();
    require(selected().size() == 7, "Command-A selects every line");
    script.setLyricManager(nullptr);
    std::cout << "Passed: script multi-selection (Command, Shift, plain clicks) and split on the selected lines only\n";
}

void checkCommandBackspace()
{
   #if JUCE_MAC
    LyricTextEditor field;
    field.setSize(400, 40);
    const juce::KeyPress commandBackspace(juce::KeyPress::backspaceKey,
                                          juce::ModifierKeys::commandModifier, 0);

    field.setText("before the caret and after", false);
    field.setCaretPosition(16);
    require(field.keyPressed(commandBackspace), "Command-Backspace was not handled");
    require(field.getText() == " and after" && field.getCaretPosition() == 0,
            "Command-Backspace did not preserve the suffix after a middle caret");
    require(field.undo() && field.getText() == "before the caret and after",
            "Command-Backspace cannot be undone as an editing operation");

    field.setText("a whole lyric", false);
    field.moveCaretToEnd();
    field.keyPressed(commandBackspace);
    require(field.isEmpty(), "Command-Backspace did not clear text before an end caret");

    field.setText("keep selected suffix", false);
    field.setHighlightedRegion({ 5, 13 });
    field.keyPressed(commandBackspace);
    require(field.getText() == "keep  suffix",
            "Command-Backspace deleted text outside the highlighted selection");

    field.setText("unchanged", false);
    field.setCaretPosition(0);
    field.keyPressed(commandBackspace);
    require(field.getText() == "unchanged", "Command-Backspace at the beginning deleted the suffix");
    field.moveCaretToEnd();
    field.setReadOnly(true);
    field.keyPressed(commandBackspace);
    require(field.getText() == "unchanged", "Command-Backspace changed a read-only text field");
    std::cout << "Passed: Command-Backspace caret, selection, suffix, undo, and read-only behavior\n";
   #endif
}

class TestPlayHead final : public juce::AudioPlayHead
{
public:
    bool hasPosition = true;
    bool playing = false;

    juce::Optional<PositionInfo> getPosition() const override
    {
        if (!hasPosition)
            return {};
        PositionInfo position;
        position.setIsPlaying(playing);
        position.setTimeInSeconds(10.0);
        return position;
    }
};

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

void checkPublishedParameters(LyricVSTAudioProcessor& processor)
{
    require(processor.getName() == "Lyric Video Maker", "The host-facing plugin name is incorrect");
    for (const auto& entry : startupDefaults)
    {
        auto* parameter = processor.getAPVTS().getParameter(juce::String(entry.id.data()));
        require(parameter != nullptr, "A defaultIdea parameter is missing");
        require(std::abs(parameter->convertFrom0to1(parameter->getValue()) - entry.value) < 0.001f,
                "Fresh plugin state does not match defaultIdea");
        require(std::abs(parameter->convertFrom0to1(parameter->getDefaultValue()) - entry.value) < 0.001f,
                "Parameter reset value does not match defaultIdea");
    }
    require(processor.getLyricManager().getEvents().empty(), "Startup look added unwanted lyric content");
    // A look is only a fresh-instance default, never an override of saved work.
    LyricVSTAudioProcessor saved, restored;
    for (const auto& entry : startupDefaults)
        saved.getAPVTS().getParameter(juce::String(entry.id.data()))->setValueNotifyingHost(0.42f);
    juce::MemoryBlock state;
    saved.getStateInformation(state);
    restored.setStateInformation(state.getData(), (int)state.getSize());
    for (const auto& entry : startupDefaults)
    {
        const juce::String id(entry.id.data());
        require(std::abs(saved.getAPVTS().getRawParameterValue(id)->load()
                         - restored.getAPVTS().getRawParameterValue(id)->load()) < 0.001f,
                "Startup look overwrote a restored project parameter");
    }
    // Host parameters: Blend, then every look control in look stack order
    // (the typeface just before Size), then preview quality and the two
    // content revision channels.
    juce::StringArray expectedIDs { "preset_blend" };
    for (const auto& control : lookControls)
    {
        if (juce::String(control.id) == "text_size") expectedIDs.add("font_choice");
        expectedIDs.add(control.id);
    }
    expectedIDs.addArray({ "render_scale", "content_revision", "script_revision" });
    const auto& parameters = processor.getParameters();
    require(parameters.size() == expectedIDs.size(), "The processor publishes every look control once");
    for (int index = 0; index < juce::jmin(parameters.size(), expectedIDs.size()); ++index)
    {
        auto* parameter = dynamic_cast<juce::AudioProcessorParameterWithID*>(parameters[index]);
        require(parameter != nullptr && parameter->paramID == expectedIDs[index],
                "Published parameters are not in look stack order");
        require(parameter->getParameterIndex() == index
                    && processor.getAPVTS().getParameter(expectedIDs[index]) == parameter,
                "Host parameter indices and the parameter state disagree");
    }
    std::cout << "Passed: " << expectedIDs.size() << " parameters in look stack order\n";
}

void checkTimelineLanes()
{
    LyricManager manager;
    for (int i = 0; i < 4; ++i)
    {
        manager.addEvent(i - 1, "line " + juce::String(i + 1));
        manager.updateTiming(i, 2.0 + i * 3.0);
    }
    manager.setSections({ "Verse 1", "Verse 1", "Chorus", "Chorus" });
    LyricLookAndFeel lookAndFeel;
    TimelineComponent timeline(manager);
    timeline.setLookAndFeel(&lookAndFeel);
    timeline.setSize(900, 150);
    timeline.setSnapshots({ "Verse", "Chorus", "Bridge" });
    timeline.fitToEvents();
    const auto click = [&](juce::Point<int> position, juce::ModifierKeys mods)
    {
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent event { juce::Desktop::getInstance().getMainMouseSource(), position.toFloat(), mods,
            1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &timeline, &timeline, now, position.toFloat(), now, 1, false };
        timeline.mouseDown(event);
        timeline.mouseUp(event);
    };
    // In a DAW there is no Blend lane: Blend is the DAW's automation, so
    // clicking where the lane would be adds nothing.
    const int laneY = 150 - 14 - 12;
    click({ 300, laneY }, juce::ModifierKeys::leftButtonModifier);
    require(manager.getBlendLane().empty() && !manager.isFollowingBlendLane(), "A plugin in a DAW has no Blend lane");
    // The app has one.
    AppMode::setStandalone(true);
    click({ 300, laneY }, juce::ModifierKeys::leftButtonModifier);
    require(manager.getBlendLane().size() == 1, "Clicking the followed lane adds a Blend point");
    const float value = manager.getBlendLane().front().blend;
    require(value == 0.0f || value == 0.5f || value == 1.0f, "A new Blend point snaps to a snapshot");
    const double pointTime = manager.getBlendLane().front().time;
    require(std::abs(timeline.getTimeAtX(300) - pointTime) < 0.05, "The point lands at the clicked time");
    // A drop marker at a time, then the lane values drive the processor-side lookup.
    manager.setDrops({ { 5.0, 1 } });
    require(manager.getDrops().size() == 1 && manager.getDrops()[0].kind == 1, "Drops are stored with their kind");
    require(std::abs(blendLaneValueAt(manager.getBlendLane(), pointTime + 10.0) - value) < 1.0e-6f,
            "The lane holds its last value");
    AppMode::setStandalone(false);
    // Dragging a cue by its middle moves its start and end together.
    timeline.onEventTimingChanged = [&manager](int index, double time) { manager.updateTiming(index, time); };
    const auto at = [&](juce::Point<int> position)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent { juce::Desktop::getInstance().getMainMouseSource(), position.toFloat(),
            juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &timeline, &timeline, now,
            position.toFloat(), now, 1, false };
    };
    const double start = manager.getEvents()[1].startTime, length = manager.getEvents()[1].duration;
    juce::Point<int> middle { timeline.getXAtTime(start + length * 0.5), -1 };
    for (int y = 0; y < 150 && middle.y < 0; ++y)
    {
        timeline.mouseMove(at({ middle.x, y }));
        if (timeline.getTooltip().contains("move this cue")) middle.y = y;
    }
    require(middle.y >= 0, "A cue offers to move when hovered in its middle");
    timeline.mouseDown(at(middle));
    const int shifted = timeline.getXAtTime(start + length * 0.5 + 0.5);
    timeline.mouseDrag(at({ shifted, middle.y }));
    timeline.mouseUp(at({ shifted, middle.y }));
    const auto& moved = manager.getEvents()[1];
    require(std::abs(moved.startTime - (start + 0.5)) < 0.05 && std::abs(moved.duration - length) < 1.0e-6,
            "Moving a cue keeps its length: start and end move together");
    // Earlier: the end stays on the next line's start.
    const double nextStart = manager.getEvents()[2].startTime, from = manager.getEvents()[1].startTime;
    const int grabX = timeline.getXAtTime(from + 0.2);
    timeline.mouseDown(at({ grabX, middle.y }));
    const int earlierX = timeline.getXAtTime(from + 0.2 - 1.0);
    timeline.mouseDrag(at({ earlierX, middle.y }));
    timeline.mouseUp(at({ earlierX, middle.y }));
    const auto& earlier = manager.getEvents()[1];
    require(std::abs(earlier.startTime - (from - 1.0)) < 0.05
                && std::abs(earlier.startTime + earlier.duration - nextStart) < 1.0e-6,
            "Moving a cue earlier keeps its end on the next line's start");

    // Selecting as Timing Lab does: a rectangle over empty space selects the cues it touches.
    {
        std::vector<int> picked;
        timeline.onEventsSelected = [&picked, &timeline](const std::vector<int>& rows)
        {
            picked = rows;
            timeline.setSelectedEvents(rows);
        };
        const auto dragAcross = [&](juce::Point<int> from, juce::Point<int> to)
        {
            const auto now = juce::Time::getCurrentTime();
            const auto event = [&](juce::Point<int> p, bool dragged)
            {
                return juce::MouseEvent { juce::Desktop::getInstance().getMainMouseSource(), p.toFloat(),
                    juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &timeline, &timeline, now,
                    from.toFloat(), now, 1, dragged };
            };
            timeline.mouseDown(event(from, false));
            timeline.mouseDrag(event(from + (to - from) / 2, true));
            timeline.mouseDrag(event(to, true));
            timeline.mouseUp(event(to, true));
        };
        const auto& events = manager.getEvents();
        const int emptyX = timeline.getXAtTime(events[0].startTime * 0.5);
        const int pastSecond = timeline.getXAtTime(events[1].startTime + 0.3);
        dragAcross({ emptyX, middle.y }, { pastSecond, middle.y });
        require(picked == std::vector<int> { 0, 1 }, "A rectangle dragged over empty space selects the cues it touches");
        // Dragging one of the selected cues moves both, by as much.
        const double firstStart = events[0].startTime, secondStart = events[1].startTime;
        const int inFirst = timeline.getXAtTime(firstStart + 0.2);
        timeline.mouseDown(at({ inFirst, middle.y }));
        timeline.mouseDrag(at({ timeline.getXAtTime(firstStart + 0.2 + 0.4), middle.y }));
        timeline.mouseUp(at({ timeline.getXAtTime(firstStart + 0.2 + 0.4), middle.y }));
        require(std::abs(events[0].startTime - (firstStart + 0.4)) < 0.05
                    && std::abs((events[1].startTime - secondStart) - (events[0].startTime - firstStart)) < 1.0e-6,
                "Dragging one of the selected cues moves every one selected by as much");
        // Blend points: a rectangle selects them, Delete removes them.
        AppMode::setStandalone(true);
        manager.setBlendLane({ { 3.0, 0.0f }, { 4.0, 1.0f }, { 9.0, 0.5f } });
        timeline.repaint();
        dragAcross({ timeline.getXAtTime(2.5), laneY - 30 }, { timeline.getXAtTime(4.5), 149 - 14 });
        require(timeline.getSelectedKeys().size() == 2, "A rectangle over the Blend lane selects the points in it ("
                    + juce::String((int)timeline.getSelectedKeys().size()) + ")");
        timeline.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
        require(manager.getBlendLane().size() == 1 && std::abs(manager.getBlendLane().front().time - 9.0) < 1.0e-6,
                "Delete removes the selected Blend points");
        AppMode::setStandalone(false);
    }
    timeline.setLookAndFeel(nullptr);
    std::cout << "Passed: section band, Blend lane points and drops; selecting by rectangle, moving several\n";
}

// The editor (and then its processor) can go while the Quick call-out is
// still open: the call-out lets go of the parameters first (under the
// sanitizers this would otherwise be a use after free).
void checkQuickCallOutTeardown()
{
    auto processor = std::make_unique<LyricVSTAudioProcessor>();
    auto editor = std::make_unique<LyricVSTAudioProcessorEditor>(*processor);
    editor->setSize(760, 700);
    auto* macros = findComponent<QuickMacros>(*editor, [](auto&) { return true; });
    auto* quick = macros != nullptr ? findComponent<juce::TextButton>(*macros, [](auto& b) { return b.getButtonText() == "Quick"; })
                                    : nullptr;
    require(quick != nullptr && quick->isVisible(), "A narrow editor has the Quick button");
    quick->onClick();
    require(findComponent<juce::CallOutBox>(*editor, [](auto&) { return true; }) != nullptr, "Quick opens its call-out");
    // The editor goes, then the processor, before the dismissed call-out is
    // deleted (on a later message).
    editor.reset();
    processor.reset();
    std::cout << "Passed: closing the editor with the Quick call-out open\n";
}

void checkInspectorLayoutAndUnits(LyricVSTAudioProcessor& processor)
{
    LyricLookAndFeel lookAndFeel;
    DesignPanel inspector;
    inspector.setLookAndFeel(&lookAndFeel);
    inspector.attachToParameters(processor.getAPVTS());
    inspector.setVisible(true);
    inspector.setSize(254, inspector.getContentHeight());

    const auto checkLayout = [&](const juce::String& where)
    {
        require(inspector.getWidth() == 254 && inspector.getHeight() == inspector.getContentHeight(),
                "Changing Design pages did not update the narrow inspector's content height: " + where);
        std::vector<juce::Rectangle<int>> occupied;
        int controls = 0;
        int lastControlBottom = 0;
        for (auto* child : inspector.getChildren())
        {
            if (!child->isVisible())
                continue;
            const auto bounds = child->getBounds();
            require(!bounds.isEmpty() && inspector.getLocalBounds().contains(bounds),
                    "A visible Design control is outside the narrow inspector: " + where);
            for (const auto& previous : occupied)
                require(!bounds.intersects(previous), "Visible Design controls overlap in the narrow rail: " + where);
            occupied.push_back(bounds);
            lastControlBottom = juce::jmax(lastControlBottom, bounds.getBottom());
            if (dynamic_cast<juce::Slider*>(child) != nullptr || dynamic_cast<juce::ToggleButton*>(child) != nullptr
                || dynamic_cast<juce::ComboBox*>(child) != nullptr || dynamic_cast<ColourSwatchButton*>(child) != nullptr
                || child->getTitle() == "Lyric typeface") // (The Typeface button: it opens the font browser.)
                ++controls;
        }
        require(inspector.getContentHeight() >= lastControlBottom + 6, "The Design controls lack bottom padding: " + where);
        checkComponentUiText(inspector);
        return controls;
    };

    // The look stack: every stage and every page; no controls (the quick
    // macros are in the toolbar).
    inspector.showPage(DesignPanel::stackPageId);
    require(checkLayout("look stack") == 0, "The look stack shows no controls of its own (the quick macros are in the toolbar)");
    for (const auto& info : lookPages)
    {
        if (info.page == LookPage::quick) continue;
        auto* row = findComponent<juce::Button>(inspector, [&info](auto& b)
        {
            return b.getTitle() == juce::String("Look stack: ") + info.name;
        });
        require(row != nullptr && row->isVisible(), juce::String("The look stack lists ") + info.name);
    }

    // Every page shows exactly its own controls (bypass switches are the dots).
    for (const auto& info : lookPages)
    {
        if (info.page == LookPage::quick) continue;
        inspector.showPage(DesignPanel::pageId(info.page));
        int expected = info.page == LookPage::type ? 1 : 0; // Typeface.
        for (const auto& control : lookControls)
            expected += control.page == info.page && !control.hidden ? 1 : 0;
        require(checkLayout(info.name) == expected, juce::String("A Design page shows the wrong controls: ") + info.name);
        auto* back = findComponent<juce::Button>(inspector, [](auto& b) { return b.getTitle() == "Back to the look stack"; });
        require(back != nullptr && back->isVisible(), "Every page has a way back to the look stack");
    }

    // The dot of an untouched effect turns it on to try it; clicking again
    // before changing anything puts it back to its defaults.
    {
        auto* decode = findComponent<juce::Button>(inspector, [](auto& b) { return b.getTitle() == "Look stack: Decode"; });
        require(decode != nullptr, "The look stack lists Decode");
        const auto clickDot = [&]
        {
            const juce::Point<float> dot { 15.0f, (float)decode->getHeight() * 0.5f };
            const auto now = juce::Time::getCurrentTime();
            const juce::MouseEvent event { juce::Desktop::getInstance().getMainMouseSource(), dot,
                juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, decode, decode, now, dot, now, 1, false };
            static_cast<juce::Component*>(decode)->mouseUp(event);
        };
        auto* amount = processor.getAPVTS().getRawParameterValue("dec_amount");
        const float before = amount->load();
        clickDot();
        require(amount->load() > 0.5f && before < 0.01f, "Clicking an untouched effect's dot turns it on");
        clickDot();
        require(amount->load() < 0.01f && processor.getAPVTS().getRawParameterValue("byp_dec")->load() < 0.5f,
                "Clicking it again before any change restores its defaults");
    }

    // Opening a page from the stack and returning.
    inspector.showPage(DesignPanel::stackPageId);
    auto* inkRow = findComponent<juce::Button>(inspector, [](auto& b) { return b.getTitle() == "Look stack: Watercolor"; });
    require(inkRow != nullptr && inkRow->isVisible(), "The look stack does not list Watercolor");
    inkRow->onClick();
    auto* back = findComponent<juce::Button>(inspector, [](auto& b) { return b.getTitle() == "Back to the look stack"; });
    require(inspector.getPageId() == DesignPanel::pageId(LookPage::watercolor) && back != nullptr && back->isVisible()
                && !inkRow->isVisible(),
            "Opening a page must show its controls and a back link");
    back->onClick();
    require(inspector.getPageId() == DesignPanel::stackPageId && inkRow->isVisible() && !back->isVisible(),
            "Back link did not return to the look stack");

    // Search finds a control on any page and reveals it.
    // (The search field lives in the toolbar and forwards its text here.)
    inspector.setSearchText("bloom");
    auto* result = findComponent<juce::Button>(inspector, [](auto& b) { return b.getTitle() == "Search result: Bloom"; });
    require(result != nullptr && result->isVisible(), "Searching bloom lists the Bloom control");
    if (result != nullptr) result->onClick();
    auto* bloom = findComponent<juce::Slider>(inspector, [](auto& slider) { return slider.getTitle() == "Bloom"; });
    require(inspector.getPageId() == DesignPanel::pageId(LookPage::light) && bloom != nullptr && bloom->isVisible(),
            "A search result opens its control's page");

    const auto checkUnit = [&](LookPage page, const juce::String& title, double rawValue,
                               const juce::String& expectedText, const juce::String& typedNumber,
                               double expectedTypedValue)
    {
        inspector.showPage(DesignPanel::pageId(page));
        auto* slider = findComponent<juce::Slider>(inspector, [&title](auto& candidate)
        {
            return candidate.isVisible() && candidate.getTitle() == title;
        });
        require(slider != nullptr && (bool)slider->textFromValueFunction
                    && (bool)slider->valueFromTextFunction,
                "A Design slider is missing its value formatter or parser: " + title);
        if (slider == nullptr) return;
        const auto formatted = slider->textFromValueFunction(rawValue);
        require(formatted == expectedText, "A Design slider displayed the wrong value or unit: " + title);
        require(std::abs(slider->valueFromTextFunction(formatted) - rawValue) < 0.000001,
                "A displayed Design value cannot round-trip back to its raw parameter value: " + title);
        require(std::abs(slider->valueFromTextFunction(typedNumber) - expectedTypedValue) < 0.000001,
                "Typing a Design value without the suffix changed its unit meaning: " + title);
    };
    checkUnit(LookPage::colour, "Opacity", 0.37, "37%", "42", 0.42);
    checkUnit(LookPage::colour, "Brightness", 1.25, "125%", "150", 1.5);
    checkUnit(LookPage::light, "Glow", 1.75, "175%", "250", 2.5);
    checkUnit(LookPage::light, "Bloom", 0.35, "35%", "50", 0.5);
    checkUnit(LookPage::audio, "Bass", 1.42, "1.42x", "0.8", 0.8);
    checkUnit(LookPage::camera, "Zoom", 1.25, "1.25x", "1.5", 1.5);
    checkUnit(LookPage::camera, "Rotation", -45.0, "-45" + juce::String::charToString(0x00b0), "90", 90.0);
    checkUnit(LookPage::light, "Horizontal", -12.0, "-12 px", "8", 8.0);
    checkUnit(LookPage::light, "Vertical", 9.0, "9 px", "-7", -7.0);
    checkUnit(LookPage::grade, "Exposure", -1.25, "-1.25 EV", "0.5", 0.5);
    checkUnit(LookPage::grade, "Warmth", -0.6, "-60%", "40", 0.4);
    checkUnit(LookPage::prism, "Echo", 0.4, "40%", "50", 0.5);
    checkUnit(LookPage::watercolor, "Absorb time", 0.8, "0.8 s", "1.25 s", 1.25);
    checkUnit(LookPage::watercolor, "Watercolor blend", 0.4, "40%", "75", 0.75);
    checkUnit(LookPage::colour, "Lightness", 0.6, "60%", "25", 0.25);
    checkUnit(LookPage::cutPaper, "Pose hold", 0.16, "0.16 s", "0.25 s", 0.25);
    checkUnit(LookPage::frame, "Letterbox", 0.12, "12%", "18", 0.18);

    inspector.setLookAndFeel(nullptr);
    std::cout << "Passed: look stack, every page's controls, search, navigation and all value units\n";
}

class EditorInteractionChecks final : private juce::Timer
{
public:
    void start()
    {
        // (Under the thread sanitizer everything takes several times as long:
        // EDITOR_CHECKS_TIMEOUT_MS gives it longer.)
        startTimer(juce::jmax(10000, juce::SystemStats::getEnvironmentVariable("EDITOR_CHECKS_TIMEOUT_MS", "0").getIntValue()));
        schedule([this] { checkRestoredFontValues(); });
    }

    int getExitCode() const { return exitCode; }

private:
    TestPlayHead playHead;
    LyricVSTAudioProcessor processor;
    std::unique_ptr<LyricVSTAudioProcessorEditor> editor;
    juce::TextButton* fontButton = nullptr;
    std::function<void(int)> fontBrowserOpener;
    int restorationNotifications = 0;
    int exitCode = 1;
    juce::Component::SafePointer<juce::TextEditor> focusedLyricRow;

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
        checkPublishedParameters(processor);
        checkInspectorLayoutAndUnits(processor);
        checkQuickCallOutTeardown();
        checkTimelineLanes();
        auto* previewQuality = processor.getAPVTS().getParameter("render_scale");
        require(previewQuality != nullptr, "Preview quality parameter was not found");
        previewQuality->setValueNotifyingHost(previewQuality->convertTo0to1(0.75f));
        createEditor();

        // An empty project shows the preview itself (no welcome panel over it).
        auto* emptyPreview = findComponent<LyricPreview>(*editor, [](auto&) { return true; });
        require(emptyPreview != nullptr && emptyPreview->isVisible() && !emptyPreview->getBounds().isEmpty(),
                "An empty project does not show the preview");
        require(findComponent<juce::TextButton>(*editor, [this](auto& button)
                {
                    bool shown = true; // (Its own flag and every parent's, up to the editor.)
                    for (juce::Component* c = &button; c != nullptr && c != editor.get(); c = c->getParentComponent())
                        shown = shown && c->isVisible();
                    return shown && (button.getButtonText() == "Newcomer Demo" || button.getButtonText() == "Add lyrics");
                }) == nullptr,
                "An empty project still shows a welcome panel's buttons");
        checkQuickMacros();

        auto* qualitySlider = findComponent<juce::Slider>(*editor, [](auto& slider)
        {
            return slider.getTooltip().startsWith("Preview quality:");
        });
        require(qualitySlider != nullptr && std::abs(qualitySlider->getValue() - 0.75) < 0.001,
                "Opening the editor did not display saved preview quality");
        require(qualitySlider->getTooltip() == "Preview quality: lower = lighter on CPU. Export not affected by preview quality.",
                "Preview quality hint does not match the requested wording");
        require(std::abs(processor.getAPVTS().getRawParameterValue("render_scale")->load()
                         - 0.75f) < 0.001f,
                "Opening the editor overwrote saved preview quality");
        auto* qualityLabel = findComponent<juce::Label>(*editor, [](auto& label)
        {
            return label.getText() == "Preview quality";
        });
        require(qualityLabel != nullptr && qualityLabel->isVisible(),
                "Preview quality does not have its complete visible label");
        qualitySlider->setValue(0.5, juce::sendNotificationSync);
        require(qualityLabel->getText() == "Preview quality",
                "Changing quality replaced its label with an abbreviated percentage");
        require(findComponent<juce::Button>(*editor, [](auto& button)
        {
            return button.getTitle().containsIgnoreCase("preset actions")
                || button.getTooltip().containsIgnoreCase("preset actions")
                || button.getButtonText() == "..."
                || button.getButtonText() == juce::String::charToString(0x2026);
        }) == nullptr, "The redundant preset actions button is still present");

        checkComponentUiText(*editor);
        checkExportView();

        fontButton = findComponent<juce::TextButton>(*editor, [](auto& button) { return button.getTitle() == "Lyric typeface"; });
        require(fontButton != nullptr, "Typeface button (it opens the font browser) was not found");
        auto* inspector = findComponent<DesignPanel>(*editor, [](auto&) { return true; });
        require(inspector != nullptr, "Property inspector was not found");

        // Count browser openings: parameter-originated changes must never open it.
        fontBrowserOpener = inspector->onBrowseFonts;
        inspector->onBrowseFonts = [this](int) { ++restorationNotifications; };

        auto* parameter = processor.getAPVTS().getParameter("font_choice");
        require(parameter != nullptr, "Published font parameter was not found");
        require(parameter->getNormalisableRange().start == 0.0f
                    && parameter->getNormalisableRange().end == (float)FontLibrary::lastChoice,
                "Published font range: six system typefaces, the custom font, then the bundled fonts");

        constexpr float last = (float)FontLibrary::lastChoice;
        for (int rawValue = 0; rawValue <= FontLibrary::lastChoice; ++rawValue)
        {
            parameter->setValueNotifyingHost((float)rawValue / last);
            require(fontButton->getButtonText() == FontLibrary::menuName(rawValue),
                    "Host font value shows the wrong typeface on the Typeface button");
            require(juce::roundToInt(processor.getAPVTS().getRawParameterValue("font_choice")->load())
                        == rawValue,
                    "Displaying a font changed the host parameter");
        }

        parameter->setValueNotifyingHost((float)FontLibrary::customChoice / last);
        inspector->detachFromParameters();
        inspector->attachToParameters(processor.getAPVTS());
        require(fontButton->getButtonText() == FontLibrary::menuName(FontLibrary::customChoice),
                "Reattaching the editor did not restore the custom font");

        // Let any accidentally queued ComboBox notifications arrive before checking.
        schedule([this] { checkFontSelectionAndPaste(); });
    }

    void checkToolbarSearchAndTiming()
    {
        auto* search = findComponent<juce::TextEditor>(*editor, [](auto& e) { return e.getTitle() == "Search controls"; });
        auto* design = findComponent<DesignPanel>(*editor, [](auto&) { return true; });
        require(search != nullptr && design != nullptr, "The editor has the control search");
        // On top of the controls it finds: in the Design column, above the look stack.
        const auto searchArea = editor->getLocalArea(search, search->getLocalBounds());
        const auto* designView = design->findParentComponentOfClass<juce::Viewport>();
        require(designView != nullptr && searchArea.getBottom() <= designView->getY()
                    && searchArea.getX() >= designView->getX() - 16 && searchArea.getRight() <= designView->getRight() + 16,
                "The control search sits on top of the Design column");
       #if JUCE_MAC
        search->setText("bloom", false);
        search->moveCaretToEnd();
        require(search->keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey, juce::ModifierKeys::commandModifier, 0))
                    && search->isEmpty(),
                "Command-Backspace clears the control search");
       #endif
        // Shift-Left selects leftwards; plain Left then lands on the
        // selection's left edge (not one step past it), plain Right on its right edge.
        const juce::KeyPress shiftLeft(juce::KeyPress::leftKey, juce::ModifierKeys::shiftModifier, 0);
        search->setText("abcdefgh", false);
        search->setCaretPosition(6);
        for (int i = 0; i < 3; ++i) search->keyPressed(shiftLeft);
        require(search->getHighlightedRegion() == juce::Range<int>(3, 6), "Shift-Left selects in the control search");
        search->keyPressed(juce::KeyPress(juce::KeyPress::leftKey));
        require(search->getCaretPosition() == 3 && search->getHighlightedRegion().isEmpty(),
                "Left collapses a selection to its left edge");
        for (int i = 0; i < 2; ++i) search->keyPressed(shiftLeft);
        search->keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
        require(search->getCaretPosition() == 3, "Right collapses a selection to its right edge");
        search->setText("glow", false);
        search->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        require(search->getText() == "glow", "Escape keeps the control search text");
        search->setText({}, false);
        auto* clearTiming = findComponent<juce::TextButton>(*editor, [](auto& b) { return b.getButtonText() == "Clear timing"; });
        require(clearTiming != nullptr && findComponent<juce::TextButton>(*editor, [](auto& b) { return b.getButtonText() == "Tools"; }) == nullptr,
                "The timeline has Clear timing instead of the Tools menu");
    }

    void checkSnapshotEdits()
    {
        auto* inspector = findComponent<DesignPanel>(*editor, [](auto&) { return true; });
        auto* bar = findComponent<PresetBlendBar>(*editor, [](auto&) { return true; });
        require(inspector != nullptr && bar != nullptr, "Design panel and snapshot strip exist");
        const auto original = *processor.getBlendBank();
        const auto originalLook = processor.getRawLook();
        auto bank = original;
        bank.slots[(size_t)bank.activeSlot].look = processor.getRawLook();
        bank.slots.resize(3, bank.slots[(size_t)bank.activeSlot]);
        processor.setBlendBank(bank, false);
        processor.enterBlendSlot(1);
        inspector->showPage(DesignPanel::pageId(LookPage::type));
        const auto sizeSlider = [inspector]
        {
            return findComponent<juce::Slider>(*inspector, [](auto& s) { return s.isVisible() && s.getTitle() == "Size"; });
        };
        require(sizeSlider() != nullptr, "The Size slider is on the Type page");
        sizeSlider()->setValue(90.0, juce::sendNotificationSync);
        processor.enterBlendSlot(0);
        inspector->showValues([this](const juce::String& id) { return processor.getLayerValue(id); }); // As the editor's timer does.
        // The host still holds 90 from snapshot 2; setting 90 here must still
        // reach this snapshot.
        sizeSlider()->setValue(90.0, juce::sendNotificationSync);
        require(std::abs(processor.getLayerValue("text_size") - 90.0f) < 0.01f,
                "An edit equal to the host's value (left by another snapshot) reaches the entered snapshot");
        processor.enterBlendSlot(2);
        require(std::abs(processor.getBlendBank()->slots[0].look.textSize - 90.0f) < 0.01f
                    && std::abs(processor.getBlendBank()->slots[2].look.textSize - 90.0f) > 1.0f,
                "Snapshots keep their own edits");
        // The strip rebuilds its buttons on its timer.
        juce::Timer::callAfterDelay(300, [this, original, originalLook] { schedule([=, this] { checkSnapshotSelection(original, originalLook); }); });
    }

    void checkSnapshotSelection(const PresetBlendBank& original, const LookParams& originalLook)
    {
        auto* inspector = findComponent<DesignPanel>(*editor, [](auto&) { return true; });
        auto* bar = findComponent<PresetBlendBar>(*editor, [](auto&) { return true; });
        // Cmd-click and Shift-click select snapshots without entering them.
        const auto clickSnapshot = [&](int number, juce::ModifierKeys mods) { bar->snapshotClicked(number - 1, mods); };
        processor.enterBlendSlot(2);
        clickSnapshot(1, juce::ModifierKeys::shiftModifier);
        require(processor.getBlendBank()->activeSlot == 2 && bar->getSelection() == std::vector<int> { 0, 1, 2 },
                "Shift-click selects the run from the snapshot being edited, without entering one");
        clickSnapshot(2, juce::ModifierKeys::commandModifier);
        require(bar->getSelection() == std::vector<int> { 0, 2 }, "Cmd-click removes a snapshot from the selection");
        clickSnapshot(2, juce::ModifierKeys::commandModifier);
        require(bar->getSelection() == std::vector<int> { 0, 1, 2 }, "Cmd-click adds it again");
        clickSnapshot(2, {});
        require(bar->getSelection().empty() && processor.getBlendBank()->activeSlot == 1,
                "A plain click clears the selection and enters the snapshot");

        processor.removeSnapshots({ 0, 2 });
        require(processor.getBlendBank()->slots.size() == 1 && processor.getBlendBank()->activeSlot == 0,
                "Several snapshots are removed at once");
        processor.removeSnapshots({ 0 });
        require(processor.getBlendBank()->slots.size() == 1, "The last snapshot always stays");

        processor.setBlendBank(original, false);
        processor.loadLayer(originalLook);
        inspector->showPage(DesignPanel::stackPageId);
        std::cout << "Passed: control search, Clear timing, per-snapshot edits and snapshot selection\n";
        checkSavedLookNamesSnapshot();
    }

    // Saving the current look names the edited snapshot after it, at once.
    void checkSavedLookNamesSnapshot()
    {
        const auto scratch = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("lyricvst-save-look-" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt()));
        PresetManager::setLibraryDirectoryForTesting(scratch); // Never the real library.
        const auto original = *processor.getBlendBank();
        auto* looks = findComponent<juce::TextButton>(*editor, [](auto& b) { return b.getButtonText() == "Looks"; });
        require(looks != nullptr, "Looks button is missing");
        looks->onClick();
        auto* save = findComponent<juce::TextButton>(*editor, [](auto& b) { return b.getButtonText() == "Save current look..."; });
        require(save != nullptr, "The library has Save current look");
        save->onClick();
        // The save window opens once the library has closed.
        schedule([this, scratch, original]
        {
            auto* name = findComponent<juce::TextEditor>(*editor, [](auto& e) { return e.isVisible() && e.getText() == "My look"; });
            auto* ok = findComponent<juce::TextButton>(*editor, [](auto& b) { return b.getButtonText() == "Save look"; });
            require(name != nullptr && ok != nullptr, "Save your look asks for a name");
            name->setText("Saved Name", true);
            ok->onClick();
            const auto bank = processor.getBlendBank();
            const auto& slot = bank->slots[(size_t)bank->activeSlot];
            require(scratch.getChildFile("Presets").getChildFile("Saved Name.xml").existsAsFile(), "The look was saved");
            require(slot.name == "Saved Name", "Saving a look names the edited snapshot after it");
            require(std::abs(slot.look.textSize - processor.getRawLook().textSize) < 0.01f,
                    "The named snapshot holds the saved look");
            PresetManager::setLibraryDirectoryForTesting({});
            scratch.deleteRecursively();
            processor.setBlendBank(original, false);
            std::cout << "Passed: saving a look names the snapshot\n";
            schedule([this] { checkNewcomerDemo(); });
        });
    }

    // The Newcomer Demo: the tour, then the quick start, whose "One look per
    // section" works even though the demo's lyrics never repeat.
    void checkNewcomerDemo()
    {
        auto* project = findComponent<juce::TextButton>(*editor, [](auto& b) { return b.getButtonText() == "Project"; });
        require(project != nullptr, "Project button");
        auto& lyrics = processor.getLyricManager();
        {
            LyricManager::ScopedEdit edit(lyrics);
            while (lyrics.getNumEvents() > 0) lyrics.removeEvent(0);
        }
        editor->timerCallback();
        editor->startNewcomerDemo(); // Project > Newcomer Demo.
        auto* tour = findComponent<NewcomerTour>(*editor, [](auto&) { return true; });
        require(tour != nullptr, "The Newcomer Demo starts its tour");
        tour->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        schedule([this]
        {
            auto* panel = findComponent<QuickStartPanel>(*editor, [](auto&) { return true; });
            require(findComponent<NewcomerTour>(*editor, [](auto&) { return true; }) == nullptr
                        && panel != nullptr && panel->findParentComponentOfClass<juce::Viewport>() != nullptr
                        && panel->findParentComponentOfClass<juce::Viewport>()->isVisible(),
                    "The Newcomer Demo ends in the quick start");
            auto& manager = processor.getLyricManager();
            std::vector<double> starts;
            for (int i = 0; i < manager.getNumEvents(); ++i) starts.push_back(1.0 + i * 2.0);
            manager.setTimings(starts);
            auto* perSection = findComponent<juce::TextButton>(*panel, [](auto& b) { return b.getButtonText() == "One look per section"; });
            require(perSection != nullptr, "The quick start has One look per section");
            perSection->onClick();
            require(processor.getBlendBank()->slots.size() >= 2 && !manager.isFollowingBlendLane() && manager.getBlendLane().empty(),
                    "In a DAW, one look per section makes snapshots without repeated lines, and no Blend lane (Blend is automated in the DAW)");
            std::cout << "Passed: Newcomer Demo hands over to the quick start; one look per section\n";
            finish(0);
        });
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
        require(filename.startsWith(juce::String(Edition::title) + "_"), "Generated video does not start with the product's short title");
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
                "Font restoration opened the font browser");
        if (auto* inspector = findComponent<DesignPanel>(*editor, [](auto&) { return true; }))
            inspector->onBrowseFonts = fontBrowserOpener;

        // The Typeface button opens the font browser on the font in use; using a
        // font there sets the parameter.
        auto* parameter = processor.getAPVTS().getParameter("font_choice");
        for (const int rawValue : { 0, 3, FontLibrary::firstBundled, FontLibrary::firstBundled + 20, FontLibrary::lastChoice })
        {
            fontButton->onClick(); // (triggerClick is asynchronous.)
            auto* browser = findComponent<FontBrowser>(*editor, [](auto& b) { return b.isVisible(); });
            require(browser != nullptr, "The Typeface button opens the font browser");
            if (browser == nullptr) break;
            require(browser->getStill().isValid(), "The font browser shows a still of the selected font");
            browser->selectChoice(rawValue);
            require(browser->selectedChoice() == rawValue, "The font browser lists every font");
            browser->chooseSelected();
            require(juce::roundToInt(processor.getAPVTS().getRawParameterValue("font_choice")->load())
                        == rawValue,
                    "Using a font in the browser wrote the wrong raw font value");
            require(std::abs(parameter->getValue() - (float)rawValue / (float)FontLibrary::lastChoice) < 0.0001f,
                    "Using a font changed its published automation mapping");
            require(fontButton->getButtonText() == FontLibrary::menuName(rawValue), "The Typeface button shows the font in use");
        }
        require(findComponent<FontBrowser>(*editor, [](auto& b) { return b.isVisible(); }) == nullptr, "Using a font closes the browser");

        // The arrow keys go from font to font over the section headings.
        fontButton->onClick();
        if (auto* browser = findComponent<FontBrowser>(*editor, [](auto& b) { return b.isVisible(); }))
        {
            auto& list = browser->getList();
            const auto press = [&](int key) { list.keyPressed(juce::KeyPress(key)); };
            browser->selectChoice(FontLibrary::systemCount - 1);
            press(juce::KeyPress::downKey);
            require(browser->selectedChoice() == FontLibrary::firstBundled, "Down from the last system font: the first bundled font, not the heading");
            press(juce::KeyPress::upKey);
            require(browser->selectedChoice() == FontLibrary::systemCount - 1, "Up from the first bundled font: the last system font");
            browser->selectChoice(0);
            press(juce::KeyPress::upKey);
            require(browser->selectedChoice() == 0, "Up from the first font stays on it (the heading above is not selected)");
            press(juce::KeyPress::homeKey);
            require(browser->selectedChoice() == 0, "Home: the first font");
            press(juce::KeyPress::endKey);
            require(browser->selectedChoice() == FontLibrary::lastChoice, "End: the last font");

            // Font spam's list is not here (it is on Font spam's page): Space ticks nothing.
            browser->selectChoice(FontLibrary::lastChoice);
            browser->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
            require(browser->inSpam(FontLibrary::lastChoice), "the Typeface's font browser has no Font spam checkboxes");
            browser->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        }
        else
            require(false, "The Typeface button opens the font browser again");
        auto* spamInspector = findComponent<DesignPanel>(*editor, [](auto&) { return true; });
        require(spamInspector != nullptr && spamInspector->onBrowseSpamFonts != nullptr, "Font spam's page opens its list of fonts");
        if (spamInspector != nullptr && spamInspector->onBrowseSpamFonts) spamInspector->onBrowseSpamFonts();
        if (auto* browser = findComponent<FontBrowser>(*editor, [](auto& b) { return b.isVisible(); }))
        {
            // Font spam's checkboxes: every font at first; each box, Space, and a heading's box for its section.
            const int fontBefore = juce::roundToInt(processor.getAPVTS().getRawParameterValue("font_choice")->load());
            browser->selectChoice(0);
            browser->chooseSelected();
            require(browser->isVisible() && !browser->inSpam(0)
                        && juce::roundToInt(processor.getAPVTS().getRawParameterValue("font_choice")->load()) == fontBefore,
                    "in Font spam's list Return leaves a font out: it does not change the Typeface or close the list");
            browser->chooseSelected();
            const auto leftOut = [this]
            {
                const auto raw = [this](const char* id) { return processor.getAPVTS().getRawParameterValue(id)->load(); };
                return FontLibrary::spamMask(raw("fsp_skip_a"), raw("fsp_skip_b"), raw("fsp_skip_c"));
            };
            require(leftOut() == 0 && browser->inSpam(0) && browser->inSpam(FontLibrary::lastChoice), "every font is in Font spam at first");
            browser->setInSpam(FontLibrary::firstBundled + 1, false);
            require(leftOut() == (std::uint64_t)1 << (FontLibrary::firstBundled + 1) && !browser->inSpam(FontLibrary::firstBundled + 1),
                    "unticking a font leaves it out of Font spam (in the look)");
            browser->selectChoice(FontLibrary::lastChoice);
            browser->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
            require(!browser->inSpam(FontLibrary::lastChoice) && FontLibrary::spamMaskPart(leftOut(), 2) > 0.0f,
                    "Space unticks the selected font (stored in the third part)");
            const int bundledHeading = browser->rowOf(FontLibrary::firstBundled) - 1;
            require(browser->isHeading(bundledHeading), "the bundled fonts have a heading");
            browser->toggleSection(bundledHeading);
            require(leftOut() == 0, "a heading's box with some of its fonts out puts them all in");
            browser->toggleSection(bundledHeading);
            const auto fonts = FontLibrary::spamFonts(leftOut(), false);
            require(fonts == std::vector<int> { 0, 1, 2, 3, 4, 5 }, "and again leaves the whole section out: the system fonts remain");
            LookParams look = processor.getRawLook();
            look.effects.fspAmount = 1.0f;
            LyricRenderContext cue;
            cue.timed = true;
            cue.frameRate = 30.0;
            bool onlyTicked = true;
            for (int frame = 0; frame < 120; ++frame)
            {
                cue.timelineTime = frame / 30.0;
                onlyTicked = onlyTicked && LookRenderer::frameFontChoice(look, cue, 0.0) < FontLibrary::systemCount;
            }
            require(onlyTicked, "Font spam shows only the ticked fonts");
            browser->toggleSection(bundledHeading);
            require(leftOut() == 0, "every font is back in");
            browser->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        }
        else
            require(false, "Font spam's page opens the font browser as its list");
        std::cout << "Passed: font mapping, silent restoration, choosing fonts, arrow keys over headings, and Font spam's checkboxes\n";

        auto* addRow = findComponent<juce::TextEditor>(*editor, [](auto& textEditor)
        {
            return textEditor.getTitle() == "New lyric lines";
        });
        require(addRow != nullptr, "New-lyric field was not found");
        // Exercise TextEditor's actual paste insertion and asynchronous change callback.
        addRow->insertTextAtCaret("First lyric\r\nSecond lyric\n\nThird lyric");
        schedule([this] { checkPasteAndSelection(); });
    }

    // Energy, Grit and Chaos: in the toolbar, beside the search, not on
    // the Design panel; they edit the look like any control, follow the
    // entered snapshot, and fold into a Quick button when the window is narrow.
    void checkQuickMacros()
    {
        auto* macros = findComponent<QuickMacros>(*editor, [](auto&) { return true; });
        require(macros != nullptr && macros->isVisible() && macros->hasMacros(), "The app bar has the quick macros");
        auto* project = findComponent<juce::TextButton>(*editor, [](auto& b) { return b.getButtonText() == "Project"; });
        auto* exportVideo = findComponent<juce::TextButton>(*editor, [](auto& b) { return b.getButtonText() == "Export video"; });
        require(project != nullptr && exportVideo != nullptr, "The app bar has Project and Export video");
        const auto inEditor = [this](juce::Component& c) { return editor->getLocalArea(&c, c.getLocalBounds()); };
        require(inEditor(*macros).getBottom() <= 52 && inEditor(*macros).getX() >= inEditor(*project).getRight()
                    && inEditor(*macros).getRight() <= inEditor(*exportVideo).getX(),
                "The quick macros sit in the app bar between Project and Export video");
        juce::StringArray names;
        for (const auto* id : { "macro_energy", "macro_grit", "macro_chaos" })
        {
            auto* slider = findComponent<juce::Slider>(*macros, [id](auto& s) { return s.getComponentID() == juce::String("quick_") + id; });
            require(slider != nullptr && slider->isVisible() && slider->getWidth() >= 80,
                    juce::String("The toolbar shows the ") + id + " slider (macros at " + macros->getBounds().toString()
                        + (slider != nullptr ? ", slider at " + slider->getBounds().toString() + (slider->isVisible() ? "" : " hidden") : juce::String(", no slider")) + ")");
            names.add(slider->getTitle());
        }
        require(names == juce::StringArray { "Energy", "Grit", "Chaos" }, "The macros are Energy, Grit and Chaos");
        auto* design = findComponent<DesignPanel>(*editor, [](auto&) { return true; });
        require(design != nullptr, "The Design panel is there");
        design->showPage(DesignPanel::stackPageId);
        require(findComponent<juce::Slider>(*design, [](auto& s) { return s.isVisible() && s.getTitle() == "Energy"; }) == nullptr,
                "The Design panel no longer shows the quick macros");

        // An edit: the host parameter and the entered snapshot's look.
        auto* energy = findComponent<juce::Slider>(*macros, [](auto& s) { return s.getComponentID() == "quick_macro_energy"; });
        energy->setValue(0.4, juce::sendNotificationSync);
        require(std::abs(processor.getAPVTS().getRawParameterValue("macro_energy")->load() - 0.4f) < 1.0e-4f
                    && std::abs(processor.getLayerValue("macro_energy") - 0.4f) < 1.0e-4f,
                "Moving Energy sets its parameter and the entered snapshot's look");
        // Entering a snapshot (a silent layer change) shows its value.
        auto look = processor.getRawLook();
        look.effects.macroEnergy = -0.25f;
        processor.loadLayer(look);
        editor->timerCallback();
        require(std::abs(energy->getValue() + 0.25) < 1.0e-4, "The macros follow the entered snapshot");
        energy->setValue(0.0, juce::sendNotificationSync);
        // Chosen from the search: shown where it is (no crash, nothing opened on the Design panel).
        design->revealControl("macro_grit");
        require(design->getPageId() == DesignPanel::stackPageId, "Revealing a macro leaves the Design panel on the look stack");

        // A narrow window folds them into a Quick button.
        const auto size = editor->getBounds();
        editor->setSize(760, size.getHeight());
        auto* quick = findComponent<juce::TextButton>(*macros, [](auto& b) { return b.getButtonText() == "Quick"; });
        require(quick != nullptr && quick->isVisible() && !energy->isVisible() && macros->compact(),
                "A narrow window shows a Quick button for the macros");
        require(inEditor(*quick).getX() >= inEditor(*project).getRight() && inEditor(*quick).getRight() <= inEditor(*exportVideo).getX(),
                "In a narrow window the Quick button fits between Project and Export video");
        // The Quick button opens the three in a call-out, inside the editor,
        // editing the same parameters.
        quick->onClick();
        auto* callOut = findComponent<juce::CallOutBox>(*editor, [](auto&) { return true; });
        require(callOut != nullptr, "Quick opens a call-out inside the editor");
        auto* popup = findComponent<QuickMacros>(*callOut, [](auto&) { return true; });
        auto* popupGrit = popup != nullptr ? findComponent<juce::Slider>(*popup, [](auto& s) { return s.getComponentID() == "quick_macro_grit"; })
                                           : nullptr;
        require(popupGrit != nullptr && popupGrit->isVisible() && popupGrit->getWidth() >= 120,
                "The call-out shows the macros");
        popupGrit->setValue(-0.3, juce::sendNotificationSync);
        require(std::abs(processor.getAPVTS().getRawParameterValue("macro_grit")->load() + 0.3f) < 1.0e-4f
                    && std::abs(processor.getLayerValue("macro_grit") + 0.3f) < 1.0e-4f,
                "The call-out's Grit sets its parameter and the entered snapshot's look");
        popupGrit->setValue(0.0, juce::sendNotificationSync);
        callOut->dismiss();
        editor->setBounds(size);
        require(!macros->compact() && energy->isVisible(), "A wide window shows the three macros again");
        std::cout << "Passed: the quick macros are in the app bar, edit the look, follow snapshots and fold when narrow\n";
    }

    void checkPasteAndSelection()
    {
        const auto& events = processor.getLyricManager().getEvents();
        require(events.size() == 3, "Multiline paste did not create three distinct lyric events");
        require(events[0].text == "First lyric" && events[1].text == "Second lyric"
                    && events[2].text == "Third lyric",
                "Multiline paste changed the lyric order or retained blank lines");
        auto* shownPreview = findComponent<LyricPreview>(*editor, [](auto&) { return true; });
        require(shownPreview != nullptr && shownPreview->isVisible(), "The preview is shown after lyrics were added");
        std::cout << "Passed: the preview shows the pasted lyrics\n";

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

        checkCommandBackspace();
        checkScriptMultiSelection();
        // Focus changes require a real peer. Add it only after paste assertions:
        // native focus notifications must not prematurely commit that fixture.
       #if JUCE_MAC
        // CTest launches a plain executable, not an application bundle. Register
        // it as a UI process before asking macOS to make its window key.
        juce::Process::setDockIconVisible(true);
       #endif
        editor->addToDesktop(0);
        juce::Process::makeForegroundProcess();
        editor->toFront(true);
        // macOS activates the process asynchronously, in its own time: wait
        // until it has (up to three seconds), not a fixed moment.
        waitForForeground(juce::Time::getMillisecondCounterHiRes() + 3000.0);
    }

    void waitForForeground(double deadlineMs)
    {
        if (juce::Process::isForegroundProcess() || juce::Time::getMillisecondCounterHiRes() > deadlineMs)
        {
            juce::Timer::callAfterDelay(100, [this] { schedule([this] { checkOutsideClickCommit(); }); });
            return;
        }
        juce::Timer::callAfterDelay(50, [this, deadlineMs] { waitForForeground(deadlineMs); });
    }

    juce::TextEditor& newLyricField()
    {
        auto* field = findComponent<juce::TextEditor>(*editor, [](auto& candidate)
        {
            return candidate.getTitle() == "New lyric lines";
        });
        require(field != nullptr, "New-lyric text field was not found");
        return *field;
    }

    void checkOutsideClickCommit()
    {
        auto& field = newLyricField();
        field.grabKeyboardFocus();
        if (!field.hasKeyboardFocus(true))
            std::cerr << "Focus diagnostics: showing=" << field.isShowing()
                      << " enabled=" << field.isEnabled()
                      << " wants=" << field.getWantsKeyboardFocus()
                      << " peer=" << (field.getPeer() != nullptr)
                      << " peerFocused=" << (field.getPeer() != nullptr && field.getPeer()->isFocused())
                      << " foreground=" << juce::Process::isForegroundProcess() << "\n";
        require(field.hasKeyboardFocus(true), "Native peer did not give the lyric field keyboard focus");
        field.setText("Pending outside click", true);
        field.setHighlightedRegion({ 0, 7 });

        editor->mouseDown(mouseDownOn(field));
        require(processor.getLyricManager().getNumEvents() == 3,
                "Clicking within the text field prematurely committed a new lyric");
        require(field.hasKeyboardFocus(true) && field.getHighlightedRegion() == juce::Range<int>(0, 7),
                "Clicking within the text field stole focus or cleared its selection");

        editor->mouseDown(mouseDownOn(*editor));
        const auto& events = processor.getLyricManager().getEvents();
        require(events.size() == 4 && events.back().text == "Pending outside click",
                "An outside click did not append the pending lyric immediately");
        require(field.isEmpty() && editor->hasKeyboardFocus(false),
                "An outside click left the old lyric caret active instead of restoring shortcuts");
        editor->mouseDown(mouseDownOn(*editor));
        require(processor.getLyricManager().getNumEvents() == 4,
                "Repeated outside clicks appended the pending lyric more than once");

        // A clicked button does not stay selected: the editor takes the focus
        // back (so Return cannot press it again), and Tab never lands on one.
        auto* focusButton = findComponent<juce::TextButton>(*editor, [](auto& b) { return b.getButtonText() == "Focus"; });
        require(focusButton != nullptr && focusButton->isShowing(), "The Focus button is there");
        focusButton->grabKeyboardFocus(); // What the click gives it.
        editor->mouseDown(mouseDownOn(*focusButton));
        require(!focusButton->hasKeyboardFocus(true) && editor->hasKeyboardFocus(false),
                "A clicked button kept the keyboard focus (it stays selected, and Return presses it again)");
        if (auto traverser = editor->createKeyboardFocusTraverser())
            for (auto* candidate : traverser->getAllComponents(editor.get()))
                require(dynamic_cast<juce::Button*>(candidate) == nullptr,
                        "Tab can land on a button (" + candidate->getName() + ")");
        schedule([this] { checkFocusLossCommit(); });
    }

    void checkFocusLossCommit()
    {
        require(processor.getLyricManager().getNumEvents() == 4,
                "A queued text notification appended an already committed lyric again");
        auto& field = newLyricField();
        field.grabKeyboardFocus();
        field.setText("Saved on focus loss", true);
        focusedLyricRow = findComponent<juce::TextEditor>(*editor, [](auto& candidate)
        {
            return candidate.getTitle() == "Lyric line 1";
        });
        require(focusedLyricRow != nullptr, "Existing lyric text field was not found");
        focusedLyricRow->grabKeyboardFocus();
        require(focusedLyricRow != nullptr && focusedLyricRow->hasKeyboardFocus(true),
                "Committing pending lyrics destroyed or stole focus from the clicked row");
        require(processor.getLyricManager().getNumEvents() == 5
                    && processor.getLyricManager().getEvents().back().text == "Saved on focus loss",
                "Leaving the new-lyric field did not save its pending text");

        // Commit before the TextEditor's asynchronous onTextChange can fire.
        focusedLyricRow->setText("Edited existing lyric", true);
        editor->mouseDown(mouseDownOn(*editor));
        require(processor.getLyricManager().getEvents().front().text == "Edited existing lyric",
                "An outside click did not flush an existing lyric edit immediately");
        schedule([this]
        {
            require(processor.getLyricManager().getNumEvents() == 5,
                    "Focus loss and queued notifications created a duplicate lyric");
            require(focusedLyricRow != nullptr,
                    "Appending a lyric invalidated another text field's component");
            std::cout << "Passed: outside-click commits, focus release, buttons that do not keep the focus, safe selection, and exactly-once appends\n";
            checkDeleteKeepsScrollPosition();
            checkTimingArmLifecycle();
        });
    }

    // Deleting a line being edited keeps the list where it was; it must not
    // jump to the top (focus used to fall to the first row during rebuild).
    void checkDeleteKeepsScrollPosition()
    {
        auto& manager = processor.getLyricManager();
        const int original = manager.getNumEvents();
        for (int i = 0; i < 40; ++i)
            manager.addEvent(manager.getNumEvents() - 1, "Scroll fixture " + juce::String(i));
        auto* lyricEditor = findComponent<LyricLineEditorComponent>(*editor, [](auto&) { return true; });
        lyricEditor->rebuild();
        auto* script = findComponent<juce::Viewport>(*editor, [](auto& viewport)
        {
            return viewport.getTitle() == "Lyric lines";
        });
        require(script != nullptr, "Script list viewport was not found");
        script->setViewPosition(0, script->getViewedComponent()->getHeight());
        const int before = script->getViewPositionY();
        require(before > 200, "Fixture could not scroll the script list");
        juce::TextEditor* row = nullptr;
        juce::Button* remove = nullptr;
        for (auto* child : script->getViewedComponent()->getChildren())
        {
            const auto bounds = child->getBounds();
            if (bounds.getY() < before + 50 || bounds.getBottom() > before + script->getHeight() - 60) continue;
            if (auto* field = dynamic_cast<juce::TextEditor*>(child); field != nullptr && field->getTitle().startsWith("Lyric line") && row == nullptr)
                row = field;
        }
        require(row != nullptr, "No visible script row");
        for (auto* child : script->getViewedComponent()->getChildren())
            if (auto* button = dynamic_cast<juce::Button*>(child); button != nullptr && button->getName() == "Delete lyric line"
                && std::abs(button->getY() - row->getY()) < 10)
                remove = button;
        require(remove != nullptr, "Visible row has no delete button");
        row->grabKeyboardFocus(); // Editing a line, then deleting it.
        require(row->hasKeyboardFocus(true), "Script row could not take focus");
        const int count = manager.getNumEvents();
        {
            // A real click (juce::Button's whole click: its action must run once).
            const juce::Point<float> middle = remove->getLocalBounds().getCentre().toFloat();
            const auto now = juce::Time::getCurrentTime();
            const juce::MouseEvent press { juce::Desktop::getInstance().getMainMouseSource(), middle,
                juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, remove, remove, now, middle, now, 1, false };
            remove->setTriggeredOnMouseDown(true);
            static_cast<juce::Component*>(remove)->mouseDown(press);
        }
        require(manager.getNumEvents() == count - 1, "Deleting a script line removed " + juce::String(count - manager.getNumEvents()) + " lines");
        require(script->getViewPositionY() > before - 100,
                "Deleting a script line jumped the list towards the top");
        while (manager.getNumEvents() > original)
            manager.removeEvent(manager.getNumEvents() - 1);
        lyricEditor->rebuild();
        std::cout << "Passed: deleting a script line keeps the list position\n";
    }

    void checkTimingArmLifecycle()
    {
        processor.setPlayHead(&playHead);
        playHead.playing = false;
        editor->timerCallback();
        auto* timing = findComponent<juce::TextButton>(*editor, [](auto& button)
        {
            return button.getButtonText() == "Start timing";
        });
        require(timing != nullptr && (bool)timing->onClick, "Timing arm control was not found");

        const auto renderEditorBackground = [this]
        {
            juce::Image image(juce::Image::ARGB, editor->getWidth(), editor->getHeight(), true);
            juce::Graphics graphics(image);
            editor->paint(graphics);
            return image;
        };
        const auto unarmed = renderEditorBackground();
        timing->setToggleState(true, juce::dontSendNotification);
        timing->onClick();
        editor->timerCallback();
        require(timing->getToggleState() && timing->getButtonText() == "Timing armed",
                "Timing disarmed while waiting for initial DAW playback");
        const auto armed = renderEditorBackground();
        require(!haveIdenticalPixels(unarmed, armed),
                "Arming timing did not draw a visible timeline border indicator");
        juce::Thread::sleep(120);
        require(!haveIdenticalPixels(armed, renderEditorBackground()),
                "The armed timeline glow does not change gently over time");

        playHead.playing = true;
        editor->timerCallback();
        require(timing->getToggleState(), "Starting DAW playback disarmed timing");
        playHead.hasPosition = false;
        editor->timerCallback();
        require(timing->getToggleState(), "A missing transport position incorrectly disarmed timing");
        playHead.hasPosition = true;
        playHead.playing = false;
        editor->timerCallback();
        require(!timing->getToggleState() && timing->getButtonText() == "Start timing",
                "Stopping DAW playback did not disarm timing");
        const auto stopped = renderEditorBackground();
        juce::Thread::sleep(120);
        require(haveIdenticalPixels(stopped, renderEditorBackground()),
                "The timeline glow kept animating after DAW playback stopped");

        // A subsequent take must wait for a fresh start, not inherit the last stop.
        timing->setToggleState(true, juce::dontSendNotification);
        timing->onClick();
        editor->timerCallback();
        require(timing->getToggleState(), "Rearming timing inherited a completed take's playback state");
        timing->setToggleState(false, juce::dontSendNotification);
        timing->onClick();
        processor.setPlayHead(nullptr);
        std::cout << "Passed: timing glow, initial arm, playback stop, missing transport, and rearming\n";

        // Looks opens the library over the editor; applying a look replaces
        // the edited snapshot.
        auto* looks = findComponent<juce::TextButton>(*editor, [](auto& button)
        {
            return button.getButtonText() == "Looks";
        });
        require(looks != nullptr, "Looks button is missing");
        looks->onClick();
        auto* library = findComponent<juce::ListBox>(*editor, [](auto& list) { return list.getTitle() == "Looks"; });
        require(library != nullptr && library->getModel() != nullptr && library->getModel()->getNumRows() > 5,
                "The Looks library did not open with the look collection");
        auto* overlay = library->getParentComponent();
        const auto shows = [overlay](const juce::String& text)
        {
            return findComponent<juce::Label>(*overlay, [&text](auto& label) { return label.isVisible() && label.getText() == text; }) != nullptr;
        };
        for (int row = 0; row < library->getModel()->getNumRows() && !shows("Tuff"); ++row)
            library->selectRow(row);
        require(shows("Tuff"), "The library lists the factory looks");
        const float tuffSize = PresetManager().getPresetByName("Tuff").look.textSize;
        auto* apply = findComponent<juce::TextButton>(*overlay, [](auto& b) { return b.getButtonText() == "Apply look"; });
        require(apply != nullptr && apply->isVisible(), "The library has Apply look");
        checkComponentUiText(*overlay);
        apply->onClick();
        require(std::abs(processor.getRawLook().textSize - tuffSize) < 0.01f
                    && processor.getBlendBank()->slots[(size_t)processor.getBlendBank()->activeSlot].name == "Tuff",
                "Applying a look from the library did not replace the edited snapshot");
        schedule([this]
        {
            editor->timerCallback();
            auto* renderer = findComponent<LyricPreview>(*editor, [](auto&) { return true; });
            require(renderer != nullptr && renderer->isVisible(),
                    "Preview is not visible after closing the library");
            closeEditorWithOverlay("Looks", false);
            createEditor();
            closeEditorWithOverlay("Looks", true);
            // Drain the queued dismissal after its editor has gone.
            schedule([this]
            {
                std::cout << "Passed: hover help, modal visibility, restoration, and safe teardown\n";
                createEditor();
                checkToolbarSearchAndTiming();
                checkSnapshotEdits();
            });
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
        auto* renderer = findComponent<LyricPreview>(*editor, [](auto&) { return true; });
        require(renderer != nullptr, "Preview components are missing");
        for (int refresh = 0; refresh < 3; ++refresh)
        {
            editor->timerCallback();
            editor->resized();
            require(!renderer->isVisible(),
                    "Editor refresh restored the native preview over the preset dialog");
        }
        require(overlay->getBounds() == editor->getLocalBounds(),
                "Preset overlay does not cover the resized editor");
        require(findComponent<juce::TooltipWindow>(*editor, [](auto&) { return true; }) == nullptr,
                "Floating tooltip windows are still enabled");
        juce::Component scope, outside, child;
        juce::TextButton control;
        scope.addChildComponent(control);
        control.addChildComponent(child);
        control.setTooltip("Helpful description");
        HoverHelp help;
        scope.addChildComponent(help);
        help.setDefaultText("Default help");
        help.updateFor(&child);
        require(help.getDescription() == "Helpful description", "Hover help did not update its text");
        help.updateFor(nullptr);
        require(help.getDescription() == "Default help", "Hover help retained stale control text");
        require(HoverHelp::textFor(&child, scope) == "Helpful description",
                "Hover help cannot resolve a control through its child component");
        require(HoverHelp::textFor(&outside, scope).isEmpty()
                    && HoverHelp::textFor(nullptr, scope).isEmpty(),
                "Hover help includes unrelated windows");
        if (queueDismissal)
        {
            require(overlay->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)),
                    "Preset overlay did not handle Escape");
            editor->timerCallback();
            require(!renderer->isVisible(), "Preview appeared during deferred modal dismissal");
        }

        editor.reset();
        require(overlay == nullptr, "Preset overlay survived its editor's destruction");
    }
};
}

class EditorChecksApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Lyric Video Maker UI checks"; }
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
