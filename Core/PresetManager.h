#pragma once
#include "Edition.h"
#include "LookParams.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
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
    // This product's looks, or (`audioLabEdition` set apart from the
    // product's own) the other's: Timing Lab's visualizer tracks wear Audio
    // Playground's looks, from its factory looks and its library.
    explicit PresetManager(bool audioLabEdition = Edition::audioLab);
    ~PresetManager();

    void loadPresets();
    // Saves one of the user's looks, and says under which name ("" if it
    // could not be written). The name is made legal first (legalName), and a
    // factory look cannot be changed, so a look saved with a factory look's
    // name is saved beside it as "name (2)".
    juce::String savePreset(const VisualPreset& preset);
    // A look's name as it can be a file's name on the Mac and on Windows: no
    // path separators or characters a file name cannot have, no dots or
    // spaces at its ends ("" if nothing is left). A look's file is always
    // inside the Presets folder, whatever its name says.
    static juce::String legalName(const juce::String& name);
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
    // ~/Library/Hainstorm/<product> (looks in Presets/). A Templates folder
    // from before templates were removed is left alone.
    static juce::File getLibraryDirectory();
    // Either product's library (preset banks fill both).
    static juce::File getLibraryDirectory(bool audioLabEdition);
    static juce::File getPresetDirectory();
    // Tests point the whole library at a scratch folder;
    // the other product's library is then a folder inside it.
    static void setLibraryDirectoryForTesting(const juce::File& directory);
    // Where a look of yours with this name is stored.
    juce::File getPresetFile(const juce::String& name) const;
    // Whose looks these are (true: Audio Playground's).
    bool isAudioLabEdition() const { return edition; }

private:
    const bool edition;
    // The Presets folder of the product whose looks these are.
    juce::File presetFolder() const;
    juce::String nameForUserLook(const juce::String& name) const;
    bool isUserName(const juce::String& name) const;
    std::vector<VisualPreset> presets;
    // The file each of the user's looks was read from or saved to (a file is
    // not always named after the look inside it).
    std::map<juce::String, juce::File> userFiles;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetManager)
};
