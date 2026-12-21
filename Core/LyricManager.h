#pragma once

#include "BeatGrid.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include "AppMode.h"
#include <atomic>
#include <vector>
#include <string>
#include <map>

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
    // Timing Lab: the lyric chunk (clip) this line is in its project; empty
    // for a line just written (it gets a chunk of its own).
    juce::String id;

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

// A point on the app's Blend lane (the app has no DAW to automate Blend).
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

// Script helpers -------------------------------------------------------------------

// Characters per second a timed line asks the viewer to read (0 if untimed).
inline double readingSpeed(const LyricEvent& event)
{
    if (event.startTime < 0.0 || event.duration <= 0.05) return 0.0;
    return (double)event.text.trim().length() / event.duration;
}

// Comfortable limits: faster than this, or longer than this, is hard to read.
inline constexpr double comfortableCharactersPerSecond = 20.0;
inline constexpr int comfortableLineLength = 48;

inline bool isHardToRead(const LyricEvent& event)
{
    return readingSpeed(event) > comfortableCharactersPerSecond
        || event.text.trim().length() > comfortableLineLength;
}

// Words in the first half when a line is split in two (by characters, at a
// word boundary); 0 if it cannot be split.
inline int balancedSplit(const juce::String& text)
{
    auto words = juce::StringArray::fromTokens(text, false);
    words.removeEmptyStrings();
    if (words.size() < 2) return 0;
    const int total = words.joinIntoString(" ").length();
    int best = 1, bestDifference = total, length = 0;
    for (int k = 1; k < words.size(); ++k)
    {
        length += words[k - 1].length() + (k > 1 ? 1 : 0);
        const int difference = std::abs(total - 2 * length);
        if (difference < bestDifference) { bestDifference = difference; best = k; }
    }
    return best;
}

// Sections suggested from the script: runs of repeated lines are the
// chorus, the other runs verses (a late short run between choruses is the
// bridge). Empty when nothing repeats.
inline juce::StringArray suggestSections(const std::vector<LyricEvent>& events)
{
    const auto normalise = [](const juce::String& text)
    {
        return text.toLowerCase().retainCharacters("abcdefghijklmnopqrstuvwxyz0123456789 ").trim();
    };
    std::map<juce::String, int> counts;
    for (const auto& event : events) ++counts[normalise(event.text)];
    std::vector<bool> repeated;
    bool any = false;
    for (const auto& event : events)
    {
        const bool isRepeated = counts[normalise(event.text)] >= 2 && normalise(event.text).isNotEmpty();
        repeated.push_back(isRepeated);
        any = any || isRepeated;
    }
    juce::StringArray result;
    if (!any) return result;
    // Runs of equal "repeated" state.
    struct Run { size_t start, end; bool chorus; };
    std::vector<Run> runs;
    for (size_t i = 0; i < events.size(); ++i)
        if (runs.empty() || runs.back().chorus != repeated[i]) runs.push_back({ i, i + 1, repeated[i] });
        else runs.back().end = i + 1;
    int verse = 0, choruses = 0;
    for (size_t r = 0; r < runs.size(); ++r)
    {
        const auto& run = runs[r];
        juce::String name;
        if (run.chorus) { name = "Chorus"; ++choruses; }
        else if (choruses >= 2 && run.end - run.start <= 4 && r + 1 < runs.size()) name = "Bridge";
        else if (choruses >= 1 && r + 1 == runs.size() && run.end - run.start <= 2) name = "Outro";
        else name = "Verse " + juce::String(++verse);
        for (size_t i = run.start; i < run.end; ++i) result.add(name);
    }
    return result;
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
    // Every line's words onto lines of their own; or only `lines`' (others
    // stay as they are). `produced` gets the lines they became. One edit.
    bool splitWords();
    bool splitWords(const std::vector<int>& lines, std::vector<int>* produced = nullptr);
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
    // Replace one row with the first line and insert the rest, or append
    // all lines when no row is supplied. Existing timed events keep their metadata.
    void pasteLines(const juce::StringArray& lines, int replaceRow = -1);
    void removeEvent(int index);
    void updateEventText(int index, const juce::String& text);
    void setSection(int index, const juce::String& section);
    void setSections(const juce::StringArray& sectionPerLine);
    void setMarks(int index, const juce::String& marks);
    // Replaces every cue start (and recomputes durations) in one edit.
    void setTimings(const std::vector<double>& startTimes);
    // Moves `lines`' timed cues onto the grid's nearest beats, their starts
    // and ends (a cue that would end where it starts lasts a beat), as one
    // edit. Lines that touched still touch: a neighbour left as it is ends
    // where a quantized line now starts, and a quantized line ending where
    // an unquantized one starts keeps that end. Returns how many moved.
    // No line that shows is hidden by it (two cues on one beat: the earlier
    // never shows): the grid is then halved until none is, to a sixteenth of
    // a beat (`step`: the one used, in beats), and a line that still cannot
    // keep its place keeps its time (`kept`: how many did).
    int quantize(const std::vector<int>& lines, const BeatGrid& grid, double* step = nullptr, int* kept = nullptr);
    // Splits a line in two at a word boundary; timing is shared in proportion.
    bool splitLine(int index, int wordsInFirst);
    // Several lines split at once ({ line, words in its first half }), as
    // one edit (one undo). `produced` gets the lines they became.
    bool splitLines(const std::vector<std::pair<int, int>>& splits, std::vector<int>* produced = nullptr);

    // Arrangement: drop markers and (in the apps) the Blend lane.
    const std::vector<DropMarker>& getDrops() const { return drops; }
    void setDrops(std::vector<DropMarker> markers);
    const std::vector<BlendKey>& getBlendLane() const { return blendLane; }
    // Only the apps have a Blend lane (Blend follows it, there being no DAW to
    // automate it); in a DAW, Blend is the host's own automation.
    bool isFollowingBlendLane() const { return AppMode::isStandalone(); }
    void setBlendLane(std::vector<BlendKey> keys);
    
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
    int editDepth = 0;
    bool editChanged = false;
};
