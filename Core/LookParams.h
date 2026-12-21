#pragma once

#include <juce_graphics/juce_graphics.h>
#include "CreativeEffects.h"
#include "ColourLut.h"
#include <memory>

struct PresetBlendBank;

// A custom font file, read and turned into a typeface once when chosen. Each
// processor owns its own; renders reach it through LookParams.
struct CustomFontState
{
    juce::File file;
    juce::String key; // path + modification time, for glyph-field caches
    juce::Typeface::Ptr typeface;
};

struct LookParams
{
    float glow = 0.5f;
    float bloom = 0.3f;
    float scanlines = 0.2f;
    float warp = 0.1f;
    float noise = 0.05f;
    float chromatic = 0.1f;
    float textSize = 60.0f;
    float opacity = 1.0f;
    float shake = 0.0f;
    float sensitivity = 1.0f;
    float crtStatic = 0.0f;
    float staticBrightness = 0.3f;
    float textBrightness = 0.8f;
    int fontChoice = 0; // The Typeface: numbered as FontLibrary.h lists them.
    float textHue = 0.0f;
    float textSaturation = 0.0f;
    float bgRotation = 0.0f;
    float bgScale = 1.0f;
    float bgBlur = 0.0f;
    float tracking = 0.0f;
    float cameraZoom = 1.0f;
    float cameraRotation = 0.0f;
    float bassSens = 1.0f;
    float midSens = 1.0f;
    float trebleSens = 1.0f;
    float colorTint = 0.0f;
    float shadowOffsetX = 2.0f;
    float shadowOffsetY = 2.0f;
    float shadowBlur = 4.0f;
    float shadowBrightness = 0.3f;
    float filmGrain = 0.0f;
    float lightLeak = 0.0f;
    float lightLeakHue = 30.0f;
    float lineSpacing = 1.2f;
    CreativeEffects effects;
    // Immutable recipe travels with offline audio-block snapshots. Endpoints
    // never contain another recipe, so rendering cannot recurse indefinitely.
    std::shared_ptr<const PresetBlendBank> blendBank;
    float blendPosition = 0.0f;
    // Used when fontChoice selects the custom font slot.
    std::shared_ptr<const CustomFontState> customFont;
    // The project's .cube LUT (Colour grade), if one is loaded.
    std::shared_ptr<const ColourLut> lut;

    bool operator==(const LookParams& o) const
    {
        return glow == o.glow
            && bloom == o.bloom
            && scanlines == o.scanlines
            && warp == o.warp
            && noise == o.noise
            && chromatic == o.chromatic
            && textSize == o.textSize
            && opacity == o.opacity
            && shake == o.shake
            && sensitivity == o.sensitivity
            && crtStatic == o.crtStatic
            && staticBrightness == o.staticBrightness
            && textBrightness == o.textBrightness
            && fontChoice == o.fontChoice
            && textHue == o.textHue
            && textSaturation == o.textSaturation
            && bgRotation == o.bgRotation
            && bgScale == o.bgScale
            && bgBlur == o.bgBlur
            && tracking == o.tracking
            && cameraZoom == o.cameraZoom
            && cameraRotation == o.cameraRotation
            && bassSens == o.bassSens
            && midSens == o.midSens
            && trebleSens == o.trebleSens
            && colorTint == o.colorTint
            && shadowOffsetX == o.shadowOffsetX
            && shadowOffsetY == o.shadowOffsetY
            && shadowBlur == o.shadowBlur
            && shadowBrightness == o.shadowBrightness
            && filmGrain == o.filmGrain
            && lightLeak == o.lightLeak
            && lightLeakHue == o.lightLeakHue
            && lineSpacing == o.lineSpacing
            && effects == o.effects
            && blendBank == o.blendBank && blendPosition == o.blendPosition
            && customFont == o.customFont && lut == o.lut;
    }
};
