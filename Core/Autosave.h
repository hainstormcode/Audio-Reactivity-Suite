#pragma once

#include <juce_core/juce_core.h>
#include "SafeFiles.h"
#include "StagedFile.h"
#include <functional>
#include <future>
#include <chrono>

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
        if (!due(unsavedChanges, editCount, busy) || !folder.createDirectory()) return;
        if (save(recoveryFile()).wasOk() && saveDetails(folder, name, original)) writtenEdits = editCount;
    }

    // Prepare an immutable snapshot only when due. One writer owns the
    // recovery slot until both the project and its description are saved.
    using Writer = std::function<juce::Result()>;
    void tickAsync(bool unsavedChanges, int editCount, bool busy, const juce::String& name, const juce::File& original,
                   const std::function<Writer(const juce::File&)>& prepare)
    {
        if (!due(unsavedChanges, editCount, busy)) return;
        try
        {
            auto write = prepare(recoveryFile());
            pending = std::async(std::launch::async, [directory = folder, name, original, write = std::move(write)]
            {
                return directory.createDirectory().wasOk() && write().wasOk() && saveDetails(directory, name, original);
            });
            pendingEdits = editCount;
        }
        catch (const std::system_error&) {} // No worker available. Retry next interval.
    }

    void waitForPending()
    {
        if (!pending.valid()) return;
        try
        {
            if (pending.get()) writtenEdits = pendingEdits;
        }
        catch (...) {} // An unsuccessful write must leave this revision eligible for retry.
    }

    // An unreadable project may still open in another version. Move it
    // outside the rotating slot. If that fails, never reuse or clear it.
    juce::File preserveFailedRecovery()
    {
        const auto copy = recoveryFile();
        waitForPending();
        const auto kept = folder.getNonexistentChildFile("Unopened recovery", extension, false);
        protectInPlace = !copy.moveFileTo(kept);
        return protectInPlace ? copy : kept;
    }

    // The project was saved, or the app quits normally: no copy is needed.
    void clear()
    {
        waitForPending();
        writtenEdits = -1;
        if (protectInPlace || !folder.isDirectory()) return;
        recoveryFile().deleteFile();
        folder.getChildFile("recovery.xml").deleteFile();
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
    bool due(bool dirty, int editCount, bool busy)
    {
        if (protectInPlace) return false;
        if (!dirty)
        {
            clear();
            return false;
        }
        if (pending.valid() && pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
        waitForPending();
        const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
        if (busy || editCount == writtenEdits || now - lastWrite < intervalSeconds) return false;
        lastWrite = now;
        return true;
    }

    static bool saveDetails(const juce::File& directory, const juce::String& name, const juce::File& original)
    {
        juce::XmlElement about("Recovery");
        about.setAttribute("name", name);
        about.setAttribute("original", original.getFullPathName());
        about.setAttribute("saved", juce::Time::getCurrentTime().toISO8601(true));
        return SafeFiles::writeStagedXml(directory.getChildFile("recovery.xml"), about).wasOk();
    }

    std::future<bool> pending;
    int pendingEdits = -1;
    juce::File folder;
    juce::String extension;
    double lastWrite = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    int writtenEdits = -1;
    bool protectInPlace = false;
};
