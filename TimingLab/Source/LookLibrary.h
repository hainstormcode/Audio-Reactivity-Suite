#pragma once

#include "PresetManager.h"
#include "PresetBlend.h"

// Sharing looks. Timing Lab keeps two kinds of file: projects (AppProject)
// and looks (one .xml per look, in the library's Presets folder:
// PresetManager), which it shares with Lyric Video Maker (the same kind of
// look; its library is copied into Timing Lab's on the first launch).
//
// Preset banks (.lyricbank) carry many looks in one file: a "LYRICVSTBANK"
// header, a version, then compressed XML, the looks under the name of the
// app they are for. Timing Lab writes its own looks, and takes in Timing
// Lab's and Lyric Video Maker's, never writing into another app's library
// (Audio Playground's looks are left out). (Banks from before templates were
// removed also hold templates: those are left out.)
namespace LookLibrary
{
constexpr const char* bankExtension = ".lyricbank";
constexpr const char* lookExtension = ".xml";

// Writes every look of Timing Lab's library to a bank.
bool exportBank(const juce::File& file);
// Adds a bank's looks to the library (renaming on name clashes, skipping
// looks already there) and says what happened. `presets` is reloaded.
juce::String importBank(const juce::File& file, PresetManager& presets);
// Adds look files (as the Looks library saves them) to the library, and says
// what happened. `presets` is reloaded.
juce::String importLookFiles(const juce::Array<juce::File>& files, PresetManager& presets);

// The file to show for a look (Show Look in Finder): yours is its own file; a
// factory look is written out to the library's "Factory looks" folder, where
// it can be copied and shared (the library does not read that folder).
juce::File fileToShow(const VisualPreset& look, const PresetManager& presets);
}
