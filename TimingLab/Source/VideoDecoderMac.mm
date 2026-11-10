// The Mac's video decoder (VideoDecoder.h): AVFoundation's asset reader,
// which decodes in hardware where the Mac has it (H.264, HEVC, ProRes) and
// scales the frames while it decodes. Compiled with ARC (TimingLab/CMakeLists.txt).
#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#include "VideoDecoder.h"
#include <algorithm>
#include <cmath>
#include <cstring>

#if !__has_feature(objc_arc)
 #error "VideoDecoderMac.mm is written for ARC (-fobjc-arc)"
#endif

// The synchronous track properties are deprecated in newer SDKs in favour of
// the asynchronous loaders, which macOS 11 (the products' oldest) lacks;
// they still work, and the decoder runs on a worker thread anyway.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

namespace VideoDecoding
{
namespace
{
std::string codecName(FourCharCode code)
{
    switch (code)
    {
        case 'avc1': case 'avc3': return "H.264";
        case 'hvc1': case 'hev1': return "HEVC";
        case 'apco': return "ProRes 422 Proxy";
        case 'apcs': return "ProRes 422 LT";
        case 'apcn': return "ProRes 422";
        case 'apch': return "ProRes 422 HQ";
        case 'ap4h': return "ProRes 4444";
        case 'ap4x': return "ProRes 4444 XQ";
        case 'mp4v': return "MPEG-4";
        case 'jpeg': return "Motion JPEG";
        case 'vp09': return "VP9";
        case 'av01': return "AV1";
        default: break;
    }
    // Otherwise its four characters, when they are printable.
    char text[5] { (char)((code >> 24) & 0xff), (char)((code >> 16) & 0xff), (char)((code >> 8) & 0xff), (char)(code & 0xff), 0 };
    for (int i = 0; i < 4; ++i)
        if (text[i] < 32 || text[i] > 126) return {};
    return text;
}

// Degrees clockwise to show the stored frames upright, from the track's
// transform (phone videos are stored on their side).
int rotationOf(CGAffineTransform transform)
{
    const double degrees = std::atan2((double)transform.b, (double)transform.a) * 180.0 / M_PI;
    const int quarter = (int)std::lround(degrees / 90.0);
    return ((quarter % 4) + 4) % 4 * 90;
}

class MacDecoder final : public Decoder
{
public:
    MacDecoder(AVURLAsset* fileAsset, AVAssetTrack* videoTrack, const Facts& found)
        : asset(fileAsset), track(videoTrack), info(found) {}

    ~MacDecoder() override { stop(); }

    const Facts& facts() const override { return info; }

    void setOutputSize(int width, int height) override
    {
        outputWidth = std::max(0, width);
        outputHeight = std::max(0, height);
    }

    bool start(double seconds) override
    {
        @autoreleasepool
        {
            stop();
            NSError* error = nil;
            AVAssetReader* newReader = [[AVAssetReader alloc] initWithAsset:asset error:&error];
            if (newReader == nil) return false;
            NSMutableDictionary* settings = [NSMutableDictionary dictionary];
            settings[(id)kCVPixelBufferPixelFormatTypeKey] = @(kCVPixelFormatType_32BGRA);
            if (outputWidth > 0 && outputHeight > 0 && !scalingRefused)
            {
                settings[(id)kCVPixelBufferWidthKey] = @(outputWidth);
                settings[(id)kCVPixelBufferHeightKey] = @(outputHeight);
            }
            // HDR and wide-gamut video (HLG and Dolby Vision from phones, P3,
            // Rec. 2020) is brought to Rec. 709, the colour the project is
            // drawn and exported in: unconverted it shows flat or blown out.
            if (convertColour && !colourRefused)
                settings[AVVideoColorPropertiesKey] = @{ AVVideoColorPrimariesKey: AVVideoColorPrimaries_ITU_R_709_2,
                                                         AVVideoTransferFunctionKey: AVVideoTransferFunction_ITU_R_709_2,
                                                         AVVideoYCbCrMatrixKey: AVVideoYCbCrMatrix_ITU_R_709_2 };
            AVAssetReaderTrackOutput* newOutput = nil;
            @try
            {
                newOutput = [[AVAssetReaderTrackOutput alloc] initWithTrack:track outputSettings:settings];
                newOutput.alwaysCopiesSampleData = NO;
                if (![newReader canAddOutput:newOutput]) return false;
                [newReader addOutput:newOutput];
            }
            @catch (NSException*)
            {
                // Settings this system will not scale with: decode at the
                // file's own size (VideoReader scales the frames then).
                // (The colour conversion first: a system that will not do
                // it shows the video as it decodes.)
                if (convertColour && !colourRefused)
                {
                    colourRefused = true;
                    return start(seconds);
                }
                if (scalingRefused || outputWidth == 0) return false;
                scalingRefused = true;
                return start(seconds);
            }
            // A little before: the frame on show at `seconds` may begin before it.
            const double frame = info.frameRate > 1.0 ? 1.0 / info.frameRate : 1.0 / 24.0;
            const double from = std::max(0.0, seconds - std::max(0.1, 2.0 * frame));
            const int32_t scale = track.naturalTimeScale > 0 ? track.naturalTimeScale : 600;
            newReader.timeRange = CMTimeRangeMake(CMTimeMakeWithSeconds(from, scale), kCMTimePositiveInfinity);
            if (![newReader startReading])
            {
                if (convertColour && !colourRefused)
                {
                    colourRefused = true;
                    return start(seconds);
                }
                return false;
            }
            reader = newReader;
            output = newOutput;
            return true;
        }
    }

    bool next(Frame& frame) override
    {
        @autoreleasepool
        {
            if (reader == nil || output == nil) return false;
            // Samples without a picture (rare) are passed over.
            for (int attempt = 0; attempt < 64; ++attempt)
            {
                CMSampleBufferRef sample = [output copyNextSampleBuffer];
                if (sample == nullptr) return false; // The end, or the reader failed.
                CVImageBufferRef image = CMSampleBufferGetImageBuffer(sample);
                if (image == nullptr || CFGetTypeID(image) != CVPixelBufferGetTypeID())
                {
                    CFRelease(sample);
                    continue;
                }
                const CMTime time = CMSampleBufferGetPresentationTimeStamp(sample);
                const CMTime duration = CMSampleBufferGetDuration(sample);
                frame.time = CMTIME_IS_NUMERIC(time) ? CMTimeGetSeconds(time) : 0.0;
                frame.duration = CMTIME_IS_NUMERIC(duration) ? CMTimeGetSeconds(duration) : 0.0;
                const bool copied = copyPixels((CVPixelBufferRef)image, frame, info.hasAlpha);
                CFRelease(sample);
                return copied;
            }
            return false;
        }
    }

private:
    AVURLAsset* asset = nil;
    AVAssetTrack* track = nil;
    AVAssetReader* reader = nil;
    AVAssetReaderTrackOutput* output = nil;
    Facts info;
    int outputWidth = 0, outputHeight = 0;
    bool scalingRefused = false;
    bool colourRefused = false;

public:
    bool convertColour = false; // The file is HDR or wide gamut.

private:

    void stop()
    {
        if (reader != nil && reader.status == AVAssetReaderStatusReading) [reader cancelReading];
        reader = nil;
        output = nil;
    }

    static bool copyPixels(CVPixelBufferRef buffer, Frame& frame, bool keepAlpha)
    {
        if (CVPixelBufferLockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) return false;
        const auto* base = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(buffer));
        const size_t stride = CVPixelBufferGetBytesPerRow(buffer);
        const int width = (int)CVPixelBufferGetWidth(buffer), height = (int)CVPixelBufferGetHeight(buffer);
        const bool usable = base != nullptr && width > 0 && height > 0 && stride >= (size_t)width * 4
                         && CVPixelBufferGetPixelFormatType(buffer) == kCVPixelFormatType_32BGRA;
        if (usable)
        {
            frame.width = width;
            frame.height = height;
            frame.bgra.resize((size_t)width * (size_t)height * 4);
            const size_t row = (size_t)width * 4;
            // Video with an alpha channel (ProRes 4444, as the other apps
            // export for overlays) keeps it, premultiplied as the renderer
            // draws it. The decoder gives straight alpha unless it says otherwise.
            bool premultiplied = false;
            if (keepAlpha)
                if (CFTypeRef mode = CVBufferCopyAttachment(buffer, kCVImageBufferAlphaChannelModeKey, nullptr))
                {
                    premultiplied = CFEqual(mode, kCVImageBufferAlphaChannelMode_PremultipliedAlpha);
                    CFRelease(mode);
                }
            for (int y = 0; y < height; ++y)
            {
                auto* destination = frame.bgra.data() + (size_t)y * row;
                std::memcpy(destination, base + (size_t)y * stride, row);
                if (!keepAlpha)
                {
                    // Video is opaque: make sure every alpha byte says so.
                    for (size_t x = 3; x < row; x += 4) destination[x] = 255;
                }
                else if (!premultiplied)
                {
                    for (size_t x = 0; x < row; x += 4)
                    {
                        const unsigned alpha = destination[x + 3];
                        if (alpha == 255) continue;
                        destination[x] = (uint8_t)((destination[x] * alpha + 127) / 255);
                        destination[x + 1] = (uint8_t)((destination[x + 1] * alpha + 127) / 255);
                        destination[x + 2] = (uint8_t)((destination[x + 2] * alpha + 127) / 255);
                    }
                }
                else
                {
                    // (A colour above its alpha is not a premultiplied pixel.)
                    for (size_t x = 0; x < row; x += 4)
                    {
                        const uint8_t alpha = destination[x + 3];
                        destination[x] = std::min(destination[x], alpha);
                        destination[x + 1] = std::min(destination[x + 1], alpha);
                        destination[x + 2] = std::min(destination[x + 2], alpha);
                    }
                }
            }
        }
        CVPixelBufferUnlockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly);
        return usable;
    }
};
}

std::unique_ptr<Decoder> Decoder::open(const std::string& utf8Path, std::string& error)
{
    @autoreleasepool
    {
        NSString* path = [NSString stringWithUTF8String:utf8Path.c_str()];
        if (path == nil || ![[NSFileManager defaultManager] fileExistsAtPath:path])
        {
            error = "The file is not there.";
            return nullptr;
        }
        NSURL* url = [NSURL fileURLWithPath:path];
        AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:@{ AVURLAssetPreferPreciseDurationAndTimingKey: @YES }];
        NSArray<AVAssetTrack*>* tracks = asset != nil ? [asset tracksWithMediaType:AVMediaTypeVideo] : nil;
        if (tracks == nil || tracks.count == 0)
        {
            error = asset != nil && asset.readable && [asset tracksWithMediaType:AVMediaTypeAudio].count > 0
                ? "It has sound but no video."
                : "The Mac cannot read it as a video (try MP4 or MOV with H.264, HEVC or ProRes).";
            return nullptr;
        }
        AVAssetTrack* track = tracks.firstObject;
        Facts facts;
        const CMTime length = CMTIME_IS_NUMERIC(track.timeRange.duration) ? track.timeRange.duration : asset.duration;
        facts.duration = CMTIME_IS_NUMERIC(length) ? std::max(0.0, CMTimeGetSeconds(length)) : 0.0;
        facts.storedWidth = (int)std::lround(track.naturalSize.width);
        facts.storedHeight = (int)std::lround(track.naturalSize.height);
        facts.frameRate = track.nominalFrameRate > 0.0f ? (double)track.nominalFrameRate : 0.0;
        facts.rotation = rotationOf(track.preferredTransform);
        if (track.formatDescriptions.count > 0)
        {
            auto description = (__bridge CMFormatDescriptionRef)track.formatDescriptions.firstObject;
            facts.codec = codecName(CMFormatDescriptionGetMediaSubType(description));
            if (CFTypeRef alpha = CMFormatDescriptionGetExtension(description, kCMFormatDescriptionExtension_ContainsAlphaChannel))
                facts.hasAlpha = CFGetTypeID(alpha) == CFBooleanGetTypeID() && CFBooleanGetValue((CFBooleanRef)alpha);
            else if (CFTypeRef depth = CMFormatDescriptionGetExtension(description, kCMFormatDescriptionExtension_Depth))
            {
                // (Older files say it by their depth: 32 bits is colour and alpha.)
                int bits = 0;
                if (CFGetTypeID(depth) == CFNumberGetTypeID() && CFNumberGetValue((CFNumberRef)depth, kCFNumberIntType, &bits))
                    facts.hasAlpha = bits == 32;
            }
            const auto says = [&](CFStringRef key, CFStringRef value)
            {
                CFTypeRef found = CMFormatDescriptionGetExtension(description, key);
                return found != nullptr && CFGetTypeID(found) == CFStringGetTypeID() && CFEqual(found, value);
            };
            facts.wideColour = says(kCMFormatDescriptionExtension_TransferFunction, kCMFormatDescriptionTransferFunction_ITU_R_2100_HLG)
                            || says(kCMFormatDescriptionExtension_TransferFunction, kCMFormatDescriptionTransferFunction_SMPTE_ST_2084_PQ)
                            || says(kCMFormatDescriptionExtension_ColorPrimaries, kCMFormatDescriptionColorPrimaries_ITU_R_2020)
                            || says(kCMFormatDescriptionExtension_ColorPrimaries, kCMFormatDescriptionColorPrimaries_P3_D65);
        }
        facts.hasAudio = [asset tracksWithMediaType:AVMediaTypeAudio].count > 0;
        if (facts.storedWidth <= 0 || facts.storedHeight <= 0)
        {
            error = "Its video has no picture size.";
            return nullptr;
        }
        auto decoder = std::make_unique<MacDecoder>(asset, track, facts);
        decoder->convertColour = facts.wideColour;
        // A first frame, so a file the Mac lists but cannot decode is refused here.
        decoder->setOutputSize(std::max(2, facts.storedWidth / 8 / 2 * 2), std::max(2, facts.storedHeight / 8 / 2 * 2));
        Frame probe;
        if (!decoder->start(0.0) || !decoder->next(probe))
        {
            error = "The Mac has no decoder for its video" + (facts.codec.empty() ? std::string(".") : " (" + facts.codec + ").");
            return nullptr;
        }
        decoder->setOutputSize(0, 0);
        return decoder;
    }
}
}

#pragma clang diagnostic pop
