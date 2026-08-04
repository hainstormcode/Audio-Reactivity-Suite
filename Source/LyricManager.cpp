#include "LyricManager.h"

LyricManager::LyricManager() : state(StateId)
{
}

LyricManager::~LyricManager()
{
}

void LyricManager::setLyrics(const juce::String& text)
{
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
    events.clear();
    syncToState();
}

void LyricManager::addEvent(int afterIndex, const juce::String& text)
{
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
    if (index >= 0 && index < (int)events.size())
    {
        events[index].text = text;
        syncToState();
    }
}

void LyricManager::syncToState()
{
    state.removeAllChildren(nullptr);
    for (const auto& ev : events)
    {
        juce::ValueTree evTree(EventId);
        evTree.setProperty("text", ev.text, nullptr);
        evTree.setProperty("startTime", ev.startTime, nullptr);
        evTree.setProperty("duration", ev.duration, nullptr);
        evTree.setProperty("index", ev.index, nullptr);
        state.addChild(evTree, -1, nullptr);
    }
    stateVersion.fetch_add(1);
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
