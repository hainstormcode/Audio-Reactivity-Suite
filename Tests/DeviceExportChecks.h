#pragma once

#include "AppEngine.h"
#include "PluginProcessor.h"
#include "SongDecoder.h"
#include <stdexcept>

// The worker can finish on either side of a device restart. In both
// orders the latest complete rate/block pair must be active afterwards.
inline void checkDeviceExport(const juce::File& folder)
{
    const auto check = [](bool ok, const char* message)
    {
        if (!ok) throw std::runtime_error(message);
    };
    const auto song = folder.getChildFile("device-change.wav");
    SongDecoder::FloatWavWriter writer;
    const float silence[2048] {};
    check(writer.open(song, 44100, 2).wasOk(), "open device change fixture");
    for (int i = 0; i < 100; ++i) check(writer.write(silence, 1024), "write fixture");
    writer.close();
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    engine.prepare(48000, 512);
    check(engine.loadAudioFile(song), "load device change fixture");
    juce::String error;
    check(!engine.startExport({}, {}, error) && !processor->isNonRealtime()
              && processor->getSampleRate() == 48000 && processor->getBlockSize() == 512, "restore device after failed arm");
    VideoExporter::ExportSettings settings;
    settings.width = 160;
    settings.height = 90;
    settings.fps = 10;
    settings.renderThreads = 1;
    settings.outputPath = folder.getChildFile("device-change.mp4").getFullPathName();
    for (int pass = 0; pass < 4; ++pass)
    {
        check(engine.startExport(settings, {}, error), "arm device change render");
        const auto rate = pass % 2 == 0 ? 96000.0 : 48000.0;
        const auto block = pass % 2 == 0 ? 128 : 256;
        engine.release();
        if (pass == 2) engine.cancelExport();
        engine.prepare(rate, block);
        engine.cancelExport();
        check(!processor->isNonRealtime() && !engine.isRenderingExport()
                  && processor->getSampleRate() == rate && processor->getBlockSize() == block,
              "restore latest rate and block size after device restart");
    }
    engine.release();
}
