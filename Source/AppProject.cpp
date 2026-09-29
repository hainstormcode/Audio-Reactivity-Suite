#include "AppProject.h"
#include "PluginProcessor.h"

namespace AppProject
{
namespace
{
const juce::Identifier rootTag { "HainstormProject" };
}

juce::Result save(const juce::File& file, LyricVSTAudioProcessor& processor, const AppEngine& engine)
{
    juce::XmlElement root(rootTag.toString());
    root.setAttribute("product", Edition::productName);
    root.setAttribute("version", formatVersion);
    root.setAttribute("savedBy", juce::String(Edition::productName) + " " + JucePlugin_VersionString);
    if (auto session = engine.getSessionState(file).createXml())
        root.addChildElement(session.release());
    juce::MemoryBlock state;
    processor.getStateInformation(state);
    root.createNewChildElement("PluginState")->addTextElement(state.toBase64Encoding());

    // Written beside the project first, then moved over it: a failed save
    // never leaves a half-written project.
    const auto temporary = file.getSiblingFile(file.getFileName() + ".saving");
    if (!root.writeTo(temporary))
    {
        temporary.deleteFile();
        return juce::Result::fail("Could not write " + file.getFullPathName() + ". Is the folder writable?");
    }
    if (!temporary.moveFileTo(file))
    {
        temporary.deleteFile();
        return juce::Result::fail("Could not replace " + file.getFullPathName() + ".");
    }
    return juce::Result::ok();
}

juce::Result load(const juce::File& file, LyricVSTAudioProcessor& processor, AppEngine& engine, juce::File& missingAudio)
{
    missingAudio = juce::File();
    const auto root = juce::XmlDocument::parse(file);
    if (root == nullptr || !root->hasTagName(rootTag.toString()))
        return juce::Result::fail(file.getFileName() + " is not a " + Edition::productName + " project.");
    const auto product = root->getStringAttribute("product");
    if (product != Edition::productName)
        return juce::Result::fail(file.getFileName() + " is a " + product + " project. Open it in " + product + ".");
    if (root->getIntAttribute("version") > formatVersion)
        return juce::Result::fail(file.getFileName() + " was saved by a newer version of " + Edition::productName
                                  + ". Update the app to open it.");

    juce::MemoryBlock state;
    if (const auto* stateXml = root->getChildByName("PluginState"); stateXml == nullptr
        || !state.fromBase64Encoding(stateXml->getAllSubText().trim()))
        return juce::Result::fail(file.getFileName() + " is damaged: its project data could not be read.");
    processor.setStateInformation(state.getData(), (int)state.getSize());
    processor.applyPendingContentEdit();

    if (const auto* session = root->getChildByName("Session"))
        missingAudio = engine.setSessionState(juce::ValueTree::fromXml(*session), file);
    return juce::Result::ok();
}
}
