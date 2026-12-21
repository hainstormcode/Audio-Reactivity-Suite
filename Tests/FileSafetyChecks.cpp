#include "../Core/StagedFile.h"
#include <iostream>
#include <stdexcept>

namespace
{
void require(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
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
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        folder.deleteRecursively();
        return 1;
    }
    return folder.deleteRecursively() ? 0 : 1;
}
