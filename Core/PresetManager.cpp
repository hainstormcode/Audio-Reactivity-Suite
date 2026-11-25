#include "SafeFiles.h"
#include "PresetManager.h"
#include "PresetBlend.h"
#include "LookControls.h"
#include "StartupDefaults.h"
#include <algorithm>
#include <map>

namespace
{
std::vector<VisualPreset> factoryLooks(bool audioLabEdition); // (Below.)
}

PresetManager::PresetManager(bool audioLabEdition) : edition(audioLabEdition)
{
    loadPresets();
}

juce::File PresetManager::presetFolder() const
{
    return getLibraryDirectory(edition).getChildFile("Presets");
}

PresetManager::~PresetManager()
{
}

void PresetManager::loadPresets()
{
    presets = factoryLooks(edition);
    for (auto& p : presets)
        p.isFactory = true;
    userFiles.clear();

    // Load user presets from disk. A factory look's name is its own: a file
    // of the user's with that name (saved before the look was a factory one)
    // is their look still, under a name of its own from now on.
    auto dir = presetFolder();
    if (dir.isDirectory())
    {
        struct Stored { juce::File file; juce::String fileName; VisualPreset preset; };
        std::vector<Stored> stored;
        auto files = dir.findChildFiles(juce::File::findFiles, false, "*.xml");
        files.sort();
        for (auto& file : files)
        {
            auto xml = SafeFiles::parseXml(file, SafeFiles::maximumLookBytes);
            if (xml == nullptr || !xml->hasTagName("VisualPreset")) continue;
            auto preset = fromXml(*xml);
            // The name inside the file is only a name: it never says where a
            // file is (the look is deleted and replaced in the file it came from).
            const auto fileName = legalName(file.getFileNameWithoutExtension());
            preset.name = legalName(preset.name);
            if (preset.name.isEmpty()) preset.name = fileName;
            if (preset.name.isNotEmpty()) stored.push_back({ file, fileName, preset });
        }
        // Files named after their look first: of two files with the same look
        // name (a copy made in the folder), the copy is the one renamed.
        std::stable_partition(stored.begin(), stored.end(),
                              [](const Stored& look) { return look.preset.name.equalsIgnoreCase(look.fileName); });
        for (auto& [file, fileName, preset] : stored)
        {
            auto kept = file;
            // A look of the user's that became a factory look as it is (a
            // look of theirs added to FactoryLooks/) is that factory look: it
            // is not listed twice. The file stays where it is.
            const auto sameFactory = std::find_if(presets.begin(), presets.end(), [&](const VisualPreset& p)
            {
                return p.isFactory && p.name.equalsIgnoreCase(preset.name);
            });
            if (sameFactory != presets.end() && sameFactory->look == preset.look)
                continue;
            if (isFactoryName(preset.name))
            {
                preset.name = nameForUserLook(preset.name);
                const auto renamed = dir.getChildFile(preset.name + ".xml");
                if (SafeFiles::writeXmlAtomically(renamed, *toXml(preset)))
                {
                    file.deleteFile();
                    kept = renamed;
                }
            }
            else if (isUserName(preset.name))
            {
                // It goes by its file's name.
                auto name = fileName.isNotEmpty() ? fileName : preset.name;
                for (int number = 2; isFactoryName(name) || isUserName(name); ++number)
                    name = preset.name + " (" + juce::String(number) + ")";
                preset.name = name;
            }
            presets.push_back(preset);
            userFiles[preset.name] = kept;
        }
    }
}

juce::String PresetManager::legalName(const juce::String& name)
{
    juce::String legal;
    for (const auto character : name)
        if (character >= 32 && character != 127 && juce::String("\\/:*?\"<>|").indexOfChar(character) < 0)
            legal << juce::String::charToString(character);
    // Windows drops dots and spaces at a name's end, a dot at its start hides
    // the file, and ".." is the folder above.
    legal = legal.trim();
    while (legal.startsWithChar('.')) legal = legal.substring(1).trimStart();
    while (legal.endsWithChar('.')) legal = legal.dropLastCharacters(1).trimEnd();
    legal = legal.substring(0, 120).trimEnd();
    // Windows keeps these names for devices, with any extension.
    static const juce::StringArray devices { "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6",
                                             "COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6",
                                             "LPT7", "LPT8", "LPT9" };
    if (devices.contains(legal, true)) legal << "_";
    return legal;
}

bool PresetManager::isFactoryName(const juce::String& name) const
{
    for (const auto& p : presets)
        if (p.isFactory && p.name.equalsIgnoreCase(name)) return true;
    return false;
}

bool PresetManager::isUserName(const juce::String& name) const
{
    for (const auto& p : presets)
        if (!p.isFactory && p.name.equalsIgnoreCase(name)) return true;
    return false;
}

// `name`, or "name (2)", "name (3)"... : the first that is neither a factory
// look's nor one of the user's.
juce::String PresetManager::nameForUserLook(const juce::String& name) const
{
    const auto dir = presetFolder();
    for (int number = 2;; ++number)
    {
        const auto candidate = name + " (" + juce::String(number) + ")";
        if (!isFactoryName(candidate) && !isUserName(candidate) && !dir.getChildFile(candidate + ".xml").existsAsFile())
            return candidate;
    }
}

juce::String PresetManager::savePreset(const VisualPreset& look)
{
    // Factory looks cannot be saved over: the look is saved beside it, under
    // a name of its own.
    auto preset = look;
    preset.isFactory = false;
    preset.name = legalName(preset.name);
    if (preset.name.isEmpty()) return {};
    if (isFactoryName(preset.name))
        preset.name = nameForUserLook(preset.name);

    auto dir = presetFolder();
    dir.createDirectory();

    // A look of the user's with that name, whatever its case (the file system
    // ignores case), is replaced, in the file it has.
    const auto existing = std::find_if(presets.begin(), presets.end(), [&](const VisualPreset& p)
    {
        return !p.isFactory && p.name.equalsIgnoreCase(preset.name);
    });
    const auto file = existing != presets.end() ? getPresetFile(existing->name) : dir.getChildFile(preset.name + ".xml");
    if (!SafeFiles::writeXmlAtomically(file, *toXml(preset))) return {};

    if (existing != presets.end())
    {
        userFiles.erase(existing->name);
        *existing = preset;
    }
    else
        presets.push_back(preset);
    userFiles[preset.name] = file;
    return preset.name;
}

void PresetManager::deletePreset(const juce::String& name)
{
    // Only the user's looks: a factory look is never deleted.
    if (isFactoryName(name)) return;
    auto file = getPresetFile(name);
    if (file.existsAsFile())
        file.deleteFile();
    userFiles.erase(name);

    presets.erase(
        std::remove_if(presets.begin(), presets.end(),
                        [&name](const VisualPreset& p) { return !p.isFactory && p.name == name; }),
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

namespace
{
// Audio Playground's factory looks: each shows off a visualizer (or a pair) on a
// clean base, set by control ID.
std::vector<VisualPreset> audioLabBuiltInPresets()
{
    struct Look { const char* name; std::vector<std::pair<const char*, float>> values; };
    const std::vector<Look> looks {
        { "Neon Scope", { { "sc_amount", 1.0f }, { "sc_circle", 1.0f }, { "sc_colour", 0.9f }, { "sc_hue", 300.0f },
                          { "sc_trails", 0.6f }, { "glow", 0.6f }, { "bloom", 0.4f }, { "background_hue", 270.0f },
                          { "background_saturation", 0.6f }, { "background_value", 0.06f } } },
        { "Phosphor XY", { { "sc_amount", 1.0f }, { "sc_xy", 1.0f }, { "sc_colour", 1.0f }, { "sc_hue", 135.0f },
                           { "sc_trails", 0.7f }, { "glow", 0.5f }, { "scanlines", 0.45f }, { "warp", 0.3f },
                           { "noise", 0.04f } } },
        { "Waveform Ring", { { "wf_amount", 1.0f }, { "wf_ring", 1.0f }, { "wf_colour", 1.0f }, { "wf_height", 0.5f },
                             { "glow", 0.35f }, { "bloom", 0.2f } } },
        { "Loudness Sun", { { "lu_amount", 1.0f }, { "lu_colour", 0.85f }, { "lu_hue", 32.0f }, { "lu_size", 0.7f },
                            { "background_hue", 18.0f }, { "background_saturation", 0.6f }, { "background_value", 0.07f },
                            { "light_leak", 0.25f }, { "light_leak_hue", 30.0f }, { "glow", 0.4f } } },
        { "Moonrise", { { "lu_amount", 1.0f }, { "lu_style", 1.0f }, { "lu_colour", 0.5f }, { "lu_hue", 210.0f },
                        { "au_amount", 0.7f }, { "au_glow", 0.6f }, { "background_hue", 225.0f },
                        { "background_saturation", 0.7f }, { "background_value", 0.06f }, { "glow", 0.3f } } },
        { "Night City", { { "sk_amount", 1.0f }, { "sk_diverse", 1.0f }, { "sk_seconds", 20.0f }, { "au_amount", 0.45f },
                          { "background_hue", 230.0f }, { "background_saturation", 0.6f }, { "background_value", 0.05f },
                          { "sk_height", 0.8f }, { "glow", 0.2f } } },
        // Made for laying over footage: a transparent background (MOV with alpha).
        { "Waveform Surfer", { { "bg_transparent", 1.0f }, { "text_brightness", 0.7241f }, { "sc_amount", 0.7209f },
                               { "sc_size", 1.0f }, { "sc_gain", 0.8309f }, { "sc_width", 0.097f },
                               { "sc_trails", 0.8534f }, { "sc_hue", 55.102f }, { "sc_colour", 1.0f },
                               { "wf_amount", 1.0f }, { "wf_height", 0.5625f }, { "wf_y", -0.0037f },
                               { "byp_spec", 1.0f }, { "sp_fft", 2.0f }, { "sp_smooth", 0.0231f },
                               { "sp_tilt", 3.7335f }, { "sp_hue", 39.1837f }, { "sp_colour", 0.0f },
                               { "byp_stereo", 1.0f }, { "st_amount", 0.7f }, { "st_size", 0.05f },
                               { "glow", 0.1475f }, { "bloom", 0.402f }, { "scanlines", 0.2242f }, { "warp", 0.163f },
                               { "chromatic", 0.0824f }, { "sensitivity", 0.1202f } } },
        { "Master Overlay", { { "background_hue", 205.0f }, { "background_saturation", 0.8f },
                              { "background_value", 0.07f }, { "bg_transparent", 1.0f }, { "sc_amount", 0.3582f },
                              { "sc_size", 1.0f }, { "sc_y", -0.7433f }, { "sc_width", 0.0f }, { "vm_amount", 1.0f },
                              { "vm_style", 2.0f }, { "vm_width", 0.9047f }, { "vm_length", 0.9029f },
                              { "vm_floor", -48.895f }, { "byp_loud", 1.0f }, { "au_amount", 1.0f },
                              { "au_height", 0.85f }, { "au_shimmer", 0.6f }, { "au_glow", 1.0f },
                              { "sp_amount", 0.6125f }, { "sp_fft", 2.0f }, { "sp_smooth", 0.1026f },
                              { "sp_hue", 0.0f }, { "sp_colour", 0.0f }, { "glow", 0.45f }, { "bloom", 0.4f },
                              { "chromatic", 0.0204f }, { "sensitivity", 0.2847f } } },
        { "Refreshing Phase", { { "background_hue", 270.0f }, { "background_saturation", 0.6f },
                                { "background_value", 0.06f }, { "bg_transparent", 1.0f }, { "sc_amount", 0.5042f },
                                { "sc_size", 1.0f }, { "sc_y", -0.6386f }, { "sc_trails", 0.6f },
                                { "sc_hue", 216.7347f }, { "sc_colour", 0.6245f }, { "wf_colour", 0.0f },
                                { "st_amount", 1.0f }, { "st_size", 0.3161f }, { "st_y", 0.6869f },
                                { "st_labels", 0.0f }, { "st_hue", 203.2653f }, { "st_colour", 0.5185f },
                                { "glow", 0.0f }, { "bloom", 0.2177f }, { "scanlines", 0.6394f }, { "warp", 0.5175f } } },
    };
    std::vector<VisualPreset> builtins;
    for (const auto& look : looks)
    {
        VisualPreset p;
        p.name = look.name;
        // A clean base: no CRT texture, full brightness, a soft vignette.
        for (const auto& control : lookControls)
            control.ref(p.look) = startupDefaultValueOf(true, control.id, control.defaultValue);
        for (const auto& [id, value] : look.values)
            if (const auto* control = findControl(id)) control->ref(p.look) = value;
        builtins.push_back(p);
    }
    return builtins;
}
}

namespace
{
std::vector<VisualPreset> lyricBuiltInPresets()
{
    // The two written here; the rest of Lyric Video Maker's factory looks are
    // the files in FactoryLooks/LyricVideoMaker/.
    std::vector<VisualPreset> builtins;
    {
        // A heavy, bold CRT: big type, deep curvature, blurred backdrop, letterbox.
        VisualPreset p;
        p.name = "Tuff";
        p.look.glow = 0.02f; p.look.bloom = 0.13f; p.look.scanlines = 0.6f; p.look.warp = 0.86f; p.look.noise = 0.0f;
        p.look.chromatic = 0.07f; p.look.textSize = 178.69f; p.look.opacity = 1.0f;
        p.look.sensitivity = 1.0f; p.look.textHue = 0.0f; p.look.textSaturation = 0.0f;
        p.look.textBrightness = 0.25f; p.look.tracking = -0.34f; p.look.crtStatic = 0.3f; p.look.staticBrightness = 0.3f;
        p.look.cameraZoom = 1.37f; p.look.cameraRotation = 0.0f; 
        p.look.shadowOffsetX = -0.14f; p.look.shadowOffsetY = 6.81f; p.look.shadowBlur = 20.0f;
        p.look.shadowBrightness = 0.59f; p.look.lightLeakHue = 144.16f; p.look.lineSpacing = 1.71f;
        p.look.effects.echoAmount = 0.305f; p.look.effects.echoSpread = 0.223f; p.look.effects.gradientAngle = 237.83f;
        p.look.effects.vignetteAmount = 1.0f; p.look.effects.letterboxAmount = 0.207f;
        builtins.push_back(p);
    }
    {
        // Tuff's curvature and echo with a cooler, cleaner signal.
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
    return builtins;
}
}

// The look files of FactoryLooks/, compiled in (cmake/FactoryLooks.cmake).
namespace FactoryLooks
{
const std::vector<const char*>& filesLyricVideoMaker();
const std::vector<const char*>& filesAudioPlayground();
}

namespace
{
// A product's factory looks: the ones written above, then every look file in
// its FactoryLooks/ folder. A file named like an earlier look replaces it.
std::vector<VisualPreset> factoryLooks(bool audioLabEdition)
{
    auto looks = audioLabEdition ? audioLabBuiltInPresets() : lyricBuiltInPresets();
    for (const auto* text : audioLabEdition ? FactoryLooks::filesAudioPlayground() : FactoryLooks::filesLyricVideoMaker())
    {
        const auto xml = juce::XmlDocument::parse(juce::String::fromUTF8(text));
        if (xml == nullptr || !xml->hasTagName("VisualPreset"))
        {
            jassertfalse; // A file in FactoryLooks/ is not a look.
            continue;
        }
        auto look = PresetManager::fromXml(*xml);
        if (look.name.isEmpty()) continue;
        const auto same = std::find_if(looks.begin(), looks.end(), [&](const VisualPreset& p) { return p.name == look.name; });
        if (same != looks.end()) *same = look;
        else looks.push_back(look);
    }
    return looks;
}
}

std::vector<VisualPreset> PresetManager::getBuiltInPresets()
{
    return factoryLooks(Edition::audioLab);
}

juce::StringArray PresetManager::getFactoryPresetNames(bool audioLabEdition)
{
    juce::StringArray names;
    for (const auto& preset : factoryLooks(audioLabEdition))
        names.add(preset.name);
    return names;
}

namespace { juce::File libraryOverride; }

void PresetManager::setLibraryDirectoryForTesting(const juce::File& directory)
{
    libraryOverride = directory;
}

juce::File PresetManager::getLibraryDirectory()
{
    return getLibraryDirectory(Edition::audioLab);
}

juce::File PresetManager::getLibraryDirectory(bool audioLabEdition)
{
    if (libraryOverride != juce::File())
        return audioLabEdition == Edition::audioLab ? libraryOverride
                                                    : libraryOverride.getChildFile("Other product library");
    const auto hainstorm = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Hainstorm");
    const auto library = hainstorm.getChildFile(Edition::libraryFolderOf(audioLabEdition));
    // A library made before the products were renamed: copied to the new
    // folder the first time it is wanted (the old one is left alone).
    if (!library.exists())
        if (const auto former = hainstorm.getChildFile(Edition::formerLibraryFolderOf(audioLabEdition)); former.isDirectory())
            former.copyDirectoryTo(library);
    return library;
}

juce::File PresetManager::getPresetDirectory()
{
    return getLibraryDirectory().getChildFile("Presets");
}

juce::File PresetManager::getPresetFile(const juce::String& name) const
{
    if (const auto stored = userFiles.find(name); stored != userFiles.end()) return stored->second;
    return presetFolder().getChildFile(legalName(name) + ".xml");
}
