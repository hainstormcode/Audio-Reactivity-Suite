#pragma once

#include "AppEngine.h"
#include "Edition.h"

class LyricVSTAudioProcessor;

// The app's project file (.lyricvideo / .audioplayground): the plug-in's whole state
// (script, timing, snapshots, looks: exactly what a DAW saves), the song and
// the tempo. XML, so it stays readable and can be versioned.
namespace AppProject
{
inline juce::String fileExtension() { return Edition::projectExtensionOf(Edition::audioLab); }
// Projects saved before the products were renamed still open.
inline juce::String formerFileExtension() { return Edition::formerProjectExtensionOf(Edition::audioLab); }
inline juce::String fileWildcard() { return "*" + fileExtension() + ";*" + formerFileExtension(); }
constexpr int formatVersion = 1;

juce::Result save(const juce::File& file, LyricVSTAudioProcessor& processor, const AppEngine& engine);
// Loads into a fresh processor and engine. `missingAudio` names the song when
// it cannot be found (so the app can ask where it went).
juce::Result load(const juce::File& file, LyricVSTAudioProcessor& processor, AppEngine& engine, juce::File& missingAudio);
// A project as a template (TemplateManager::applyTemplate): its snapshots,
// Blend, custom font, and its song with the tempo and playhead position; not
// its script. Invalid (with `error` saying why) for anything but a project of
// this product.
juce::ValueTree readAsTemplate(const juce::File& file, juce::String& error);
}
