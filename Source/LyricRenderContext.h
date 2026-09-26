#pragma once

#include "LyricManager.h"
#include <limits>
#include <memory>

struct AudioVisualFrame;

// A seekable cue snapshot, shared by preview and offline export. No frame
// history or wall-clock time: a repeated word still gets its own arrival.
struct LyricRenderContext
{
    bool timed = false;
    int cueIndex = 0;
    double elapsed = 0.0;
    double timelineTime = 0.0;
    double duration = 0.0;
    juce::String previousText;
    int previousCueIndex = -1;
    double previousDuration = 0.0; // How long the previous cue was on screen.
    // Song structure: how many earlier script lines match this one (same
    // words, ignoring case and punctuation), and its word count.
    int repeatIndex = 0;
    int wordCount = 0;
    // Host musical time in quarter notes (PPQ), when the DAW provides it.
    double beat = 0.0;
    bool beatValid = false;
    // Recent audio for visualizations (null when none is shown).
    std::shared_ptr<const AudioVisualFrame> audio;

    bool operator==(const LyricRenderContext&) const = default;

    static LyricRenderContext atTime(const std::vector<LyricEvent>& events,
                                     double time, int activeIndex)
    {
        LyricRenderContext context;
        if (activeIndex < 0 || activeIndex >= (int)events.size())
            return context;
        const auto& active = events[(size_t)activeIndex];
        if (active.startTime < 0.0 || time < active.startTime)
            return context;
        context.timed = true;
        context.cueIndex = activeIndex;
        context.elapsed = time - active.startTime;
        context.timelineTime = time;
        double next = std::numeric_limits<double>::max();
        // Match LyricManager's last-eligible-script-row precedence, including
        // equal/out-of-order cue times, rather than assuming sorted events.
        for (int i = 0; i < (int)events.size(); ++i)
        {
            const auto& event = events[(size_t)i];
            if (event.startTime >= 0.0 && event.startTime < active.startTime)
            {
                context.previousText = event.text;
                context.previousCueIndex = i;
                context.previousDuration = active.startTime - event.startTime;
            }
            if (i > activeIndex && event.startTime > active.startTime)
                next = juce::jmin(next, event.startTime);
        }
        if (next != std::numeric_limits<double>::max())
            context.duration = next - active.startTime;
        const auto normalised = normaliseLine(active.text);
        context.wordCount = juce::StringArray::fromTokens(normalised, " ", "").size();
        for (int i = 0; i < activeIndex; ++i)
            if (normaliseLine(events[(size_t)i].text) == normalised)
                ++context.repeatIndex;
        return context;
    }

    // Lowercase words without punctuation, single-spaced.
    static juce::String normaliseLine(const juce::String& text)
    {
        juce::String result;
        bool space = false;
        for (auto c : text.toLowerCase())
        {
            if (juce::CharacterFunctions::isLetterOrDigit(c) || c == '\'')
            {
                if (space && result.isNotEmpty()) result << ' ';
                result << juce::String::charToString(c);
                space = false;
            }
            else if (juce::CharacterFunctions::isWhitespace(c))
                space = true;
        }
        return result.removeCharacters("'");
    }
};
