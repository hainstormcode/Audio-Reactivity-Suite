#include "VideoReader.h"
#include "PictureDecoder.h"
#include <cmath>
#include <cstring>
#if JUCE_MAC
 #include <Accelerate/Accelerate.h>
#endif

#if !defined(_WIN32) && !defined(__APPLE__)
// No system decoder here: no video.
std::unique_ptr<VideoDecoding::Decoder> VideoDecoding::Decoder::open(const std::string&, std::string& error)
{
    error = "This system has no video decoder Timing Lab can use.";
    return nullptr;
}
#endif

namespace
{
// Even sizes: the system's scalers and YUV formats want them.
int even(double value) { return juce::jmax(2, (int)std::lround(value / 2.0) * 2); }
}

VideoReader::VideoReader(std::unique_ptr<VideoDecoding::Decoder> fileDecoder, const VideoInfo& facts)
    : decoder(std::move(fileDecoder)), info(facts), wantedWidth(facts.width), wantedHeight(facts.height)
{
}

VideoReader::~VideoReader() = default;

std::unique_ptr<VideoReader> VideoReader::open(const juce::File& file, juce::String& error)
{
    std::string message;
    const auto path = file.getFullPathName().toStdString();
    auto decoder = isPictureFile(file) ? VideoDecoding::openPicture(path, message) : VideoDecoding::Decoder::open(path, message);
    if (decoder == nullptr)
    {
        error = juce::String::fromUTF8(message.c_str());
        if (error.isEmpty()) error = "It could not be read.";
        return nullptr;
    }
    const auto& facts = decoder->facts();
    VideoInfo info;
    info.duration = facts.duration;
    info.rotation = facts.rotation;
    const bool sideways = facts.rotation == 90 || facts.rotation == 270;
    info.width = sideways ? facts.storedHeight : facts.storedWidth;
    info.height = sideways ? facts.storedWidth : facts.storedHeight;
    info.frameRate = facts.frameRate;
    info.codec = juce::String::fromUTF8(facts.codec.c_str());
    info.hasAudio = facts.hasAudio;
    info.still = facts.still;
    return std::unique_ptr<VideoReader>(new VideoReader(std::move(decoder), info));
}

juce::StringArray VideoReader::pictureExtensions()
{
   #if defined(_WIN32) || defined(__APPLE__)
    juce::StringArray extensions;
    for (const auto& extension : VideoDecoding::pictureExtensions()) extensions.add(extension);
    return extensions;
   #else
    return {};
   #endif
}

bool VideoReader::isPictureFile(const juce::File& file)
{
    const auto extension = file.getFileExtension();
    return extension.isNotEmpty() && pictureExtensions().contains(extension, true);
}

juce::StringArray VideoReader::fileExtensions()
{
   #if defined(_WIN32)
    juce::StringArray extensions { ".mp4", ".mov", ".m4v", ".wmv", ".avi" };
   #elif defined(__APPLE__)
    juce::StringArray extensions { ".mov", ".mp4", ".m4v" };
   #else
    juce::StringArray extensions;
   #endif
    extensions.addArray(pictureExtensions());
    return extensions;
}

juce::String VideoReader::fileWildcard()
{
    juce::StringArray patterns;
    for (const auto& extension : fileExtensions()) patterns.add("*" + extension);
    return patterns.joinIntoString(";");
}

bool VideoReader::isVideoFile(const juce::File& file)
{
    const auto extension = file.getFileExtension();
    return extension.isNotEmpty() && fileExtensions().contains(extension, true);
}

void VideoReader::setMaximumSize(int width, int height, bool stepped)
{
    int uprightWidth = info.width, uprightHeight = info.height;
    if (width > 0 && height > 0 && info.width > 0 && info.height > 0)
    {
        const double asked = juce::jmin(1.0, juce::jmin((double)width / info.width, (double)height / info.height));
        // Decoded at one of a few sizes, not at every size asked for: a
        // decoder restarts (and seeks) when its size changes, and a clip whose
        // scale is keyframed or pulsed asks for another size nearly every
        // frame. A size up to the next step; a smaller one only once it is
        // well below the size decoded now (no flutter between two steps).
        static constexpr double steps[] { 1.0 / 8.0, 1.0 / 6.0, 1.0 / 4.0, 1.0 / 3.0, 1.0 / 2.0, 2.0 / 3.0, 5.0 / 6.0, 1.0 };
        double scale = asked;
        if (stepped)
        {
            scale = 1.0;
            for (const double step : steps)
                if (step >= asked - 1.0e-6) { scale = step; break; }
            if (scale < decodeScale && asked > decodeScale * 0.55) scale = decodeScale;
        }
        decodeScale = scale;
        if (scale < 1.0)
        {
            uprightWidth = even(info.width * scale);
            uprightHeight = even(info.height * scale);
        }
    }
    wantedWidth = uprightWidth;
    wantedHeight = uprightHeight;
    const bool native = uprightWidth == info.width && uprightHeight == info.height;
    const bool sideways = info.rotation == 90 || info.rotation == 270;
    const int storedWidth = native ? 0 : (sideways ? uprightHeight : uprightWidth);
    const int storedHeight = native ? 0 : (sideways ? uprightWidth : uprightHeight);
    if (storedWidth != decodeWidth || storedHeight != decodeHeight)
    {
        decodeWidth = storedWidth;
        decodeHeight = storedHeight;
        sizeChanged = true;
    }
}

void VideoReader::restart(double seconds)
{
    decoder->setOutputSize(decodeWidth, decodeHeight);
    sizeChanged = false;
    haveCurrent = haveUpcoming = atEnd = false;
    started = decoder->start(seconds);
}

void VideoReader::advanceTo(double seconds)
{
    // A frame's time and the asked-for time can differ by rounding: within
    // this, the frame is the one on show.
    constexpr double tolerance = 1.0e-4;
    for (int guard = 0; guard < 1000000; ++guard)
    {
        if (!haveUpcoming)
        {
            if (atEnd || !started) return;
            if (!decoder->next(upcoming))
            {
                atEnd = true;
                return;
            }
            haveUpcoming = true;
        }
        if (upcoming.time > seconds + tolerance) return;
        std::swap(current, upcoming);
        haveCurrent = true;
        haveUpcoming = false;
    }
}

bool VideoReader::readFrame(double seconds, juce::Image& frame)
{
    if (decoder == nullptr) return false;
    if (!std::isfinite(seconds)) seconds = 0.0;
    seconds = juce::jlimit(0.0, juce::jmax(0.0, info.duration), seconds);
    // A picture: the one frame, decoded once at this size.
    if (info.still)
    {
        if (!started || sizeChanged || !haveCurrent)
        {
            restart(0.0);
            advanceTo(0.0);
            if (!haveCurrent && haveUpcoming) { std::swap(current, upcoming); haveCurrent = true; haveUpcoming = false; }
        }
        if (!haveCurrent) return false;
        toImage(current, frame);
        return frame.isValid();
    }
    const double frameLength = info.frameRate > 1.0 ? 1.0 / info.frameRate : 1.0 / 30.0;
    // Back from the frame on show, or so far ahead that decoding every frame
    // on the way would take longer than a seek: start again there.
    const bool behind = haveCurrent && seconds + 1.0e-4 < current.time;
    const bool farAhead = haveCurrent && seconds > current.time + juce::jmax(2.0, 45.0 * frameLength);
    if (!started || sizeChanged || behind || farAhead || (atEnd && !haveCurrent))
        restart(seconds);
    advanceTo(seconds);
    if (!haveCurrent)
    {
        // Before the first frame (a file whose first frame starts late): show it.
        if (!haveUpcoming) return false;
        std::swap(current, upcoming);
        haveCurrent = true;
        haveUpcoming = false;
    }
    toImage(current, frame);
    return frame.isValid();
}

void VideoReader::turnUpright(const juce::uint8* in, int w, int h, int rotation, juce::uint8* out, size_t outRow, bool system)
{
    const size_t inRow = (size_t)w * 4;
    const bool sideways = rotation == 90 || rotation == 270;
    const int outWidth = sideways ? h : w, outHeight = sideways ? w : h;
#if JUCE_MAC
    // Accelerate turns it in one pass, on the vector unit and in tiles
    // (every frame of a phone video: not a pixel at a time).
    if (system && (rotation == 90 || rotation == 180 || rotation == 270))
    {
        const vImage_Buffer from { const_cast<juce::uint8*>(in), (vImagePixelCount)h, (vImagePixelCount)w, inRow };
        vImage_Buffer to { out, (vImagePixelCount)outHeight, (vImagePixelCount)outWidth, outRow };
        const uint8_t turn = rotation == 90 ? kRotate90DegreesClockwise : rotation == 180 ? kRotate180DegreesClockwise : kRotate270DegreesClockwise;
        const Pixel_8888 none { 0, 0, 0, 0 };
        if (vImageRotate90_ARGB8888(&from, &to, turn, none, kvImageNoFlags) == kvImageNoError) return;
    }
#else
    juce::ignoreUnused(system);
#endif
    // Turned clockwise: the stored frame's (sx, sy) shows at (dx, dy). Along
    // an output row the source steps by a whole pixel or a whole row.
    const auto row = (std::ptrdiff_t)inRow;
    for (int dy = 0; dy < outHeight; ++dy)
    {
        auto* line = out + (size_t)dy * outRow;
        std::ptrdiff_t at = (std::ptrdiff_t)dy * row, step = 4;
        if (rotation == 90) { at = (std::ptrdiff_t)(h - 1) * row + (std::ptrdiff_t)dy * 4; step = -row; }
        else if (rotation == 180) { at = (std::ptrdiff_t)(h - 1 - dy) * row + (std::ptrdiff_t)(w - 1) * 4; step = -4; }
        else if (rotation == 270) { at = (std::ptrdiff_t)(w - 1 - dy) * 4; step = row; }
        for (int dx = 0; dx < outWidth; ++dx, at += step)
            std::memcpy(line + (size_t)dx * 4, in + at, 4);
    }
}

void VideoReader::toImage(const VideoDecoding::Frame& source, juce::Image& image) const
{
    const int w = source.width, h = source.height;
    if (w <= 0 || h <= 0 || source.bgra.size() < (size_t)w * (size_t)h * 4) return;
    const int rotation = source.upright ? 0 : info.rotation;
    const bool sideways = rotation == 90 || rotation == 270;
    const int outWidth = sideways ? h : w, outHeight = sideways ? w : h;
    // The caller's image is written over only when nothing else shares it.
    juce::Image upright;
    if (image.isValid() && image.getReferenceCount() == 1 && image.getWidth() == outWidth
        && image.getHeight() == outHeight && image.getFormat() == juce::Image::ARGB)
        upright = image;
    else
        upright = juce::Image(juce::Image::ARGB, outWidth, outHeight, false, juce::SoftwareImageType());
    {
        juce::Image::BitmapData out(upright, juce::Image::BitmapData::writeOnly);
        const auto* in = source.bgra.data();
        const size_t inRow = (size_t)w * 4;
        if (rotation == 0 && out.pixelStride == 4)
        {
            for (int y = 0; y < h; ++y)
                std::memcpy(out.getLinePointer(y), in + (size_t)y * inRow, inRow);
        }
        else if (out.pixelStride == 4 && out.lineStride > 0)
            turnUpright(in, w, h, rotation, out.getLinePointer(0), (size_t)out.lineStride);
        else
        {
            // Turned clockwise: the stored frame's (sx, sy) shows at (dx, dy).
            for (int dy = 0; dy < outHeight; ++dy)
            {
                auto* line = out.getLinePointer(dy);
                for (int dx = 0; dx < outWidth; ++dx)
                {
                    int sx = dx, sy = dy;
                    if (rotation == 90) { sx = dy; sy = h - 1 - dx; }
                    else if (rotation == 180) { sx = w - 1 - dx; sy = h - 1 - dy; }
                    else if (rotation == 270) { sx = w - 1 - dy; sy = dx; }
                    std::memcpy(line + (size_t)dx * (size_t)out.pixelStride, in + (size_t)sy * inRow + (size_t)sx * 4, 4);
                }
            }
        }
    }
    // A decoder that could not scale gives the file's own size: scale here.
    if ((outWidth > wantedWidth + 2 || outHeight > wantedHeight + 2) && wantedWidth > 0 && wantedHeight > 0)
        upright = upright.rescaled(wantedWidth, wantedHeight, juce::Graphics::mediumResamplingQuality);
    image = upright;
}
