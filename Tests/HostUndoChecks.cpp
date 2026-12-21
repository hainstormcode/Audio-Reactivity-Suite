#include "../Source/PluginEditor.h"
#include <cmath>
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

float currentRevision(LyricVSTAudioProcessor& processor)
{
    return juce::jmax(processor.getAPVTS().getParameter("content_revision")->getValue(),
                     processor.getAPVTS().getParameter("script_revision")->getValue());
}

void selectRevision(LyricVSTAudioProcessor& processor, float value)
{
    processor.getAPVTS().getParameter("content_revision")->setValueNotifyingHost(value);
    processor.getAPVTS().getParameter("script_revision")->setValueNotifyingHost(0.0f);
}

// Deliberately emulate the host policy that caused the report: adjacent
// gestures on one parameter merge until a different parameter is edited.
struct MergingHost final : juce::AudioProcessorParameter::Listener
{
    struct Edit { int index; float before, after; };
    LyricVSTAudioProcessor& processor;
    std::vector<Edit> history;
    size_t cursor = 0;
    float before = 0.0f;
    bool restoring = false;
    explicit MergingHost(LyricVSTAudioProcessor& p) : processor(p)
    {
        for (auto* parameter : processor.getParameters()) parameter->addListener(this);
    }
    ~MergingHost() override
    {
        for (auto* parameter : processor.getParameters()) parameter->removeListener(this);
    }
    void parameterValueChanged(int, float) override {}
    void parameterGestureChanged(int index, bool starting) override
    {
        if (restoring) throw std::runtime_error("Undo echoed a gesture to the host");
        const float value = processor.getParameters()[index]->getValue();
        if (starting) { before = value; return; }
        if (before == value) return;
        history.resize(cursor);
        if (!history.empty() && history.back().index == index)
            history.back().after = value;
        else
            history.push_back({ index, before, value });
        cursor = history.size();
    }
    void undo()
    {
        require(cursor > 0, "Host undo stack is empty");
        const auto& edit = history[--cursor];
        restoring = true;
        processor.getParameters()[edit.index]->setValueNotifyingHost(edit.before);
        processor.applyPendingContentEdit();
        restoring = false;
    }
    void redo()
    {
        require(cursor < history.size(), "Host redo stack is empty");
        const auto& edit = history[cursor++];
        restoring = true;
        processor.getParameters()[edit.index]->setValueNotifyingHost(edit.after);
        processor.applyPendingContentEdit();
        restoring = false;
    }
};

void checkConsecutiveScriptCommits()
{
    LyricVSTAudioProcessor processor;
    LyricVSTAudioProcessorEditor editor(processor);
    MergingHost host(processor);
    auto& manager = processor.getLyricManager();
    auto* script = find<LyricLineEditorComponent>(editor, [](auto&) { return true; });
    std::vector<float> visualBefore;
    for (int index = 0; index < 50; ++index) visualBefore.push_back(processor.getParameters()[index]->getValue());
    const auto append = [&](const juce::String& text)
    {
        auto* field = find<juce::TextEditor>(*script, [](auto& candidate) { return candidate.getTitle() == "New lyric lines"; });
        require(field != nullptr, "New lyric field not found");
        field->setText(text, false);
        script->commitPendingText();
    };
    append("first addition");
    append("second addition");
    juce::MemoryBlock twoLaneState;
    processor.getStateInformation(twoLaneState);
    LyricVSTAudioProcessor reloaded;
    reloaded.setStateInformation(twoLaneState.getData(), (int)twoLaneState.getSize());
    require(reloaded.getLyricManager().getNumEvents() == 2, "Reload lost the active second revision channel");
    auto* reloadChannel = reloaded.getAPVTS().getParameter("script_revision");
    const auto reloadAfter = reloadChannel->getValue();
    reloadChannel->setValueNotifyingHost(0.0f);
    reloaded.applyPendingContentEdit();
    require(reloaded.getLyricManager().getNumEvents() == 1, "Reloaded undo skipped the first script addition");
    reloadChannel->setValueNotifyingHost(reloadAfter);
    reloaded.applyPendingContentEdit();
    require(reloaded.getLyricManager().getNumEvents() == 2, "Reloaded redo failed on second revision channel");
    append("third addition");
    require(host.history.size() == 3, "Consecutive script commits merged into one host undo point");
    host.undo();
    require(manager.getNumEvents() == 2 && manager.getEvents().back().text == "second addition",
            "Undo did not remove only the most recent text addition");
    host.undo();
    require(manager.getNumEvents() == 1 && manager.getEvents()[0].text == "first addition", "Second undo lost the first saved addition");
    host.undo();
    require(manager.getNumEvents() == 0, "Third undo did not reach the blank script");
    host.redo(); host.redo(); host.redo();
    require(manager.getNumEvents() == 3, "Redo failed across alternating script channels");
    host.undo();
    editor.timerCallback();
    append("new branch");
    host.undo();
    require(manager.getNumEvents() == 2, "Undo on a new script branch restored the wrong revision");
    host.redo();
    require(manager.getEvents().back().text == "new branch", "Redo restored the abandoned branch");
    editor.timerCallback();
    const auto savedCount = host.history.size();
    for (const auto* text : { "first saved replacement", "second saved replacement" })
    {
        auto* field = find<juce::TextEditor>(*script, [&](auto& candidate)
        {
            return candidate.getText() == manager.getEvents()[0].text;
        });
        require(field != nullptr, "Existing lyric row missing");
        field->setText(text, false);
        script->commitPendingText();
    }
    require(host.history.size() == savedCount + 2, "Consecutive saved edits to one row merged");
    host.undo();
    require(manager.getEvents()[0].text == "first saved replacement", "Undo skipped the previous saved text in one row");
    host.redo();
    for (int index = 0; index < 50; ++index)
        require(processor.getParameters()[index]->getValue() == visualBefore[(size_t)index],
                "Script undo changed a visual parameter");

    // Ordinary parameter gestures deliberately keep their existing host merge
    // policy. The script fix must not impose new boundaries on those edits.
    auto* glow = processor.getAPVTS().getParameter("glow");
    const auto count = host.history.size();
    for (float value : { 0.4f, 0.8f })
    {
        glow->beginChangeGesture(); glow->setValueNotifyingHost(value); glow->endChangeGesture();
    }
    require(host.history.size() == count + 1, "The script fix changed ordinary parameter undo grouping");
    const auto beforeParameterUndo = manager.state.createCopy();
    host.undo();
    require(manager.state.isEquivalentTo(beforeParameterUndo), "Parameter undo unexpectedly altered the script");

    editor.timerCallback();
    append("paste line one\npaste line two");
    append("next paste one\nnext paste two");
    require(manager.getNumEvents() == 7, "Pasted script was not committed");
    host.undo();
    require(manager.getNumEvents() == 5, "Consecutive pastes merged their host undo points");
    host.undo();
    require(manager.getNumEvents() == 3, "One paste was split into multiple undo points");
    EditLog scriptOnly;
    auto* scriptChannel = processor.getAPVTS().getParameter("script_revision");
    scriptChannel->addListener(&scriptOnly);
    manager.updateTiming(0, 1.0);
    manager.updateTiming(0, 2.0);
    processor.setCustomFontPath("/private/tmp/unchanged-undo-route.ttf");
    require(scriptOnly.events.empty(), "Script-only boundary fix altered timing or font-path edit routing");
    scriptChannel->removeListener(&scriptOnly);
}

void checkCompactHistory()
{
    LyricVSTAudioProcessor processor;
    auto& manager = processor.getLyricManager();
    juce::StringArray lines;
    for (int i = 0; i < 300; ++i) lines.add("Lyric row " + juce::String(i));
    manager.pasteLines(lines, -1);
    std::vector<std::pair<float, juce::String>> expected;
    const auto remember = [&] { expected.emplace_back(currentRevision(processor), manager.state.createXml()->toString()); };
    for (int i = 0; i < 250; ++i)
    {
        manager.updateTiming(i, 0.25 + 1.25 * i);
        if (i % 5 == 0 || i == 249) remember();
    }
    manager.setSection(203, "Chorus");
    manager.setMarks(203, "1e");
    manager.updateEventText(203, "Changed — ñ");
    remember();
    manager.setDrops({ { 3.0, 1 } });
    manager.setBlendLane({ { 5.0, 0.4f } });
    manager.setDrops({ { 6.0, 2 } });
    remember();
    manager.removeEvent(12);
    remember();

    juce::MemoryBlock state;
    processor.getStateInformation(state);
    require(state.getSize() < 2000000, "250 timing edits retained full scripts");
    auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), (int)state.getSize());
    auto* pool = xml->getChildByName("ContentHistory")->getChildByName("Pool");
    auto* first = pool->getChildByName("LyricRows");
    require(first != nullptr, "missing compact revisions");
    LyricVSTAudioProcessor loaded;
    loaded.setStateInformation(state.getData(), (int)state.getSize());
    const auto verify = [&](LyricVSTAudioProcessor& owner, const auto& item)
    {
        selectRevision(owner, item.first);
        owner.applyPendingContentEdit();
        require(owner.getLyricManager().state.createXml()->toString() == item.second, "compact history lost row data");
    };
    for (auto it = expected.rbegin(); it != expected.rend(); ++it) verify(loaded, *it);
    loaded.getLyricManager().updateEventText(0, "another branch");
    loaded.getStateInformation(state);
    LyricVSTAudioProcessor branched;
    branched.setStateInformation(state.getData(), (int)state.getSize());
    for (const auto& item : expected) verify(branched, item);

    // A corrupt replacement cannot become a partial edit or silently
    // restore the unmodified checkpoint.
    first->getFirstChildElement()->setAttribute("at", 999999);
    juce::AudioProcessor::copyXmlToBinary(*xml, state);
    LyricVSTAudioProcessor damaged;
    damaged.setStateInformation(state.getData(), (int)state.getSize());
    selectRevision(damaged, expected.front().first);
    damaged.applyPendingContentEdit();
    require(damaged.getLyricManager().state.createXml()->toString() == expected.back().second,
            "invalid row reference changed the live lyrics");
    verify(damaged, expected[1]);

    // A surviving delta can refer to a tree whose original revision fell
    // outside the 400-entry window. The tree must still travel with it.
    for (int i = 0; i < 450; ++i)
    {
        processor.getLyricManager().updateTiming(5, i + 0.5);
        if (i == 51) remember();
    }
    processor.getStateInformation(state);
    loaded.setStateInformation(state.getData(), (int)state.getSize());
    verify(loaded, expected.back());
}

void checkContentHistory()
{
    LyricVSTAudioProcessor processor;
    auto& manager = processor.getLyricManager();
    auto* revision = processor.getAPVTS().getParameter("content_revision");
    require(revision != nullptr, "Missing host-visible content revision");
    EditLog edits;
    revision->addListener(&edits);
    auto* scriptRevision = processor.getAPVTS().getParameter("script_revision");
    scriptRevision->addListener(&edits);
    const auto selectRevision = [&](float value)
    {
        // The wrapper delivers host parameter edits without GUI gestures.
        ::selectRevision(processor, value);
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
    const float originalRevision = currentRevision(processor);
    require(manager.splitWords(), "Multi-word script was not split");
    edits.requireOneEdit();
    const float splitRevision = currentRevision(processor);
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
    ::selectRevision(processor, originalRevision);
    edits.events.clear(); // Start a fresh edit before the undo timer gets a turn.
    manager.updateEventText(0, "a different branch");
    require(manager.getNumEvents() == 2, "Fresh edit raced ahead of pending host undo");
    edits.requireOneEdit();
    const float branchRevision = currentRevision(processor);
    require(branchRevision != splitRevision, "Editing after undo reused a prior revision ID");
    selectRevision(splitRevision);
    require(manager.state.isEquivalentTo(split), "A later edit overwrote the older redo branch");

    juce::MemoryBlock saved;
    processor.getStateInformation(saved);
    LyricVSTAudioProcessor loaded;
    loaded.setStateInformation(saved.getData(), (int)saved.getSize());
    auto* loadedRevision = loaded.getAPVTS().getParameter("content_revision");
    ::selectRevision(loaded, originalRevision);
    loaded.applyPendingContentEdit();
    require(loaded.getLyricManager().state.isEquivalentTo(original), "Project reload lost content undo snapshots");
    ::selectRevision(loaded, branchRevision);
    loaded.applyPendingContentEdit();
    require(loaded.getLyricManager().getEvents()[0].text == "a different branch", "Project reload lost branched history");

    // Unchanged lyric and snapshot trees are shared between revisions and
    // written once: many snapshot-list edits must not duplicate the lyrics.
    for (int i = 0; i < 20; ++i)
    {
        auto bank = *processor.getBlendBank();
        bank.slots[1].name = "Renamed " + juce::String(i);
        processor.setBlendBank(std::move(bank));
    }
    edits.events.clear();
    juce::MemoryBlock pooledData;
    processor.getStateInformation(pooledData);
    const auto pooledXml = juce::AudioProcessor::getXmlFromBinary(pooledData.getData(), (int)pooledData.getSize());
    const auto* pool = pooledXml->getChildByName("ContentHistory")->getChildByName("Pool");
    int lyricTrees = 0, bankTrees = 0;
    for (auto* child : pool->getChildIterator())
        (child->hasTagName(LyricManager::StateId.toString()) ? lyricTrees : bankTrees) += 1;
    // At most one snapshot tree per revision (each keeps the snapshots as
    // they were when it was left, the edited look included), and the lyrics
    // shared by all the snapshot edits.
    int revisions = 0;
    for (auto* child : pooledXml->getChildByName("ContentHistory")->getChildIterator())
        if (child->hasTagName("Content")) ++revisions;
    require(lyricTrees <= 6 && bankTrees <= revisions, "Undo history duplicated unchanged lyric or snapshot trees");

    // Projects saved before pooling carry a full copy per revision.
    auto legacyHistory = juce::AudioProcessor::getXmlFromBinary(saved.getData(), (int)saved.getSize());
    auto* historyXml = legacyHistory->getChildByName("ContentHistory");
    std::map<juce::String, std::unique_ptr<juce::XmlElement>> poolById;
    for (auto* child : historyXml->getChildByName("Pool")->getChildIterator())
    {
        auto copy = std::make_unique<juce::XmlElement>(*child);
        const auto id = copy->getStringAttribute("pool_id");
        copy->removeAttribute("pool_id");
        poolById[id] = std::move(copy);
    }
    historyXml->removeChildElement(historyXml->getChildByName("Pool"), true);
    for (auto* entry : historyXml->getChildIterator())
    {
        for (const auto* reference : { "lyrics_ref", "blend_ref" })
            if (entry->hasAttribute(reference))
            {
                entry->addChildElement(new juce::XmlElement(*poolById[entry->getStringAttribute(reference)]));
                entry->removeAttribute(reference);
            }
    }
    juce::MemoryBlock legacyHistoryData;
    juce::AudioProcessor::copyXmlToBinary(*legacyHistory, legacyHistoryData);
    LyricVSTAudioProcessor legacyLoaded;
    legacyLoaded.setStateInformation(legacyHistoryData.getData(), (int)legacyHistoryData.getSize());
    ::selectRevision(legacyLoaded, originalRevision);
    legacyLoaded.applyPendingContentEdit();
    require(legacyLoaded.getLyricManager().state.isEquivalentTo(original), "Legacy project history lost undo snapshots");

    auto legacy = juce::AudioProcessor::getXmlFromBinary(saved.getData(), (int)saved.getSize());
    legacy->removeChildElement(legacy->getChildByName("ContentHistory"), true);
    auto* legacyParameters = legacy->getChildByName("PARAMETERS");
    for (auto* child = legacyParameters->getFirstChildElement(); child != nullptr;)
    {
        auto* next = child->getNextElement();
        if (child->getStringAttribute("id") == "content_revision" || child->getStringAttribute("id") == "script_revision")
        {
            legacyParameters->removeChildElement(child, true);
        }
        child = next;
    }
    juce::MemoryBlock legacyData;
    juce::AudioProcessor::copyXmlToBinary(*legacy, legacyData);
    loaded.setStateInformation(legacyData.getData(), (int)legacyData.getSize());
    require(loadedRevision->getValue() == 0.0f && loaded.getLyricManager().state.isEquivalentTo(split),
            "Legacy project did not seed a fresh history from its own script");
    loaded.getLyricManager().updateEventText(0, "legacy edit");
    ::selectRevision(loaded, 0.0f);
    loaded.applyPendingContentEdit();
    require(loaded.getLyricManager().state.isEquivalentTo(split), "Undo after loading a legacy project restored unrelated history");

    const float beforeFont = currentRevision(processor);
    processor.setCustomFontPath("/private/tmp/example-font.ttf");
    edits.requireOneEdit();
    selectRevision(beforeFont);
    require(processor.getAPVTS().state.getProperty("custom_font_path").toString().isEmpty(),
            "Host undo failed to restore custom font selection");
    revision->removeListener(&edits);
    scriptRevision->removeListener(&edits);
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
    auto* scriptRevision = processor.getAPVTS().getParameter("script_revision");
    scriptRevision->addListener(&edits);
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
    const float beforeSplit = currentRevision(processor);
    auto* split = find<juce::TextButton>(*script, [](auto& button) { return button.getButtonText() == "Split words"; });
    require(split != nullptr && split->isVisible(), "Split words button was not found");
    split->onClick();
    edits.requireOneEdit();
    require(manager.getNumEvents() == 3, "Word split button did not split the saved line");
    ::selectRevision(processor, beforeSplit);
    edits.events.clear();
    processor.applyPendingContentEdit(); // processor timer may run before the editor timer
    editor.timerCallback();
    require(script->getNumEventRows() == 1, "Host undo left stale split rows in the open editor");
    revision->removeListener(&edits);
    scriptRevision->removeListener(&edits);

    auto* glow = processor.getAPVTS().getParameter("glow");
    EditLog parameterEdits;
    glow->addListener(&parameterEdits);
    auto* slider = find<juce::Slider>(editor, [](auto& component) { return component.getComponentID() == "glow"; });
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
    // Applying a look from the Looks library is one host edit per changed control.
    auto* looks = find<juce::TextButton>(editor, [](auto& button) { return button.getButtonText() == "Looks"; });
    require(looks != nullptr, "Looks button was not found");
    looks->onClick();
    auto* library = find<juce::ListBox>(editor, [](auto& list) { return list.getTitle() == "Looks"; });
    require(library != nullptr, "Looks library was not found");
    // The first factory look (under the Hainstorm heading, from row 1) whose
    // Glow differs from the current one, so applying it changes Glow.
    int lookRow = -1;
    {
        const auto factory = PresetManager::getBuiltInPresets();
        const float current = glow->convertFrom0to1(glow->getValue());
        for (size_t i = 0; i < factory.size() && lookRow < 0; ++i)
            if (std::abs(factory[i].look.glow - current) > 0.01f) lookRow = (int)i + 1;
    }
    require(lookRow > 0, "No factory look changes Glow");
    library->selectRow(lookRow);
    auto* apply = find<juce::TextButton>(editor, [](auto& b) { return b.getButtonText() == "Apply look"; });
    require(apply != nullptr, "Apply look was not found");
    apply->onClick();
    parameterEdits.requireOneEdit();
    glow->removeListener(&parameterEdits);

    auto* ink = processor.getAPVTS().getParameter("ink_amount");
    auto* inkSlider = find<juce::Slider>(editor, [](auto& component)
    { return component.getTitle() == "Watercolor blend"; });
    require(inkSlider != nullptr, "Ink blend slider was not found");
    auto* inspector = find<DesignPanel>(editor, [](auto&) { return true; });
    require(inspector != nullptr, "Design inspector was not found");
    inspector->showPage(DesignPanel::pageId(LookPage::watercolor));
    EditLog inkEdits;
    ink->addListener(&inkEdits);
    const juce::MouseEvent inkMouse { juce::Desktop::getInstance().getMainMouseSource(), position,
        juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        inkSlider, inkSlider, now, position, now, 1, false };
    inkSlider->mouseDown(inkMouse);
    inkSlider->setValue(0.65, juce::sendNotificationSync);
    inkSlider->mouseUp(inkMouse);
    require(inkEdits.events.size() >= 3 && inkEdits.events.front() == 'b'
                && inkEdits.events.back() == 'e'
                && std::count(inkEdits.events.begin(), inkEdits.events.end(), 'b') == 1
                && std::count(inkEdits.events.begin(), inkEdits.events.end(), 'e') == 1,
            "Ink slider drag did not use one host gesture");
    ink->setValueNotifyingHost(0.0f);
    require(inkSlider->getValue() == 0.0, "Host undo did not restore Ink blend in the GUI");
    ink->removeListener(&inkEdits);

    for (const auto* id : { "foreground_value", "background_saturation",
                            "background_value", "cut_amount", "cut_roughness", "cut_layers",
                            "cut_print", "cut_pose", "cut_scatter", "cut_arrival", "cut_direction",
                            "cut_tumble", "cut_grain", "cut_audio" })
    {
        auto* parameter = processor.getAPVTS().getParameter(id);
        const LookControl* definition = findControl(id);
        inspector->showPage(DesignPanel::pageId(definition->page));
        // Value/Hue names repeat on the palette page; the description uniquely
        // identifies each foreground/background attachment.
        parameter->setValueNotifyingHost(parameter->convertTo0to1(definition->minimum));
        auto* control = find<juce::Slider>(editor, [&](auto& component)
        { return component.isVisible() && component.getTitle() == definition->name
              && component.getDescription() == definition->tooltip; });
        {
            require(control != nullptr, "Palette/paper control missing from undo check");
            EditLog log; parameter->addListener(&log);
            const juce::MouseEvent event { juce::Desktop::getInstance().getMainMouseSource(), position,
                juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                control, control, now, position, now, 1, false };
            control->mouseDown(event);
            control->setValue(definition->minimum + (definition->maximum - definition->minimum) * 0.6f,
                              juce::sendNotificationSync);
            control->mouseUp(event);
            require(!log.events.empty() && log.events.front() == 'b' && log.events.back() == 'e',
                    "Palette/paper control did not communicate its gesture to the host");
            parameter->setValueNotifyingHost(0.0f);
            require(std::abs(control->getValue() - definition->minimum) < 0.001,
                    "Host undo did not restore palette/paper control");
            parameter->removeListener(&log);
        }
    }
}

// Undo and redo of a snapshot-bank edit leave every snapshot's look as it was,
// and the look being edited (the layer) is the entered snapshot's. The layer
// used to keep the look entered before the undo, and the next save wrote it
// over another snapshot; edits made since the revision began were lost too.
void checkSnapshotUndoKeepsLooks()
{
    LyricVSTAudioProcessor processor;
    const auto glowOf = [&](int slot) { return processor.getBlendBank()->slots[(size_t)slot].look.glow; };
    require(processor.getBlendBank()->slots.size() == 2 && processor.getBlendBank()->activeSlot == 0, "a new project has two snapshots");
    processor.setLayerValue("glow", 0.1f); // The first snapshot's look, edited.
    const float second = glowOf(1);
    const float before = currentRevision(processor);
    auto bank = *processor.getBlendBank();
    bank.slots.emplace_back().look = processor.getDefaultLook();
    processor.setBlendBank(std::move(bank)); // Add a snapshot (one undo step).
    const float added = currentRevision(processor);
    processor.enterBlendSlot(2);
    processor.setLayerValue("glow", 0.9f); // The new one, edited.

    selectRevision(processor, before); // Undo the addition.
    processor.applyPendingContentEdit();
    auto restored = processor.getBlendBank();
    require(restored->slots.size() == 2, "undo removed the added snapshot");
    require(restored->activeSlot == 0, "undo entered the snapshot entered before the addition");
    require(std::abs(processor.getLayerValue("glow") - 0.1f) < 1.0e-6f, "the layer holds the entered snapshot's look after undo");
    require(std::abs(glowOf(1) - second) < 1.0e-6f, "undo left the second snapshot's look alone");

    juce::MemoryBlock saved;
    processor.getStateInformation(saved);
    LyricVSTAudioProcessor reloaded;
    reloaded.setStateInformation(saved.getData(), (int)saved.getSize());
    const auto reloadedBank = reloaded.getBlendBank();
    require(reloadedBank->slots.size() == 2, "the saved project has two snapshots");
    require(std::abs(reloadedBank->slots[0].look.glow - 0.1f) < 1.0e-6f, "the first snapshot kept its edit through undo and save");
    require(std::abs(reloadedBank->slots[1].look.glow - second) < 1.0e-6f,
            "the second snapshot was not overwritten by the undone snapshot's look");

    selectRevision(processor, added); // Redo.
    processor.applyPendingContentEdit();
    require(processor.getBlendBank()->slots.size() == 3 && processor.getBlendBank()->activeSlot == 2, "redo brought the snapshot back, entered");
    require(std::abs(processor.getLayerValue("glow") - 0.9f) < 1.0e-6f, "redo brought back the added snapshot's edit");
    require(std::abs(glowOf(0) - 0.1f) < 1.0e-6f && std::abs(glowOf(1) - second) < 1.0e-6f, "redo left the other snapshots alone");
}

// A look edit undone in a DAW after another snapshot was entered goes back to
// the snapshot it was made in, not into the one entered now. (The host's undo
// sets the parameter's old value with no gesture of the plug-in's.)
void checkLookUndoAcrossSnapshots()
{
    LyricVSTAudioProcessor processor;
    auto* glow = processor.getAPVTS().getParameter("glow");
    require(glow != nullptr, "the look has a glow parameter");
    const auto edit = [&](float value)
    {
        glow->beginChangeGesture();
        glow->setValueNotifyingHost(glow->convertTo0to1(value));
        glow->endChangeGesture();
    };
    const auto hostSets = [&](float value) { glow->setValueNotifyingHost(glow->convertTo0to1(value)); };
    const auto near = [](float a, float b) { return std::abs(a - b) < 1.0e-4f; };
    const float before = glow->convertFrom0to1(glow->getValue());
    edit(0.8f); // In the first snapshot.
    require(near(processor.getLayerValue("glow"), 0.8f), "the edit reaches the first snapshot");
    processor.enterBlendSlot(1);
    const float second = processor.getLayerValue("glow");
    hostSets(before); // The host's undo.
    require(near(processor.getBlendBank()->slots[0].look.glow, before), "undo puts the first snapshot's glow back");
    require(near(processor.getLayerValue("glow"), second), "undo leaves the entered snapshot's glow alone");
    hostSets(0.8f); // Redo.
    require(near(processor.getBlendBank()->slots[0].look.glow, 0.8f) && near(processor.getLayerValue("glow"), second),
            "redo goes back to the first snapshot too");
    // An edit in the entered snapshot, undone: it gets its own glow back,
    // not the first snapshot's (which the host still held).
    edit(0.6f);
    require(near(processor.getLayerValue("glow"), 0.6f), "an edit in the entered snapshot reaches it");
    hostSets(0.8f); // Undo of that edit.
    require(near(processor.getLayerValue("glow"), second) && near(processor.getBlendBank()->slots[0].look.glow, 0.8f),
            "undoing it gives the entered snapshot its own glow back and leaves the first alone");
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    try
    {
        checkCompactHistory();
        checkContentHistory();
        checkConsecutiveScriptCommits();
        checkGuiCommitsAndParameters();
        checkSnapshotUndoKeepsLooks();
        checkLookUndoAcrossSnapshots();
        std::cout << "Host gestures, script commit grouping, split/undo/redo, branches, persistence and parameter undo passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
