#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <set>

// The app's undo. In a DAW the host records parameter changes as undo steps,
// and the plug-in's content revision parameters bring script and snapshot
// edits back (see LyricVSTAudioProcessor::applyPendingContentEdit). The app
// has no host, so it records them the same way: the changes made inside one
// gesture (a slider drag), or together in one pass of the message loop (a
// look applied at once), are one step.
class AppUndo final : private juce::AudioProcessorListener, private juce::Timer
{
public:
    explicit AppUndo(juce::AudioProcessor& processor, std::set<juce::String> ignoredParameterIds = { "render_scale" })
        : audioProcessor(processor)
    {
        for (auto* parameter : processor.getParameters())
        {
            parameters.push_back(parameter);
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(parameter);
                withId != nullptr && ignoredParameterIds.count(withId->paramID) > 0)
                ignored.insert(parameter->getParameterIndex());
        }
        resync();
        processor.addListener(this);
        startTimerHz(30);
    }

    ~AppUndo() override
    {
        stopTimer();
        audioProcessor.removeListener(this);
    }

    bool canUndo() const { return !undoSteps.empty() || !open.empty(); }
    bool canRedo() const { return !redoSteps.empty(); }

    bool undo()
    {
        collect(true);
        if (undoSteps.empty()) return false;
        auto step = std::move(undoSteps.back());
        undoSteps.pop_back();
        apply(step, true);
        redoSteps.push_back(std::move(step));
        return true;
    }

    bool redo()
    {
        collect(true);
        if (redoSteps.empty()) return false;
        auto step = std::move(redoSteps.back());
        redoSteps.pop_back();
        apply(step, false);
        undoSteps.push_back(std::move(step));
        return true;
    }

    // Forget the history (a project was opened) and take the current values.
    void clear()
    {
        {
            const juce::ScopedLock lock(pendingLock);
            pending.clear();
        }
        undoSteps.clear();
        redoSteps.clear();
        open.clear();
        openGestures = 0;
        resync();
    }

    // Record what has changed so far (tests; the timer does this).
    void flush() { collect(false); }

    // A save decision cannot wait for the timer or the end of a gesture.
    void flushForSave() { collect(true); }

    // A step was recorded, or the plug-in's other state changed: the project
    // has unsaved changes.
    std::function<void()> onChange;
    // While a step is undone or redone (its values are set with gestures, as
    // a host's undo does not): the plug-in then takes them as an undo's.
    std::function<void(bool replaying)> onReplaying;

private:
    struct Change { int index; float before, after; };
    using Step = std::vector<Change>;
    enum class Kind { value, begin, end, other };
    struct Event { Kind kind; int index; float value; };

    juce::AudioProcessor& audioProcessor;
    std::vector<juce::AudioProcessorParameter*> parameters;
    std::set<int> ignored;
    std::vector<float> known;
    std::vector<Step> undoSteps, redoSteps;
    Step open;
    int openGestures = 0;
    bool applying = false;
    juce::CriticalSection pendingLock;
    std::vector<Event> pending;
    static constexpr size_t maximumSteps = 500;

    void resync()
    {
        known.clear();
        for (auto* parameter : parameters) known.push_back(parameter->getValue());
    }

    void push(Event event)
    {
        // Our own undo and redo come straight back here: not new steps.
        if (applying && juce::MessageManager::getInstanceWithoutCreating() != nullptr
            && juce::MessageManager::getInstanceWithoutCreating()->isThisTheMessageThread())
            return;
        const juce::ScopedLock lock(pendingLock);
        pending.push_back(event);
    }

    void audioProcessorParameterChanged(juce::AudioProcessor*, int index, float value) override { push({ Kind::value, index, value }); }
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int index) override { push({ Kind::begin, index, 0.0f }); }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int index) override { push({ Kind::end, index, 0.0f }); }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override
    {
        if (details.nonParameterStateChanged) push({ Kind::other, -1, 0.0f });
    }

    void timerCallback() override { collect(false); }

    void collect(bool closeOpenStep)
    {
        std::vector<Event> events;
        {
            const juce::ScopedLock lock(pendingLock);
            events.swap(pending);
        }
        bool otherChange = false;
        for (const auto& event : events)
        {
            if (event.kind == Kind::other) { otherChange = true; continue; }
            if (event.index < 0 || event.index >= (int)known.size()) continue;
            if (event.kind == Kind::begin) { ++openGestures; continue; }
            if (event.kind == Kind::end) { openGestures = juce::jmax(0, openGestures - 1); continue; }
            auto& before = known[(size_t)event.index];
            if (ignored.count(event.index) > 0 || std::abs(event.value - before) < 1.0e-7f)
            {
                before = event.value;
                continue;
            }
            auto existing = std::find_if(open.begin(), open.end(), [&](const Change& c) { return c.index == event.index; });
            if (existing == open.end()) open.push_back({ event.index, before, event.value });
            else existing->after = event.value;
            before = event.value;
        }
        if (!open.empty() && (openGestures == 0 || closeOpenStep))
        {
            open.erase(std::remove_if(open.begin(), open.end(), [](const Change& c) { return std::abs(c.after - c.before) < 1.0e-7f; }),
                       open.end());
            if (!open.empty())
            {
                undoSteps.push_back(std::move(open));
                if (undoSteps.size() > maximumSteps) undoSteps.erase(undoSteps.begin());
                redoSteps.clear();
                otherChange = true;
            }
            open.clear();
            if (closeOpenStep) openGestures = 0;
        }
        if (otherChange && onChange) onChange();
    }

    void apply(const Step& step, bool backwards)
    {
        applying = true;
        if (onReplaying) onReplaying(true);
        const auto set = [this](const Change& change, float value)
        {
            auto* parameter = parameters[(size_t)change.index];
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(value);
            parameter->endChangeGesture();
            known[(size_t)change.index] = value;
        };
        if (backwards)
            for (auto it = step.rbegin(); it != step.rend(); ++it) set(*it, it->before);
        else
            for (const auto& change : step) set(change, change.after);
        if (onReplaying) onReplaying(false);
        applying = false;
        if (onChange) onChange();
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AppUndo)
};
