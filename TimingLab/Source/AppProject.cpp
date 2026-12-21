#include "SafeFiles.h"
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
        if (stateXml == nullptr || !state.fromBase64Encoding(stateXml->getAllSubText().trim())) return false;
        if (SafeFiles::stateHasDocumentType(state.getData(), state.getSize())) return false;
        const auto wrapper = juce::AudioProcessor::getXmlFromBinary(state.getData(), (int)state.getSize());
        return wrapper != nullptr && (wrapper->hasTagName("TimingLabState") || wrapper->hasTagName("LyricVSTWrapper"));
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
// Every absolute path a project's XML names (its media, its song, its
// font and LUT), into `paths`.
void collectPaths(const juce::XmlElement& xml, juce::StringArray& paths)
{
    for (int i = 0; i < xml.getNumAttributes(); ++i)
    {
        const auto value = xml.getAttributeValue(i);
        if (value.length() > 2 && value.length() < 4096 && (value.containsChar('/') || value.containsChar('\\'))
            && juce::File::isAbsolutePath(value))
            paths.addIfNotAlreadyThere(value);
    }
    for (const auto* child : xml.getChildIterator()) collectPaths(*child, paths);
}

// The folders a project reads from (beside it, and where its files are),
// each read once here, on the message thread, before anything reads them
// in the background. On the Mac, the first read of a protected folder
// (Downloads, Desktop, Documents, a removable disk) asks for access, and
// waits for the answer: asked here, it is asked once. Read first from many
// threads at once (video readers, thumbnails, sound extraction), it was
// asked once for every file.
void touchFolders(const juce::File& projectFile, const juce::XmlElement* state)
{
    juce::StringArray paths;
    paths.add(projectFile.getFullPathName());
    if (state != nullptr) collectPaths(*state, paths);
    juce::StringArray folders;
    for (const auto& path : paths)
        folders.addIfNotAlreadyThere(juce::File(path).getParentDirectory().getFullPathName());
    for (const auto& path : folders)
    {
        const juce::File folder(path);
        if (!folder.isDirectory()) continue;
        // (Its first entry is enough: listing the folder is what asks.)
        for (const auto& entry : juce::RangedDirectoryIterator(folder, false, "*", juce::File::findFiles))
        {
            juce::ignoreUnused(entry);
            break;
        }
    }
}

juce::Result write(const juce::File& file, LyricVSTAudioProcessor& processor, const juce::ValueTree& session)
{
    juce::XmlElement root(rootTag.toString());
    root.setAttribute("product", Edition::productName);
    root.setAttribute("version", formatVersion);
    root.setAttribute("savedBy", juce::String(Edition::productName) + " " + JucePlugin_VersionString);
    if (session.isValid())
        if (auto xml = session.createXml())
            root.addChildElement(xml.release());
    juce::MemoryBlock state;
    processor.getStateForProjectFile(state, file);
    root.createNewChildElement("PluginState")->addTextElement(state.toBase64Encoding());

    // Written beside the project first, then put in its place in one step
    // (never by deleting the saved project first): a save that fails at any
    // point leaves the project as it was last saved.
    const auto temporary = file.getSiblingFile(file.getFileName() + ".saving");
    if (!root.writeTo(temporary))
    {
        temporary.deleteFile();
        return juce::Result::fail("Could not write " + file.getFullPathName() + ". Is the folder writable?");
    }
    if (!temporary.replaceFileIn(file))
    {
        temporary.deleteFile();
        return juce::Result::fail("Could not replace " + file.getFullPathName() + ".");
    }
    return juce::Result::ok();
}
}

juce::Result save(const juce::File& file, LyricVSTAudioProcessor& processor, const AppEngine& engine)
{
    return write(file, processor, engine.getSessionState(file));
}

juce::Result save(const juce::File& file, LyricVSTAudioProcessor& processor)
{
    return write(file, processor, {});
}

juce::Result load(const juce::File& file, LyricVSTAudioProcessor& processor, AppEngine& engine, juce::File& missingAudio)
{
    missingAudio = juce::File();
    juce::MemoryBlock state;
    juce::String error;
    const auto root = readProject(file, state, error);
    if (root == nullptr) return juce::Result::fail(error);
    // Access to its folders asked for once, before anything reads them.
    {
        const auto wrapper = juce::AudioProcessor::getXmlFromBinary(state.getData(), (int)state.getSize());
        auto all = std::make_unique<juce::XmlElement>(*root);
        if (wrapper != nullptr) all->addChildElement(new juce::XmlElement(*wrapper));
        touchFolders(file, all.get());
    }
    processor.setStateInformation(state.getData(), (int)state.getSize());
    if (const auto& problem = processor.getStateProblem(); problem.isNotEmpty())
        return juce::Result::fail(file.getFileName() + " could not be opened. " + problem);
    // Videos moved with the project's folder (or copied with it) are found there.
    processor.getProject().relinkMissingMedia(file);

    if (const auto* session = root->getChildByName("Session"))
        missingAudio = engine.setSessionState(juce::ValueTree::fromXml(*session), file);
    return juce::Result::ok();
}

}
