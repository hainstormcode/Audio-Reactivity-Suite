#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include "SafeFiles.h"

// A missing song has no reader. Keep both original locations, since a
// moved project and its original may be on different offline drives.
struct OfflineSong
{
    juce::String absolute, relative;
    juce::File project;

    bool empty() const { return absolute.isEmpty() && relative.isEmpty(); }

    // Return a blocked path only as a name for the relink dialog. Never
    // normalize it into a local path or probe it while resolving the song.
    juce::File resolve() const
    {
        juce::File candidate;
        if (relative.isNotEmpty() && !SafeFiles::isNetworkPath(relative) && project != juce::File())
        {
            candidate = project.getParentDirectory().getChildFile(relative);
            if (!SafeFiles::isNetworkPath(candidate.getFullPathName()) && candidate.existsAsFile()) return candidate;
        }
        if (SafeFiles::isNetworkPath(absolute)) return juce::File::createFileWithoutCheckingPath(absolute);
        if (juce::File::isAbsolutePath(absolute)) return juce::File(absolute);
        if (SafeFiles::isNetworkPath(relative)) return juce::File::createFileWithoutCheckingPath(relative);
        return candidate;
    }

    void restorePaths(juce::ValueTree& session, const juce::File& destination) const
    {
        if (absolute.isNotEmpty()) session.setProperty("audio", absolute, nullptr);
        if (relative.isEmpty()) return;
        auto path = relative;
        if (!SafeFiles::isNetworkPath(relative) && project != juce::File() && destination != juce::File()
            && project.getParentDirectory() != destination.getParentDirectory())
        {
            const auto candidate = project.getParentDirectory().getChildFile(relative);
            path = candidate.getRelativePathFrom(destination.getParentDirectory());
        }
        session.setProperty("audioRelative", path, nullptr);
    }
};
