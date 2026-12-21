#pragma once

#include "SafeFiles.h"

// Shared projects refer to files placed beside them by the sender. Store
// only the filename, never an absolute path or parent directory chain.
namespace SharedAssets
{
inline juce::String filename(const juce::String& path)
{
    const auto name = path.replaceCharacter('\\', '/').fromLastOccurrenceOf("/", false, false);
    return name == "." || name == ".." || name.containsChar(':') ? juce::String() : name;
}

inline bool resolve(juce::XmlElement& wrapper, const juce::File& project)
{
    auto* settings = wrapper.getChildByName("PARAMETERS");
    if (settings == nullptr || SafeFiles::isNetworkPath(project.getFullPathName())) return false;
    bool changed = false;
    for (const auto* key : { "custom_font_path", "lut_path" })
    {
        const auto field = juce::String(key) + "_relative";
        if (!settings->hasAttribute(field)) continue;
        const auto name = settings->getStringAttribute(field);
        settings->removeAttribute(field);
        if (name.isNotEmpty() && filename(name) == name)
            settings->setAttribute(key, project.getParentDirectory().getChildFile(name).getFullPathName());
        changed = true;
    }
    return changed;
}
}
