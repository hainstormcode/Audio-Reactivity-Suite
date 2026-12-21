#pragma once

#include "AppEngine.h"
#include "Edition.h"
#include <functional>

class LyricVSTAudioProcessor;

// The project file (.lyricvideo / .audioplayground): the plug-in's whole state
// (script, timing, snapshots, looks: exactly what a DAW saves), the song and
// the tempo. XML, so it stays readable and can be versioned. The app opens
// and saves them; a DAW's plug-in imports a project's snapshots (no script,
// Blend lane or song) and saves its own state as one (no song).
namespace AppProject
{
inline juce::String fileExtension() { return Edition::projectExtensionOf(Edition::audioLab); }
// Projects saved before the products were renamed still open.
inline juce::String formerFileExtension() { return Edition::formerProjectExtensionOf(Edition::audioLab); }
inline juce::String fileWildcard() { return "*" + fileExtension() + ";*" + formerFileExtension(); }
inline bool isProjectFile(const juce::File& file) { return file.hasFileExtension(fileExtension() + ";" + formerFileExtension()); }
constexpr int formatVersion = 1;

juce::Result save(const juce::File& file, LyricVSTAudioProcessor& processor, const AppEngine& engine);
std::function<juce::Result()> prepareSave(const juce::File& file, LyricVSTAudioProcessor& processor, const AppEngine& engine);
// A project without a song: the plug-in's state alone (Save as project file, in a DAW).
juce::Result save(const juce::File& file, LyricVSTAudioProcessor& processor);
// Write current content only. The sender supplies any referenced assets
// beside the project. A plug-in project has no standalone song.
juce::Result saveShareableCopy(const juce::File& file, LyricVSTAudioProcessor& processor, const AppEngine* engine = nullptr);
// Loads into a fresh processor and engine. `missingAudio` names the song when
// it cannot be found (so the app can ask where it went).
juce::Result load(const juce::File& file, LyricVSTAudioProcessor& processor, AppEngine& engine, juce::File& missingAudio);
// A project's snapshots and settings, to bring into another project (also in
// a DAW): every snapshot with its transition and the one entered (with its
// edits), Blend, the custom font and LUT, the frame format, safe areas and
// preview quality. Not its script, Blend lane, drops, song, tempo or undo
// history. Invalid (with `error` saying why) for anything but a project of
// this product.
juce::ValueTree readSnapshots(const juce::File& file, juce::String& error);
// Puts what readSnapshots read into the processor: the snapshots replace its
// own (one undoable change), the settings follow. Returns a short status.
juce::String importSnapshots(LyricVSTAudioProcessor& processor, const juce::ValueTree& snapshots);
}
