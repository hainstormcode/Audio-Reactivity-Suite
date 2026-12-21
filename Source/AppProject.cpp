#include "SafeFiles.h"
#include "SharedAssets.h"
#include "StagedFile.h"
#include "AppProject.h"
#include "PluginProcessor.h"

namespace AppProject
{
namespace
{
const juce::Identifier rootTag { "HainstormProject" };

// The project's XML and its plug-in state, or why it cannot be read.
std::unique_ptr<juce::XmlElement> readProject(const juce::File& file, juce::MemoryBlock& state, juce::String& error)
{
    auto root = SafeFiles::parseXml(file);
    if (root == nullptr || !root->hasTagName(rootTag.toString()))
    {
        error = file.getFileName() + " is not a " + Edition::productName + " project.";
        return {};
    }
    const auto product = root->getStringAttribute("product");
    if (product != Edition::productName && product != Edition::formerProductNameOf(Edition::audioLab))
    {
        // The other product's project, under the name that product has now.
        const juce::String owner = product == Edition::formerProductNameOf(!Edition::audioLab)
                                       ? juce::String(Edition::productNameOf(!Edition::audioLab)) : product;
        error = file.getFileName() + " is a project made in " + owner + ". Open it in " + owner + ".";
        return {};
    }
    if (root->getIntAttribute("version") > formatVersion)
    {
        error = file.getFileName() + " was saved by a newer version of " + Edition::productName + ". Update the app to open it.";
        return {};
    }
    // The plug-in's state must be readable: the plug-in ignores state it
    // cannot read, so a damaged project opened as an empty one, and saving
    // it then replaced the project with that.
    const auto* stateXml = root->getChildByName("PluginState");
    const auto readable = [&]
    {
        if (stateXml == nullptr || !SafeFiles::decodeProjectState(stateXml->getAllSubText().trim(), state)) return false;
        if (SafeFiles::stateHasDocumentType(state.getData(), state.getSize())) return false;
        const auto wrapper = juce::AudioProcessor::getXmlFromBinary(state.getData(), (int)state.getSize());
        if (wrapper != nullptr && root->getBoolAttribute("shareable") && SharedAssets::resolve(*wrapper, file))
            juce::AudioProcessor::copyXmlToBinary(*wrapper, state);
        return wrapper != nullptr && (wrapper->hasTagName("LyricVSTWrapper") || wrapper->hasTagName("PARAMETERS"));
    };
    if (!readable())
    {
        error = file.getFileName() + " is damaged: its project data could not be read.";
        return {};
    }
    return root;
}
}

namespace
{
juce::Result write(const juce::File& file, const LyricVSTAudioProcessor::StateEncoder& encode,
                   const juce::ValueTree& session, bool sharing = false)
{
    juce::XmlElement root(rootTag.toString());
    root.setAttribute("product", Edition::productName);
    root.setAttribute("version", formatVersion);
    root.setAttribute("savedBy", juce::String(Edition::productName) + " " + JucePlugin_VersionString);
    if (session.isValid())
        if (auto xml = session.createXml())
            root.addChildElement(xml.release());
    juce::MemoryBlock state;
    encode(state);
    if (state.getSize() == 0) return juce::Result::fail("A project is still loading. Try saving again.");
    if (sharing) root.setAttribute("shareable", true);
    root.createNewChildElement("PluginState")->addTextElement(state.toBase64Encoding());

    return SafeFiles::writeStagedXml(file, root);
}
}

juce::Result save(const juce::File& file, LyricVSTAudioProcessor& processor, const AppEngine& engine)
{
    return prepareSave(file, processor, engine)();
}

std::function<juce::Result()> prepareSave(const juce::File& file, LyricVSTAudioProcessor& processor, const AppEngine& engine)
{
    return [file, encode = processor.captureState(), session = engine.getSessionState(file)]
    {
        return write(file, encode, session);
    };
}

juce::Result save(const juce::File& file, LyricVSTAudioProcessor& processor)
{
    return write(file, processor.captureState(), {});
}

juce::Result saveShareableCopy(const juce::File& file, LyricVSTAudioProcessor& processor, const AppEngine* engine)
{
    juce::ValueTree session;
    if (engine != nullptr)
    {
        session = engine->getSessionState({});
        const auto absolute = session["audio"].toString();
        const auto name = SharedAssets::filename(absolute.isNotEmpty() ? absolute : session["audioRelative"].toString());
        session.removeProperty("audio", nullptr);
        session.removeProperty("audioRelative", nullptr);
        if (name.isNotEmpty()) session.setProperty("audioRelative", name, nullptr);
    }
    return write(file, processor.captureState(true), session, true);
}

juce::Result load(const juce::File& file, LyricVSTAudioProcessor& processor, AppEngine& engine, juce::File& missingAudio)
{
    missingAudio = juce::File();
    juce::MemoryBlock state;
    juce::String error;
    const auto root = readProject(file, state, error);
    if (root == nullptr) return juce::Result::fail(error);
    processor.setStateInformation(state.getData(), (int)state.getSize());
    processor.applyPendingContentEdit();

    if (const auto* session = root->getChildByName("Session"))
        missingAudio = engine.setSessionState(juce::ValueTree::fromXml(*session), file);
    return juce::Result::ok();
}

juce::ValueTree readSnapshots(const juce::File& file, juce::String& error)
{
    juce::MemoryBlock state;
    const auto root = readProject(file, state, error);
    if (root == nullptr) return {};
    // The plug-in's state (PluginProcessor::getStateInformation): the snapshot
    // bank, with the look being edited in the entered snapshot, and the
    // parameters (Blend, preview quality) with the project's settings.
    const auto wrapper = juce::AudioProcessor::getXmlFromBinary(state.getData(), (int)state.getSize());
    const auto* bank = wrapper != nullptr ? wrapper->getChildByName("PresetBlend") : nullptr;
    if (bank == nullptr || bank->getNumChildElements() == 0)
    {
        error = file.getFileName() + " has no snapshots to import.";
        return {};
    }
    juce::ValueTree tree("ProjectSnapshots");
    tree.setProperty("name", file.getFileNameWithoutExtension(), nullptr);
    const auto* parameters = wrapper->getChildByName("PARAMETERS");
    const auto setting = [&](const char* name, const juce::var& fallback)
    {
        juce::var value = fallback;
        if (parameters != nullptr && parameters->hasAttribute(name))
            value = fallback.isBool() ? juce::var(parameters->getBoolAttribute(name))
                  : fallback.isInt() ? juce::var(parameters->getIntAttribute(name))
                                     : juce::var(parameters->getStringAttribute(name));
        tree.setProperty(name, value, nullptr);
    };
    setting("custom_font_path", juce::String());
    setting("lut_path", juce::String());
    setting("frame_format", 0);
    setting("safe_areas", false);
    setting("auto_quality", false);
    if (parameters != nullptr)
        for (const auto* parameter : parameters->getChildWithTagNameIterator("PARAM"))
        {
            const auto id = parameter->getStringAttribute("id");
            if (id == "preset_blend") tree.setProperty("blend", parameter->getDoubleAttribute("value"), nullptr);
            if (id == "render_scale") tree.setProperty("render_scale", parameter->getDoubleAttribute("value"), nullptr);
        }
    auto snapshots = juce::ValueTree::fromXml(*bank);
    snapshots.removeProperty("layer", nullptr);
    tree.appendChild(snapshots, nullptr);
    return tree;
}

juce::String importSnapshots(LyricVSTAudioProcessor& processor, const juce::ValueTree& snapshots)
{
    if (!snapshots.hasType("ProjectSnapshots")) return "That project could not be read";
    const auto name = snapshots.getProperty("name").toString();
    auto bank = PresetBlend::fromState(snapshots.getChildWithName("PresetBlend"), processor.getAPVTS());
    for (auto& slot : bank.slots) slot.pendingDefault = slot.legacyLive = false;
    const int count = (int)bank.slots.size();
    if (count == 0) return "\"" + name + "\" has no snapshots to import";
    processor.applySnapshotBank(std::move(bank), (float)(double)snapshots.getProperty("blend", 0.0));

    // The custom font and LUT are files on the computer the project was made
    // on: used when they are here too. A project without them keeps yours.
    juce::StringArray problems;
    if (const auto font = snapshots.getProperty("custom_font_path").toString(); font.isNotEmpty())
    {
        if (SafeFiles::localAsset(font) && juce::File(font).existsAsFile()) processor.setCustomFontPath(font);
        else problems.add("its custom font was not found (" + juce::File::createFileWithoutCheckingPath(font).getFileName() + ")");
    }
    if (const auto lut = snapshots.getProperty("lut_path").toString(); lut.isNotEmpty())
    {
        const auto problem = SafeFiles::localAsset(lut) ? processor.setLutPath(lut) : juce::String("not found");
        if (problem.isNotEmpty()) problems.add("its LUT was not used (" + juce::File::createFileWithoutCheckingPath(lut).getFileName() + ")");
    }
    // Its settings: the frame, safe areas and preview quality.
    auto& state = processor.getAPVTS().state;
    state.setProperty("frame_format", (int)snapshots.getProperty("frame_format", 0), nullptr);
    state.setProperty("safe_areas", (bool)snapshots.getProperty("safe_areas", false), nullptr);
    state.setProperty("auto_quality", (bool)snapshots.getProperty("auto_quality", false), nullptr);
    if (const double quality = snapshots.getProperty("render_scale", -1.0); std::isfinite(quality) && quality > 0.0)
        if (auto* parameter = processor.getAPVTS().getParameter("render_scale"))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(parameter->convertTo0to1((float)quality));
            parameter->endChangeGesture();
        }

    const auto done = "Imported " + juce::String(count) + (count == 1 ? " snapshot" : " snapshots") + " from \"" + name + "\"";
    return problems.isEmpty() ? done : done + "; " + problems.joinIntoString("; ");
}
}
