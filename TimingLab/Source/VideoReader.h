#pragma once

#include <juce_graphics/juce_graphics.h>
#include "VideoDecoder.h"
#include <memory>

// A video file's facts, as Timing Lab shows them: the picture's upright size.
struct VideoInfo
{
    double duration = 0.0;     // Seconds.
    int width = 0, height = 0; // Upright (a phone video stored on its side is tall here).
    double frameRate = 0.0;    // Nominal frames a second (0 when the file does not say).
    int rotation = 0;          // Degrees the stored frames are turned (clockwise) to be upright.
    juce::String codec;        // "H.264", "HEVC", "ProRes 422", ...
    bool hasAudio = false;
    // A picture (JPEG, PNG, HEIC, ...: PictureDecoder.h): one frame, held for
    // its duration (VideoDecoding::stillLength unless its clip is made longer).
    bool still = false;

    // Media Foundation decodes to RGB32. Its fourth byte is padding, so
    // even a source with alpha is opaque. Pictures use a separate decoder.
    juce::String importNotice() const
    {
       #if JUCE_WINDOWS
        if (!still) return "Windows imports video without transparency.";
       #endif
        return {};
    }
};

// Reads a video file's frames, upright, at most a given size (the system's
// decoder scales them as it decodes: VideoDecoder.h). Each part of the app
// that shows video (the preview, the export, the thumbnails, Subdivide's cut
// finder) has readers of its own: a reader is used by one thread at a time.
// Reading forward is quick (it decodes on from the last frame); a jump back,
// or far ahead, seeks.
class VideoReader
{
public:
    ~VideoReader();

    // The file, or nullptr with `error` saying why, in words for the user.
    static std::unique_ptr<VideoReader> open(const juce::File& file, juce::String& error);
    // The media files this system reads: videos (".mov", ".mp4", ...) and
    // pictures (".jpg", ".heic", ...), and as a file chooser's pattern.
    static juce::StringArray fileExtensions();
    static juce::String fileWildcard();
    // A video or a picture (what the app imports as media).
    static bool isVideoFile(const juce::File& file);
    // A picture alone.
    static juce::StringArray pictureExtensions();
    static bool isPictureFile(const juce::File& file);

    const VideoInfo& getInfo() const { return info; }

    // Frames come out fitting inside this size, keeping their shape, and
    // never larger than the file's own (0 x 0: the file's own size).
    // `stepped`: decoded at one of a few sizes at least this large, so a size
    // that keeps changing (a keyframed scale) does not restart the decoder
    // each frame (the render). Exact (masking, which caches what it cuts).
    void setMaximumSize(int width, int height, bool stepped = false);
    // The frame on show at `seconds` (the last one starting at or before it;
    // the first before the first, the last after the last), into `frame`.
    // False when the video cannot be decoded there.
    bool readFrame(double seconds, juce::Image& frame);
    // When the frame read last starts.
    double getFrameTime() const { return haveCurrent ? current.time : 0.0; }

    // A stored frame (`width` x `height`, four bytes a pixel) turned
    // clockwise by `rotation` (0, 90, 180 or 270 degrees) into `out` (four
    // bytes a pixel, rows `outRowBytes` apart). `system`: by the system's
    // image library where there is one (Accelerate on the Mac), else the
    // plain way, which it is the same as (the checks compare them).
    static void turnUpright(const juce::uint8* bgra, int width, int height, int rotation, juce::uint8* out, size_t outRowBytes,
                            bool system = true);

private:
    VideoReader(std::unique_ptr<VideoDecoding::Decoder> decoder, const VideoInfo& info);

    std::unique_ptr<VideoDecoding::Decoder> decoder;
    VideoInfo info;
    // The decoder's output, in stored orientation (0 x 0: the file's own size).
    int decodeWidth = 0, decodeHeight = 0;
    // The upright size wanted (frames the decoder could not scale are scaled
    // to it here).
    int wantedWidth = 0, wantedHeight = 0;
    double decodeScale = 1.0; // The step decoded at now (setMaximumSize).
    bool sizeChanged = true;
    VideoDecoding::Frame current, upcoming;
    bool started = false, haveCurrent = false, haveUpcoming = false, atEnd = false;

    void restart(double seconds);
    void advanceTo(double seconds);
    void toImage(const VideoDecoding::Frame& source, juce::Image& image) const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VideoReader)
};
