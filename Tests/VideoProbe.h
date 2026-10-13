#pragma once

#include <juce_core/juce_core.h>

// What an exported video holds, asked of `ffprobe` (the FFmpeg installed on
// the development machine: the tests use it, the products do not).
namespace VideoProbe
{
struct Info
{
    double seconds = 0.0;
    bool video = false, audio = false;
    int width = 0, height = 0;
    juce::String codec;      // The video's: "h264", "prores", "qtrle".
    juce::String audioCodec; // "aac".
    int audioSampleRate = 0;
    bool alpha = false;      // The video's pixel format has an alpha channel.
};

inline juce::String tool(const juce::String& name)
{
    for (const auto* folder : { "/opt/homebrew/bin/", "/usr/local/bin/", "/usr/bin/" })
        if (juce::File(juce::String(folder) + name).existsAsFile())
            return juce::String(folder) + name;
    return name;
}

inline Info read(const juce::File& file)
{
    Info info;
    juce::ChildProcess process;
    if (!process.start(juce::StringArray { tool("ffprobe"), "-v", "error", "-show_entries",
                                           "stream=codec_type,codec_name,width,height,pix_fmt,sample_rate:format=duration",
                                           "-of", "json", file.getFullPathName() },
                       juce::ChildProcess::wantStdOut))
        return info;
    const auto report = juce::JSON::parse(process.readAllProcessOutput());
    info.seconds = report["format"]["duration"].toString().getDoubleValue();
    if (const auto* streams = report["streams"].getArray())
        for (const auto& stream : *streams)
        {
            if (stream["codec_type"].toString() == "audio")
            {
                info.audio = true;
                info.audioCodec = stream["codec_name"].toString();
                info.audioSampleRate = stream["sample_rate"].toString().getIntValue();
            }
            if (stream["codec_type"].toString() != "video") continue;
            info.video = true;
            info.codec = stream["codec_name"].toString();
            info.width = (int)stream["width"];
            info.height = (int)stream["height"];
            const auto format = stream["pix_fmt"].toString();
            info.alpha = format.startsWith("yuva") || format.startsWith("gbrap") || format.startsWith("ya")
                      || format.contains("rgba") || format.contains("argb") || format.contains("bgra") || format.contains("abgr");
        }
    return info;
}
}
