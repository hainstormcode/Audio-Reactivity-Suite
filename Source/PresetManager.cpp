#include "PresetManager.h"
#include "PresetBlend.h"
#include "LookControls.h"
#include <map>

PresetManager::PresetManager()
{
    loadPresets();
}

PresetManager::~PresetManager()
{
}

void PresetManager::loadPresets()
{
    presets = getBuiltInPresets();
    for (auto& p : presets)
        p.isFactory = true;

    // Load user presets from disk
    auto dir = getPresetDirectory();
    if (dir.isDirectory())
    {
        for (auto& file : dir.findChildFiles(juce::File::findFiles, false, "*.xml"))
        {
            auto xml = juce::XmlDocument::parse(file);
            if (xml != nullptr && xml->hasTagName("VisualPreset"))
                presets.push_back(fromXml(*xml));
        }
    }
}

void PresetManager::savePreset(const VisualPreset& preset)
{
    auto dir = getPresetDirectory();
    dir.createDirectory();

    auto file = dir.getChildFile(preset.name + ".xml");

    toXml(preset)->writeTo(file);

    // Add to list if not already there. The file system ignores case, so a
    // differently-cased user preset was just replaced on disk too.
    bool found = false;
    for (auto& p : presets)
    {
        if (p.name == preset.name || (!p.isFactory && p.name.equalsIgnoreCase(preset.name)))
        {
            p = preset;
            found = true;
            break;
        }
    }
    if (!found)
        presets.push_back(preset);
}

void PresetManager::deletePreset(const juce::String& name)
{
    auto file = getPresetFile(name);
    if (file.existsAsFile())
        file.deleteFile();

    presets.erase(
        std::remove_if(presets.begin(), presets.end(),
                        [&name](const VisualPreset& p) { return p.name == name; }),
        presets.end());
}

int PresetManager::getFactoryPresetCount() const
{
    int count = 0;
    for (const auto& p : presets)
        if (p.isFactory)
            ++count;
    return count;
}

VisualPreset PresetManager::getPresetByName(const juce::String& name) const
{
    for (auto& p : presets)
    {
        if (p.name == name)
            return p;
    }
    return createDefaultPreset(name);
}

std::unique_ptr<juce::XmlElement> PresetManager::toXml(const VisualPreset& preset)
{
    auto xml = std::make_unique<juce::XmlElement>("VisualPreset");
    xml->setAttribute("name", preset.name);
    for (const auto& control : lookControls)
        xml->setAttribute(control.id, (double)control.get(preset.look));
    return xml;
}

VisualPreset PresetManager::fromXml(const juce::XmlElement& xml)
{
    // Older preset files named the base settings in camelCase.
    static const std::map<juce::String, juce::String> olderNames {
        { "text_size", "textSize" }, { "text_brightness", "textBrightness" }, { "crt_static", "crtStatic" },
        { "static_brightness", "staticBrightness" }, { "text_hue", "textHue" }, { "text_saturation", "textSaturation" },
        { "bg_rotation", "bgRotation" }, { "bg_scale", "bgScale" }, { "bg_blur", "bgBlur" },
        { "camera_zoom", "cameraZoom" }, { "camera_rotation", "cameraRotation" }, { "bass_sens", "bassSens" },
        { "mid_sens", "midSens" }, { "treble_sens", "trebleSens" }, { "color_tint", "colorTint" },
        { "shadow_offset_x", "shadowOffsetX" }, { "shadow_offset_y", "shadowOffsetY" }, { "shadow_blur", "shadowBlur" },
        { "shadow_brightness", "shadowBrightness" }, { "film_grain", "filmGrain" }, { "light_leak", "lightLeak" },
        { "light_leak_hue", "lightLeakHue" }, { "line_spacing", "lineSpacing" } };
    VisualPreset p;
    p.name = xml.getStringAttribute("name", "Unnamed");
    for (const auto& control : lookControls)
    {
        juce::String attribute = control.id;
        if (!xml.hasAttribute(attribute))
            if (const auto older = olderNames.find(attribute); older != olderNames.end()) attribute = older->second;
        const float fallback = control.get(p.look);
        const float value = (float)xml.getDoubleAttribute(attribute, fallback);
        control.ref(p.look) = std::isfinite(value) ? juce::jlimit(control.minimum, control.maximum, value) : fallback;
    }
    return p;
}

VisualPreset PresetManager::createDefaultPreset(const juce::String& name)
{
    VisualPreset p;
    p.name = name;
    return p;
}

std::vector<VisualPreset> PresetManager::getBuiltInPresets()
{
    std::vector<VisualPreset> builtins;

    // Classic CRT
    {
        VisualPreset p;
        p.name = "Classic CRT";
        p.look.glow = 0.6f; p.look.bloom = 0.4f; p.look.scanlines = 0.3f; p.look.warp = 0.15f;
        p.look.noise = 0.05f; p.look.chromatic = 0.12f;
        p.look.textSize = 64.0f; p.look.opacity = 1.0f; p.look.shake = 0.05f; p.look.sensitivity = 1.0f;
        builtins.push_back(p);
    }

    // Dreamy Glow
    {
        VisualPreset p;
        p.name = "Dreamy Glow";
        p.look.glow = 0.9f; p.look.bloom = 0.8f; p.look.scanlines = 0.0f; p.look.warp = 0.05f;
        p.look.noise = 0.0f; p.look.chromatic = 0.2f;
        p.look.textSize = 58.0f; p.look.opacity = 0.9f; p.look.shake = 0.0f; p.look.sensitivity = 0.7f;
        builtins.push_back(p);
    }

    // Retro Terminal
    {
        VisualPreset p;
        p.name = "Retro Terminal";
        p.look.glow = 0.4f; p.look.bloom = 0.2f; p.look.scanlines = 0.5f; p.look.warp = 0.0f;
        p.look.noise = 0.1f; p.look.chromatic = 0.0f;
        p.look.textSize = 50.0f; p.look.opacity = 1.0f; p.look.shake = 0.0f; p.look.sensitivity = 1.2f;
        builtins.push_back(p);
    }

    // Glitch Wave
    {
        VisualPreset p;
        p.name = "Glitch Wave";
        p.look.glow = 0.3f; p.look.bloom = 0.2f; p.look.scanlines = 0.1f; p.look.warp = 0.3f;
        p.look.noise = 0.15f; p.look.chromatic = 0.35f;
        p.look.textSize = 72.0f; p.look.opacity = 1.0f; p.look.shake = 0.3f; p.look.sensitivity = 1.5f;
        builtins.push_back(p);
    }

    // Soft Minimal
    {
        VisualPreset p;
        p.name = "Soft Minimal";
        p.look.glow = 0.2f; p.look.bloom = 0.1f; p.look.scanlines = 0.0f; p.look.warp = 0.0f;
        p.look.noise = 0.0f; p.look.chromatic = 0.03f;
        p.look.textSize = 60.0f; p.look.opacity = 0.85f; p.look.shake = 0.0f; p.look.sensitivity = 0.5f;
        builtins.push_back(p);
    }

    // New starting points keep the words readable; the additional effects
    // supply the palette and framing instead of excessive glow.
    auto creativeBase = [](const juce::String& name)
    {
        VisualPreset p;
        p.name = name;
        p.look.glow = 0.08f; p.look.bloom = 0.03f; p.look.scanlines = 0.0f; p.look.warp = 0.0f;
        p.look.noise = 0.0f; p.look.chromatic = 0.0f;
        p.look.textSize = 86.0f; p.look.textBrightness = 1.0f;
        p.look.sensitivity = 0.35f; p.look.shadowBrightness = 0.0f;
        return p;
    };
    {
        auto p = creativeBase("Afterhours");
        p.look.effects.gradientAmount = 0.8f; p.look.effects.gradientHue = 230.0f;
        p.look.effects.gradientAngle = 120.0f; p.look.effects.vignetteAmount = 0.6f;
        p.look.effects.gradeSaturation = 0.7f; p.look.effects.gradeWarmth = -0.15f;
        p.look.effects.echoAmount = 0.16f; p.look.effects.echoSpread = 0.12f;
        builtins.push_back(p);
    }
    {
        auto p = creativeBase("Neon Pulse");
        p.look.glow = 0.15f; p.look.bloom = 0.1f;
        p.look.textHue = 175.0f; p.look.textSaturation = 0.25f;
        p.look.effects.gradientAmount = 0.55f; p.look.effects.gradientHue = 290.0f;
        p.look.effects.gradeContrast = 1.15f; p.look.effects.gradeSaturation = 1.3f;
        p.look.effects.prismAmount = 0.08f; p.look.effects.prismAngle = 15.0f;
        p.look.effects.echoAmount = 0.24f; p.look.effects.echoSpread = 0.12f;
        p.look.effects.vignetteAmount = 0.35f;
        builtins.push_back(p);
    }
    {
        auto p = creativeBase("Silver Screen");
        p.look.glow = 0.02f; p.look.bloom = 0.0f; p.look.filmGrain = 0.045f;
        p.look.effects.gradientAmount = 0.35f; p.look.effects.gradeSaturation = 0.0f;
        p.look.effects.gradeContrast = 1.12f; p.look.effects.vignetteAmount = 0.65f;
        p.look.effects.letterboxAmount = 0.12f;
        builtins.push_back(p);
    }
    {
        auto p = creativeBase("Golden Hour");
        p.look.effects.gradientAmount = 0.75f; p.look.effects.gradientHue = 350.0f;
        p.look.effects.gradientAngle = 65.0f; p.look.effects.gradeWarmth = 0.45f;
        p.look.effects.gradeSaturation = 0.7f; p.look.effects.vignetteAmount = 0.35f;
        p.look.filmGrain = 0.035f;
        builtins.push_back(p);
    }

    {
        auto p = creativeBase("Watercolor");
        p.look.glow = p.look.bloom = 0.0f;
        p.look.textSize = 112.0f;
        p.look.sensitivity = 1.0f;
        p.look.effects.inkAmount = 1.0f;
        p.look.effects.inkBleed = 0.55f;
        p.look.effects.inkSeparation = 0.65f;
        p.look.textHue = 218.0f; p.look.textSaturation = 0.76f;
        p.look.effects.foregroundValue = 0.3f;
        p.look.effects.backgroundHue = 40.0f;
        p.look.effects.backgroundSaturation = 0.065f;
        p.look.effects.backgroundValue = 0.96f;
        builtins.push_back(p);
    }
    // The newcomer demo's three looks.
    {
        // A heavy, bold CRT: big type, deep curvature, blurred backdrop, letterbox.
        VisualPreset p;
        p.name = "Tuff";
        p.look.glow = 0.02f; p.look.bloom = 0.13f; p.look.scanlines = 0.6f; p.look.warp = 0.86f; p.look.noise = 0.0f;
        p.look.chromatic = 0.07f; p.look.textSize = 178.69f; p.look.opacity = 1.0f;
        p.look.shake = 0.0f; p.look.sensitivity = 1.0f; p.look.textHue = 0.0f; p.look.textSaturation = 0.0f;
        p.look.textBrightness = 0.25f; p.look.tracking = -0.34f; p.look.crtStatic = 0.3f; p.look.staticBrightness = 0.3f;
        p.look.cameraZoom = 1.37f; p.look.cameraRotation = 0.0f; 
        p.look.shadowOffsetX = -0.14f; p.look.shadowOffsetY = 6.81f; p.look.shadowBlur = 20.0f;
        p.look.shadowBrightness = 0.59f; p.look.lightLeakHue = 144.16f; p.look.lineSpacing = 1.71f;
        p.look.effects.echoAmount = 0.305f; p.look.effects.echoSpread = 0.223f; p.look.effects.gradientAngle = 237.83f;
        p.look.effects.vignetteAmount = 1.0f; p.look.effects.letterboxAmount = 0.207f;
        builtins.push_back(p);
    }
    {
        // Clean and quiet: a readable line on a gently curved, lightly scanned screen.
        VisualPreset p;
        p.name = "Minimalist CRT";
        p.look.glow = 0.15f; p.look.bloom = 0.1f; p.look.scanlines = 0.35f; p.look.warp = 0.35f; p.look.noise = 0.0f;
        p.look.chromatic = 0.02f; p.look.textSize = 128.0f; p.look.opacity = 1.0f;
        p.look.shake = 0.0f; p.look.sensitivity = 0.6f; p.look.textBrightness = 0.55f; p.look.tracking = 1.5f;
        p.look.crtStatic = 0.08f; p.look.staticBrightness = 0.25f; p.look.cameraZoom = 1.1f;
        p.look.shadowOffsetX = 0.0f; p.look.shadowOffsetY = 3.0f; p.look.shadowBlur = 10.0f; p.look.shadowBrightness = 0.25f;
        p.look.lineSpacing = 1.5f;
        p.look.effects.vignetteAmount = 0.6f;
        builtins.push_back(p);
    }
    {
        // Between the two: Tuff's curvature and echo with a cooler, cleaner signal.
        VisualPreset p;
        p.name = "Night Signal";
        p.look.glow = 0.06f; p.look.bloom = 0.15f; p.look.scanlines = 0.5f; p.look.warp = 0.6f; p.look.noise = 0.0f;
        p.look.chromatic = 0.05f; p.look.textSize = 150.0f; p.look.opacity = 1.0f;
        p.look.sensitivity = 0.85f; p.look.textBrightness = 0.4f; p.look.textHue = 200.0f; p.look.textSaturation = 0.15f;
        p.look.tracking = 0.5f; p.look.crtStatic = 0.18f; p.look.staticBrightness = 0.3f; p.look.cameraZoom = 1.2f;
        p.look.shadowOffsetY = 5.0f;
        p.look.shadowBlur = 16.0f; p.look.shadowBrightness = 0.45f; p.look.lightLeak = 0.15f; p.look.lightLeakHue = 210.0f;
        p.look.filmGrain = 0.03f; p.look.lineSpacing = 1.6f;
        p.look.effects.echoAmount = 0.18f; p.look.effects.echoSpread = 0.2f;
        p.look.effects.vignetteAmount = 0.85f; p.look.effects.letterboxAmount = 0.1f;
        builtins.push_back(p);
    }
    {
        auto p = creativeBase("Cut-Paper Stage");
        p.look.glow = p.look.bloom = 0.0f;
        p.look.textSize = 142.0f;
        p.look.effects.cutAmount = 1.0f;
        p.look.effects.foregroundValue = 0.06f;
        p.look.effects.backgroundHue = 42.0f;
        p.look.effects.backgroundSaturation = 0.1f;
        p.look.effects.backgroundValue = 0.98f;
        builtins.push_back(p);
    }

    return builtins;
}

namespace { juce::File libraryOverride; }

void PresetManager::setLibraryDirectoryForTesting(const juce::File& directory)
{
    libraryOverride = directory;
}

juce::File PresetManager::getLibraryDirectory()
{
    if (libraryOverride != juce::File()) return libraryOverride;
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Hainstorm").getChildFile("LyricVST");
}

juce::File PresetManager::getPresetDirectory()
{
    return getLibraryDirectory().getChildFile("Presets");
}

juce::File PresetManager::getPresetFile(const juce::String& name)
{
    return getPresetDirectory().getChildFile(name + ".xml");
}
