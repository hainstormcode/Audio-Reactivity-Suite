#pragma once

#include "AppEngine.h"
#include "Edition.h"

class LyricVSTAudioProcessor;

// The project file (.timinglab): the processor's state (the TimingProject:
// media, layers, clips, transitions, design), the song and the tempo. XML,
// so it stays readable and can be versioned. A Lyric Video Maker project
// (.lyricvideo) opens too: the processor converts it.
namespace AppProject
{
inline juce::String fileExtension() { return Edition::projectExtensionOf(Edition::audioLab); }
// Projects saved before the products were renamed still open.
inline juce::String formerFileExtension() { return Edition::formerProjectExtensionOf(Edition::audioLab); }
inline juce::String fileWildcard() { return "*" + fileExtension() + ";*" + formerFileExtension(); }
inline bool isProjectFile(const juce::File& file) { return file.hasFileExtension(fileExtension() + ";" + formerFileExtension()); }
constexpr int formatVersion = 1;

juce::Result save(const juce::File& file, LyricVSTAudioProcessor& processor, const AppEngine& engine);
// A project without a song: the plug-in's state alone (Save as project file, in a DAW).
juce::Result save(const juce::File& file, LyricVSTAudioProcessor& processor);
// Loads into a fresh processor and engine. `missingAudio` names the song when
// it cannot be found (so the app can ask where it went).
juce::Result load(const juce::File& file, LyricVSTAudioProcessor& processor, AppEngine& engine, juce::File& missingAudio);
}
