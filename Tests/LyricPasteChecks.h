#pragma once

#include "../Core/LyricLineEditor.h"
#include <stdexcept>
#include <iostream>

inline void checkLyricPaste()
{
    const auto check = [](bool ok, const char* message) { if (!ok) throw std::runtime_error(message); };
    LyricManager manager;
    manager.pasteLines({ "Before", "Keep old ending", "After" });
    auto& events = manager.getEditableEvents();
    events[1].startTime = 2.0;
    events[1].section = "Verse";
    events[1].marks = "1h";
    events[1].id = "original";
    events[2].startTime = 5.0;
    manager.syncToState();
    LyricLineEditorComponent editor;
    editor.setSize(480, 380);
    editor.setLyricManager(&manager);
    juce::TextEditor* middle = nullptr;
    juce::TextEditor* add = nullptr;
    std::function<void(juce::Component&)> find = [&](juce::Component& c)
    {
        if (auto* row = dynamic_cast<juce::TextEditor*>(&c))
        {
            if (row->getText() == "Keep old ending") middle = row;
            if (row->getTextToShowWhenEmpty().startsWith("Add or paste")) add = row;
        }
        for (auto* child : c.getChildren()) find(*child);
    };
    find(editor);
    check(middle && add, "find paste targets");
    int edits = 0;
    manager.onEditEnd = [&] { ++edits; };
    const int before = manager.stateVersion.load();
    middle->setHighlightedRegion({ 5, 8 });
    middle->insertTextAtCaret("first\r\n\nsecond\nthird");
    check(edits == 1 && manager.stateVersion.load() == before + 1 && manager.getNumEvents() == 5,
          "middle paste publishes one change");
    check(events[1].text == "Keep first" && events[1].startTime == 2.0 && events[1].section == "Verse"
              && events[1].marks == "1h" && events[1].id == "original", "original timing and metadata survive");
    check(events[2].startTime == -1.0 && events[2].id.isEmpty() && events[3].text == "third ending"
              && events[4].text == "After" && events[4].startTime == 5.0 && editor.getSelectedRow() == 3,
          "suffix, selection and following timings survive middle paste");
    add->insertTextAtCaret(" one \n two ");
    editor.commitPendingText();
    check(edits == 2 && events.size() == 7 && events.back().text == "two", "append paste in one change");
    for (int i = 0; i < manager.getNumEvents(); ++i) check(events[(size_t)i].index == i, "consecutive indices");

    LyricManager bulk;
    juce::StringArray lines;
    for (int i = 0; i < 1000; ++i) lines.add("line " + juce::String(i));
    const auto version = bulk.stateVersion.load();
    const auto start = juce::Time::getMillisecondCounterHiRes();
    bulk.pasteLines(lines);
    const auto elapsed = juce::Time::getMillisecondCounterHiRes() - start;
    check(bulk.stateVersion.load() == version + 1 && bulk.getNumEvents() == 1000, "one publication for a thousand lines");
    std::cout << "Passed: timed middle and end paste. Model-only 1,000-line insertion in " << elapsed << " ms\n";
}
