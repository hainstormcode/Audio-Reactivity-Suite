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
    double frameRate = 0.0;  // The video's (r_frame_rate: 30000/1001 is 29.97).
    // How the video's colours are labelled: "bt709", "tv" (empty: not labelled).
    juce::String colourMatrix, colourPrimaries, colourTransfer, colourRange;
};

inline juce::String tool(const juce::String& name)
{
    for (const auto* folder : { "/opt/homebrew/bin/", "/usr/local/bin/", "/usr/bin/" })
        if (juce::File(juce::String(folder) + name).existsAsFile())
            return juce::String(folder) + name;
    return name;
}

// The loudest sample of the file's audio, in dB (ffmpeg's volumedetect);
// -1000 when it has none.
inline double peakDecibels(const juce::File& file)
{
    juce::ChildProcess process;
    if (!process.start(juce::StringArray { tool("ffmpeg"), "-hide_banner", "-nostats", "-i", file.getFullPathName(), "-vn",
                                           "-af", "volumedetect", "-f", "null", "-" },
                       juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
        return -1000.0;
    const auto report = process.readAllProcessOutput();
    if (!report.contains("max_volume:")) return -1000.0;
    return report.fromFirstOccurrenceOf("max_volume:", false, false).upToFirstOccurrenceOf("dB", false, false).trim().getDoubleValue();
}

// Converts a song with ffmpeg (for songs in other formats, such as M4A).
inline bool convertSong(const juce::File& source, const juce::File& destination, const juce::StringArray& codecArguments)
{
    destination.deleteFile();
    juce::StringArray arguments { tool("ffmpeg"), "-hide_banner", "-loglevel", "error", "-y", "-i", source.getFullPathName() };
    arguments.addArray(codecArguments);
    arguments.add(destination.getFullPathName());
    juce::ChildProcess process;
    if (!process.start(arguments, juce::ChildProcess::wantStdErr)) return false;
    process.readAllProcessOutput();
    return process.getExitCode() == 0 && destination.getSize() > 0;
}

inline Info read(const juce::File& file)
{
    Info info;
    juce::ChildProcess process;
    if (!process.start(juce::StringArray { tool("ffprobe"), "-v", "error", "-show_entries",
                                           "stream=codec_type,codec_name,width,height,pix_fmt,sample_rate,r_frame_rate,color_space,color_primaries,color_transfer,color_range:format=duration",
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
            const auto rate = stream["r_frame_rate"].toString();
            const double over = rate.fromFirstOccurrenceOf("/", false, false).getDoubleValue();
            info.frameRate = rate.upToFirstOccurrenceOf("/", false, false).getDoubleValue() / (over > 0.0 ? over : 1.0);
            const auto label = [&](const char* name)
            {
                const auto text = stream[name].toString();
                return text == "unknown" ? juce::String() : text;
            };
            info.colourMatrix = label("color_space");
            info.colourPrimaries = label("color_primaries");
            info.colourTransfer = label("color_transfer");
            info.colourRange = label("color_range");
            const auto format = stream["pix_fmt"].toString();
            info.alpha = format.startsWith("yuva") || format.startsWith("gbrap") || format.startsWith("ya")
                      || format.contains("rgba") || format.contains("argb") || format.contains("bgra") || format.contains("abgr");
        }
    return info;
}
}
