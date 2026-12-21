#pragma once

#include <juce_core/juce_core.h>
#include <cstdio>
#include <filesystem>

namespace SafeFiles
{
// The writer closes the file and returns true only for a finished, wanted
// result. Preserve the suffix so encoders can infer the output container.
template <typename Writer>
juce::Result writeStaged(const juce::File& destination, Writer&& write)
{
    const auto stage = destination.getSiblingFile("stage-" + juce::Uuid().toString() + destination.getFileExtension());
    const auto path = [](const juce::File& file) -> std::filesystem::path
    {
       #if JUCE_WINDOWS
        return file.getFullPathName().toWideCharPointer();
       #else
        return file.getFullPathName().toRawUTF8();
       #endif
    };
    const auto stagePath = path(stage);
   #if JUCE_WINDOWS
    auto* handle = _wfopen(stagePath.c_str(), L"wbx");
   #else
    auto* handle = std::fopen(stagePath.c_str(), "wbx");
   #endif
    if (handle == nullptr)
        return juce::Result::fail("Could not create a temporary file beside " + destination.getFullPathName());

    juce::TemporaryFile cleanup(destination, stage);
    if (std::fclose(handle) != 0 || !write(stage) || !stage.existsAsFile() || stage.getSize() <= 0)
        return juce::Result::fail("Could not finish writing " + destination.getFullPathName());

    // Both paths are in the same directory. Never fall back to copying over
    // the existing file if the filesystem refuses the rename.
    std::error_code error;
    std::filesystem::rename(stagePath, path(destination), error);
    if (error)
        return juce::Result::fail("Could not replace " + destination.getFullPathName());
    return juce::Result::ok();
}

inline juce::Result writeStagedXml(const juce::File& destination, const juce::XmlElement& xml)
{
    return writeStaged(destination, [&](const juce::File& stage)
    {
        juce::FileOutputStream stream(stage);
        if (!stream.openedOk()) return false;
        xml.writeTo(stream);
        stream.flush();
        return stream.getStatus().wasOk();
    });
}
}
