#pragma once
#include "LookParams.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

// A saved look: every look control (see LookControls.h). The typeface and
// custom font belong to the project, not the preset.
struct VisualPreset
{
    juce::String name;
    bool isFactory = false;
    LookParams look;
};

class PresetManager
{
public:
    PresetManager();
    ~PresetManager();

    void loadPresets();
    // Saves one of the user's looks, and says under which name: a factory
    // look cannot be changed, so a look saved with a factory look's name is
    // saved beside it as "name (2)".
    juce::String savePreset(const VisualPreset& preset);
    // Deletes one of the user's looks (never a factory look).
    void deletePreset(const juce::String& name);
    bool isFactoryName(const juce::String& name) const;

    const std::vector<VisualPreset>& getPresets() const { return presets; }
    int getFactoryPresetCount() const;
    VisualPreset getPresetByName(const juce::String& name) const;

    static VisualPreset createDefaultPreset(const juce::String& name);
    static std::vector<VisualPreset> getBuiltInPresets();
    // The names of either product's factory looks.
    static juce::StringArray getFactoryPresetNames(bool audioLabEdition);

    // Preset file format, shared by preset files and preset banks.
    static std::unique_ptr<juce::XmlElement> toXml(const VisualPreset& preset);
    static VisualPreset fromXml(const juce::XmlElement& xml);
    // ~/Library/Hainstorm/LyricVST (presets in Presets/, templates in Templates/).
    static juce::File getLibraryDirectory();
    // Either product's library (preset banks fill both).
    static juce::File getLibraryDirectory(bool audioLabEdition);
    static juce::File getPresetDirectory();
    // Tests point the whole library (presets, templates) at a scratch folder;
    // the other product's library is then a folder inside it.
    static void setLibraryDirectoryForTesting(const juce::File& directory);
    // Where a look of yours with this name is stored.
    juce::File getPresetFile(const juce::String& name);

private:
    juce::String nameForUserLook(const juce::String& name) const;
    std::vector<VisualPreset> presets;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetManager)
};
