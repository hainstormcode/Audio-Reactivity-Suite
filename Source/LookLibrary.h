#pragma once

#include "PresetManager.h"
#include "PresetBlend.h"

class LyricVSTAudioProcessor;

// Sharing looks, and the Newcomer Demo. The products keep two kinds of file:
// projects (every snapshot, the script, the song: AppProject, which a DAW's
// plug-in can import snapshots from) and looks (one .xml per look, in the
// library's Presets folder: PresetManager).
//
// Preset banks (.lyricbank) carry every look of both Lyric Video Maker and
// Audio Playground in one file: a "LYRICVSTBANK" header, a version, then
// compressed XML. Importing one, in either product, puts each product's looks
// into that product's library. (Banks from before templates were removed also
// hold templates: those are left out.)
namespace LookLibrary
{
constexpr const char* bankExtension = ".lyricbank";
constexpr const char* lookExtension = ".xml";

// Writes every look of both products to a bank.
bool exportBank(const juce::File& file);
// Adds a bank's looks to each product's library (renaming on name clashes,
// skipping looks already there) and says how many went where. `presets` (this
// product's library) is reloaded.
juce::String importBank(const juce::File& file, PresetManager& presets);
// Adds look files (as the Looks library saves them) to the library of the
// product each one is for, and says what happened. `presets` is reloaded.
juce::String importLookFiles(const juce::Array<juce::File>& files, PresetManager& presets);

// The file to show for a look (Show Look in Finder): yours is its own file; a
// factory look is written out to the library's "Factory looks" folder, where
// it can be copied and shared (the library does not read that folder).
juce::File fileToShow(const VisualPreset& look, const PresetManager& presets);

// The Newcomer Demo (Lyric Video Maker): three factory looks as snapshots
// (Tuff, CRT 1, Night Signal), Blend at 0. Returns a short status.
constexpr const char* newcomerDemoName = "Newcomer Demo";
juce::String loadNewcomerDemo(LyricVSTAudioProcessor& processor, const PresetManager& presets);
// Script lines the demo adds to an empty project.
juce::StringArray newcomerDemoLyrics();
}
