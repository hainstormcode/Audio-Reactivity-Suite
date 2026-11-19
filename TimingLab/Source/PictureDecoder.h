#pragma once

// Picture files (JPEG, PNG, HEIC, ...) as media: read by the system's image
// codecs, ImageIO on the Mac (PictureDecoderMac.mm: HEIC and HEIF built in)
// and the Windows Imaging Component on Windows (PictureDecoderWindows.cpp:
// HEIC, HEIF, AVIF and WebP through Microsoft's Store extensions, which the
// errors name when they are missing). A picture opens as a still
// (openPicture): a Decoder of one frame that holds for its whole length, so
// it is trimmed, split, masked and exported like any video. No JUCE types
// here, as in VideoDecoder.h.

#include "VideoDecoder.h"
#include <string>
#include <vector>

namespace VideoDecoding
{
// How long a picture's media is: a clip of it is this long unless its end is
// set (dragged longer, it holds the picture).
constexpr double stillLength = 5.0;
// The longest side a picture is read at (a 48-megapixel phone photo is read
// at this size: larger is memory the video never shows).
constexpr int largestPicture = 8192;

// The picture file extensions, lower case with their dot (".jpg", ".heic", ...).
const std::vector<std::string>& pictureExtensions();
bool isPicturePath(const std::string& utf8Path);

// A picture's facts without decoding it: upright size, alpha, format name.
struct PictureFacts
{
    int width = 0, height = 0; // Upright (EXIF orientation applied), at most largestPicture.
    bool hasAlpha = false;
    std::string format;        // "JPEG", "HEIC", ...
};

// The system's side (one per platform).
bool readPictureFacts(const std::string& utf8Path, PictureFacts& facts, std::string& error);
// The picture, upright, in sRGB, as premultiplied BGRA, fitting inside
// maxWidth x maxHeight (0 x 0: at the size its facts give).
bool decodePicture(const std::string& utf8Path, int maxWidth, int maxHeight, Frame& frame, std::string& error);

// A still of the picture at `utf8Path`, or nullptr with `error` saying why.
std::unique_ptr<Decoder> openPicture(const std::string& utf8Path, std::string& error);

// Turns BGRA pixels upright by an EXIF orientation (1 to 8), in place
// (the size swaps for 5 to 8). For a system that does not do it itself.
void applyOrientation(std::vector<uint8_t>& bgra, int& width, int& height, int orientation);
// The size a picture of width x height is drawn at to fit inside maxWidth x
// maxHeight (never larger, nor larger than largestPicture on its long side).
void fitPicture(int width, int height, int maxWidth, int maxHeight, int& outWidth, int& outHeight);
}
