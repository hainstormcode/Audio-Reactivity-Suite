#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

struct VisualPreset
{
    juce::String name;
    bool isFactory = false;
    float glow = 0.5f;
    float bloom = 0.3f;
    float scanlines = 0.2f;
    float warp = 0.1f;
    float noise = 0.05f;
    float chromatic = 0.1f;
    float bgBrightness = 0.1f;
    float textSize = 60.0f;
    float opacity = 1.0f;
    float shake = 0.0f;
    float sensitivity = 1.0f;
    float textHue = 0.0f;
    float textSaturation = 0.0f;
    float textBrightness = 0.8f;
    float tracking = 0.0f;
    float crtStatic = 0.0f;
    float staticBrightness = 0.3f;
    float cameraZoom = 1.0f;
    float cameraRotation = 0.0f;
    float bassSens = 1.0f;
    float midSens = 1.0f;
    float trebleSens = 1.0f;
    float spectrumInfluence = 0.5f;
    float bgRotation = 0.0f;
    float bgScale = 1.0f;
    float bgBlur = 0.0f;
    float shadowOffsetX = 2.0f;
    float shadowOffsetY = 2.0f;
    float shadowBlur = 4.0f;
    float shadowBrightness = 0.3f;
    float filmGrain = 0.0f;
    float lightLeak = 0.0f;
    float lightLeakHue = 30.0f;
    float colorTint = 0.0f;
    float lineSpacing = 1.2f;
    float resonanceAmount = 0.0f;
    float resonanceNodeSize = 4.0f;
    float resonanceLineWidth = 1.5f;
    float resonanceSpring = 0.5f;
    float resonanceDamping = 0.3f;
};

class PresetManager
{
public:
    PresetManager();
    ~PresetManager();

    void loadPresets();
    void savePreset(const VisualPreset& preset);
    void deletePreset(const juce::String& name);

    const std::vector<VisualPreset>& getPresets() const { return presets; }
    int getFactoryPresetCount() const;
    VisualPreset getPresetByName(const juce::String& name) const;

    static VisualPreset createDefaultPreset(const juce::String& name);
    static std::vector<VisualPreset> getBuiltInPresets();

private:
    std::vector<VisualPreset> presets;
    juce::File getPresetDirectory();
    juce::File getPresetFile(const juce::String& name);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetManager)
};
