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
    juce::String control; // Parameter ID of the control to reveal on click.
};

// `value(id)` reads a parameter's current (plain) value.
inline std::vector<AudioRoute> activeAudioRoutes(const std::function<float(const char*)>& value)
{
    std::vector<AudioRoute> routes;
    const float intensity = value("sensitivity");
    if (intensity <= 0.001f) return routes;
    const float bassSens = value("bass_sens"), midSens = value("mid_sens"), trebleSens = value("treble_sens");
    const auto bypassed = [&](const char* id) { return value(id) >= 0.5f; };
    const auto add = [&](const char* name, float bass, float mid, float treble, const char* control,
                         bool bands = true)
    {
        AudioRoute route { name, bass, mid, treble, control };
        if (bands) { route.bass *= bassSens; route.mid *= midSens; route.treble *= trebleSens; }
        if (route.bass + route.mid + route.treble > 0.0001f) routes.push_back(route);
    };
    const bool crt = !bypassed("byp_crt");
    const bool ink = value("ink_amount") > 0.0f && !bypassed("byp_ink");
    const bool paper = value("cut_amount") > 0.0f && !bypassed("byp_cut");
    const bool crtSurface = !((ink && value("ink_amount") >= 1.0f) || (paper && value("cut_amount") >= 1.0f));

    if (value("glow") > 0.01f)
    {
        add("Glow size", 1, 0, 0, "glow");
        add("Glow brightness", 0, 1, 0, "glow");
    }
    if (value("bloom") > 0.01f) add("Bloom", 0, 0, 1, "bloom");
    if (crtSurface) add("Lyric brightness pulse", 1, 0, 0, "sensitivity");
    if (value("shake") > 0.001f) add("Shake", 1, 0, 0, "shake");
    if (crt && value("chromatic") > 0.005f) add("RGB split", 1, 0, 0, "chromatic");
    if (ink && value("ink_audio") > 0.0f)
    {
        add("Watercolor spread", 1, 0, 0, "ink_audio");
        add("Watercolor edge roughness", 0, 0, 1, "ink_audio");
    }
    if (paper && value("cut_audio") > 0.0f)
    {
        add("Paper pose nudge", 1, 0, 0, "cut_audio");
        add("Paper flutter", 0, 0, 1, "cut_audio");
    }
    if (value("mel_amount") > 0.0f && value("mel_vibrato") > 0.0f && !bypassed("byp_mel"))
        add("Melisma vibrato shimmer", 0, 0, 1, "mel_vibrato");
    if (value("rep_amount") > 0.0f && value("rep_tremor") > 0.0f && !bypassed("byp_rep"))
        add("Repetition tremor", 1, 0, 0, "rep_tremor");
    // Visualizations draw the audio itself (all bands, before sensitivity).
    if (!bypassed("byp_viz"))
    {
        if (value("sc_amount") > 0.0f) add("Oscilloscope", 1, 1, 1, "sc_amount", false);
        if (value("wf_amount") > 0.0f) add("Waveform", 1, 1, 1, "wf_amount", false);
    }
    const auto show = [&](const char* amount, const char* bypass, const char* name)
    {
        if (value(amount) > 0.0f && !bypassed(bypass)) add(name, 1, 1, 1, amount, false);
    };
    show("vm_amount", "byp_meter", "Level meters");
    show("lu_amount", "byp_loud", "Loudness sun");
    show("sk_amount", "byp_loud", "Loudness skyline");
    show("au_amount", "byp_loud", "Aurora");
    show("sl_amount", "byp_loud", "Stage lights");
    show("sp_amount", "byp_spec", "Spectrum");
    show("st_amount", "byp_stereo", "Stereometer");
    return routes;
}

// A fixed-height, scrollable list of the active routes. Hovering a row shows
// a small three-band EQ graph to its left: the share of each band.
class AudioRoutesList final : public juce::Component, private juce::Timer
{
public:
    // Called with a route's control when its row is clicked.
    std::function<void(const juce::String&)> onReveal;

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
    struct Rows final : public juce::Component, public juce::SettableTooltipClient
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
            constexpr int graphWidth = 52;
            for (int i = 0; i < (int)routes.size(); ++i)
            {
                const auto& route = routes[(size_t)i];
                const juce::Rectangle<int> row(0, i * rowHeight, getWidth(), rowHeight);
                const bool over = i == hovered;
                if (over)
                {
                    g.setColour(LyricTheme::elevated);
                    g.fillRect(row);
                }
                drawCurve(g, row.withWidth(graphWidth).reduced(6, 3).toFloat(), route,
                          over ? LyricTheme::accent : LyricTheme::muted.withAlpha(0.7f));
                g.setColour(LyricTheme::text.withAlpha(over ? 1.0f : 0.85f));
                g.setFont(juce::FontOptions(11.5f));
                g.drawText(route.name, row.withTrimmedLeft(graphWidth + 2).withTrimmedRight(6),
                           juce::Justification::centredLeft, true);
            }
        }

        // A three-band EQ curve: flat at the centre line where a band has no
        // effect, rising to a full bell over that band's third at full effect.
        static void drawCurve(juce::Graphics& g, juce::Rectangle<float> area, const AudioRoute& route,
                              juce::Colour colour)
        {
            const float peak = juce::jmax(0.0001f, juce::jmax(route.bass, route.mid, route.treble));
            const float gains[] { route.bass / peak, route.mid / peak, route.treble / peak };
            const float centreY = area.getCentreY(), rise = area.getHeight() * 0.5f;
            g.setColour(colour.withMultipliedAlpha(0.35f));
            g.drawHorizontalLine((int)centreY, area.getX(), area.getRight());
            juce::Path curve;
            constexpr int steps = 36;
            for (int k = 0; k <= steps; ++k)
            {
                const float t = (float)k / (float)steps;
                float lift = 0.0f;
                for (int b = 0; b < 3; ++b)
                {
                    const float d = (t - (1.0f + 2.0f * (float)b) / 6.0f) / 0.1f; // Bell over its third.
                    lift = juce::jmax(lift, gains[b] * std::exp(-0.5f * d * d));
                }
                const juce::Point<float> p { area.getX() + t * area.getWidth(), centreY - lift * rise };
                if (k == 0) curve.startNewSubPath(p); else curve.lineTo(p);
            }
            g.setColour(colour);
            g.strokePath(curve, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        void mouseMove(const juce::MouseEvent& e) override { setHovered(e.y / rowHeight); }
        void mouseUp(const juce::MouseEvent& e) override
        {
            const int index = e.y / rowHeight;
            if (index >= 0 && index < (int)owner->routes.size() && owner->onReveal)
                owner->onReveal(owner->routes[(size_t)index].control);
        }
        void mouseExit(const juce::MouseEvent&) override { setHovered(-1); }
        void setHovered(int index)
        {
            if (index >= (int)owner->routes.size()) index = -1;
            if (index == hovered) return;
            hovered = index;
            setMouseCursor(index >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            if (index >= 0)
            {
                const auto& r = owner->routes[(size_t)index];
                const float total = juce::jmax(0.0001f, r.bass + r.mid + r.treble);
                const auto pct = [&](float v) { return juce::String(juce::roundToInt(100.0f * v / total)) + "%"; };
                setTooltip(r.name + ": bass " + pct(r.bass) + ", mids " + pct(r.mid) + ", treble " + pct(r.treble)
                            + ". Click to go to its control.");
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
