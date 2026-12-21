#include "LyricManager.h"
#include <algorithm>
#include <cmath>
#include <limits>

LyricManager::LyricManager() : state(StateId)
{
}

LyricManager::~LyricManager()
{
}

void LyricManager::setLyrics(const juce::String& text)
{
    if (onBeforeEdit) onBeforeEdit();
    events.clear();
    auto lines = juce::StringArray::fromLines(text);
    
    int index = 0;
    for (auto& line : lines)
    {
        auto words = juce::StringArray::fromTokens(line, " ", "");
        for (auto& word : words)
        {
            if (word.trim().isNotEmpty())
            {
                LyricEvent ev;
                ev.text = word;
                ev.startTime = -1.0;
                ev.duration = 0.0;
                ev.index = index++;
                events.push_back(ev);
            }
        }
    }
    syncToState();
}

void LyricManager::updateTiming(int index, double startTime)
{
    if (onBeforeEdit) onBeforeEdit();
    if (index >= 0 && index < (int)events.size())
    {
        events[index].startTime = startTime;
        
        // Update duration of previous event
        // (Only a timed one that starts before this: otherwise its length
        // is not this line's to say.)
        if (index > 0 && events[index - 1].startTime >= 0.0 && startTime >= events[index - 1].startTime)
        {
            events[index - 1].duration = startTime - events[index - 1].startTime;
        }

        // Update own duration from the next assigned event, if any
        if (index + 1 < (int)events.size() && events[index + 1].startTime >= 0.0)
        {
            events[index].duration = juce::jmax(0.0, events[index + 1].startTime - startTime);
        }

        syncToState();
    }
}

void LyricManager::clearTiming(int index)
{
    if (onBeforeEdit) onBeforeEdit();
    if (index >= 0 && index < (int)events.size())
    {
        events[index].startTime = -1.0;
        events[index].duration = 0.0;

        // Bridge the previous event's duration to the next assigned event, if any
        if (index > 0 && events[index - 1].startTime >= 0.0)
        {
            double nextStart = -1.0;
            for (int j = index; j < (int)events.size(); ++j)
            {
                if (events[j].startTime >= 0.0)
                {
                    nextStart = events[j].startTime;
                    break;
                }
            }
            events[index - 1].duration = (nextStart >= 0.0)
                ? nextStart - events[index - 1].startTime
                : 0.0;
        }

        syncToState();
    }
}

void LyricManager::clearAllTiming()
{
    if (onBeforeEdit) onBeforeEdit();
    for (auto& ev : events)
    {
        ev.startTime = -1.0;
        ev.duration = 0.0;
    }
    syncToState();
}

int LyricManager::getFirstUnassignedIndex() const
{
    for (int i = 0; i < (int)events.size(); ++i)
        if (events[i].startTime < 0.0)
            return i;
    return -1;
}

int LyricManager::getActiveLyricIndex(double currentTime) const
{
    if (events.empty()) return -1;
    
    int result = -1;
    for (int i = 0; i < (int)events.size(); ++i)
    {
        if (events[i].startTime >= 0.0 && currentTime >= events[i].startTime)
            result = i;
    }
    
    return result;
}

void LyricManager::clear()
{
    if (onBeforeEdit) onBeforeEdit();
    events.clear();
    syncToState();
}

void LyricManager::addEvent(int afterIndex, const juce::String& text)
{
    if (onBeforeEdit) onBeforeEdit();
    LyricEvent ev;
    ev.text = text;
    ev.startTime = -1.0;
    ev.duration = 0.0;

    if (afterIndex >= 0 && afterIndex < (int)events.size())
    {
        ev.index = afterIndex + 1;
        events.insert(events.begin() + afterIndex + 1, ev);
    }
    else
    {
        ev.index = (int)events.size();
        events.push_back(ev);
    }

    for (int i = 0; i < (int)events.size(); ++i)
        events[i].index = i;

    syncToState();
}

void LyricManager::pasteLines(const juce::StringArray& lines, int replaceRow)
{
    if (lines.isEmpty()) return;
    if (editDepth == 0 && onBeforeEdit) onBeforeEdit();
    if (replaceRow < -1 || replaceRow >= getNumEvents()) return;
    const int first = replaceRow < 0 ? getNumEvents() : replaceRow + 1;
    const int skip = replaceRow < 0 ? 0 : 1;
    if (skip != 0) events[(size_t)replaceRow].text = lines[0];
    const int added = lines.size() - skip;
    if (added > 0)
    {
        LyricEvent untimed;
        untimed.startTime = -1.0;
        events.insert(events.begin() + first, (size_t)added, untimed);
        for (int i = first; i < getNumEvents(); ++i)
        {
            auto& event = events[(size_t)i];
            event.index = i;
            if (i - first < added) event.text = lines[skip + i - first];
        }
    }
    syncToState();
}

void LyricManager::removeEvent(int index)
{
    if (onBeforeEdit) onBeforeEdit();
    if (index >= 0 && index < (int)events.size())
    {
        events.erase(events.begin() + index);
        for (int i = 0; i < (int)events.size(); ++i)
            events[i].index = i;
        syncToState();
    }
}

void LyricManager::updateEventText(int index, const juce::String& text)
{
    if (onBeforeEdit) onBeforeEdit();
    if (index >= 0 && index < (int)events.size())
    {
        events[index].text = text;
        syncToState();
    }
}

void LyricManager::syncToState()
{
    juce::ValueTree next(StateId);
    for (const auto& ev : events)
    {
        juce::ValueTree evTree(EventId);
        evTree.setProperty("text", ev.text, nullptr);
        evTree.setProperty("startTime", ev.startTime, nullptr);
        evTree.setProperty("duration", ev.duration, nullptr);
        evTree.setProperty("index", ev.index, nullptr);
        if (ev.section.isNotEmpty()) evTree.setProperty("section", ev.section, nullptr);
        if (ev.marks.isNotEmpty()) evTree.setProperty("marks", ev.marks, nullptr);
        if (ev.id.isNotEmpty()) evTree.setProperty("id", ev.id, nullptr);
        next.addChild(evTree, -1, nullptr);
    }
    for (const auto& drop : drops)
    {
        juce::ValueTree tree("Drop");
        tree.setProperty("time", drop.time, nullptr);
        tree.setProperty("kind", drop.kind, nullptr);
        next.addChild(tree, -1, nullptr);
    }
    for (const auto& key : blendLane)
    {
        juce::ValueTree tree("BlendKey");
        tree.setProperty("time", key.time, nullptr);
        tree.setProperty("blend", key.blend, nullptr);
        next.addChild(tree, -1, nullptr);
    }
    if (next.isEquivalentTo(state))
        return;
    if (!editChanged && onEditBegin)
    {
        bool scriptChanged = next.getNumChildren() != state.getNumChildren();
        for (int i = 0; !scriptChanged && i < next.getNumChildren(); ++i)
            scriptChanged = next.getChild(i).getType() != state.getChild(i).getType()
                         || next.getChild(i).getProperty("text") != state.getChild(i).getProperty("text");
        onEditBegin(scriptChanged);
    }
    editChanged = true;
    state = next;
    stateVersion.fetch_add(1);
    if (editDepth == 0)
    {
        editChanged = false;
        if (onEditEnd) onEditEnd();
    }
}

void LyricManager::beginEdit()
{
    if (onBeforeEdit) onBeforeEdit();
    ++editDepth;
}

void LyricManager::endEdit()
{
    if (editDepth > 0 && --editDepth == 0 && editChanged)
    {
        editChanged = false;
        if (onEditEnd) onEditEnd();
    }
}

bool LyricManager::splitWords()
{
    std::vector<int> all;
    for (int i = 0; i < (int)events.size(); ++i) all.push_back(i);
    return splitWords(all);
}

bool LyricManager::splitWords(const std::vector<int>& lines, std::vector<int>* produced)
{
    if (onBeforeEdit) onBeforeEdit();
    if (produced != nullptr) produced->clear();
    std::vector<LyricEvent> words;
    bool changed = false;
    for (int i = 0; i < (int)events.size(); ++i)
    {
        const auto& event = events[(size_t)i];
        const bool chosen = std::find(lines.begin(), lines.end(), i) != lines.end();
        auto tokens = juce::StringArray::fromTokens(event.text, false);
        tokens.removeEmptyStrings();
        if (!chosen || tokens.size() <= 1)
        {
            if (chosen && produced != nullptr) produced->push_back((int)words.size());
            auto copy = event;
            copy.index = (int)words.size();
            words.push_back(copy);
            continue;
        }
        changed = true;
        // A line's timestamp cannot describe its individual words. Leave
        // newly split words untimed; Undo restores the original exact timing.
        // The first word keeps the line's chunk (Timing Lab), so its look;
        // the others get chunks of their own with that look.
        for (const auto& token : tokens)
        {
            if (produced != nullptr) produced->push_back((int)words.size());
            LyricEvent word { token, -1.0, 0.0, (int)words.size() };
            if (&token == &tokens.getReference(0)) word.id = event.id;
            word.section = event.section;
            words.push_back(word);
        }
    }
    if (!changed) return false;
    events = std::move(words);
    syncToState();
    return true;
}

void LyricManager::syncFromState()
{
    events.clear();
    drops.clear();
    blendLane.clear();
    // The state comes from a saved project, which may be damaged or made by
    // hand: a time that is not a number ("nan", "inf") is no time, and one
    // beyond any song (-1e9, 1e308) is brought within one: the timeline
    // draws at it, and at such a place its drawing overflowed.
    const auto number = [](const juce::var& value, double fallback)
    {
        const double read = value.isVoid() ? fallback : (double)value;
        return std::isfinite(read) ? read : fallback;
    };
    constexpr double longest = 1.0e6; // Seconds (eleven days).
    const auto time = [&](const juce::var& value) { return juce::jlimit(0.0, longest, number(value, 0.0)); };
    for (int i = 0; i < state.getNumChildren(); ++i)
    {
        auto child = state.getChild(i);
        if (child.hasType("Drop"))
        {
            drops.push_back({ time(child.getProperty("time")), (int)child.getProperty("kind", 0) });
            continue;
        }
        if (child.hasType("BlendKey"))
        {
            blendLane.push_back({ time(child.getProperty("time")),
                                  juce::jlimit(0.0f, 1.0f, (float)number(child.getProperty("blend"), 0.0)) });
            continue;
        }
        if (!child.hasType(EventId)) continue;
        LyricEvent ev;
        ev.text = child.getProperty("text");
        const double start = number(child.getProperty("startTime"), -1.0);
        ev.startTime = start < 0.0 ? -1.0 : juce::jmin(start, longest); // (Negative: untimed.)
        ev.duration = time(child.getProperty("duration"));
        ev.index = (int)events.size();
        ev.section = child.getProperty("section").toString();
        ev.marks = child.getProperty("marks").toString();
        ev.id = child.getProperty("id").toString();
        events.push_back(ev);
    }
    stateVersion.fetch_add(1);
}

void LyricManager::setSection(int index, const juce::String& section)
{
    if (onBeforeEdit) onBeforeEdit();
    if (index < 0 || index >= (int)events.size()) return;
    events[(size_t)index].section = section;
    syncToState();
}

void LyricManager::setSections(const juce::StringArray& sectionPerLine)
{
    if (onBeforeEdit) onBeforeEdit();
    for (int i = 0; i < (int)events.size() && i < sectionPerLine.size(); ++i)
        events[(size_t)i].section = sectionPerLine[i];
    syncToState();
}

void LyricManager::setMarks(int index, const juce::String& marks)
{
    if (onBeforeEdit) onBeforeEdit();
    if (index < 0 || index >= (int)events.size()) return;
    events[(size_t)index].marks = marks;
    syncToState();
}

void LyricManager::setTimings(const std::vector<double>& startTimes)
{
    if (onBeforeEdit) onBeforeEdit();
    for (size_t i = 0; i < events.size() && i < startTimes.size(); ++i)
        events[i].startTime = startTimes[i];
    // Each timed cue lasts until the next timed one.
    for (size_t i = 0; i < events.size(); ++i)
    {
        events[i].duration = 0.0;
        if (events[i].startTime < 0.0) continue;
        for (size_t j = i + 1; j < events.size(); ++j)
            if (events[j].startTime >= 0.0) { events[i].duration = events[j].startTime - events[i].startTime; break; }
    }
    syncToState();
}

int LyricManager::quantize(const std::vector<int>& lines, const BeatGrid& grid, double* stepUsed, int* keptCount)
{
    if (stepUsed != nullptr) *stepUsed = 1.0;
    if (keptCount != nullptr) *keptCount = 0;
    const double beat = grid.beatLength();
    if (!(beat > 0.0)) return 0;
    if (onBeforeEdit) onBeforeEdit(); // A pending edit lands first.
    const int count = (int)events.size();
    std::vector<bool> chosen((size_t)count, false);
    for (const int line : lines)
        if (line >= 0 && line < count && events[(size_t)line].startTime >= 0.0) chosen[(size_t)line] = true;
    const auto nextTimed = [&](int i)
    {
        for (int j = i + 1; j < count; ++j)
            if (events[(size_t)j].startTime >= 0.0) return j;
        return -1;
    };
    const auto touches = [](double end, double start) { return std::abs(end - start) < 1.0e-6; };
    // Each cue's start and duration on a grid `step` apart.
    using Timings = std::vector<std::pair<double, double>>;
    const auto onGrid = [&](double step)
    {
        Timings timings;
        for (const auto& event : events) timings.emplace_back(event.startTime, event.duration);
        for (int i = 0; i < count; ++i)
        {
            if (!chosen[(size_t)i]) continue;
            const auto& event = events[(size_t)i];
            const double start = grid.snap(event.startTime, step);
            timings[(size_t)i].first = start;
            if (event.duration > 0.0)
            {
                // Ending where the next line starts, it goes on doing so: snapped
                // with it, or kept there when that line is not quantized.
                const int next = nextTimed(i);
                const double oldEnd = event.startTime + event.duration;
                double end = grid.snap(oldEnd, step);
                if (next >= 0 && !chosen[(size_t)next] && touches(oldEnd, events[(size_t)next].startTime)) end = oldEnd;
                timings[(size_t)i].second = end > start + 1.0e-6 ? end - start : step;
            }
        }
        // A line not quantized that ended where a quantized one started ends where it starts now.
        for (int i = 0; i < count; ++i)
        {
            if (chosen[(size_t)i] || events[(size_t)i].startTime < 0.0) continue;
            const int next = nextTimed(i);
            if (next < 0 || !chosen[(size_t)next] || !touches(events[(size_t)i].startTime + events[(size_t)i].duration, events[(size_t)next].startTime)) continue;
            const double length = timings[(size_t)next].first - events[(size_t)i].startTime;
            if (length > 1.0e-6) timings[(size_t)i].second = length;
        }
        return timings;
    };
    // A timed cue shows when no later line starts at or before it (the
    // preview and the export show the last line that has started).
    const auto hidden = [&](const Timings& timings)
    {
        std::vector<bool> result((size_t)count, false);
        double earliestLater = std::numeric_limits<double>::infinity();
        for (int i = count - 1; i >= 0; --i)
        {
            const double start = timings[(size_t)i].first;
            if (start < 0.0) continue;
            result[(size_t)i] = earliestLater <= start;
            earliestLater = juce::jmin(earliestLater, start);
        }
        return result;
    };
    Timings original;
    for (const auto& event : events) original.emplace_back(event.startTime, event.duration);
    const auto hiddenBefore = hidden(original);
    const auto hidesNone = [&](const Timings& timings)
    {
        const auto after = hidden(timings);
        for (int i = 0; i < count; ++i)
            if (after[(size_t)i] && !hiddenBefore[(size_t)i]) return false;
        return true;
    };
    // The beat, or the coarsest of its halves to a sixteenth that hides nothing.
    double fraction = 1.0;
    auto timings = onGrid(beat);
    while (!hidesNone(timings) && fraction > 1.0 / 16.0 + 1.0e-9)
    {
        fraction *= 0.5;
        timings = onGrid(beat * fraction);
    }
    // Still a hidden line: the lines in its way keep their own times, until
    // none is hidden (the times as they were hid none).
    int kept = 0;
    for (bool changed = true; changed;)
    {
        changed = false;
        const auto after = hidden(timings);
        for (int i = 0; i < count; ++i)
        {
            if (!after[(size_t)i] || hiddenBefore[(size_t)i]) continue;
            // `i` is hidden by later lines starting at or before it: it and
            // those keep their times.
            for (int j = i; j < count; ++j)
                if ((j == i || (timings[(size_t)j].first >= 0.0 && timings[(size_t)j].first <= timings[(size_t)i].first))
                    && chosen[(size_t)j] && timings[(size_t)j] != original[(size_t)j])
                {
                    timings[(size_t)j] = original[(size_t)j];
                    ++kept;
                    changed = true;
                }
        }
    }
    if (stepUsed != nullptr) *stepUsed = fraction;
    if (keptCount != nullptr) *keptCount = kept;
    int moved = 0;
    for (int i = 0; i < count; ++i)
        if (chosen[(size_t)i] && (std::abs(timings[(size_t)i].first - events[(size_t)i].startTime) > 1.0e-9
                                  || std::abs(timings[(size_t)i].second - events[(size_t)i].duration) > 1.0e-9))
            ++moved;
    if (moved == 0) return 0;
    for (int i = 0; i < count; ++i)
    {
        events[(size_t)i].startTime = timings[(size_t)i].first;
        events[(size_t)i].duration = timings[(size_t)i].second;
    }
    syncToState();
    return moved;
}

bool LyricManager::splitLine(int index, int wordsInFirst)
{
    return splitLines({ { index, wordsInFirst } });
}

bool LyricManager::splitLines(const std::vector<std::pair<int, int>>& splits, std::vector<int>* produced)
{
    if (onBeforeEdit) onBeforeEdit();
    if (produced != nullptr) produced->clear();
    // From the last line up, so the lines still to split keep their places.
    auto order = splits;
    std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<int> done; // The lines split, where they were.
    for (const auto& split : order)
    {
        const int index = split.first;
        if (index < 0 || index >= (int)events.size()
            || std::find(done.begin(), done.end(), index) != done.end()) continue;
        auto words = juce::StringArray::fromTokens(events[(size_t)index].text, false);
        words.removeEmptyStrings();
        if (words.size() < 2) continue;
        const int wordsInFirst = juce::jlimit(1, words.size() - 1, split.second);
        auto first = events[(size_t)index], second = first;
        first.text = words.joinIntoString(" ", 0, wordsInFirst);
        second.text = words.joinIntoString(" ", wordsInFirst, words.size() - wordsInFirst);
        // Marks follow their words into the second line.
        first.marks = second.marks = {};
        for (int w = 0; w < words.size(); ++w)
            if (const auto flag = wordMark(events[(size_t)index].marks, w); flag != 0)
            {
                if (w < wordsInFirst) first.marks = withWordMark(first.marks, w, flag);
                else second.marks = withWordMark(second.marks, w - wordsInFirst, flag);
            }
        if (first.startTime >= 0.0 && first.duration > 0.0)
        {
            // Time shared by character count, as a sung line roughly is.
            const double share = (double)first.text.length() / (double)juce::jmax(1, first.text.length() + second.text.length());
            second.startTime = first.startTime + first.duration * share;
            second.duration = first.duration - (second.startTime - first.startTime);
            first.duration = second.startTime - first.startTime;
        }
        else
        {
            second.startTime = -1.0;
            second.duration = 0.0;
        }
        events[(size_t)index] = first;
        events.insert(events.begin() + index + 1, second);
        done.push_back(index);
    }
    if (done.empty()) return false;
    for (int i = 0; i < (int)events.size(); ++i)
        events[(size_t)i].index = i;
    if (produced != nullptr)
    {
        // Each split line is two now, moved down one by each split above it.
        std::sort(done.begin(), done.end());
        for (size_t k = 0; k < done.size(); ++k)
        {
            produced->push_back(done[k] + (int)k);
            produced->push_back(done[k] + (int)k + 1);
        }
    }
    syncToState();
    return true;
}

void LyricManager::setDrops(std::vector<DropMarker> markers)
{
    if (onBeforeEdit) onBeforeEdit();
    std::sort(markers.begin(), markers.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
    drops = std::move(markers);
    syncToState();
}

void LyricManager::setBlendLane(std::vector<BlendKey> keys)
{
    if (onBeforeEdit) onBeforeEdit();
    std::sort(keys.begin(), keys.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
    blendLane = std::move(keys);
    syncToState();
}
