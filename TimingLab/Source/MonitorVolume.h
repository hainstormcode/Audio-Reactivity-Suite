#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "AppHost.h"
#include "LyricLookAndFeel.h"

// The app's monitor volume, in the timeline's transport: a speaker (click to
// mute, again to unmute) and a slider. It sets how loud the song plays
// through the speakers and nothing else: the lyrics' audio response, the
// visualizers and exports always take the song as it is (AppHost).
class MonitorVolume final : public juce::Component
{
public:
    static constexpr int iconWidth = 18, iconGap = 4;

    explicit MonitorVolume(AppHost& appHost) : host(appHost)
    {
        setTitle("Monitor volume");
        speaker.onClick = [this] { toggleMute(); };
        speaker.setTitle("Mute");
        addAndMakeVisible(speaker);

        slider.setTitle("Monitor volume");
        slider.setComponentID("monitor_volume");
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setScrollWheelEnabled(false);
        slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        slider.setRange(0.0, 1.0, 0.0);
        slider.setDoubleClickReturnValue(true, 1.0);
        slider.setColour(juce::Slider::trackColourId, LyricTheme::accent);
        slider.setColour(juce::Slider::thumbColourId, LyricTheme::text);
        slider.textFromValueFunction = [](double value) { return juce::String(juce::roundToInt(value * 100.0)) + "%"; };
        slider.setPopupDisplayEnabled(true, false, nullptr);
        slider.onValueChange = [this]
        {
            host.setMonitorVolume((float)slider.getValue());
            showVolume();
        };
        addAndMakeVisible(slider);
        refresh();
    }

    // Shows the host's volume (it may have changed elsewhere). Sends nothing.
    void refresh()
    {
        const double volume = host.getMonitorVolume();
        if (std::abs(slider.getValue() - volume) > 1.0e-6) slider.setValue(volume, juce::dontSendNotification);
        showVolume();
    }

    juce::Slider& getSlider() { return slider; }
    juce::Button& getMuteButton() { return speaker; }

    void resized() override
    {
        auto area = getLocalBounds();
        speaker.setBounds(area.removeFromLeft(iconWidth));
        area.removeFromLeft(iconGap);
        slider.setBounds(area);
    }

private:
    // A speaker with sound waves for the volume, crossed out when silent.
    class Speaker final : public juce::Button
    {
    public:
        Speaker() : juce::Button("Mute") {}
        float volume = 1.0f;

        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            const auto area = getLocalBounds().toFloat().withSizeKeepingCentre(16.0f, 14.0f);
            const auto colour = (over || down ? LyricTheme::text : LyricTheme::muted).withMultipliedAlpha(isEnabled() ? 1.0f : 0.4f);
            g.setColour(colour);
            juce::Path body;
            const float x = area.getX(), y = area.getY(), h = area.getHeight();
            body.startNewSubPath(x, y + h * 0.34f);
            body.lineTo(x + 3.5f, y + h * 0.34f);
            body.lineTo(x + 7.5f, y);
            body.lineTo(x + 7.5f, y + h);
            body.lineTo(x + 3.5f, y + h * 0.66f);
            body.lineTo(x, y + h * 0.66f);
            body.closeSubPath();
            g.fillPath(body);
            const float cx = x + 7.5f, cy = y + h * 0.5f;
            if (volume <= 0.0f)
            {
                g.drawLine(cx + 3.0f, cy - 3.0f, cx + 8.0f, cy + 3.0f, 1.4f);
                g.drawLine(cx + 3.0f, cy + 3.0f, cx + 8.0f, cy - 3.0f, 1.4f);
                return;
            }
            const int waves = volume < 0.34f ? 1 : volume < 0.67f ? 2 : 3;
            for (int wave = 0; wave < waves; ++wave)
            {
                const float radius = 3.0f + 2.6f * (float)wave;
                juce::Path arc;
                arc.addCentredArc(cx, cy, radius, radius, 0.0f, juce::MathConstants<float>::pi * 0.22f,
                                  juce::MathConstants<float>::pi * 0.78f, true);
                g.strokePath(arc, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        }
    };

    AppHost& host;
    Speaker speaker;
    juce::Slider slider;
    float volumeBeforeMute = 1.0f;
    float shownVolume = -1.0f; // What the tooltips and the speaker show.

    void toggleMute()
    {
        const float volume = host.getMonitorVolume();
        if (volume > 0.0f)
        {
            volumeBeforeMute = volume;
            host.setMonitorVolume(0.0f);
        }
        else
            host.setMonitorVolume(volumeBeforeMute > 0.0f ? volumeBeforeMute : 1.0f);
        refresh();
    }

    void showVolume()
    {
        const float volume = (float)slider.getValue();
        if (volume == shownVolume) return;
        shownVolume = volume;
        const auto percent = juce::String(juce::roundToInt(volume * 100.0f)) + "%";
        const auto tooltip = "Monitor volume (" + percent + "): how loud the song plays while you work. "
                             "The lyrics, visualizers and exports always use the song as it is.";
        slider.setTooltip(tooltip);
        speaker.setTooltip(volume > 0.0f ? "Mute the song (" + percent + ")" : juce::String("Unmute the song"));
        speaker.setTitle(volume > 0.0f ? "Mute" : "Unmute");
        speaker.volume = volume;
        speaker.repaint();
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MonitorVolume)
};
