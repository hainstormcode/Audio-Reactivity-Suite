#pragma once

#include "LyricManager.h"
#include <limits>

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
        return context;
    }
};
