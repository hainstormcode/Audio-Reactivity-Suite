// The Mac's picture decoder (PictureDecoder.h): ImageIO, which reads JPEG,
// PNG, GIF, BMP, TIFF, WebP, HEIC and HEIF on every macOS the products run
// on (AVIF from macOS 13). It turns photos upright by their EXIF
// orientation and scales them while decoding; the pixels are drawn in sRGB
// (Rec. 709's primaries: a Display P3 photo from a phone shows as it should).
// Compiled with ARC (TimingLab/CMakeLists.txt); Core Foundation's objects are
// released here by hand.
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <CoreGraphics/CoreGraphics.h>
#include "PictureDecoder.h"
#include <algorithm>
#include <cmath>

#if !__has_feature(objc_arc)
 #error "PictureDecoderMac.mm is written for ARC (-fobjc-arc)"
#endif

namespace VideoDecoding
{
namespace
{
// A Core Foundation object, released when it goes.
template <typename T>
struct Held
{
    T ref = nullptr;
    Held() = default;
    explicit Held(T r) : ref(r) {}
    ~Held() { if (ref != nullptr) CFRelease(ref); }
    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;
    explicit operator bool() const { return ref != nullptr; }
};

std::string lowerExtension(const std::string& path)
{
    const auto dot = path.find_last_of('.');
    std::string extension = dot == std::string::npos ? std::string() : path.substr(dot + 1);
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return extension;
}

std::string formatName(CFStringRef type, const std::string& path)
{
    if (type != nullptr)
    {
        NSString* uti = (__bridge NSString*)type;
        NSDictionary<NSString*, NSString*>* names = @{
            @"public.jpeg": @"JPEG", @"public.png": @"PNG", @"com.compuserve.gif": @"GIF", @"com.microsoft.bmp": @"BMP",
            @"public.tiff": @"TIFF", @"org.webmproject.webp": @"WebP", @"public.heic": @"HEIC", @"public.heif": @"HEIF",
            @"public.heics": @"HEIC", @"public.avif": @"AVIF", @"public.avci": @"HEIF"
        };
        if (NSString* name = names[uti]) return name.UTF8String;
    }
    auto extension = lowerExtension(path);
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return (char)std::toupper(c); });
    return extension;
}

std::string cannotRead(const std::string& path)
{
    const auto extension = lowerExtension(path);
    if (extension == "avif")
        return "macOS could not read it as a picture (AVIF pictures need macOS 13 or later).";
    return "macOS could not read it as a picture.";
}

Held<CGImageSourceRef> openSource(const std::string& utf8Path, std::string& error)
{
    @autoreleasepool
    {
        NSString* text = [NSString stringWithUTF8String:utf8Path.c_str()];
        if (text == nil || ![[NSFileManager defaultManager] fileExistsAtPath:text])
        {
            error = "The file is not there.";
            return Held<CGImageSourceRef>();
        }
        NSURL* url = [NSURL fileURLWithPath:text];
        CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, nullptr);
        if (source == nullptr || CGImageSourceGetCount(source) == 0 || CGImageSourceGetType(source) == nullptr)
        {
            if (source != nullptr) CFRelease(source);
            error = cannotRead(utf8Path);
            return Held<CGImageSourceRef>();
        }
        return Held<CGImageSourceRef>(source);
    }
}

int intOf(CFDictionaryRef properties, CFStringRef key, int fallback)
{
    const auto value = (CFNumberRef)CFDictionaryGetValue(properties, key);
    int number = fallback;
    if (value != nullptr && CFGetTypeID(value) == CFNumberGetTypeID()) CFNumberGetValue(value, kCFNumberIntType, &number);
    return number;
}
}

bool readPictureFacts(const std::string& utf8Path, PictureFacts& facts, std::string& error)
{
    @autoreleasepool
    {
        auto source = openSource(utf8Path, error);
        if (!source) return false;
        Held<CFDictionaryRef> properties(CGImageSourceCopyPropertiesAtIndex(source.ref, 0, nullptr));
        if (!properties)
        {
            error = cannotRead(utf8Path);
            return false;
        }
        int width = intOf(properties.ref, kCGImagePropertyPixelWidth, 0);
        int height = intOf(properties.ref, kCGImagePropertyPixelHeight, 0);
        const int orientation = intOf(properties.ref, kCGImagePropertyOrientation, 1);
        if (orientation >= 5 && orientation <= 8) std::swap(width, height);
        if (width <= 0 || height <= 0)
        {
            error = cannotRead(utf8Path);
            return false;
        }
        fitPicture(width, height, 0, 0, facts.width, facts.height);
        const auto alpha = (CFBooleanRef)CFDictionaryGetValue(properties.ref, kCGImagePropertyHasAlpha);
        facts.hasAlpha = alpha != nullptr && CFGetTypeID(alpha) == CFBooleanGetTypeID() && CFBooleanGetValue(alpha);
        facts.format = formatName(CGImageSourceGetType(source.ref), utf8Path);
        return true;
    }
}

bool decodePicture(const std::string& utf8Path, int maxWidth, int maxHeight, Frame& frame, std::string& error)
{
    @autoreleasepool
    {
        PictureFacts facts;
        if (!readPictureFacts(utf8Path, facts, error)) return false;
        auto source = openSource(utf8Path, error);
        if (!source) return false;
        int width = 0, height = 0;
        fitPicture(facts.width, facts.height, maxWidth, maxHeight, width, height);
        // Upright (its EXIF orientation), its long side at most this: ImageIO
        // decodes JPEG and HEIC smaller directly, rather than whole and scaled.
        NSDictionary* options = @{
            (id)kCGImageSourceCreateThumbnailFromImageAlways: @YES,
            (id)kCGImageSourceCreateThumbnailWithTransform: @YES,
            (id)kCGImageSourceShouldCacheImmediately: @YES,
            (id)kCGImageSourceThumbnailMaxPixelSize: @(std::max(width, height))
        };
        Held<CGImageRef> image(CGImageSourceCreateThumbnailAtIndex(source.ref, 0, (__bridge CFDictionaryRef)options));
        if (!image)
        {
            error = cannotRead(utf8Path);
            return false;
        }
        // Drawn at the size wanted (the thumbnail can come out a pixel off).
        frame.width = width;
        frame.height = height;
        frame.bgra.assign((size_t)width * (size_t)height * 4, 0);
        Held<CGColorSpaceRef> sRGB(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
        Held<CGContextRef> context(CGBitmapContextCreate(frame.bgra.data(), (size_t)width, (size_t)height, 8, (size_t)width * 4, sRGB.ref,
                                                         (uint32_t)kCGImageAlphaPremultipliedFirst | (uint32_t)kCGBitmapByteOrder32Little));
        if (!context)
        {
            error = "The picture could not be drawn.";
            return false;
        }
        CGContextSetInterpolationQuality(context.ref, kCGInterpolationHigh);
        CGContextDrawImage(context.ref, CGRectMake(0, 0, width, height), image.ref);
        frame.time = 0.0;
        frame.upright = true;
        return true;
    }
}
}
