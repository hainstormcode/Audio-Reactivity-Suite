#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <vector>
#include <string>

struct LyricEvent
{
    juce::String text;
    double startTime = 0.0; // In seconds
    double duration = 0.0;  // In seconds
    int index = 0;

    bool operator<(const LyricEvent& other) const { return startTime < other.startTime; }
};

class LyricManager
{
public:
    LyricManager();
    ~LyricManager();

    void setLyrics(const juce::String& text);
    void updateTiming(int index, double startTime);
    void clearTiming(int index);
    void clearAllTiming();
    bool splitWords();
    void beginEdit();
    void endEdit();
    struct ScopedEdit
    {
        explicit ScopedEdit(LyricManager& manager) : owner(manager) { owner.beginEdit(); }
        ~ScopedEdit() { owner.endEdit(); }
        LyricManager& owner;
    };
    std::function<void()> onBeforeEdit, onEditEnd;
    std::function<void(bool scriptChanged)> onEditBegin;
    int getFirstUnassignedIndex() const;
    
    const std::vector<LyricEvent>& getEvents() const { return events; }
    std::vector<LyricEvent>& getEditableEvents() { return events; }
    int getActiveLyricIndex(double currentTime) const;
    int getNumEvents() const { return (int)events.size(); }

    void addEvent(int afterIndex, const juce::String& text);
    void removeEvent(int index);
    void updateEventText(int index, const juce::String& text);
    
    void clear();

    // ValueTree for state persistence. Always replaced with a new tree, never
    // mutated in place: the undo history shares these trees between revisions.
    juce::ValueTree state;
    static const inline juce::Identifier StateId { "LyricManager" };
    static const inline juce::Identifier EventId { "LyricEvent" };

    void syncFromState();
    void syncToState();

    std::atomic<int> stateVersion{ 0 };

private:
    std::vector<LyricEvent> events;
    int editDepth = 0;
    bool editChanged = false;
};
