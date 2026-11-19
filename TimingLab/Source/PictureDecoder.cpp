#include "PictureDecoder.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace VideoDecoding
{
const std::vector<std::string>& pictureExtensions()
{
    // The common photo and graphics formats both systems read (on Windows,
    // HEIC, HEIF, AVIF and WebP need Microsoft's extensions: the error says so).
    static const std::vector<std::string> extensions { ".jpg", ".jpeg", ".jfif", ".png", ".gif", ".bmp", ".tif", ".tiff",
                                                        ".webp", ".heic", ".heif", ".hif", ".avif" };
    return extensions;
}

bool isPicturePath(const std::string& utf8Path)
{
    const auto dot = utf8Path.find_last_of('.');
    const auto slash = utf8Path.find_last_of("/\\");
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return false;
    std::string extension = utf8Path.substr(dot);
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    const auto& known = pictureExtensions();
    return std::find(known.begin(), known.end(), extension) != known.end();
}

void fitPicture(int width, int height, int maxWidth, int maxHeight, int& outWidth, int& outHeight)
{
    outWidth = std::max(1, width);
    outHeight = std::max(1, height);
    double scale = 1.0;
    if (maxWidth > 0 && maxHeight > 0)
        scale = std::min(scale, std::min((double)maxWidth / outWidth, (double)maxHeight / outHeight));
    scale = std::min(scale, (double)largestPicture / std::max(outWidth, outHeight));
    if (scale < 1.0)
    {
        outWidth = std::max(1, (int)std::lround(outWidth * scale));
        outHeight = std::max(1, (int)std::lround(outHeight * scale));
    }
}

void applyOrientation(std::vector<uint8_t>& bgra, int& width, int& height, int orientation)
{
    if (orientation < 2 || orientation > 8 || width <= 0 || height <= 0) return;
    const int w = width, h = height;
    const bool swaps = orientation >= 5;
    const int outWidth = swaps ? h : w, outHeight = swaps ? w : h;
    std::vector<uint8_t> turned((size_t)outWidth * (size_t)outHeight * 4);
    // EXIF: where the stored pixel (sx, sy) shows upright, as (dx, dy).
    for (int dy = 0; dy < outHeight; ++dy)
        for (int dx = 0; dx < outWidth; ++dx)
        {
            int sx = dx, sy = dy;
            switch (orientation)
            {
                case 2: sx = w - 1 - dx; sy = dy; break;          // Mirrored.
                case 3: sx = w - 1 - dx; sy = h - 1 - dy; break;  // Upside down.
                case 4: sx = dx; sy = h - 1 - dy; break;          // Mirrored, upside down.
                case 5: sx = dy; sy = dx; break;                  // Mirrored, on its side.
                case 6: sx = dy; sy = h - 1 - dx; break;          // Turned a quarter clockwise to show.
                case 7: sx = w - 1 - dy; sy = h - 1 - dx; break;  // Mirrored, on its other side.
                case 8: sx = w - 1 - dy; sy = dx; break;          // Turned a quarter anticlockwise to show.
                default: break;
            }
            std::memcpy(turned.data() + ((size_t)dy * (size_t)outWidth + (size_t)dx) * 4,
                        bgra.data() + ((size_t)sy * (size_t)w + (size_t)sx) * 4, 4);
        }
    bgra.swap(turned);
    width = outWidth;
    height = outHeight;
}

namespace
{
// A picture as a video of one frame, held from 0 to its length. It decodes
// once per size asked for and hands out that frame.
class StillDecoder final : public Decoder
{
public:
    StillDecoder(std::string file, const PictureFacts& picture) : path(std::move(file))
    {
        info.duration = stillLength;
        info.storedWidth = picture.width;
        info.storedHeight = picture.height;
        info.codec = picture.format;
        info.hasAlpha = picture.hasAlpha;
        info.still = true;
    }

    const Facts& facts() const override { return info; }

    void setOutputSize(int width, int height) override
    {
        wantedWidth = std::max(0, width);
        wantedHeight = std::max(0, height);
    }

    bool start(double) override
    {
        given = false;
        if (decoded && decodedWidth == wantedWidth && decodedHeight == wantedHeight) return true;
        std::string error;
        decoded = decodePicture(path, wantedWidth, wantedHeight, picture, error);
        decodedWidth = wantedWidth;
        decodedHeight = wantedHeight;
        picture.time = 0.0;
        picture.duration = stillLength;
        picture.upright = true;
        return decoded;
    }

    bool next(Frame& frame) override
    {
        if (!decoded || given) return false;
        frame.bgra = picture.bgra;
        frame.width = picture.width;
        frame.height = picture.height;
        frame.time = picture.time;
        frame.duration = picture.duration;
        frame.upright = true;
        given = true;
        return true;
    }

private:
    std::string path;
    Facts info;
    int wantedWidth = 0, wantedHeight = 0;
    int decodedWidth = -1, decodedHeight = -1;
    Frame picture;
    bool decoded = false, given = false;
};
}

std::unique_ptr<Decoder> openPicture(const std::string& utf8Path, std::string& error)
{
    PictureFacts facts;
    if (!readPictureFacts(utf8Path, facts, error)) return nullptr;
    if (facts.width <= 0 || facts.height <= 0)
    {
        error = "The picture has no size.";
        return nullptr;
    }
    // Decoded once now, small: a file the system names but cannot decode
    // (an extension without its codec) says so here, not later as a blank.
    Frame test;
    if (!decodePicture(utf8Path, 64, 64, test, error)) return nullptr;
    return std::make_unique<StillDecoder>(utf8Path, facts);
}

#if !defined(_WIN32) && !defined(__APPLE__)
// No system image codecs here.
bool readPictureFacts(const std::string&, PictureFacts&, std::string& error)
{
    error = "This system has no picture decoder Timing Lab can use.";
    return false;
}

bool decodePicture(const std::string&, int, int, Frame&, std::string& error)
{
    error = "This system has no picture decoder Timing Lab can use.";
    return false;
}
#endif
}
