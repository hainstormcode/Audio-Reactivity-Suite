#pragma once

#include "VideoExporter.h"
#include "FrameRenderer.h"
#include "LyricManager.h"
#include "LyricRenderContext.h"
#include "PresetBlend.h"
#include "Edition.h"
#include <limits>

// What Lyric Video Maker and Audio Playground export: the script as it was
// when the export was armed, drawn with the look each audio block was
// processed with (so automation during the bounce is in the video).
class LyricFrameSource final : public VideoExporter::FrameSource
{
public:
    LyricFrameSource(const LyricManager& lyrics, const LookParams& lookWhenArmed)
        : events(lyrics.getEvents()), drops(lyrics.getDrops()), transparentWhenArmed(PresetBlend::usesTransparency(lookWhenArmed)),
          normalised(LyricRenderContext::normalisedLines(events))
    {
        for (int i = 0; i < (int)events.size(); ++i)
            if (events[(size_t)i].startTime >= 0.0)
                eventsByStart.push_back(i);
        std::stable_sort(eventsByStart.begin(), eventsByStart.end(), [this](int a, int b)
        {
            return events[(size_t)a].startTime < events[(size_t)b].startTime;
        });
    }

    // Transparent background anywhere in the look (it, or any of its snapshots).
    bool transparent() const override { return transparentWhenArmed; }
    bool showsVisualizers(const LookParams& look) const override { return PresetBlend::showsVisualizers(look); }

    juce::Image render(const VideoExporter::Frame& frame) override
    {
        const int activeIndex = activeEventAt(frame.time);
        juce::String text; // Audio Playground never draws words.
        if (Edition::lyrics && activeIndex >= 0 && activeIndex < (int)events.size())
            text = events[(size_t)activeIndex].text;

        // Previous/next cue details depend only on the active cue.
        if (activeIndex != contextIndex)
        {
            contextIndex = activeIndex;
            contextForIndex = LyricRenderContext::atTime(events, frame.time, activeIndex, &normalised);
        }
        auto context = contextForIndex;
        if (context.timed)
            context.elapsed = frame.time - events[(size_t)activeIndex].startTime;
        context.timelineTime = frame.time;
        context.applyDrops(drops, frame.time);
        context.opaque = frame.opaque;
        context.frameRate = frame.frameRate; // Font spam: a font per video frame.
        context.audio = frame.audio;
        context.beat = frame.beat;
        context.beatValid = frame.beatValid;

        static const LookParams plain;
        return FrameRenderer::renderImage(frame.width, frame.height, frame.time, text, frame.look != nullptr ? *frame.look : plain,
                                          frame.bass, frame.mid, frame.treble, 1.0f, frame.threads, true, context);
    }

private:
    std::vector<LyricEvent> events;
    std::vector<DropMarker> drops;
    bool transparentWhenArmed = false;
    std::vector<juce::String> normalised; // Each line as Repetition compares it.
    // Export time only moves forward: the active cue (last eligible event in
    // script order) is found incrementally over events sorted by start time,
    // and the cue's render context is rebuilt only when the cue changes.
    std::vector<int> eventsByStart;
    size_t eventCursor = 0;
    int eligibleMaximum = -1;
    double lastActiveQueryTime = -std::numeric_limits<double>::infinity();
    int contextIndex = -2;
    LyricRenderContext contextForIndex;

    int activeEventAt(double timelineSeconds)
    {
        if (timelineSeconds < lastActiveQueryTime)
        {
            eventCursor = 0; // Time went backwards: rescan from the start.
            eligibleMaximum = -1;
        }
        lastActiveQueryTime = timelineSeconds;
        while (eventCursor < eventsByStart.size()
               && timelineSeconds >= events[(size_t)eventsByStart[eventCursor]].startTime)
            eligibleMaximum = juce::jmax(eligibleMaximum, eventsByStart[eventCursor++]);
        return eligibleMaximum;
    }
};
