#include "../Core/StagedFile.h"
#include "../Core/SafeFiles.h"
#include <iostream>
#include <stdexcept>

namespace
{
void require(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}

void checkStateLimits()
{
    juce::MemoryBlock data;
    for (int i = 0; i < 256; ++i)
    {
        const auto byte = (unsigned char)i;
        data.append(&byte, 1);
        juce::MemoryBlock decoded;
        require(SafeFiles::decodeProjectState(data.toBase64Encoding(), decoded) && decoded == data,
                "JUCE encoding round trip at every alignment");
    }
    const auto before = data;
    for (const auto* text : { "", ".", "0.", "-1...", "+2....", "1.a", "1....", "1.!!", "2.abc!",
                              "202000000.", "9999999999999999999999.", "12x.abcd" })
    {
        require(!SafeFiles::decodeProjectState(text, data) && data == before, "reject invalid state before decoding");
    }
    require(!SafeFiles::validHostStateSize(nullptr, 1) && !SafeFiles::validHostStateSize(&data, -1)
                && !SafeFiles::validHostStateSize(&data, 0)
                && SafeFiles::validHostStateSize(&data, SafeFiles::maximumHostStateBytes)
                && !SafeFiles::validHostStateSize(&data, SafeFiles::maximumHostStateBytes + 1),
            "host bounds before copy");
}

void checkProjectSave(const juce::File& folder)
{
    const auto project = folder.getChildFile("song.lyricvideo");
    const auto neighbour = project.getSiblingFile(project.getFileName() + ".saving");
    require(neighbour.replaceWithText("unrelated"), "create pre-existing sibling");
    juce::XmlElement xml("HainstormProject");
    xml.setAttribute("title", "Mix & vocals");
    require(SafeFiles::writeStagedXml(project, xml).wasOk(), "save new project");
    const auto restored = juce::XmlDocument::parse(project);
    require(restored != nullptr && restored->isEquivalentTo(&xml, false), "project XML round trip");
    const auto outer = SafeFiles::writeStaged(project, [&](const juce::File& stage)
    {
        require(stage.appendText("unfinished"), "write outer save");
        xml.setAttribute("title", "Second save");
        require(SafeFiles::writeStagedXml(project, xml).wasOk(), "save while another writer is pending");
        require(stage.loadFileAsString() == "unfinished", "independent staging paths");
        return false;
    });
    const auto saved = juce::XmlDocument::parse(project);
    require(outer.failed() && saved != nullptr && saved->isEquivalentTo(&xml, false), "preserve second save");
    require(neighbour.loadFileAsString() == "unrelated", "never touch the old staging filename");
    require(folder.getNumberOfChildFiles(juce::File::findFiles, "stage-*") == 0, "remove failed stages");
}

void checkReplacement(const juce::File& folder)
{
    const auto target = folder.getChildFile("my video.mov");
    require(target.replaceWithText("original"), "prepare target");
    for (const auto* partial : { "", "incomplete video", "cancelled" })
    {
        const auto failed = SafeFiles::writeStaged(target, [&](const juce::File& stage)
        {
            require(stage != target && stage.hasFileExtension(".mov") && stage.existsAsFile(), "reserved sibling");
            require(stage.appendText(partial), "write partial output");
            require(target.loadFileAsString() == "original", "previous output survives until commit");
            return false;
        });
        require(failed.failed() && target.loadFileAsString() == "original", "failure preserves original");
    }
    require(SafeFiles::writeStaged(target, [](const auto&) { return true; }).failed(), "reject empty result");
    require(target.loadFileAsString() == "original", "empty result preserves original");
    require(SafeFiles::writeStaged(target, [](const auto& stage) { return stage.appendText("complete"); }).wasOk(),
            "publish finished file");
    require(target.loadFileAsString() == "complete" && folder.getNumberOfChildFiles(juce::File::findFiles) == 1,
            "only finished output remains");
}
}

int main()
{
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getChildFile("suite-files-" + juce::Uuid().toString());
    if (folder.createDirectory().failed()) return 1;
    try
    {
        checkReplacement(folder);
        checkProjectSave(folder);
        checkStateLimits();
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        folder.deleteRecursively();
        return 1;
    }
    return folder.deleteRecursively() ? 0 : 1;
}
