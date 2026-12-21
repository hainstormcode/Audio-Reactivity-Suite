#pragma once

#include "PluginProcessor.h"

// The app's undo: the project's (TimingProject keeps every edit in one
// UndoManager, grouped into steps: one pass of the message loop, or one
// gesture). `onChange` hears every edit, undo and redo (the app marks the
// project as changed); playing never is one.
class AppUndo final : private juce::ChangeListener
{
public:
    explicit AppUndo(LyricVSTAudioProcessor& owner) : processor(owner), lastVersion(owner.getProject().getVersion())
    {
        processor.getProject().addChangeListener(this);
    }

    ~AppUndo() override { processor.getProject().removeChangeListener(this); }

    bool canUndo() const { return processor.getProject().getUndoManager().canUndo(); }
    bool canRedo() const { return processor.getProject().getUndoManager().canRedo(); }

    bool undo()
    {
        auto& undoManager = processor.getProject().getUndoManager();
        undoManager.beginNewTransaction();
        return undoManager.undo();
    }

    bool redo()
    {
        auto& undoManager = processor.getProject().getUndoManager();
        undoManager.beginNewTransaction();
        return undoManager.redo();
    }

    // A fresh history (a project just opened).
    void clear()
    {
        processor.getProject().getUndoManager().clearUndoHistory();
        lastVersion = processor.getProject().getVersion();
    }

    std::function<void()> onChange;

    // A save prompt can precede the asynchronous project notification.
    void flushForSave()
    {
        const int version = processor.getProject().getVersion();
        if (version == lastVersion) return;
        lastVersion = version;
        if (onChange) onChange();
    }

private:
    LyricVSTAudioProcessor& processor;
    int lastVersion = 0;

    void changeListenerCallback(juce::ChangeBroadcaster*) override { flushForSave(); }
};
