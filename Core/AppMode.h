#pragma once

#include <juce_core/juce_core.h>
#include <atomic>

// Lyric Video Maker and Audio Playground also run as their own apps (the Standalone target):
// the app plays the project's audio file through the plug-in, keeps the
// timeline's time, and renders exports itself, with no DAW.
namespace AppMode
{
inline std::atomic<bool> standaloneFlag { false };
// Set once by the app at startup, before any editor exists.
inline void setStandalone(bool standalone) { standaloneFlag.store(standalone); }
inline bool isStandalone() { return standaloneFlag.load(); }
// Wording that mentions the DAW has an app version.
inline juce::String pick(const juce::String& plugin, const juce::String& app) { return isStandalone() ? app : plugin; }
}
