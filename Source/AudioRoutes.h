#pragma once

#include "LyricLookAndFeel.h"
#include <functional>
#include <vector>

// Design > Audio response: every control in the current look that the audio
// is moving right now, with how much each band (bass, mids, treble) drives
// it. The weights mirror the renderer; band sensitivities scale them.
struct AudioRoute
{
    juce::String name;
    float bass = 0.0f, mid = 0.0f, treble = 0.0f;
};

// `value(id)` reads a parameter's current (plain) value.
inline std::vector<AudioRoute> activeAudioRoutes(const std::function<float(const char*)>& value)
{
    std::vector<AudioRoute> routes;
    const float intensity = value("sensitivity");
    if (intensity <= 0.001f) return routes;
    const float bassSens = value("bass_sens"), midSens = value("mid_sens"), trebleSens = value("treble_sens");
    const auto bypassed = [&](const char* id) { return value(id) >= 0.5f; };
    const auto add = [&](const char* name, float bass, float mid, float treble, bool bands = true)
    {
        AudioRoute route { name, bass, mid, treble };
        if (bands) { route.bass *= bassSens; route.mid *= midSens; route.treble *= trebleSens; }
        if (route.bass + route.mid + route.treble > 0.0001f) routes.push_back(route);
    };
    const bool crt = !bypassed("byp_crt");
    const bool ink = value("ink_amount") > 0.0f && !bypassed("byp_ink");
    const bool paper = value("cut_amount") > 0.0f && !bypassed("byp_cut");
    const bool crtSurface = !((ink && value("ink_amount") >= 1.0f) || (paper && value("cut_amount") >= 1.0f));

    if (value("glow") > 0.01f)
    {
        add("Glow size", 1, 0, 0);
        add("Glow brightness", 0, crtSurface ? 1.0f : 0.0f, ink || paper ? 0.25f : 0.0f);
    }
    if (value("bloom") > 0.01f) add("Bloom", 0, 0, 1);
    if (crtSurface) add("Lyric brightness pulse", 1, 0, 0);
    if (value("shake") > 0.001f) add("Shake", 1, 0, 0);
    if (crt && value("chromatic") > 0.005f) add("RGB split", 1, 0, 0);
    if (ink && value("ink_audio") > 0.0f)
    {
        add("Watercolor spread", 1, 0, 0);
        add("Watercolor edge roughness", 0, 0, 1);
    }
    if (paper && value("cut_audio") > 0.0f)
    {
        add("Paper pose nudge", 1, 0, 0);
        add("Paper flutter", 0, 0, 1);
    }
    if (value("mel_amount") > 0.0f && value("mel_vibrato") > 0.0f && !bypassed("byp_mel"))
        add("Melisma vibrato shimmer", 0, 0, 1);
    if (value("rep_amount") > 0.0f && value("rep_tremor") > 0.0f && !bypassed("byp_rep"))
        add("Repetition tremor", 1, 0, 0);
    // Visualizations draw the audio itself (all bands, before sensitivity).
    if (!bypassed("byp_viz"))
    {
        if (value("sc_amount") > 0.0f) add("Oscilloscope", 1, 1, 1, false);
        if (value("wf_amount") > 0.0f) add("Waveform", 1, 1, 1, false);
        if (value("lu_amount") > 0.0f) add("Loudness art", 1, 1, 1, false);
    }
    return routes;
}

// A fixed-height, scrollable list of the active routes. Hovering a row shows
// a small three-band EQ graph to its left: the share of each band.
class AudioRoutesList final : public juce::Component, private juce::Timer
{
public:
    explicit AudioRoutesList(std::function<std::vector<AudioRoute>()> source) : routesNow(std::move(source))
    {
        setTitle("Parameters moved by audio");
        viewport.setViewedComponent(&rows, false);
        viewport.setScrollBarsShown(true, false);
        viewport.setScrollBarThickness(5);
        addAndMakeVisible(viewport);
        rows.owner = this;
        startTimerHz(4);
    }

    static constexpr int rowHeight = 26;

    void refresh()
    {
        auto now = routesNow();
        const auto same = [&]
        {
            if (now.size() != routes.size()) return false;
            for (size_t i = 0; i < now.size(); ++i)
                if (now[i].name != routes[i].name || now[i].bass != routes[i].bass
                    || now[i].mid != routes[i].mid || now[i].treble != routes[i].treble) return false;
            return true;
        };
        if (same()) return;
        routes = std::move(now);
        resized();
        rows.repaint();
    }

    void resized() override
    {
        viewport.setBounds(getLocalBounds());
        rows.setSize(viewport.getMaximumVisibleWidth(), juce::jmax(viewport.getHeight(), (int)routes.size() * rowHeight));
    }

    void paint(juce::Graphics& g) override
    {
        g.setColour(LyricTheme::raised);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 6.0f);
        g.setColour(LyricTheme::borderSoft);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 6.0f, 1.0f);
    }

private:
    struct Rows final : public juce::Component
    {
        AudioRoutesList* owner = nullptr;
        int hovered = -1;

        void paint(juce::Graphics& g) override
        {
            const auto& routes = owner->routes;
            if (routes.empty())
            {
                g.setColour(LyricTheme::muted);
                g.setFont(juce::FontOptions(11.0f));
                g.drawFittedText("Nothing in this look moves with the audio (or Intensity is 0).",
                                 getLocalBounds().reduced(10, 4), juce::Justification::centredLeft, 2);
                return;
            }
            constexpr int graphWidth = 46;
            for (int i = 0; i < (int)routes.size(); ++i)
            {
                const auto& route = routes[(size_t)i];
                const juce::Rectangle<int> row(0, i * rowHeight, getWidth(), rowHeight);
                if (i == hovered)
                {
                    g.setColour(LyricTheme::elevated);
                    g.fillRect(row);
                    // EQ graph: one bar per band, heights are each band's share.
                    const float total = juce::jmax(0.0001f, juce::jmax(route.bass, route.mid, route.treble));
                    const auto area = row.withWidth(graphWidth).reduced(6, 4).toFloat();
                    const float bands[] { route.bass, route.mid, route.treble };
                    const float barWidth = area.getWidth() / 3.0f;
                    g.setColour(LyricTheme::borderSoft);
                    g.drawHorizontalLine((int)area.getBottom(), area.getX(), area.getRight());
                    for (int b = 0; b < 3; ++b)
                    {
                        const float h = juce::jmax(1.5f, area.getHeight() * bands[b] / total);
                        g.setColour(LyricTheme::accent.withAlpha(bands[b] > 0.0f ? 0.95f : 0.25f));
                        g.fillRoundedRectangle(area.getX() + barWidth * (float)b + 1.5f, area.getBottom() - h,
                                               barWidth - 3.0f, h, 1.5f);
                    }
                }
                g.setColour(LyricTheme::text.withAlpha(0.85f));
                g.setFont(juce::FontOptions(11.5f));
                g.drawText(route.name, row.withTrimmedLeft(graphWidth + 2).withTrimmedRight(6),
                           juce::Justification::centredLeft, true);
            }
        }

        void mouseMove(const juce::MouseEvent& e) override { setHovered(e.y / rowHeight); }
        void mouseExit(const juce::MouseEvent&) override { setHovered(-1); }
        void setHovered(int index)
        {
            if (index >= (int)owner->routes.size()) index = -1;
            if (index == hovered) return;
            hovered = index;
            if (index >= 0)
            {
                const auto& r = owner->routes[(size_t)index];
                const float total = juce::jmax(0.0001f, r.bass + r.mid + r.treble);
                const auto pct = [&](float v) { return juce::String(juce::roundToInt(100.0f * v / total)) + "%"; };
                setHelpText(r.name + ": bass " + pct(r.bass) + ", mids " + pct(r.mid) + ", treble " + pct(r.treble));
            }
            repaint();
        }
    };

    void timerCallback() override { refresh(); }

    std::function<std::vector<AudioRoute>()> routesNow;
    std::vector<AudioRoute> routes;
    juce::Viewport viewport;
    Rows rows;
};
