#pragma once

#include <juce_data_structures/juce_data_structures.h>

// A missing song has no reader. Keep both original locations, since a
// moved project and its original may be on different offline drives.
struct OfflineSong
{
    juce::String absolute, relative;
    juce::File project;

    bool empty() const { return absolute.isEmpty() && relative.isEmpty(); }

    void restorePaths(juce::ValueTree& session, const juce::File& destination) const
    {
        if (absolute.isNotEmpty()) session.setProperty("audio", absolute, nullptr);
        if (relative.isEmpty()) return;
        auto path = relative;
        if (project != juce::File() && destination != juce::File()
            && project.getParentDirectory() != destination.getParentDirectory())
        {
            const auto candidate = project.getParentDirectory().getChildFile(relative);
            path = candidate.getRelativePathFrom(destination.getParentDirectory());
        }
        session.setProperty("audioRelative", path, nullptr);
    }
};
