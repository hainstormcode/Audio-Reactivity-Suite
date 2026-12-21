// Windows' picture decoder (PictureDecoder.h): the Windows Imaging Component,
// which reads JPEG, PNG, GIF, BMP and TIFF itself, and HEIC, HEIF, AVIF and
// WebP through Microsoft's free Store extensions (HEIF Image Extensions with
// HEVC Video Extensions; AV1 Video Extension; WebP Image Extensions). When
// one is missing, the error says which to install. Pictures are scaled while
// decoding, brought to sRGB where they carry a colour profile, and turned
// upright by their EXIF orientation here (applyOrientation).
#ifdef _WIN32

#include "PictureDecoder.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <propidl.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <vector>

#ifdef _MSC_VER
 #pragma comment(lib, "windowscodecs.lib")
 #pragma comment(lib, "ole32.lib")
#endif

namespace VideoDecoding
{
namespace
{
using Microsoft::WRL::ComPtr;

std::wstring widen(const std::string& utf8)
{
    if (utf8.empty()) return {};
    const int count = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
    std::wstring wide((size_t)std::max(0, count), L'\0');
    if (count > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), wide.data(), count);
    return wide;
}

std::string hexOf(HRESULT hr)
{
    char text[16];
    std::snprintf(text, sizeof(text), "0x%08lX", (unsigned long)hr);
    return text;
}

std::string lowerExtension(const std::string& path)
{
    const auto dot = path.find_last_of('.');
    std::string extension = dot == std::string::npos ? std::string() : path.substr(dot + 1);
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return extension;
}

// What Windows needs installed to read pictures of this sort, or "" (built in).
std::string extensionNeeded(const std::string& path)
{
    const auto extension = lowerExtension(path);
    if (extension == "heic" || extension == "heif" || extension == "hif")
        return "Windows needs two free extensions from the Microsoft Store to open HEIC and HEIF pictures: "
               "\"HEIF Image Extensions\" and \"HEVC Video Extensions\". Install both, then import it again.";
    if (extension == "avif")
        return "Windows needs the free \"AV1 Video Extension\" from the Microsoft Store to open AVIF pictures. "
               "Install it, then import it again.";
    if (extension == "webp")
        return "Windows needs the free \"WebP Image Extensions\" from the Microsoft Store to open WebP pictures. "
               "Install it, then import it again.";
    return {};
}

std::string cannotRead(const std::string& path, HRESULT hr)
{
    const bool noCodec = hr == WINCODEC_ERR_COMPONENTNOTFOUND || hr == WINCODEC_ERR_UNKNOWNIMAGEFORMAT;
    // (Other failures of these sorts too: with the HEIF extension but not the
    // HEVC one, Windows opens a HEIC and then fails to decode it.)
    if (const auto needed = extensionNeeded(path); !needed.empty()) return noCodec ? needed : needed + " (" + hexOf(hr) + ")";
    if (noCodec) return "Windows does not recognize it as a picture.";
    return "Windows could not read the picture (" + hexOf(hr) + ").";
}

void initialiseCom()
{
    // Each thread that reads pictures joins COM once (as the video decoder does).
    thread_local const bool joined = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    (void)joined;
}

ComPtr<IWICImagingFactory> factory()
{
    initialiseCom();
    ComPtr<IWICImagingFactory> made;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(made.GetAddressOf()));
    return made;
}

// The picture's EXIF orientation (1: as stored).
int orientationOf(IWICBitmapFrameDecode* frame)
{
    ComPtr<IWICMetadataQueryReader> reader;
    if (FAILED(frame->GetMetadataQueryReader(reader.GetAddressOf())) || reader == nullptr) return 1;
    for (const wchar_t* name : { L"System.Photo.Orientation", L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}" })
    {
        PROPVARIANT value;
        PropVariantInit(&value);
        int orientation = 0;
        if (SUCCEEDED(reader->GetMetadataByName(name, &value)))
        {
            if (value.vt == VT_UI2) orientation = value.uiVal;
            else if (value.vt == VT_UI4) orientation = (int)value.ulVal;
            else if (value.vt == VT_I4) orientation = value.lVal;
        }
        PropVariantClear(&value);
        if (orientation >= 1 && orientation <= 8) return orientation;
    }
    return 1;
}

struct Opened
{
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    UINT storedWidth = 0, storedHeight = 0;
    int orientation = 1;
};

bool open(const std::string& utf8Path, Opened& opened, std::string& error)
{
    const auto path = widen(utf8Path);
    if (path.empty() || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        error = "The file is not there.";
        return false;
    }
    opened.wic = factory();
    if (opened.wic == nullptr)
    {
        error = "The Windows Imaging Component did not start.";
        return false;
    }
    HRESULT hr = opened.wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                                       opened.decoder.GetAddressOf());
    if (FAILED(hr) || opened.decoder == nullptr)
    {
        error = cannotRead(utf8Path, hr);
        return false;
    }
    hr = opened.decoder->GetFrame(0, opened.frame.GetAddressOf());
    if (FAILED(hr) || opened.frame == nullptr || FAILED(opened.frame->GetSize(&opened.storedWidth, &opened.storedHeight))
        || opened.storedWidth == 0 || opened.storedHeight == 0)
    {
        error = cannotRead(utf8Path, hr);
        return false;
    }
    opened.orientation = orientationOf(opened.frame.Get());
    return true;
}

std::string formatName(IWICBitmapDecoder* decoder, const std::string& path)
{
    GUID container {};
    if (SUCCEEDED(decoder->GetContainerFormat(&container)))
    {
        if (container == GUID_ContainerFormatJpeg) return "JPEG";
        if (container == GUID_ContainerFormatPng) return "PNG";
        if (container == GUID_ContainerFormatGif) return "GIF";
        if (container == GUID_ContainerFormatBmp) return "BMP";
        if (container == GUID_ContainerFormatTiff) return "TIFF";
    }
    // (HEIC, HEIF, WebP, AVIF: by their extension.)
    auto extension = lowerExtension(path);
    if (extension == "webp") return "WebP";
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return (char)std::toupper(c); });
    return extension == "JPG" || extension == "JFIF" ? "JPEG" : extension == "HIF" ? "HEIF" : extension;
}

bool supportsTransparency(IWICImagingFactory* wic, IWICBitmapFrameDecode* frame)
{
    WICPixelFormatGUID format {};
    if (FAILED(frame->GetPixelFormat(&format))) return false;
    ComPtr<IWICComponentInfo> component;
    if (FAILED(wic->CreateComponentInfo(format, component.GetAddressOf())) || component == nullptr) return false;
    ComPtr<IWICPixelFormatInfo2> info;
    if (FAILED(component.As(&info)) || info == nullptr) return false;
    BOOL transparent = FALSE;
    return SUCCEEDED(info->SupportsTransparency(&transparent)) && transparent;
}

// The frame brought to sRGB, when it carries a colour profile and Windows
// can convert it (otherwise as it is).
ComPtr<IWICBitmapSource> inSRGB(IWICImagingFactory* wic, IWICBitmapFrameDecode* frame)
{
    ComPtr<IWICBitmapSource> plain;
    frame->QueryInterface(IID_PPV_ARGS(plain.GetAddressOf()));
    UINT count = 0;
    if (FAILED(frame->GetColorContexts(0, nullptr, &count)) || count == 0) return plain;
    std::vector<ComPtr<IWICColorContext>> contexts(count);
    std::vector<IWICColorContext*> raw(count);
    for (UINT i = 0; i < count; ++i)
    {
        if (FAILED(wic->CreateColorContext(contexts[i].GetAddressOf()))) return plain;
        raw[i] = contexts[i].Get();
    }
    if (FAILED(frame->GetColorContexts(count, raw.data(), &count)) || count == 0) return plain;
    ComPtr<IWICColorContext> sRGB;
    if (FAILED(wic->CreateColorContext(sRGB.GetAddressOf())) || FAILED(sRGB->InitializeFromExifColorSpace(1))) return plain;
    ComPtr<IWICColorTransform> transform;
    if (FAILED(wic->CreateColorTransformer(transform.GetAddressOf()))) return plain;
    if (FAILED(transform->Initialize(plain.Get(), raw[0], sRGB.Get(), GUID_WICPixelFormat32bppBGRA))) return plain;
    ComPtr<IWICBitmapSource> converted;
    transform.As(&converted);
    return converted != nullptr ? converted : plain;
}
}

bool readPictureFacts(const std::string& utf8Path, PictureFacts& facts, std::string& error)
{
    Opened opened;
    if (!open(utf8Path, opened, error)) return false;
    int width = (int)opened.storedWidth, height = (int)opened.storedHeight;
    if (opened.orientation >= 5) std::swap(width, height);
    fitPicture(width, height, 0, 0, facts.width, facts.height);
    facts.hasAlpha = supportsTransparency(opened.wic.Get(), opened.frame.Get());
    facts.format = formatName(opened.decoder.Get(), utf8Path);
    return true;
}

bool decodePicture(const std::string& utf8Path, int maxWidth, int maxHeight, Frame& frame, std::string& error)
{
    Opened opened;
    if (!open(utf8Path, opened, error)) return false;
    const bool swaps = opened.orientation >= 5;
    const int uprightWidth = (int)(swaps ? opened.storedHeight : opened.storedWidth);
    const int uprightHeight = (int)(swaps ? opened.storedWidth : opened.storedHeight);
    int width = 0, height = 0;
    fitPicture(uprightWidth, uprightHeight, maxWidth, maxHeight, width, height);
    // Scaled in its stored orientation, turned upright after.
    const UINT storedWidth = (UINT)(swaps ? height : width), storedHeight = (UINT)(swaps ? width : height);

    auto source = inSRGB(opened.wic.Get(), opened.frame.Get());
    if (source == nullptr)
    {
        error = cannotRead(utf8Path, E_FAIL);
        return false;
    }
    if (storedWidth != opened.storedWidth || storedHeight != opened.storedHeight)
    {
        ComPtr<IWICBitmapScaler> scaler;
        if (SUCCEEDED(opened.wic->CreateBitmapScaler(scaler.GetAddressOf()))
            && SUCCEEDED(scaler->Initialize(source.Get(), storedWidth, storedHeight, WICBitmapInterpolationModeFant)))
            scaler.As(&source);
    }
    ComPtr<IWICFormatConverter> converter;
    HRESULT hr = opened.wic->CreateFormatConverter(converter.GetAddressOf());
    if (SUCCEEDED(hr))
        hr = converter->Initialize(source.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                   WICBitmapPaletteTypeMedianCut);
    UINT outWidth = 0, outHeight = 0;
    if (SUCCEEDED(hr)) hr = converter->GetSize(&outWidth, &outHeight);
    if (FAILED(hr) || outWidth == 0 || outHeight == 0)
    {
        error = cannotRead(utf8Path, hr);
        return false;
    }
    frame.bgra.assign((size_t)outWidth * (size_t)outHeight * 4, 0);
    hr = converter->CopyPixels(nullptr, outWidth * 4, (UINT)frame.bgra.size(), frame.bgra.data());
    if (FAILED(hr))
    {
        // (A HEIC with the HEIF extension but not the HEVC one fails here.)
        error = cannotRead(utf8Path, hr);
        return false;
    }
    frame.width = (int)outWidth;
    frame.height = (int)outHeight;
    applyOrientation(frame.bgra, frame.width, frame.height, opened.orientation);
    frame.time = 0.0;
    frame.upright = true;
    return true;
}
}

#endif
