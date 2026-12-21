// Windows' video decoder (VideoDecoder.h): Media Foundation's source reader,
// with its video processing on (Windows 8 and later), which converts the
// frames to RGB32 and scales them while decoding. Like SongDecoder, Media
// Foundation's DLLs are loaded from the system folder when a video needs them,
// so the app still starts where they are missing (Windows N without the Media
// Feature Pack).
#ifdef _WIN32

#include "VideoDecoder.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <propidl.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

#ifdef _MSC_VER
 // Media Foundation's GUIDs (a static library); its functions come from its
 // DLLs at run time (MediaFoundation below).
 #pragma comment(lib, "mfuuid.lib")
 #pragma comment(lib, "ole32.lib")
#endif

namespace VideoDecoding
{
namespace
{
using Microsoft::WRL::ComPtr;

// Media Foundation's functions, from its DLLs in the system folder, loaded once.
struct MediaFoundation
{
    using Startup = HRESULT(WINAPI*)(ULONG, DWORD);
    using Shutdown = HRESULT(WINAPI*)();
    using CreateAttributes = HRESULT(WINAPI*)(IMFAttributes**, UINT32);
    using CreateMediaType = HRESULT(WINAPI*)(IMFMediaType**);
    using CreateSourceReaderFromURL = HRESULT(WINAPI*)(LPCWSTR, IMFAttributes*, IMFSourceReader**);

    Startup startup = nullptr;
    Shutdown shutdown = nullptr;
    CreateAttributes createAttributes = nullptr;
    CreateMediaType createMediaType = nullptr;
    CreateSourceReaderFromURL createSourceReader = nullptr;

    bool available() const
    {
        return startup != nullptr && shutdown != nullptr && createAttributes != nullptr
            && createMediaType != nullptr && createSourceReader != nullptr;
    }

    static MediaFoundation& get()
    {
        static MediaFoundation mf;
        static std::once_flag loaded;
        std::call_once(loaded, [] { mf.load(); });
        return mf;
    }

private:
    void load()
    {
        wchar_t folder[MAX_PATH] {};
        const UINT length = GetSystemDirectoryW(folder, MAX_PATH);
        if (length == 0 || length >= MAX_PATH) return;
        const std::wstring system(folder, length);
        // Loaded for the life of the app (never freed: decoders on any thread use them).
        HMODULE platform = LoadLibraryW((system + L"\\mfplat.dll").c_str());
        HMODULE readWrite = LoadLibraryW((system + L"\\mfreadwrite.dll").c_str());
        if (platform == nullptr || readWrite == nullptr) return;
        startup = reinterpret_cast<Startup>(GetProcAddress(platform, "MFStartup"));
        shutdown = reinterpret_cast<Shutdown>(GetProcAddress(platform, "MFShutdown"));
        createAttributes = reinterpret_cast<CreateAttributes>(GetProcAddress(platform, "MFCreateAttributes"));
        createMediaType = reinterpret_cast<CreateMediaType>(GetProcAddress(platform, "MFCreateMediaType"));
        createSourceReader = reinterpret_cast<CreateSourceReaderFromURL>(GetProcAddress(readWrite, "MFCreateSourceReaderFromURL"));
    }
};

// COM on the calling thread (each decoder thread needs it). A thread that
// already has an apartment (the message thread's) keeps it.
void initialiseCom()
{
    thread_local bool done = false;
    if (done) return;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED); // S_FALSE or RPC_E_CHANGED_MODE: COM is already on.
    done = true;
}

std::wstring widen(const std::string& utf8)
{
    if (utf8.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
    std::wstring wide((size_t)std::max(0, length), L'\0');
    if (length > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), wide.data(), length);
    return wide;
}

std::string hexOf(HRESULT result)
{
    char text[16] {};
    std::snprintf(text, sizeof(text), "0x%08lX", (unsigned long)result);
    return text;
}

std::string codecName(const GUID& subtype)
{
    if (subtype == MFVideoFormat_H264) return "H.264";
    if (subtype == MFVideoFormat_HEVC) return "HEVC";
    if (subtype == MFVideoFormat_MP4V || subtype == MFVideoFormat_M4S2 || subtype == MFVideoFormat_MP4S) return "MPEG-4";
    if (subtype == MFVideoFormat_WMV3 || subtype == MFVideoFormat_WMV2 || subtype == MFVideoFormat_WMV1) return "Windows Media Video";
    if (subtype == MFVideoFormat_MJPG) return "Motion JPEG";
    // ProRes (by its four-character codes, which Windows' MP4/MOV reader gives
    // either way round): Windows has no decoder for it.
    for (const auto* fourCC : { "apco", "apcs", "apcn", "apch", "ap4h", "ap4x" })
    {
        const auto byte = [fourCC](int i) { return (DWORD)(BYTE)fourCC[i]; };
        if (subtype.Data1 == (byte(0) | byte(1) << 8 | byte(2) << 16 | byte(3) << 24)
            || subtype.Data1 == (byte(3) | byte(2) << 8 | byte(1) << 16 | byte(0) << 24))
            return "ProRes";
    }
    return {};
}

// Media Foundation started for as long as a decoder lives (calls pair up).
struct Started
{
    Started() { ok = SUCCEEDED(MediaFoundation::get().startup(MF_VERSION, MFSTARTUP_LITE)); }
    ~Started() { if (ok) MediaFoundation::get().shutdown(); }
    bool ok = false;
};

class WindowsDecoder final : public Decoder
{
public:
    WindowsDecoder(std::wstring file, const Facts& found) : path(std::move(file)), info(found) {}

    ~WindowsDecoder() override { reader.Reset(); }

    const Facts& facts() const override { return info; }

    void setOutputSize(int width, int height) override
    {
        wantedWidth = std::max(0, width) / 2 * 2;
        wantedHeight = std::max(0, height) / 2 * 2;
    }

    bool start(double seconds) override
    {
        initialiseCom();
        if (!media.ok) return false;
        // A reader of this thread's own, at the size wanted (the processor's
        // output size is set when the reader is made).
        if (reader == nullptr || readerWidth != wantedWidth || readerHeight != wantedHeight)
        {
            reader.Reset();
            if (!openReader()) return false;
        }
        const double frame = info.frameRate > 1.0 ? 1.0 / info.frameRate : 1.0 / 24.0;
        const double from = std::max(0.0, seconds - std::max(0.1, 2.0 * frame));
        PROPVARIANT position;
        PropVariantInit(&position);
        position.vt = VT_I8;
        position.hVal.QuadPart = (LONGLONG)std::llround(from * 1.0e7);
        const HRESULT hr = reader->SetCurrentPosition(GUID_NULL, position);
        PropVariantClear(&position);
        ended = false;
        return SUCCEEDED(hr);
    }

    bool next(Frame& frame) override
    {
        if (reader == nullptr || ended) return false;
        for (int attempt = 0; attempt < 64; ++attempt)
        {
            DWORD flags = 0;
            LONGLONG timestamp = 0;
            ComPtr<IMFSample> sample;
            const HRESULT hr = reader->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags,
                                                  &timestamp, sample.GetAddressOf());
            if (FAILED(hr)) { ended = true; return false; }
            if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0) readOutputType();
            if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) ended = true;
            if (sample == nullptr)
            {
                if (ended) return false;
                continue; // A gap or a stream tick: no picture.
            }
            LONGLONG duration = 0;
            sample->GetSampleDuration(&duration);
            frame.time = (double)timestamp / 1.0e7;
            frame.duration = (double)duration / 1.0e7;
            if (copyPixels(sample.Get(), frame)) return true;
            return false;
        }
        return false;
    }

private:
    std::wstring path;
    Facts info;
    Started media;
    ComPtr<IMFSourceReader> reader;
    int wantedWidth = 0, wantedHeight = 0;     // 0: the file's own size.
    int readerWidth = 0, readerHeight = 0;     // The reader was made for this size.
    int outputWidth = 0, outputHeight = 0;     // What it gives.
    LONG outputStride = 0;
    bool ended = false;
    int systemTurns = -1;                      // The video processor turns the frames upright (-1: not seen yet).

    bool openReader()
    {
        auto& mf = MediaFoundation::get();
        ComPtr<IMFAttributes> attributes;
        if (FAILED(mf.createAttributes(attributes.GetAddressOf(), 2))) return false;
        attributes->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);
        attributes->SetUINT32(MF_READWRITE_DISABLE_CONVERTERS, FALSE);
        if (FAILED(mf.createSourceReader(path.c_str(), attributes.Get(), reader.GetAddressOf())) || reader == nullptr)
            return false;
        reader->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
        reader->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);
        const auto requestType = [&](int width, int height)
        {
            ComPtr<IMFMediaType> wanted;
            if (FAILED(mf.createMediaType(wanted.GetAddressOf()))) return false;
            wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            wanted->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
            if (width > 0 && height > 0) MFSetAttributeSize(wanted.Get(), MF_MT_FRAME_SIZE, (UINT32)width, (UINT32)height);
            return SUCCEEDED(reader->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, wanted.Get()));
        };
        // The video processor turns a video stored on its side upright itself
        // (and would squeeze it into a stored-orientation size asked for). Seen
        // once, at the file's own size: a sideways video coming out the other
        // way round has been turned.
        const bool sideways = info.rotation == 90 || info.rotation == 270;
        if (info.rotation != 0 && systemTurns < 0)
        {
            if (!requestType(0, 0) || !readOutputType())
            {
                reader.Reset();
                return false;
            }
            systemTurns = !sideways || (outputWidth == info.storedHeight && outputHeight == info.storedWidth) ? 1 : 0;
        }
        // Then the size wanted, turned as the frames come.
        const bool swap = sideways && systemTurns == 1;
        const int requestWidth = swap ? wantedHeight : wantedWidth, requestHeight = swap ? wantedWidth : wantedHeight;
        // Scaled by the video processor when it can; else the file's own size
        // (VideoReader scales the frames then).
        if (!(requestWidth > 0 && requestHeight > 0 && requestType(requestWidth, requestHeight)) && !requestType(0, 0))
        {
            reader.Reset();
            return false;
        }
        readerWidth = wantedWidth;
        readerHeight = wantedHeight;
        return readOutputType();
    }

    bool readOutputType()
    {
        ComPtr<IMFMediaType> actual;
        if (FAILED(reader->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, actual.GetAddressOf())) || actual == nullptr)
            return false;
        UINT32 width = 0, height = 0;
        MFGetAttributeSize(actual.Get(), MF_MT_FRAME_SIZE, &width, &height);
        outputWidth = (int)width;
        outputHeight = (int)height;
        // RGB32 rows run bottom up unless the type says otherwise.
        UINT32 stride = 0;
        if (SUCCEEDED(actual->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride)))
            outputStride = (LONG)(INT32)stride;
        else
            outputStride = -(LONG)(width * 4);
        return outputWidth > 0 && outputHeight > 0;
    }

    bool copyPixels(IMFSample* sample, Frame& frame) const
    {
        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED(sample->ConvertToContiguousBuffer(buffer.GetAddressOf())) || buffer == nullptr) return false;
        const int width = outputWidth, height = outputHeight;
        if (width <= 0 || height <= 0) return false;
        BYTE* first = nullptr; // The top row.
        LONG pitch = 0;
        ComPtr<IMF2DBuffer> twoD;
        bool lockedTwoD = false;
        BYTE* data = nullptr;
        DWORD length = 0;
        if (SUCCEEDED(buffer.As(&twoD)) && twoD != nullptr && SUCCEEDED(twoD->Lock2D(&first, &pitch)))
            lockedTwoD = true;
        else
        {
            if (FAILED(buffer->Lock(&data, nullptr, &length)) || data == nullptr) return false;
            pitch = outputStride;
            const size_t rowBytes = (size_t)std::abs(pitch);
            if (rowBytes < (size_t)width * 4 || (size_t)length < rowBytes * (size_t)height)
            {
                buffer->Unlock();
                return false;
            }
            first = pitch >= 0 ? data : data + rowBytes * (size_t)(height - 1);
        }
        frame.upright = systemTurns == 1;
        frame.width = width;
        frame.height = height;
        frame.bgra.resize((size_t)width * (size_t)height * 4);
        const size_t row = (size_t)width * 4;
        for (int y = 0; y < height; ++y)
        {
            auto* destination = frame.bgra.data() + (size_t)y * row;
            std::memcpy(destination, first + (ptrdiff_t)y * (ptrdiff_t)pitch, row);
            for (size_t x = 3; x < row; x += 4) destination[x] = 255; // RGB32's fourth byte is padding.
        }
        if (lockedTwoD) twoD->Unlock2D();
        else buffer->Unlock();
        return true;
    }
};
}

std::unique_ptr<Decoder> Decoder::open(const std::string& utf8Path, std::string& error)
{
    auto& mf = MediaFoundation::get();
    if (!mf.available())
    {
        error = "Windows Media Foundation is missing from this PC. On Windows N, install the Media Feature Pack.";
        return nullptr;
    }
    initialiseCom();
    const auto path = widen(utf8Path);
    if (path.empty() || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        error = "The file is not there.";
        return nullptr;
    }
    Started media;
    if (!media.ok)
    {
        error = "Windows Media Foundation did not start.";
        return nullptr;
    }
    // A reader of its own to read the facts (the decoder makes one per thread).
    ComPtr<IMFSourceReader> probe;
    HRESULT hr = mf.createSourceReader(path.c_str(), nullptr, probe.GetAddressOf());
    if (FAILED(hr) || probe == nullptr)
    {
        error = hr == MF_E_UNSUPPORTED_BYTESTREAM_TYPE ? "Windows does not recognize it as a video (try MP4 or MOV with H.264)."
                                                       : "Windows could not open it (" + hexOf(hr) + ").";
        return nullptr;
    }
    ComPtr<IMFMediaType> native;
    if (FAILED(probe->GetNativeMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, native.GetAddressOf())) || native == nullptr)
    {
        ComPtr<IMFMediaType> audio;
        error = SUCCEEDED(probe->GetNativeMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, audio.GetAddressOf()))
            ? "It has sound but no video." : "Windows cannot read it as a video.";
        return nullptr;
    }
    Facts facts;
    UINT32 width = 0, height = 0;
    MFGetAttributeSize(native.Get(), MF_MT_FRAME_SIZE, &width, &height);
    facts.storedWidth = (int)width;
    facts.storedHeight = (int)height;
    UINT32 rateNumerator = 0, rateDenominator = 0;
    if (SUCCEEDED(MFGetAttributeRatio(native.Get(), MF_MT_FRAME_RATE, &rateNumerator, &rateDenominator)) && rateDenominator > 0)
        facts.frameRate = (double)rateNumerator / (double)rateDenominator;
    // The stored frames are turned this far counter-clockwise from upright:
    // turning them back clockwise shows them upright.
    const UINT32 rotation = MFGetAttributeUINT32(native.Get(), MF_MT_VIDEO_ROTATION, 0);
    facts.rotation = ((int)(rotation / 90) % 4) * 90;
    GUID subtype {};
    if (SUCCEEDED(native->GetGUID(MF_MT_SUBTYPE, &subtype))) facts.codec = codecName(subtype);
    PROPVARIANT duration;
    PropVariantInit(&duration);
    if (SUCCEEDED(probe->GetPresentationAttribute((DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &duration))
        && duration.vt == VT_UI8)
        facts.duration = (double)duration.uhVal.QuadPart / 1.0e7;
    PropVariantClear(&duration);
    ComPtr<IMFMediaType> audio;
    facts.hasAudio = SUCCEEDED(probe->GetNativeMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, audio.GetAddressOf()));
    probe.Reset();
    if (facts.storedWidth <= 0 || facts.storedHeight <= 0)
    {
        error = "Its video has no picture size.";
        return nullptr;
    }
    auto decoder = std::make_unique<WindowsDecoder>(path, facts);
    // A first frame, so a file Windows lists but cannot decode (HEVC without
    // Microsoft's extension, say) is refused here.
    decoder->setOutputSize(std::max(2, facts.storedWidth / 8), std::max(2, facts.storedHeight / 8));
    Frame frame;
    if (!decoder->start(0.0) || !decoder->next(frame))
    {
        error = "Windows has no decoder for its video" + (facts.codec.empty() ? std::string(".") : " (" + facts.codec + ").")
              + (facts.codec == "HEVC" ? " Install Microsoft's HEVC Video Extensions." : "")
              + (facts.codec == "ProRes" ? " Convert it to H.264 or HEVC to use it on Windows." : "");
        return nullptr;
    }
    decoder->setOutputSize(0, 0);
    return decoder;
}
}

#endif
