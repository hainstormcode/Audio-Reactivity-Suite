#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

// A split with only one line or clip selected asks first: just that one, or
// all of them? (Split words, Split line in two, Subdivide clips, Split at
// Playhead.) The same file serves Lyric Video Maker and Timing Lab (a copy
// in TimingLab/Source).
namespace SplitScope
{
enum Answer { cancel = 0, justSelected = 1, all = 2 };

// Tests answer here instead of a dialog (unset: the dialog asks).
inline std::function<Answer(const juce::String& action)>& testAnswer()
{
    static std::function<Answer(const juce::String&)> answer;
    return answer;
}

// `action`: what is done ("Split words"); `one`: the selected item ("the
// selected line"); `every`: all of them ("all 12 lines"). `then(true)` for
// all, `then(false)` for just the selected one; nothing on Cancel.
inline void ask(juce::Component* over, const juce::String& action, const juce::String& one, const juce::String& every,
                std::function<void(bool all)> then)
{
    if (auto& answer = testAnswer())
    {
        if (const auto result = answer(action); result != cancel) then(result == all);
        return;
    }
    auto options = juce::MessageBoxOptions()
                       .withIconType(juce::MessageBoxIconType::QuestionIcon)
                       .withTitle(action)
                       .withMessage("Only one is selected. " + action + " just " + one + ", or " + every + "?")
                       .withButton("Just " + one)
                       .withButton(every.substring(0, 1).toUpperCase() + every.substring(1))
                       .withButton("Cancel")
                       .withAssociatedComponent(over);
    juce::AlertWindow::showAsync(options, [then = std::move(then)](int result)
    {
        if (result == 1) then(false);
        else if (result == 2) then(true);
    });
}
}
