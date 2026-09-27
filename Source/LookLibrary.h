#pragma once

#include "LookControls.h"
#include <juce_core/juce_core.h>
#include <map>
#include <vector>

// Everything the Looks gallery offers besides whole saved looks: tags that
// describe a look, stage looks (one stage of a look, applied on top of
// another look) and recipes (a starting look plus a note on how its effects
// work together).
namespace LookLibrary
{
// Mood tags, derived from what a look actually does.
juce::StringArray tagsFor(const LookParams& look);
inline const juce::StringArray& allTags()
{
    static const juce::StringArray tags { "Retro CRT", "Paper & ink", "Clean", "Glitch", "Organic", "Energetic", "Calm" };
    return tags;
}

// A look with every effect off, clean light and readable type: where
// recipes start, and what "without this page" falls back towards.
LookParams cleanBase();

// Sets a control by ID (clamped to its range); unknown IDs are ignored.
void set(LookParams& look, const juce::String& id, float value);

// --- Stage looks ------------------------------------------------------------------

struct StageLook
{
    juce::String name;
    LookStage stage = LookStage::words;
    bool isFactory = false;
    juce::String note;                  // Factory looks say what they do.
    std::map<juce::String, float> values; // Only these controls change.
};

// Every control of a stage, as a stage look (saving "just the Lens").
StageLook capture(const LookParams& look, LookStage stage, const juce::String& name);
void apply(LookParams& look, const StageLook& stageLook);
// Stages that can be saved or applied on their own (all but the quick macros).
bool stageCanBeSaved(LookStage stage);
const char* stageKey(LookStage stage);

std::vector<StageLook> factoryStageLooks();
// ~/Library/.../LyricVST/Stages: user stage looks as small XML files.
juce::File stageDirectory();
std::vector<StageLook> loadStageLooks(); // Factory first, then the user's.
bool saveStageLook(const StageLook& stageLook);
bool deleteStageLook(const juce::String& name);

// --- Recipes ------------------------------------------------------------------------

struct Recipe
{
    juce::String name;
    juce::String note; // What each effect contributes; shown when applied.
    LookParams look;
};
const std::vector<Recipe>& recipes();
}
