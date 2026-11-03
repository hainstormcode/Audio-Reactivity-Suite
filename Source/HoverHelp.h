#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "LyricLookAndFeel.h"

// Keep contextual help in the layout, never in a window over the user's work.
class HoverHelp final : public juce::Component, private juce::Timer
{
public:
    HoverHelp()
    {
        setTitle("Contextual help");
        setInterceptsMouseClicks(false, false);
        startTimerHz(15);
    }

    void setDefaultText(juce::String text)
    {
        defaultText = std::move(text);
        updateFor(nullptr);
    }

    void updateFor(juce::Component* target)
    {
        auto text = getParentComponent() != nullptr ? textFor(target, *getParentComponent()) : juce::String();
        if (warningText.isNotEmpty() && (text.isEmpty() || juce::Time::getMillisecondCounterHiRes() < warningUntil))
            text = warningText;
        if (noticeText.isNotEmpty() && juce::Time::getMillisecondCounterHiRes() < noticeUntil)
            text = noticeText;
        if (text.isEmpty())
            text = defaultText;
        if (text != currentText)
        {
            currentText = text;
            setDescription(text);
            repaint();
        }
    }

    // A short confirmation (e.g. "Imported 3 snapshots") shown for a few seconds.
    void showNotice(juce::String text)
    {
        noticeText = std::move(text);
        noticeUntil = juce::Time::getMillisecondCounterHiRes() + 6000.0;
        updateFor(nullptr);
    }

    void setWarningText(juce::String text)
    {
        if (warningText == text) return;
        warningText = std::move(text);
        warningUntil = juce::Time::getMillisecondCounterHiRes() + 8000.0;
        updateFor(nullptr);
    }

    static juce::String textFor(juce::Component* target, juce::Component& scope)
    {
        if (target == nullptr || (target != &scope && !scope.isParentOf(target)))
            return {};
        for (auto* component = target; component != nullptr; component = component->getParentComponent())
        {
            if (auto* client = dynamic_cast<juce::TooltipClient*>(component))
                if (auto text = client->getTooltip(); text.isNotEmpty())
                    return text;
            if (component == &scope)
                break;
        }
        return {};
    }

    void paint(juce::Graphics& g) override
    {
        // Notices in the accent, warnings in amber, help in grey (two lines at most).
        g.setColour(noticeText.isNotEmpty() && currentText == noticeText ? LyricTheme::accent
                    : warningText.isNotEmpty() && currentText == warningText ? LyricTheme::warning : LyricTheme::muted);
        g.setFont(LyricTheme::Type::caption());
        g.drawFittedText(currentText, getLocalBounds().reduced(2, 1),
                         juce::Justification::centredLeft, 2, 1.0f);
    }

private:
    void timerCallback() override
    {
        if (!isShowing() || getParentComponent() == nullptr)
            return;
        updateFor(juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse());
    }

    juce::String currentText, defaultText, warningText, noticeText;
    double warningUntil = 0.0, noticeUntil = 0.0;
};
