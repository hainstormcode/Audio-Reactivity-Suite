#include "PresetManager.h"
#include "PresetBlend.h"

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
    for (const auto& field : PresetBlend::fields)
        xml->setAttribute(field.presetAttribute, (double)(preset.*(field.presetMember)));
    for (const auto& effect : creativeEffectDefinitions)
        xml->setAttribute(effect.xmlAttribute, (double)(preset.effects.*(effect.member)));
    return xml;
}

VisualPreset PresetManager::fromXml(const juce::XmlElement& xml)
{
    VisualPreset p;
    p.name = xml.getStringAttribute("name", "Unnamed");
    for (const auto& field : PresetBlend::fields)
        p.*(field.presetMember) = (float)xml.getDoubleAttribute(field.presetAttribute, p.*(field.presetMember));
    for (const auto& effect : creativeEffectDefinitions)
        p.effects.*(effect.member) = juce::jlimit(effect.minimum, effect.maximum,
            (float)xml.getDoubleAttribute(effect.xmlAttribute, effect.defaultValue));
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
        p.glow = 0.6f; p.bloom = 0.4f; p.scanlines = 0.3f; p.warp = 0.15f;
        p.noise = 0.05f; p.chromatic = 0.12f; p.bgBrightness = 0.1f;
        p.textSize = 64.0f; p.opacity = 1.0f; p.shake = 0.05f; p.sensitivity = 1.0f;
        builtins.push_back(p);
    }

    // Dreamy Glow
    {
        VisualPreset p;
        p.name = "Dreamy Glow";
        p.glow = 0.9f; p.bloom = 0.8f; p.scanlines = 0.0f; p.warp = 0.05f;
        p.noise = 0.0f; p.chromatic = 0.2f; p.bgBrightness = 0.3f;
        p.textSize = 58.0f; p.opacity = 0.9f; p.shake = 0.0f; p.sensitivity = 0.7f;
        builtins.push_back(p);
    }

    // Retro Terminal
    {
        VisualPreset p;
        p.name = "Retro Terminal";
        p.glow = 0.4f; p.bloom = 0.2f; p.scanlines = 0.5f; p.warp = 0.0f;
        p.noise = 0.1f; p.chromatic = 0.0f; p.bgBrightness = 0.05f;
        p.textSize = 50.0f; p.opacity = 1.0f; p.shake = 0.0f; p.sensitivity = 1.2f;
        builtins.push_back(p);
    }

    // Glitch Wave
    {
        VisualPreset p;
        p.name = "Glitch Wave";
        p.glow = 0.3f; p.bloom = 0.2f; p.scanlines = 0.1f; p.warp = 0.3f;
        p.noise = 0.15f; p.chromatic = 0.35f; p.bgBrightness = 0.0f;
        p.textSize = 72.0f; p.opacity = 1.0f; p.shake = 0.3f; p.sensitivity = 1.5f;
        builtins.push_back(p);
    }

    // Soft Minimal
    {
        VisualPreset p;
        p.name = "Soft Minimal";
        p.glow = 0.2f; p.bloom = 0.1f; p.scanlines = 0.0f; p.warp = 0.0f;
        p.noise = 0.0f; p.chromatic = 0.03f; p.bgBrightness = 0.0f;
        p.textSize = 60.0f; p.opacity = 0.85f; p.shake = 0.0f; p.sensitivity = 0.5f;
        builtins.push_back(p);
    }

    // New starting points keep the words readable; the additional effects
    // supply the palette and framing instead of excessive glow.
    auto creativeBase = [](const juce::String& name)
    {
        VisualPreset p;
        p.name = name;
        p.glow = 0.08f; p.bloom = 0.03f; p.scanlines = 0.0f; p.warp = 0.0f;
        p.noise = 0.0f; p.chromatic = 0.0f; p.bgBrightness = 0.0f;
        p.textSize = 86.0f; p.textBrightness = 1.0f;
        p.sensitivity = 0.35f; p.shadowBrightness = 0.0f;
        return p;
    };
    {
        auto p = creativeBase("Afterhours");
        p.effects.gradientAmount = 0.8f; p.effects.gradientHue = 230.0f;
        p.effects.gradientAngle = 120.0f; p.effects.vignetteAmount = 0.6f;
        p.effects.gradeSaturation = 0.7f; p.effects.gradeWarmth = -0.15f;
        p.effects.echoAmount = 0.16f; p.effects.echoSpread = 0.12f;
        builtins.push_back(p);
    }
    {
        auto p = creativeBase("Neon Pulse");
        p.glow = 0.15f; p.bloom = 0.1f;
        p.textHue = 175.0f; p.textSaturation = 0.25f;
        p.effects.gradientAmount = 0.55f; p.effects.gradientHue = 290.0f;
        p.effects.gradeContrast = 1.15f; p.effects.gradeSaturation = 1.3f;
        p.effects.prismAmount = 0.08f; p.effects.prismAngle = 15.0f;
        p.effects.echoAmount = 0.24f; p.effects.echoSpread = 0.12f;
        p.effects.vignetteAmount = 0.35f;
        builtins.push_back(p);
    }
    {
        auto p = creativeBase("Silver Screen");
        p.glow = 0.02f; p.bloom = 0.0f; p.filmGrain = 0.045f;
        p.effects.gradientAmount = 0.35f; p.effects.gradeSaturation = 0.0f;
        p.effects.gradeContrast = 1.12f; p.effects.vignetteAmount = 0.65f;
        p.effects.letterboxAmount = 0.12f;
        builtins.push_back(p);
    }
    {
        auto p = creativeBase("Golden Hour");
        p.effects.gradientAmount = 0.75f; p.effects.gradientHue = 350.0f;
        p.effects.gradientAngle = 65.0f; p.effects.gradeWarmth = 0.45f;
        p.effects.gradeSaturation = 0.7f; p.effects.vignetteAmount = 0.35f;
        p.filmGrain = 0.035f;
        builtins.push_back(p);
    }

    {
        auto p = creativeBase("Watercolor");
        p.glow = p.bloom = 0.0f;
        p.textSize = 112.0f;
        p.sensitivity = 1.0f;
        p.effects.inkAmount = 1.0f;
        p.effects.inkBleed = 0.55f;
        p.effects.inkSeparation = 0.65f;
        p.textHue = 218.0f; p.textSaturation = 0.76f;
        p.effects.foregroundValue = 0.3f;
        p.effects.backgroundHue = 40.0f;
        p.effects.backgroundSaturation = 0.065f;
        p.effects.backgroundValue = 0.96f;
        builtins.push_back(p);
    }
    // The newcomer demo's three looks.
    {
        // A heavy, bold CRT: big type, deep curvature, blurred backdrop, letterbox.
        VisualPreset p;
        p.name = "Tuff";
        p.glow = 0.02f; p.bloom = 0.13f; p.scanlines = 0.6f; p.warp = 0.86f; p.noise = 0.0f;
        p.chromatic = 0.07f; p.bgBrightness = 0.0f; p.textSize = 178.69f; p.opacity = 1.0f;
        p.shake = 0.0f; p.sensitivity = 1.0f; p.textHue = 0.0f; p.textSaturation = 0.0f;
        p.textBrightness = 0.25f; p.tracking = -0.34f; p.crtStatic = 0.3f; p.staticBrightness = 0.3f;
        p.cameraZoom = 1.37f; p.cameraRotation = 0.0f; 
        p.shadowOffsetX = -0.14f; p.shadowOffsetY = 6.81f; p.shadowBlur = 20.0f;
        p.shadowBrightness = 0.59f; p.lightLeakHue = 144.16f; p.lineSpacing = 1.71f;
        p.effects.echoAmount = 0.305f; p.effects.echoSpread = 0.223f; p.effects.gradientAngle = 237.83f;
        p.effects.vignetteAmount = 1.0f; p.effects.letterboxAmount = 0.207f;
        builtins.push_back(p);
    }
    {
        // Clean and quiet: a readable line on a gently curved, lightly scanned screen.
        VisualPreset p;
        p.name = "Minimalist CRT";
        p.glow = 0.15f; p.bloom = 0.1f; p.scanlines = 0.35f; p.warp = 0.35f; p.noise = 0.0f;
        p.chromatic = 0.02f; p.bgBrightness = 0.0f; p.textSize = 128.0f; p.opacity = 1.0f;
        p.shake = 0.0f; p.sensitivity = 0.6f; p.textBrightness = 0.55f; p.tracking = 1.5f;
        p.crtStatic = 0.08f; p.staticBrightness = 0.25f; p.cameraZoom = 1.1f;
        p.shadowOffsetX = 0.0f; p.shadowOffsetY = 3.0f; p.shadowBlur = 10.0f; p.shadowBrightness = 0.25f;
        p.lineSpacing = 1.5f;
        p.effects.vignetteAmount = 0.6f;
        builtins.push_back(p);
    }
    {
        // Between the two: Tuff's curvature and echo with a cooler, cleaner signal.
        VisualPreset p;
        p.name = "Night Signal";
        p.glow = 0.06f; p.bloom = 0.15f; p.scanlines = 0.5f; p.warp = 0.6f; p.noise = 0.0f;
        p.chromatic = 0.05f; p.bgBrightness = 0.0f; p.textSize = 150.0f; p.opacity = 1.0f;
        p.sensitivity = 0.85f; p.textBrightness = 0.4f; p.textHue = 200.0f; p.textSaturation = 0.15f;
        p.tracking = 0.5f; p.crtStatic = 0.18f; p.staticBrightness = 0.3f; p.cameraZoom = 1.2f;
        p.shadowOffsetY = 5.0f;
        p.shadowBlur = 16.0f; p.shadowBrightness = 0.45f; p.lightLeak = 0.15f; p.lightLeakHue = 210.0f;
        p.filmGrain = 0.03f; p.lineSpacing = 1.6f;
        p.effects.echoAmount = 0.18f; p.effects.echoSpread = 0.2f;
        p.effects.vignetteAmount = 0.85f; p.effects.letterboxAmount = 0.1f;
        builtins.push_back(p);
    }
    {
        auto p = creativeBase("Cut-Paper Stage");
        p.glow = p.bloom = 0.0f;
        p.textSize = 142.0f;
        p.effects.cutAmount = 1.0f;
        p.effects.foregroundValue = 0.06f;
        p.effects.backgroundHue = 42.0f;
        p.effects.backgroundSaturation = 0.1f;
        p.effects.backgroundValue = 0.98f;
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
