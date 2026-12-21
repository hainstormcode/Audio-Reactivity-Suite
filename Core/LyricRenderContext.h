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
    // Script details: this cue's section and word marks (and the previous
    // cue's marks, for its leaving words).
    juce::String section, marks, previousMarks;
    // Drop markers: seconds since the latest drop at or before this moment
    // (-1 when none), and its kind (see LookModifiers::applyDrop).
    double sinceDrop = -1.0;
    int dropKind = 0;
    // An opaque frame whatever Transparent background says: an export to a
    // format without alpha.
    bool opaque = false;
    // The video's frame rate (the export's, or in a preview the export
    // settings'), for effects that change on every frame (Font spam). 0: not
    // known, taken as 30.
    double frameRate = 0.0;
    // Timing Lab: Scene & frame (camera, backdrop, light leak, scene tint,
    // vignette, letterbox, grade) is applied once over every layer, so a
    // lyric chunk is rendered without it (after beat pulses and drops have
    // moved the look: a zoom punch moves the whole picture, not the words).
    bool sceneApart = false;
    // Timing Lab: where a lyric chunk is placed (its Position: move, scale,
    // turn, flip), in output pixels. The words, their shadow, vines and
    // visualizations are drawn already placed, so glow, bloom and the
    // frame-wide texture are made on the placed frame (no edge where the
    // unplaced frame ended). Identity: as Lyric Video Maker draws them.
    juce::AffineTransform wordsTransform;

    bool operator==(const LyricRenderContext&) const = default;

    // `normalised`: every line through normaliseLine (normalisedLines), when
    // the caller keeps them; without, each call normalises every line before
    // the active one, which over a whole word-level script grows with the
    // square of its length.
    static LyricRenderContext atTime(const std::vector<LyricEvent>& events,
                                     double time, int activeIndex,
                                     const std::vector<juce::String>* normalised = nullptr)
    {
        LyricRenderContext context;
        if (activeIndex < 0 || activeIndex >= (int)events.size())
            return context;
        const auto& active = events[(size_t)activeIndex];
        if (active.startTime < 0.0 || time < active.startTime)
            return context;
        context.timed = true;
        context.section = active.section;
        context.marks = active.marks;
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
                context.previousMarks = event.marks;
                context.previousCueIndex = i;
                context.previousDuration = active.startTime - event.startTime;
            }
            if (i > activeIndex && event.startTime > active.startTime)
                next = juce::jmin(next, event.startTime);
        }
        if (next != std::numeric_limits<double>::max())
            context.duration = next - active.startTime;
        const bool kept = normalised != nullptr && normalised->size() == events.size();
        const auto line = kept ? (*normalised)[(size_t)activeIndex] : normaliseLine(active.text);
        context.wordCount = juce::StringArray::fromTokens(line, " ", "").size();
        for (int i = 0; i < activeIndex; ++i)
            if ((kept ? (*normalised)[(size_t)i] : normaliseLine(events[(size_t)i].text)) == line)
                ++context.repeatIndex;
        return context;
    }

    // Every line of a script through normaliseLine, for atTime.
    static std::vector<juce::String> normalisedLines(const std::vector<LyricEvent>& events)
    {
        std::vector<juce::String> lines;
        lines.reserve(events.size());
        for (const auto& event : events) lines.push_back(normaliseLine(event.text));
        return lines;
    }

    // Sets the drop fields for this moment (call every frame: they change
    // with time within a cue).
    void applyDrops(const std::vector<DropMarker>& drops, double time)
    {
        sinceDrop = -1.0;
        dropKind = 0;
        for (const auto& drop : drops)
            if (drop.time <= time) { sinceDrop = time - drop.time; dropKind = drop.kind; }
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
