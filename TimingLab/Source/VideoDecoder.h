#pragma once

// The system's video decoder, under VideoReader (which is what the rest of the
// app uses): AVFoundation on the Mac (VideoDecoderMac.mm), Media Foundation on
// Windows (VideoDecoderWindows.cpp). No JUCE types here: the Mac side is
// Objective-C++ with ARC, which JUCE's headers are not written for.
//
// A decoder is used by one thread at a time. Frames come out in presentation
// order, as 32-bit BGRA (B, G, R, A bytes: JUCE's ARGB layout, premultiplied;
// A is 255 throughout unless Facts::hasAlpha), in the file's
// stored orientation (VideoReader turns them upright), unless the frame says
// the system has already turned it (Frame::upright).

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace VideoDecoding
{
struct Facts
{
    double duration = 0.0;   // Seconds.
    int storedWidth = 0;     // The frames as stored in the file.
    int storedHeight = 0;
    double frameRate = 0.0;  // Nominal frames a second (0 when the file does not say).
    // Degrees to turn the stored frames clockwise to show them upright (phone
    // videos are stored on their side): 0, 90, 180 or 270.
    int rotation = 0;
    std::string codec;       // "H.264", "HEVC", "ProRes 422", ... ("" unknown).
    bool hasAudio = false;
    bool hasAlpha = false;   // Its frames carry an alpha channel (premultiplied in Frame::bgra).
    bool wideColour = false; // HDR or wide gamut: converted to Rec. 709 while decoding.
    bool still = false;      // A picture (PictureDecoder.h): one frame, held for its duration.
};

struct Frame
{
    std::vector<uint8_t> bgra; // width * height * 4 bytes, rows top to bottom.
    int width = 0, height = 0;
    double time = 0.0;         // When it is first shown (seconds).
    double duration = 0.0;     // How long (0 when the file does not say).
    // Already turned upright by the system (Windows' video processor does
    // this itself): VideoReader shows it as it is.
    bool upright = false;
};

class Decoder
{
public:
    virtual ~Decoder() = default;

    // The file at `utf8Path`, or nullptr with `error` saying why (in words
    // for the user).
    static std::unique_ptr<Decoder> open(const std::string& utf8Path, std::string& error);

    virtual const Facts& facts() const = 0;
    // The size frames come out at, in stored orientation (0 x 0: the file's
    // own). The system scales them while decoding. Takes effect at the next start().
    virtual void setOutputSize(int width, int height) = 0;
    // (Re)starts decoding a little before `seconds`: the next frames are the
    // ones leading up to it, then the one on show there, and on.
    virtual bool start(double seconds) = 0;
    // The next frame, into `frame` (its buffer is reused). False at the end
    // of the video, or when decoding fails.
    virtual bool next(Frame& frame) = 0;
};
}
