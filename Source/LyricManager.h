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
    juce::String section;   // Song section this line belongs to ("" none).
    // Word marks: comma-separated word index + flag, e.g. "2e,4h":
    // e emphasise, h hold (Melisma's held word), x hide.
    juce::String marks;

    bool operator<(const LyricEvent& other) const { return startTime < other.startTime; }
};

// A one-shot hit at a moment in the song. Kinds: 0 flash, 1 zoom punch,
// 2 glitch, 3 glow burst (see LookModifiers::applyDrop).
struct DropMarker
{
    double time = 0.0;
    int kind = 0;
    bool operator==(const DropMarker&) const = default;
};

// A point on the plugin's own Blend lane (used instead of DAW automation
// when the lane is followed).
struct BlendKey
{
    double time = 0.0;
    float blend = 0.0f;
    bool operator==(const BlendKey&) const = default;
};

// The Blend lane's value at a time: linear between keys, held beyond them.
inline float blendLaneValueAt(const std::vector<BlendKey>& keys, double time)
{
    if (keys.empty()) return 0.0f;
    if (time <= keys.front().time) return keys.front().blend;
    for (size_t i = 1; i < keys.size(); ++i)
        if (time < keys[i].time)
        {
            const auto& a = keys[i - 1];
            const auto& b = keys[i];
            const double span = b.time - a.time;
            const float t = span > 0.0 ? (float)((time - a.time) / span) : 1.0f;
            return a.blend + (b.blend - a.blend) * t;
        }
    return keys.back().blend;
}

// The flag for word `index` in a marks string (0 if unmarked).
inline juce::juce_wchar wordMark(const juce::String& marks, int index)
{
    if (marks.isEmpty()) return 0;
    for (const auto& token : juce::StringArray::fromTokens(marks, ",", ""))
        if (token.length() >= 2 && token.dropLastCharacters(1).getIntValue() == index
            && token.dropLastCharacters(1).containsOnly("0123456789"))
            return token.getLastCharacter();
    return 0;
}

// `marks` with word `index` set to `flag` (0 clears it).
inline juce::String withWordMark(const juce::String& marks, int index, juce::juce_wchar flag)
{
    juce::StringArray kept;
    for (const auto& token : juce::StringArray::fromTokens(marks, ",", ""))
        if (token.length() >= 2 && token.dropLastCharacters(1).getIntValue() != index)
            kept.add(token);
    if (flag != 0) kept.add(juce::String(index) + juce::String::charToString(flag));
    return kept.joinIntoString(",");
}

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
    void setSection(int index, const juce::String& section);
    void setSections(const juce::StringArray& sectionPerLine);
    void setMarks(int index, const juce::String& marks);
    // Replaces every cue start (and recomputes durations) in one edit.
    void setTimings(const std::vector<double>& startTimes);
    // Splits a line in two at a word boundary; timing is shared in proportion.
    bool splitLine(int index, int wordsInFirst);

    // Arrangement: drop markers and the plugin's Blend lane.
    const std::vector<DropMarker>& getDrops() const { return drops; }
    void setDrops(std::vector<DropMarker> markers);
    const std::vector<BlendKey>& getBlendLane() const { return blendLane; }
    bool isFollowingBlendLane() const { return followBlendLane; }
    void setBlendLane(std::vector<BlendKey> keys, bool follow);
    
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
    std::vector<DropMarker> drops;
    std::vector<BlendKey> blendLane;
    bool followBlendLane = false;
    int editDepth = 0;
    bool editChanged = false;
};
