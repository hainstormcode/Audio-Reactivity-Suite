#pragma once

#include "PresetManager.h"
#include "PresetBlend.h"

class LyricVSTAudioProcessor;

// Templates store a whole look setup: every snapshot (with its transition),
// the entered snapshot, Blend and the custom font. Lyrics are not included.
// A snapshot that exactly matches an existing preset is stored as a reference
// to it by name instead of repeating its values. Made in the app, a template
// also keeps the song (a reference to its file, with its tempo) and the
// playhead position, which the app loads with it (a DAW keeps its own song).
// The app's saved projects load as templates too (AppProject::readAsTemplate).
//
// Preset banks (.lyricbank) bundle all your presets and templates, of both
// Lyric Video Maker and Audio Playground, into one file for sharing: a "LYRICVSTBANK" header
// followed by compressed XML. Importing one, in either product, puts each
// product's looks and templates into that product's library.
class TemplateManager
{
public:
    explicit TemplateManager(PresetManager& presets);

    struct Entry
    {
        juce::String name;
        bool isFactory = false;
    };
    // Factory templates first, then yours (alphabetical).
    std::vector<Entry> getTemplates() const;

    // A template of the processor's current look setup.
    juce::ValueTree capture(const LyricVSTAudioProcessor& processor, const juce::String& name) const;
    bool saveTemplate(const LyricVSTAudioProcessor& processor, const juce::String& name);
    bool deleteTemplate(const juce::String& name);
    // The name of your saved template that saving `name` would replace (the
    // disk ignores case), or empty when the name is free.
    juce::String findSavedTemplateName(const juce::String& name) const;
    // Applies a template (factory or yours). Returns a short status message.
    juce::String loadTemplate(LyricVSTAudioProcessor& processor, const juce::String& name);
    juce::String applyTemplate(LyricVSTAudioProcessor& processor, const juce::ValueTree& tree);
    juce::ValueTree findTemplate(const juce::String& name) const;

    static juce::File getTemplateDirectory();
    static constexpr const char* fileExtension = ".lyrictemplate";
    static constexpr const char* bankExtension = ".lyricbank";
    static constexpr const char* newcomerDemoName = "Newcomer Demo";
    static juce::ValueTree newcomerDemo();
    // Script lines the demo adds to an empty project.
    static juce::StringArray newcomerDemoLyrics();

    // Preset banks. Export writes every user preset and template of both
    // products (without the app's song, a path on this computer); import adds
    // them to each product's library (renaming on name clashes and fixing
    // references) and says how many went where.
    bool exportBank(const juce::File& file) const;
    juce::String importBank(const juce::File& file);

private:
    PresetManager& presets;
    const VisualPreset* findPreset(const juce::String& name, bool factory) const;
    // Replaces preset references with full snapshot values.
    juce::ValueTree resolveReferences(const juce::ValueTree& blendState, juce::StringArray& missing) const;
};
