#pragma once

#include <juce_core/juce_core.h>
#include "SafeFiles.h"
#include <functional>

// Autosave and crash recovery for the apps (Lyric Video Maker, Audio
// Playground, Timing Lab). While a project has changes not yet saved, a copy
// is written to a Recovery folder in the app's settings folder every minute
// (never over the project itself). Saving the project, or quitting normally,
// removes it. After a crash, the next launch finds it and offers to open it.
class Autosave
{
public:
    // `folder`: the app's own (Hainstorm/<library>/Recovery); `extension`:
    // its projects' (".lyricvideo" style).
    Autosave(juce::File recoveryFolder, juce::String projectExtension)
        : folder(std::move(recoveryFolder)), extension(std::move(projectExtension)) {}

    double intervalSeconds = 60.0; // (The checks make it shorter.)

    // Called often (the app's timer). Writes a copy when there are unsaved
    // changes made since the last copy and the interval has passed. `save`
    // writes the project to a file; `name` is the project's (or "Untitled").
    void tick(bool unsavedChanges, int editCount, bool busy, const juce::String& name, const juce::File& original,
              const std::function<juce::Result(const juce::File&)>& save)
    {
        if (protectInPlace) return;
        const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
        if (!unsavedChanges)
        {
            clear();
            return;
        }
        if (busy || editCount == writtenEdits || now - lastWrite < intervalSeconds) return;
        // Limit attempts even when the folder is unavailable. A failed
        // attempt must not suppress the next interval's retry.
        lastWrite = now;
        if (!folder.createDirectory()) return;
        const auto copy = recoveryFile();
        if (save(copy).wasOk())
        {
            juce::XmlElement about("Recovery");
            about.setAttribute("name", name);
            about.setAttribute("original", original.getFullPathName());
            about.setAttribute("saved", juce::Time::getCurrentTime().toISO8601(true));
            if (about.writeTo(folder.getChildFile("recovery.xml")))
                writtenEdits = editCount;
        }
    }

    // An unreadable project may still open in another version. Move it
    // outside the rotating slot. If that fails, never reuse or clear it.
    juce::File preserveFailedRecovery()
    {
        const auto copy = recoveryFile();
        const auto kept = folder.getNonexistentChildFile("Unopened recovery", extension, false);
        protectInPlace = !copy.moveFileTo(kept);
        return protectInPlace ? copy : kept;
    }

    // The project was saved, or the app quits normally: no copy is needed.
    void clear()
    {
        if (protectInPlace || !folder.isDirectory()) return;
        recoveryFile().deleteFile();
        folder.getChildFile("recovery.xml").deleteFile();
        writtenEdits = -1;
    }

    // What a crash left: the copy, the project's name, the file it was
    // (none: never saved) and when the copy was written. Invalid copy: nothing.
    struct Found
    {
        juce::File copy, original;
        juce::String name;
        juce::Time saved;
    };
    Found find() const
    {
        Found found;
        const auto copy = recoveryFile();
        if (!copy.existsAsFile()) return found;
        found.copy = copy;
        found.saved = copy.getLastModificationTime();
        if (const auto about = juce::XmlDocument::parse(folder.getChildFile("recovery.xml")); about != nullptr && about->hasTagName("Recovery"))
        {
            found.name = about->getStringAttribute("name");
            if (const auto path = about->getStringAttribute("original"); SafeFiles::localAsset(path)) found.original = juce::File(path);
        }
        if (found.name.isEmpty()) found.name = "Untitled";
        return found;
    }

    juce::File recoveryFile() const { return folder.getChildFile("Recovered project" + extension); }

private:
    juce::File folder;
    juce::String extension;
    double lastWrite = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    int writtenEdits = -1;
    bool protectInPlace = false;
};
