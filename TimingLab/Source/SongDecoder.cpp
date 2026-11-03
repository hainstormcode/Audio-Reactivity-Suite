#include "SongDecoder.h"
#include "Edition.h"
#include <thread>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <objbase.h>
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
 #include <mferror.h>
 #include <wrl/client.h>
 #ifdef _MSC_VER
  // Media Foundation's GUIDs (a static library). Its DLLs are loaded when a
  // song needs them, so the app still starts where they are missing
  // (Windows N without the Media Feature Pack).
  #pragma comment(lib, "mfuuid.lib")
  #pragma comment(lib, "ole32.lib")
 #endif
#endif

namespace SongDecoder
{
namespace
{
juce::String filePrefix() { return juce::String(Edition::productName).removeCharacters(" ") + "-song-"; }
}

juce::StringArray extensions()
{
#if JUCE_WINDOWS
    return { ".m4a", ".aac", ".mp4" };
#else
    return {};
#endif
}

bool canDecode(const juce::File& file)
{
    const auto extension = file.getFileExtension();
    return extension.isNotEmpty() && extensions().contains(extension, true);
}

juce::File newTemporaryFile()
{
    return juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile(filePrefix() + juce::Uuid().toString().substring(0, 8), ".wav", false);
}

void removeStaleFiles()
{
    if (extensions().isEmpty()) return; // Nothing is ever decoded here.
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const auto dayAgo = juce::Time::getCurrentTime() - juce::RelativeTime::days(1.0);
    for (const auto& entry : juce::RangedDirectoryIterator(folder, false, filePrefix() + "*.wav", juce::File::findFiles))
        if (entry.getModificationTime() < dayAgo) entry.getFile().deleteFile();
}

// --- FloatWavWriter ----------------------------------------------------------------

juce::Result FloatWavWriter::open(const juce::File& destination, double sampleRate, int numChannels)
{
    writer.reset();
    written = 0;
    channels = 0;
    if (numChannels <= 0 || numChannels > 64 || !(sampleRate >= 8000.0 && sampleRate <= 768000.0))
        return juce::Result::fail("Its audio is in a layout the app cannot use.");
    destination.deleteFile();
    auto file = std::make_unique<juce::FileOutputStream>(destination);
    if (!file->openedOk())
        return juce::Result::fail("The decoded song could not be written to " + destination.getParentDirectory().getFullPathName() + ".");
    std::unique_ptr<juce::OutputStream> stream = std::move(file);
    juce::WavAudioFormat wav;
    writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}
                                             .withSampleRate(sampleRate)
                                             .withNumChannels(numChannels)
                                             .withBitsPerSample(32)
                                             .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (writer == nullptr) return juce::Result::fail("The decoded song could not be written.");
    channels = numChannels;
    return juce::Result::ok();
}

bool FloatWavWriter::write(const float* interleaved, int frames)
{
    if (writer == nullptr || interleaved == nullptr || frames < 0) return false;
    if (frames == 0) return true;
    block.setSize(channels, frames, false, false, true);
    for (int channel = 0; channel < channels; ++channel)
    {
        float* out = block.getWritePointer(channel);
        for (int i = 0; i < frames; ++i) out[i] = interleaved[(size_t)i * (size_t)channels + (size_t)channel];
    }
    if (!writer->writeFromAudioSampleBuffer(block, 0, frames)) return false;
    written += frames;
    return true;
}

// --- Media Foundation (Windows) ------------------------------------------------------

#if JUCE_WINDOWS
namespace
{
using Microsoft::WRL::ComPtr;

juce::String describe(HRESULT result)
{
    return "Windows error 0x" + juce::String::toHexString((int)result).paddedLeft('0', 8).toUpperCase();
}

// Media Foundation's entry points, from its DLLs in the system folder.
struct MediaFoundation
{
    using Startup = HRESULT(WINAPI*)(ULONG, DWORD);
    using Shutdown = HRESULT(WINAPI*)();
    using CreateMediaType = HRESULT(WINAPI*)(IMFMediaType**);
    using CreateSourceReaderFromURL = HRESULT(WINAPI*)(LPCWSTR, IMFAttributes*, IMFSourceReader**);

    MediaFoundation()
    {
        const auto system = juce::File::getSpecialLocation(juce::File::windowsSystemDirectory);
        if (platform.open(system.getChildFile("mfplat.dll").getFullPathName())
            && readWrite.open(system.getChildFile("mfreadwrite.dll").getFullPathName()))
        {
            startup = (Startup)platform.getFunction("MFStartup");
            shutdown = (Shutdown)platform.getFunction("MFShutdown");
            createMediaType = (CreateMediaType)platform.getFunction("MFCreateMediaType");
            createSourceReader = (CreateSourceReaderFromURL)readWrite.getFunction("MFCreateSourceReaderFromURL");
        }
    }

    bool available() const { return startup != nullptr && shutdown != nullptr && createMediaType != nullptr && createSourceReader != nullptr; }

    juce::DynamicLibrary platform, readWrite;
    Startup startup = nullptr;
    Shutdown shutdown = nullptr;
    CreateMediaType createMediaType = nullptr;
    CreateSourceReaderFromURL createSourceReader = nullptr;
};

// With Media Foundation started: the file's first audio stream, decoded to
// float, written to the WAV.
juce::Result decodeStarted(MediaFoundation& mf, const juce::File& source, const juce::File& destination)
{
    ComPtr<IMFSourceReader> reader;
    HRESULT hr = mf.createSourceReader(source.getFullPathName().toWideCharPointer(), nullptr, reader.GetAddressOf());
    if (FAILED(hr) || reader == nullptr)
        return juce::Result::fail(hr == MF_E_UNSUPPORTED_BYTESTREAM_TYPE ? juce::String("Windows does not recognise it as a song.")
                                                                         : "Windows could not open it (" + describe(hr) + ").");

    const auto audio = (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    reader->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (FAILED(reader->SetStreamSelection(audio, TRUE))) return juce::Result::fail("It has no audio.");

    // Decoded to float, at the song's own rate and channels.
    ComPtr<IMFMediaType> wanted;
    hr = mf.createMediaType(wanted.GetAddressOf());
    if (SUCCEEDED(hr)) hr = wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    if (SUCCEEDED(hr)) hr = wanted->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    if (SUCCEEDED(hr)) hr = reader->SetCurrentMediaType(audio, nullptr, wanted.Get());
    if (FAILED(hr))
        return juce::Result::fail("Windows has no decoder for its audio (" + describe(hr) + "). On Windows N, install the Media Feature Pack.");

    FloatWavWriter wav;
    UINT32 channels = 0, sampleRate = 0;
    // Starts (or, before any audio, restarts) the WAV in the decoder's
    // current format. HE-AAC can change its rate once decoding starts.
    const auto followFormat = [&]() -> juce::Result
    {
        ComPtr<IMFMediaType> actual;
        if (FAILED(reader->GetCurrentMediaType(audio, actual.GetAddressOf())) || actual == nullptr)
            return juce::Result::fail("Windows could not decode its audio.");
        const UINT32 newChannels = MFGetAttributeUINT32(actual.Get(), MF_MT_AUDIO_NUM_CHANNELS, 0);
        const UINT32 newRate = MFGetAttributeUINT32(actual.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 0);
        if (MFGetAttributeUINT32(actual.Get(), MF_MT_AUDIO_BITS_PER_SAMPLE, 0) != 32)
            return juce::Result::fail("Windows could not decode its audio to the app's format.");
        if (wav.isOpen() && newChannels == channels && newRate == sampleRate) return juce::Result::ok();
        if (wav.getFramesWritten() > 0) return juce::Result::fail("Its audio changes format partway through.");
        channels = newChannels;
        sampleRate = newRate;
        return wav.open(destination, (double)sampleRate, (int)channels);
    };
    if (const auto started = followFormat(); started.failed()) return started;

    for (;;)
    {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        hr = reader->ReadSample(audio, 0, nullptr, &flags, nullptr, sample.GetAddressOf());
        if (FAILED(hr)) return juce::Result::fail("Decoding stopped partway (" + describe(hr) + ").");
        if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0)
            if (const auto changed = followFormat(); changed.failed()) return changed;
        if (sample != nullptr)
        {
            ComPtr<IMFMediaBuffer> buffer;
            if (FAILED(sample->ConvertToContiguousBuffer(buffer.GetAddressOf())) || buffer == nullptr)
                return juce::Result::fail("Windows could not decode its audio.");
            BYTE* data = nullptr;
            DWORD length = 0;
            if (FAILED(buffer->Lock(&data, nullptr, &length)) || data == nullptr)
                return juce::Result::fail("Windows could not decode its audio.");
            const int frames = (int)(length / (sizeof(float) * channels));
            const bool wrote = wav.write(reinterpret_cast<const float*>(data), frames);
            buffer->Unlock();
            if (!wrote) return juce::Result::fail("The decoded song could not be written (is the disk full?).");
        }
        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) break;
    }
    const auto frames = wav.getFramesWritten();
    wav.close();
    return frames > 0 ? juce::Result::ok() : juce::Result::fail("It has no audio.");
}

juce::Result decodeOnThisThread(const juce::File& source, const juce::File& destination)
{
    MediaFoundation mf; // Outlives every Media Foundation object below.
    if (!mf.available())
        return juce::Result::fail("Windows Media Foundation is missing from this PC. On Windows N, install the Media Feature Pack.");
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const HRESULT started = mf.startup(MF_VERSION, MFSTARTUP_LITE);
    auto result = SUCCEEDED(started) ? decodeStarted(mf, source, destination)
                                     : juce::Result::fail("Windows Media Foundation did not start (" + describe(started) + ").");
    if (SUCCEEDED(started)) mf.shutdown();
    if (SUCCEEDED(com)) CoUninitialize();
    return result;
}
}
#endif

juce::Result decodeToWav(const juce::File& source, const juce::File& destination)
{
    if (!source.existsAsFile()) return juce::Result::fail("The file is not there any more.");
#if JUCE_WINDOWS
    // On a thread of its own, in Media Foundation's preferred COM apartment
    // (the caller's thread may already have another).
    auto result = juce::Result::ok();
    std::thread worker([&] { result = decodeOnThisThread(source, destination); });
    worker.join();
    return result;
#else
    juce::ignoreUnused(destination);
    return juce::Result::fail("This system has no decoder for it.");
#endif
}
}
