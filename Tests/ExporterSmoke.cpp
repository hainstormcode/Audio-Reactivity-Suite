#include "../Source/PluginProcessor.h"
#include "../Source/FrameRenderer.h"
#include "VideoProbe.h"
#include <cmath>
#include <iostream>

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto mode = argc > 1 ? juce::String(argv[1]) : juce::String();
    const bool appPause = mode == "--app-pause", appShort = mode == "--app-short", hostTimeout = mode == "--host-timeout";
    const bool inkTest = argc > 1 && juce::String(argv[1]) == "--ink";
    const bool paperTest = argc > 1 && juce::String(argv[1]).startsWith("--paper");
    const bool darkPaper = argc > 1 && juce::String(argv[1]) == "--paper-dark";
    const bool materialTest = inkTest || paperTest;
    const bool blendTest = argc > 1 && juce::String(argv[1]).startsWith("--blend");
    // Transparent background: asked for an MP4, it must write a MOV with alpha.
    const bool alphaTest = argc > 1 && juce::String(argv[1]) == "--alpha";
    // A DAW that bounces at another rate than it plays at: armed at 44.1 kHz,
    // rendered at 48 kHz.
    const bool rateTest = argc > 1 && juce::String(argv[1]) == "--rate";
    // An NTSC frame rate (29.97, as the menu shows it): exactly 30000 / 1001.
    const bool ntscTest = argc > 1 && juce::String(argv[1]) == "--ntsc";
    LyricVSTAudioProcessor processor;
    const double sampleRate = rateTest ? 48000.0 : 44100.0;
    constexpr int blockSize = 512;
    if (rateTest) processor.setRateAndBufferSizeDetails(44100.0, blockSize);
    processor.prepareToPlay(44100.0, blockSize);

    auto& lyrics = processor.getLyricManager();
    lyrics.addEvent(-1, "OFFLINE EXPORT");
    lyrics.updateTiming(0, 0.0);

    const auto setParameter = [&](const char* id, float value)
    {
        if (auto* parameter = processor.getAPVTS().getParameter(id))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    };
    for (const auto* id : { "glow", "bloom", "scanlines", "warp", "noise", "chromatic",
                            "sensitivity", "shadow_brightness", "bg_brightness" })
        setParameter(id, 0.0f);
    setParameter("text_brightness", 1.0f);
    // Materials now take the gradient on their paper; the paper checks
    // below measure the bare sheet.
    setParameter("gradient_amount", materialTest ? 0.0f : 1.0f);
    setParameter("gradient_hue", 225.0f);
    setParameter("grade_saturation", 0.0f);
    setParameter("letterbox_amount", 0.2f);
    if (alphaTest)
        setParameter("bg_transparent", 1.0f);
    if (materialTest)
    {
        lyrics.updateEventText(0, "SOAK IN");
        lyrics.addEvent(0, "INK BLOOM");
        lyrics.updateTiming(1, 0.3);
        setParameter(inkTest ? "ink_amount" : "cut_amount", 1.0f);
        setParameter("ink_absorb", 0.3f);
        setParameter("cut_arrival", 0.12f);
        setParameter("background_value", darkPaper ? 0.0f : 1.0f);
        setParameter("foreground_value", darkPaper ? 1.0f : 0.0f);
        setParameter("text_size", 180.0f);
        setParameter("grade_saturation", 1.0f);
        setParameter("letterbox_amount", 0.0f);
        setParameter("vignette_amount", 0.0f);
    }

    if (blendTest)
    {
        PresetBlendBank bank;
        bank.slots.resize(2);
        for (auto& slot : bank.slots) { slot.pendingDefault = false; slot.look = processor.getRawLook(); }
        bank.slots[1].look.effects.backgroundValue = 1.0f;
        bank.slots[1].look.effects.foregroundValue = 0.0f;
        bank.slots[1].look.textSize = 260.0f;
        bank.slots[0].transition = juce::String(argv[1]) == "--blend-swipe" ? PresetTransition::swipe
                                : juce::String(argv[1]) == "--blend-crt" ? PresetTransition::crt : PresetTransition::blend;
        processor.setBlendBank(std::move(bank));
    }
    LookParams expectedBlend;

    // Each run's own names: CTest runs the variants side by side, and two
    // asking for the first free name at once got the same file.
    const auto tempDirectory = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const auto runId = juce::Uuid().toString().substring(0, 12);
    auto output = tempDirectory.getNonexistentChildFile("lyricvst_export_smoke_" + runId, ".mp4", false);

    VideoExporter::ExportSettings settings;
    settings.fromApp = appPause || appShort;
    if (settings.fromApp) settings.expectedSeconds = 44.0 * blockSize / sampleRate;
    if (appShort && !output.replaceWithText("previous video")) return 5;
    settings.width = 160;
    settings.height = 90;
    settings.fps = ntscTest ? 29.97 : 10.0;
    settings.bitrate = 500000;
    settings.renderThreads = 2;
    settings.outputPath = output.getFullPathName();
    std::cout << "Destination: " << settings.outputPath << "\n";

    if (!processor.armDawExport(settings, processor.getCurrentLook()))
    {
        std::cerr << "Could not arm exporter\n";
        return 1;
    }

    juce::AudioBuffer<float> audio(2, blockSize);
    juce::MidiBuffer midi;
    if (rateTest)
    {
        processor.setRateAndBufferSizeDetails(sampleRate, blockSize);
        processor.prepareToPlay(sampleRate, blockSize);
    }
    processor.setNonRealtime(true);

    double phase = 0.0;
    const double phaseStep = juce::MathConstants<double>::twoPi * 110.0 / sampleRate;
    for (int block = 0; block < (appShort ? 22 : 44); ++block)
    {
        if (appPause && block == 22) juce::Thread::sleep(5000); // Longer than a host timeout.
        if (blendTest)
        {
            setParameter("preset_blend", (float)block / 43.0f);
            if ((double)block * blockSize / sampleRate <= 0.4
                && (double)(block + 1) * blockSize / sampleRate > 0.4)
                expectedBlend = processor.getCurrentLook();
        }
        for (int sample = 0; sample < blockSize; ++sample)
        {
            const float value = (float)(std::sin(phase) * 0.15);
            phase += phaseStep;
            audio.setSample(0, sample, value);
            audio.setSample(1, sample, value * 0.8f);
        }
        processor.processBlock(audio, midi);
    }

    if (settings.fromApp) processor.getExporter().finishInput();
    else if (!hostTimeout)
    {
        processor.setNonRealtime(false);
        processor.processBlock(audio, midi); // Signals the offline-to-realtime transition.
    }

    for (int attempt = 0; attempt < 600 && processor.isExporting(); ++attempt)
        juce::Thread::sleep(50);

    const auto progress = processor.getExportProgress();
    if (appShort)
    {
        const bool protectedOutput = progress.hasError && progress.errorText.contains("timeline")
                                     && output.loadFileAsString() == "previous video";
        output.deleteFile();
        return protectedOutput ? 0 : 6;
    }
    if (appPause || hostTimeout)
    {
        const bool ok = progress.isComplete && progress.hasWarning == hostTimeout
                        && (!hostTimeout || progress.statusText.contains("length"))
                        && progress.renderedFrames == 6 && output.getSize() > 0;
        std::cout << progress.statusText << " (" << progress.renderedFrames << " frames) " << progress.errorText << "\n";
        output.deleteFile();
        return ok ? 0 : 7;
    }
    if (alphaTest)
    {
        if (!progress.outputPath.endsWithIgnoreCase(".mov"))
        {
            std::cerr << "A transparent export was not written as a MOV: " << progress.outputPath << "\n";
            output.deleteFile();
            return 4;
        }
        output = juce::File(progress.outputPath);
    }
    const bool succeeded = progress.state == VideoExporter::State::complete
                        && output.existsAsFile() && output.getSize() > 0;

    if (!succeeded)
    {
        std::cerr << "Export failed: " << progress.errorText << "\n";
        output.deleteFile();
        return 2;
    }

    std::cout << "Rendered " << progress.renderedFrames << " frames to "
              << output.getSize() << " bytes\n";

    if (ntscTest)
    {
        const auto video = VideoProbe::read(output);
        const double seconds = 44.0 * blockSize / sampleRate;
        std::cout << "Video stream: " << video.frameRate << " fps, " << progress.renderedFrames << " frames\n";
        output.deleteFile();
        if (std::abs(video.frameRate - 30000.0 / 1001.0) > 1.0e-6
            || std::abs((double)progress.renderedFrames - std::ceil(seconds * 30000.0 / 1001.0)) > 1.0)
        {
            std::cerr << "A 29.97 fps export should be 30000/1001 fps, " << seconds * 30000.0 / 1001.0 << " frames\n";
            return 7;
        }
        return 0;
    }

    if (rateTest)
    {
        // The audio is the bounce's: at its rate and its length (44 blocks of
        // 512 samples at 48 kHz), not stretched to the rate the export was
        // armed at.
        const auto video = VideoProbe::read(output);
        const double expected = 44.0 * blockSize / sampleRate;
        std::cout << "Audio stream: " << video.audioSampleRate << " Hz, " << video.seconds << " s\n";
        output.deleteFile();
        if (video.audioSampleRate != 48000 || std::abs(video.seconds - expected) > 0.035)
        {
            std::cerr << "A bounce at 48 kHz, armed at 44.1 kHz, should give 48 kHz audio of " << expected << " s\n";
            return 6;
        }
        return 0;
    }

    if (alphaTest)
    {
        // The container holds the alpha format (ProRes 4444 where Apple's
        // encoder is, else QuickTime Animation) with an alpha channel.
        const auto video = VideoProbe::read(output);
        const juce::String expected = VideoExporter::findAlphaEncoder() == "prores_videotoolbox" ? "prores" : "qtrle";
        std::cout << "Video stream: " << video.codec << (video.alpha ? ", with alpha" : ", no alpha") << '\n';
        if (video.codec != expected || !video.alpha)
        {
            std::cerr << "The transparent export is not " << expected << " with alpha\n";
            output.deleteFile();
            return 5;
        }

        // Frames of pure detail, in colour and alpha (as CRT scanlines and
        // noise over a transparent watercolor look make them): the Mac's
        // ProRes engine gave up on these ("Error encoding frame: -12912");
        // the alpha encoder as the exporter runs it takes them.
        VideoExporter::ExportSettings noisy;
        noisy.width = 640;
        noisy.height = 360;
        noisy.alpha = true;
        const auto noiseVideo = tempDirectory.getNonexistentChildFile("lyricvst_noise_smoke_" + runId, ".mov", false);
        const auto noiseLog = juce::File::createTempFile(".log");
        EncoderProcess encoder;
        const std::atomic<bool> never { false };
        bool encoded = encoder.start(VideoExporter::encoderArguments(VideoExporter::findAlphaEncoder(), noisy,
                                                                     noiseVideo.getFullPathName()),
                                     noiseLog.getFullPathName().toStdString());
        juce::Random random(12912);
        std::vector<uint8_t> noise((size_t)noisy.width * (size_t)noisy.height * 4);
        for (int frame = 0; frame < 4 && encoded; ++frame)
        {
            for (auto& byte : noise) byte = (uint8_t)random.nextInt(256);
            encoded = encoder.write(noise.data(), noise.size(), never);
        }
        encoded = encoded && encoder.finish(never) == 0 && noiseVideo.getSize() > 0;
        const auto complaint = noiseLog.loadFileAsString().trim();
        noiseVideo.deleteFile();
        noiseLog.deleteFile();
        if (!encoded)
        {
            std::cerr << "The alpha encoder gave up on frames of pure detail: " << complaint << "\n";
            output.deleteFile();
            return 7;
        }
        std::cout << "Frames of pure detail encode with alpha\n";
    }

    // Check the actual encoded frame, not just the shared render function.
    // The monochrome backdrop and black bars must survive the offline path.
    juce::String ffmpeg = "ffmpeg";
    for (const auto* candidate : { "/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg", "/usr/bin/ffmpeg" })
        if (juce::File(candidate).existsAsFile()) { ffmpeg = candidate; break; }
    juce::ChildProcess decoder;
    const bool started = decoder.start(juce::StringArray { ffmpeg, "-v", "error", "-i",
        output.getFullPathName(), "-vf", materialTest || blendTest ? "select=eq(n\\,4)" : "select=eq(n\\,0)",
        "-frames:v", "1", "-f", "image2pipe", "-vcodec", "png", "-pix_fmt", alphaTest ? "rgba" : "rgb24", "pipe:1" },
        juce::ChildProcess::wantStdOut);
    juce::MemoryOutputStream frameData;
    char chunk[4096];
    if (started)
        for (int bytes; (bytes = decoder.readProcessOutput(chunk, sizeof(chunk))) > 0;)
            frameData.write(chunk, (size_t)bytes);
    const auto frame = juce::ImageFileFormat::loadFrom(frameData.getData(), frameData.getDataSize());
    const bool decoded = started && decoder.waitForProcessToFinish(5000)
        && decoder.getExitCode() == 0 && frame.isValid();
    bool effectsPresent = false;
    if (decoded && (materialTest || blendTest))
    {
        // At 0.4s the second lyric is arriving over the first lyric's stain.
        // Compare the encoded frame with the shared renderer at the same cue
        // time, allowing only codec colour conversion/compression error.
        juce::Image expected(juce::Image::ARGB, settings.width, settings.height, true);
        juce::Graphics graphics(expected);
        FrameRenderer::render(graphics, settings.width, settings.height, 0.4,
            blendTest ? "OFFLINE EXPORT" : "INK BLOOM", blendTest ? expectedBlend : processor.getCurrentLook(),
            0.0f, 0.0f, 0.0f, 1.0f, 1, true,
            LyricRenderContext::atTime(lyrics.getEvents(), 0.4, blendTest ? 0 : 1));
        double error = 0.0;
        int pigmentPixels = 0;
        for (int y = 0; y < settings.height; ++y)
            for (int x = 0; x < settings.width; ++x)
            {
                auto a = frame.getPixelAt(x, y), b = expected.getPixelAt(x, y);
                error += std::abs(a.getFloatRed() - b.getFloatRed())
                       + std::abs(a.getFloatGreen() - b.getFloatGreen())
                       + std::abs(a.getFloatBlue() - b.getFloatBlue());
                if (darkPaper ? a.getBrightness() > 0.3f : a.getBrightness() < 0.7f) ++pigmentPixels;
            }
        error /= settings.width * settings.height * 3;
        effectsPresent = blendTest ? error < 0.04 : error < 0.035 && pigmentPixels > 8
                      && (darkPaper ? frame.getPixelAt(5, 5).getBrightness() < 0.15f
                                    : frame.getPixelAt(5, 5).getBrightness() > 0.85f);
        std::cout << "Encoded material mean color error: " << error
                  << "; pigment pixels: " << pigmentPixels
                  << "; paper brightness: " << frame.getPixelAt(5, 5).getBrightness() << '\n';
    }
    else if (decoded && alphaTest)
    {
        // Solid black letterbox bars; a see-through gradient backdrop (its
        // colour kept, over nothing); no alpha anywhere it should not be.
        const auto top = frame.getPixelAt(settings.width / 2, 4);
        const auto backdrop = frame.getPixelAt(12, settings.height / 2);
        effectsPresent = top.getAlpha() == 255 && top.getBrightness() < 0.03f
                      && backdrop.getAlpha() > 8 && backdrop.getAlpha() < 230;
        std::cout << "Letterbox alpha " << (int)top.getAlpha() << ", backdrop alpha " << (int)backdrop.getAlpha() << '\n';
    }
    else if (decoded)
    {
        const auto top = frame.getPixelAt(settings.width / 2, 4);
        const auto bottom = frame.getPixelAt(settings.width / 2, settings.height - 5);
        const auto backdrop = frame.getPixelAt(12, settings.height / 2);
        effectsPresent = top.getBrightness() < 0.03f && bottom.getBrightness() < 0.03f
            && backdrop.getBrightness() > 0.04f
            && std::abs((int)backdrop.getRed() - (int)backdrop.getGreen()) <= 3
            && std::abs((int)backdrop.getGreen() - (int)backdrop.getBlue()) <= 3;
    }
    output.deleteFile();
    if (!effectsPresent)
    {
        std::cerr << "Exported frame is missing the expected creative effects\n";
        return 3;
    }
    std::cout << "Verified creative effects in the encoded video frame\n";
    return 0;
}
