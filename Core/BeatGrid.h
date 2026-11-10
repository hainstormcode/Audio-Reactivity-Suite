#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_graphics/juce_graphics.h>
#include <cmath>
#include <functional>

// A song's beats on a timeline in seconds: the tempo, where bar 1's downbeat
// falls and how many beats make a bar. Beats fall at offset + k * 60 / bpm.
// The apps take it from the song (TempoDetection, or a typed BPM); a plug-in
// takes it from the DAW's project (fromHost). Every product draws, snaps and
// quantizes to it the same way.
struct BeatGrid
{
    double bpm = 0.0;    // 0: no grid.
    double offset = 0.0; // Seconds: a bar's downbeat (bar 1's in the apps).
    int beatsPerBar = 4;
    // A beat's length in quarter notes (the DAW's tempo counts quarters):
    // 1 in 4/4, 0.5 in 6/8.
    double beatUnit = 1.0;

    bool isValid() const { return bpm > 0.0 && std::isfinite(bpm) && std::isfinite(offset) && beatsPerBar > 0 && beatUnit > 0.0; }
    double beatLength() const { return isValid() ? 60.0 / bpm * beatUnit : 0.0; }
    double barLength() const { return beatLength() * beatsPerBar; }

    bool operator==(const BeatGrid& other) const
    {
        return bpm == other.bpm && offset == other.offset && beatsPerBar == other.beatsPerBar && beatUnit == other.beatUnit;
    }
    bool operator!=(const BeatGrid& other) const { return !(*this == other); }

    // The nearest line of a grid `step` apart (a beat by default), never before 0.
    double snap(double seconds, double step = 0.0) const
    {
        if (step <= 0.0) step = beatLength();
        if (!(step > 0.0) || !std::isfinite(seconds)) return seconds;
        double snapped = offset + std::round((seconds - offset) / step) * step;
        while (snapped < -1.0e-9) snapped += step;
        return snapped > 0.0 ? snapped : 0.0;
    }

    bool isBarLine(double seconds) const
    {
        const double bar = barLength();
        if (bar <= 0.0) return false;
        const double inBars = (seconds - offset) / bar;
        return std::abs(inBars - std::round(inBars)) < 1.0e-6;
    }

    // The spacing drawn at a zoom: a beat, or whole bars (doubling) when
    // lines would come closer than `minimumPixels` (0: none).
    double stepFor(double pixelsPerSecond, double minimumPixels) const
    {
        double step = beatLength();
        if (step <= 0.0 || pixelsPerSecond <= 0.0) return 0.0;
        if (step * pixelsPerSecond >= minimumPixels) return step;
        step = barLength();
        while (step * pixelsPerSecond < minimumPixels && step < 3600.0) step *= 2.0;
        return step;
    }

    // Lines from `from` to `to` seconds, a step apart: bars stronger than beats.
    void paint(juce::Graphics& g, juce::Rectangle<int> area, double from, double to, double pixelsPerSecond,
               const std::function<float(double)>& timeToX, juce::Colour colour, float alpha = 1.0f) const
    {
        const double step = stepFor(pixelsPerSecond, 7.0);
        if (step <= 0.0) return;
        from = juce::jmax(0.0, from);
        const float top = (float)area.getY(), height = (float)area.getHeight();
        for (double t = offset + std::ceil((from - offset) / step - 1.0e-9) * step; t <= to; t += step)
        {
            g.setColour(colour.withAlpha(alpha * (isBarLine(t) ? 0.13f : 0.055f)));
            g.fillRect(timeToX(t) - 0.5f, top, 1.0f, height);
        }
    }

    // A DAW's project tempo and bars, from its play head where it is now
    // (invalid when the host gives no tempo or position). The tempo is
    // taken as steady from there: a tempo change moves the grid as the
    // playhead reaches it.
    static BeatGrid fromHost(const juce::AudioPlayHead::PositionInfo& position)
    {
        BeatGrid grid;
        const auto bpm = position.getBpm();
        const auto seconds = position.getTimeInSeconds();
        const auto ppq = position.getPpqPosition();
        if (!bpm.hasValue() || !seconds.hasValue() || !ppq.hasValue() || !(*bpm > 0.0) || !std::isfinite(*seconds) || !std::isfinite(*ppq))
            return grid;
        grid.bpm = *bpm;
        if (const auto signature = position.getTimeSignature(); signature.hasValue() && signature->numerator > 0 && signature->denominator > 0)
        {
            grid.beatsPerBar = juce::jlimit(1, 32, signature->numerator);
            grid.beatUnit = 4.0 / (double)signature->denominator;
        }
        const auto barStart = position.getPpqPositionOfLastBarStart();
        const double barPpq = barStart.hasValue() && std::isfinite(*barStart) ? *barStart : 0.0;
        // That bar's downbeat in seconds, brought to the bar nearest 0 so
        // the offset stays put while the playhead moves on.
        double offset = *seconds - (*ppq - barPpq) * 60.0 / *bpm;
        if (const double bar = grid.barLength(); bar > 0.0) offset -= std::floor(offset / bar) * bar;
        grid.offset = offset;
        return grid;
    }
};
