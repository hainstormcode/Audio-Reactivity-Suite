#include "LyricManager.h"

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
        if (index > 0)
        {
            events[index - 1].duration = startTime - events[index - 1].startTime;
        }

        // Update own duration from the next assigned event, if any
        if (index + 1 < (int)events.size() && events[index + 1].startTime >= 0.0)
        {
            events[index].duration = events[index + 1].startTime - startTime;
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
        next.addChild(evTree, -1, nullptr);
    }
    if (next.isEquivalentTo(state))
        return;
    if (!editChanged && onEditBegin)
    {
        bool scriptChanged = next.getNumChildren() != state.getNumChildren();
        for (int i = 0; !scriptChanged && i < next.getNumChildren(); ++i)
            scriptChanged = next.getChild(i).getProperty("text") != state.getChild(i).getProperty("text");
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
    if (onBeforeEdit) onBeforeEdit();
    std::vector<LyricEvent> words;
    bool changed = false;
    for (const auto& event : events)
    {
        auto tokens = juce::StringArray::fromTokens(event.text, false);
        tokens.removeEmptyStrings();
        if (tokens.size() <= 1)
        {
            auto copy = event;
            copy.index = (int)words.size();
            words.push_back(copy);
            continue;
        }
        changed = true;
        // A line's timestamp cannot describe its individual words. Leave
        // newly split words untimed; Undo restores the original exact timing.
        for (const auto& token : tokens)
            words.push_back({ token, -1.0, 0.0, (int)words.size() });
    }
    if (!changed) return false;
    events = std::move(words);
    syncToState();
    return true;
}

void LyricManager::syncFromState()
{
    events.clear();
    for (int i = 0; i < state.getNumChildren(); ++i)
    {
        auto child = state.getChild(i);
        LyricEvent ev;
        ev.text = child.getProperty("text");
        ev.startTime = child.getProperty("startTime");
        ev.duration = child.getProperty("duration");
        ev.index = child.getProperty("index");
        events.push_back(ev);
    }
    stateVersion.fetch_add(1);
}
