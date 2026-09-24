#include "../Source/PluginEditor.h"
#include <iostream>
#include <stdexcept>

namespace
{
void require(bool value, const char* message)
{
    if (!value) throw std::runtime_error(message);
}

struct EditLog final : juce::AudioProcessorParameter::Listener
{
    std::vector<char> events;
    void parameterValueChanged(int, float) override { events.push_back('v'); }
    void parameterGestureChanged(int, bool starting) override { events.push_back(starting ? 'b' : 'e'); }
    void requireOneEdit()
    {
        require(events == std::vector<char> { 'b', 'v', 'e' }, "Edit was not one begin/value/end host gesture");
        events.clear();
    }
};

template <typename Type, typename Predicate>
Type* find(juce::Component& root, Predicate predicate)
{
    if (auto* result = dynamic_cast<Type*>(&root); result != nullptr && predicate(*result)) return result;
    for (auto* child : root.getChildren())
        if (auto* result = find<Type>(*child, predicate)) return result;
    return nullptr;
}

void checkContentHistory()
{
    LyricVSTAudioProcessor processor;
    auto& manager = processor.getLyricManager();
    auto* revision = processor.getAPVTS().getParameter("content_revision");
    require(revision != nullptr, "Missing host-visible content revision");
    EditLog edits;
    revision->addListener(&edits);
    const auto selectRevision = [&](float value)
    {
        // The wrapper delivers host parameter edits without GUI gestures.
        revision->setValueNotifyingHost(value);
        edits.events.clear();
        processor.applyPendingContentEdit();
        require(edits.events.empty(), "Restoring a host edit echoed it back to the host");
    };
    {
        LyricManager::ScopedEdit transaction(manager);
        manager.addEvent(-1, "Hello,\tbrave  world!");
        manager.addEvent(0, "one");
        manager.updateTiming(0, 2.0);
        manager.updateTiming(1, 5.0);
    }
    edits.requireOneEdit();
    const auto original = manager.state.createCopy();
    const float originalRevision = revision->getValue();
    require(manager.splitWords(), "Multi-word script was not split");
    edits.requireOneEdit();
    const float splitRevision = revision->getValue();
    require(manager.getNumEvents() == 4 && manager.getEvents()[0].text == "Hello,"
                && manager.getEvents()[2].text == "world!", "Split lost words or punctuation");
    require(manager.getEvents()[0].startTime < 0.0 && manager.getEvents()[3].startTime == 5.0,
            "Split did not preserve unaffected timing/reset split timing");
    const auto split = manager.state.createCopy();
    require(!manager.splitWords() && edits.events.empty(), "No-op split created an undo step");
    selectRevision(originalRevision);
    require(manager.state.isEquivalentTo(original), "Host undo failed to restore script and timing");
    selectRevision(splitRevision);
    require(manager.state.isEquivalentTo(split), "Host redo failed to restore split script");
    revision->setValueNotifyingHost(originalRevision);
    edits.events.clear(); // Start a fresh edit before the undo timer gets a turn.
    manager.updateEventText(0, "a different branch");
    require(manager.getNumEvents() == 2, "Fresh edit raced ahead of pending host undo");
    edits.requireOneEdit();
    const float branchRevision = revision->getValue();
    require(branchRevision != splitRevision, "Editing after undo reused a prior revision ID");
    selectRevision(splitRevision);
    require(manager.state.isEquivalentTo(split), "A later edit overwrote the older redo branch");

    juce::MemoryBlock saved;
    processor.getStateInformation(saved);
    LyricVSTAudioProcessor loaded;
    loaded.setStateInformation(saved.getData(), (int)saved.getSize());
    auto* loadedRevision = loaded.getAPVTS().getParameter("content_revision");
    loadedRevision->setValueNotifyingHost(originalRevision);
    loaded.applyPendingContentEdit();
    require(loaded.getLyricManager().state.isEquivalentTo(original), "Project reload lost content undo snapshots");
    loadedRevision->setValueNotifyingHost(branchRevision);
    loaded.applyPendingContentEdit();
    require(loaded.getLyricManager().getEvents()[0].text == "a different branch", "Project reload lost branched history");

    auto legacy = juce::AudioProcessor::getXmlFromBinary(saved.getData(), (int)saved.getSize());
    legacy->removeChildElement(legacy->getChildByName("ContentHistory"), true);
    auto* legacyParameters = legacy->getChildByName("PARAMETERS");
    for (auto* child = legacyParameters->getFirstChildElement(); child != nullptr; child = child->getNextElement())
        if (child->getStringAttribute("id") == "content_revision")
        {
            legacyParameters->removeChildElement(child, true);
            break;
        }
    juce::MemoryBlock legacyData;
    juce::AudioProcessor::copyXmlToBinary(*legacy, legacyData);
    loaded.setStateInformation(legacyData.getData(), (int)legacyData.getSize());
    require(loadedRevision->getValue() == 0.0f && loaded.getLyricManager().state.isEquivalentTo(split),
            "Legacy project did not seed a fresh history from its own script");
    loaded.getLyricManager().updateEventText(0, "legacy edit");
    loadedRevision->setValueNotifyingHost(0.0f);
    loaded.applyPendingContentEdit();
    require(loaded.getLyricManager().state.isEquivalentTo(split), "Undo after loading a legacy project restored unrelated history");

    const float beforeFont = revision->getValue();
    processor.setCustomFontPath("/private/tmp/example-font.ttf");
    edits.requireOneEdit();
    selectRevision(beforeFont);
    require(processor.getAPVTS().state.getProperty("custom_font_path").toString().isEmpty(),
            "Host undo failed to restore custom font selection");
    revision->removeListener(&edits);
}

void checkGuiCommitsAndParameters()
{
    LyricVSTAudioProcessor processor;
    auto& manager = processor.getLyricManager();
    manager.addEvent(-1, "original line");
    LyricVSTAudioProcessorEditor editor(processor);
    auto* script = find<LyricLineEditorComponent>(editor, [](auto&) { return true; });
    auto* row = find<juce::TextEditor>(*script, [](auto& field) { return field.getText() == "original line"; });
    auto* revision = processor.getAPVTS().getParameter("content_revision");
    EditLog edits;
    revision->addListener(&edits);
    require(row != nullptr, "Script field was not found");
    for (const auto* text : { "first keystrokes", "finished saved line" })
    {
        row->setText(text, false);
        row->onTextChange();
    }
    require(edits.events.empty() && manager.getEvents()[0].text == "original line",
            "Live typing was sent to host undo before committing");
    script->commitPendingText();
    edits.requireOneEdit();
    script->commitPendingText();
    require(edits.events.empty(), "Saving unchanged text generated a second undo step");
    const float beforeSplit = revision->getValue();
    auto* split = find<juce::TextButton>(*script, [](auto& button) { return button.getButtonText() == "Split words"; });
    require(split != nullptr && split->isVisible(), "Split words button was not found");
    split->onClick();
    edits.requireOneEdit();
    require(manager.getNumEvents() == 3, "Word split button did not split the saved line");
    revision->setValueNotifyingHost(beforeSplit);
    edits.events.clear();
    processor.applyPendingContentEdit(); // processor timer may run before the editor timer
    editor.timerCallback();
    require(script->getNumEventRows() == 1, "Host undo left stale split rows in the open editor");
    revision->removeListener(&edits);

    auto* glow = processor.getAPVTS().getParameter("glow");
    EditLog parameterEdits;
    glow->addListener(&parameterEdits);
    auto* slider = find<juce::Slider>(editor, [](auto& component) { return component.getTitle() == "Glow"; });
    require(slider != nullptr, "Glow slider was not found");
    const float before = glow->getValue();
    const juce::Point<float> position(12.0f, slider->getHeight() * 0.5f);
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent mouse { juce::Desktop::getInstance().getMainMouseSource(), position,
        juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        slider, slider, now, position, now, 1, false };
    slider->mouseDown(mouse);
    slider->setValue(1.0, juce::sendNotificationSync);
    slider->setValue(1.5, juce::sendNotificationSync);
    slider->mouseUp(mouse);
    require(parameterEdits.events.size() >= 4 && parameterEdits.events.front() == 'b'
                && parameterEdits.events.back() == 'e'
                && std::count(parameterEdits.events.begin(), parameterEdits.events.end(), 'b') == 1
                && std::count(parameterEdits.events.begin(), parameterEdits.events.end(), 'e') == 1,
            "Slider drag did not use one host gesture");
    glow->setValueNotifyingHost(before);
    require(std::abs(slider->getValue() - glow->convertFrom0to1(before)) < 0.001,
            "Host parameter undo did not update the GUI");
    parameterEdits.events.clear();
    auto* presets = find<juce::ComboBox>(editor, [](auto& combo) { return combo.getNumItems() > 8; });
    require(presets != nullptr, "Preset selector was not found");
    presets->setSelectedItemIndex(0, juce::sendNotificationSync);
    parameterEdits.requireOneEdit();
    glow->removeListener(&parameterEdits);
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    try
    {
        checkContentHistory();
        checkGuiCommitsAndParameters();
        std::cout << "Host gestures, script commit grouping, split/undo/redo, branches, persistence and parameter undo passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
