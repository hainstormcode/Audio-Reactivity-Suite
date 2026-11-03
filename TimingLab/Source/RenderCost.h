#pragma once

#include <juce_core/juce_core.h>
#include <array>

// How long a rendered frame took, by part of the look. The preview's render
// thread points sink() at one of these; LookRenderer adds each stage's time.
struct RenderCost
{
    enum Part { words, light, medium, finish, partCount };
    std::array<double, partCount> ms {};
    int looks = 0; // Looks rendered for the frame (two during a transition).

    double totalMs() const
    {
        double total = 0.0;
        for (const double part : ms) total += part;
        return total;
    }
    int heaviest() const
    {
        int best = 0;
        for (int i = 1; i < partCount; ++i)
            if (ms[(size_t)i] > ms[(size_t)best]) best = i;
        return best;
    }
    static const char* partName(int part)
    {
        static constexpr const char* names[] { "Words & artwork", "Light", "Medium", "Lens & scene" };
        return names[juce::jlimit(0, (int)partCount - 1, part)];
    }

    // The RenderCost this thread's renders add to (nullptr: not measured).
    static RenderCost*& sink()
    {
        static thread_local RenderCost* current = nullptr;
        return current;
    }

    // Times one part while in scope, if this thread is measuring.
    class Scope
    {
    public:
        explicit Scope(Part partToTime) : part(partToTime), target(sink()),
            start(target != nullptr ? juce::Time::getMillisecondCounterHiRes() : 0.0) {}
        ~Scope()
        {
            if (target != nullptr)
                target->ms[(size_t)part] += juce::Time::getMillisecondCounterHiRes() - start;
        }
    private:
        Part part;
        RenderCost* target;
        double start;
        JUCE_DECLARE_NON_COPYABLE(Scope)
    };
};
