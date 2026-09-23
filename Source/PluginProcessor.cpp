#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <limits>

namespace
{
juce::ValueTree restoreParameterTree(const juce::XmlElement& xml)
{
    auto state = juce::ValueTree::fromXml(xml);
    // JUCE retains the current value when a parameter is absent from a saved
    // tree. Older projects must not inherit a creative look loaded previously.
    for (const auto& effect : creativeEffectDefinitions)
        if (!state.getChildWithProperty("id", effect.id).isValid())
        {
            juce::ValueTree parameter("PARAM");
            parameter.setProperty("id", effect.id, nullptr);
            parameter.setProperty("value", effect.defaultValue, nullptr);
            state.appendChild(parameter, nullptr);
        }
    return state;
}
}

LyricVSTAudioProcessor::LyricVSTAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PARAMETERS", createParameterLayout())
{
}

LyricVSTAudioProcessor::~LyricVSTAudioProcessor()
{
}

void LyricVSTAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = samplesPerBlock;
    spec.numChannels = getTotalNumInputChannels();
    
    analyzer.prepare(spec);
}

void LyricVSTAudioProcessor::releaseResources()
{
}

void LyricVSTAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    auto totalNumInputChannels = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();

    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear(i, 0, buffer.getNumSamples());

    analyzer.process(buffer);

    // Playhead tracking for lyric highlighting
    double timelineStart = std::numeric_limits<double>::quiet_NaN();
    if (auto* playHead = getPlayHead())
    {
        if (auto position = playHead->getPosition())
        {
            auto timeInSeconds = position->getTimeInSeconds();
            if (timeInSeconds.hasValue())
            {
                timelineStart = *timeInSeconds;
                int index = lyricManager.getActiveLyricIndex(*timeInSeconds);
                if (index != lastLyricIndex)
                {
                    lastLyricIndex = index;
                    // Potential trigger for visuals
                }
            }
        }
    }

    // Hosts mark their accelerated bounce path as non-realtime. Once armed,
    // each of those blocks is streamed to the video worker. The bounded queue
    // may slow the host's bounce, which keeps video and audio frame-accurate.
    if (exporter.isActive())
    {
        const bool offline = isNonRealtime();
        const auto renderParams = offline ? getCurrentCrtParams() : CrtParams{};
        exporter.processAudioBlock(buffer, timelineStart, offline,
                                   analyzer.getBassLevel(), analyzer.getMidLevel(),
                                   analyzer.getTrebleLevel(), renderParams);
    }
}

juce::AudioProcessorEditor* LyricVSTAudioProcessor::createEditor()
{
    return new LyricVSTAudioProcessorEditor(*this);
}

void LyricVSTAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto wrapper = std::make_unique<juce::XmlElement>("LyricVSTWrapper");

    auto apvtsTree = parameters.copyState();
    wrapper->addChildElement(apvtsTree.createXml().release());

    auto lyricsXml = lyricManager.state.createXml();
    wrapper->addChildElement(lyricsXml.release());

    copyXmlToBinary(*wrapper, destData);
}

void LyricVSTAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> wrapper(getXmlFromBinary(data, sizeInBytes));
    if (wrapper == nullptr || !wrapper->hasTagName("LyricVSTWrapper"))
    {
        // Legacy format: try old approach where APVTS state was the root
        if (wrapper != nullptr && wrapper->hasTagName(parameters.state.getType()))
        {
            parameters.replaceState(restoreParameterTree(*wrapper));
            auto lyricsState = parameters.state.getChildWithName(LyricManager::StateId);
            if (lyricsState.isValid())
            {
                lyricManager.state = lyricsState.createCopy();
                lyricManager.syncFromState();
            }
        }
        return;
    }

    auto* apvtsXml = wrapper->getChildByName(parameters.state.getType());
    if (apvtsXml != nullptr)
        parameters.replaceState(restoreParameterTree(*apvtsXml));

    auto* lyricsXml = wrapper->getChildByName(LyricManager::StateId.toString());
    if (lyricsXml != nullptr)
    {
        lyricManager.state = juce::ValueTree::fromXml(*lyricsXml);
        lyricManager.syncFromState();
    }

    lyricManager.stateVersion.fetch_add(1);
}

juce::AudioProcessorValueTreeState::ParameterLayout LyricVSTAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // Visual Parameters
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"glow", 1}, "Glow", 0.0f, 3.0f, 0.5f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"bloom", 1}, "Bloom", 0.0f, 1.0f, 0.3f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"scanlines", 1}, "Scanline Amount", 0.0f, 1.0f, 0.2f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"warp", 1}, "CRT Warp", 0.0f, 1.0f, 0.1f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"noise", 1}, "Noise", 0.0f, 1.0f, 0.05f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"chromatic", 1}, "Chromatic Aberation", 0.0f, 1.0f, 0.1f));
    
    // Background
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"bg_brightness", 1}, "Background Brightness", 0.0f, 1.0f, 0.1f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"bg_rotation", 1}, "Background Rotation", 0.0f, 360.0f, 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"bg_scale", 1}, "Background Scale", 0.1f, 2.0f, 1.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"bg_blur", 1}, "Background Blur", 0.0f, 1.0f, 0.0f));
    
    // Typography
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"text_size", 1}, "Text Size", 30.0f, 400.0f, 60.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"text_brightness", 1}, "Text Brightness", 0.0f, 2.0f, 0.8f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"tracking", 1}, "Letter Spacing", -10.0f, 50.0f, 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"opacity", 1}, "Opacity", 0.0f, 1.0f, 1.0f));
    
    // Movement/Vibration
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"shake", 1}, "Shake", 0.0f, 1.0f, 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"camera_zoom", 1}, "Camera Zoom", 0.5f, 2.0f, 1.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"camera_rotation", 1}, "Camera Rotation", -180.0f, 180.0f, 0.0f));
    
    // Audio Reactivity
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"sensitivity", 1}, "Audio Sensitivity", 0.0f, 2.0f, 1.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"spectrum_influence", 1}, "Spectrum Influence", 0.0f, 1.0f, 0.5f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"bass_sens", 1}, "Bass Sensitivity", 0.0f, 2.0f, 1.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"mid_sens", 1}, "Mid Sensitivity", 0.0f, 2.0f, 1.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"treble_sens", 1}, "Treble Sensitivity", 0.0f, 2.0f, 1.0f));
    
    // Color
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"color_tint", 1}, "Color Tint", 0.0f, 1.0f, 0.0f));

    // CRT Static background
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"crt_static", 1}, "CRT Static", 0.0f, 1.0f, 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"static_brightness", 1}, "Static Brightness", 0.0f, 1.0f, 0.3f));

    // 0-5 are built-in fonts; 6 is the persisted custom-font slot.
    // Keep the published range so saved host automation retains its normalized values.
    params.push_back(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{"font_choice", 1}, "Font", 0, 7, 0));

    // Text Color
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"text_hue", 1}, "Text Hue", 0.0f, 360.0f, 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"text_saturation", 1}, "Text Saturation", 0.0f, 1.0f, 0.0f));

    // Settings
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"render_scale", 1}, "Preview Quality", 0.2f, 1.0f, 0.5f));

    // Text Shadow
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"shadow_offset_x", 1}, "Shadow Offset X", -20.0f, 20.0f, 2.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"shadow_offset_y", 1}, "Shadow Offset Y", -20.0f, 20.0f, 2.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"shadow_blur", 1}, "Shadow Blur", 0.0f, 20.0f, 4.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"shadow_brightness", 1}, "Shadow Brightness", 0.0f, 1.0f, 0.3f));

    // Film Grain
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"film_grain", 1}, "Film Grain", 0.0f, 1.0f, 0.0f));

    // Light Leak
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"light_leak", 1}, "Light Leak", 0.0f, 1.0f, 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"light_leak_hue", 1}, "Light Leak Hue", 0.0f, 360.0f, 30.0f));

    // Line Spacing
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"line_spacing", 1}, "Line Spacing", 0.5f, 3.0f, 1.2f));

    // Append new effects so all retained parameter IDs and indices stay stable.
    for (const auto& effect : creativeEffectDefinitions)
    {
        const juce::String group = effect.page == CreativeEffectPage::grade ? "Grade "
                                 : effect.page == CreativeEffectPage::prism ? "Prism " : "Atmosphere ";
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { effect.id, 1 }, group + effect.name,
            juce::NormalisableRange<float> { effect.minimum, effect.maximum }, effect.defaultValue));
    }

    return { params.begin(), params.end() };
}

bool LyricVSTAudioProcessor::armDawExport(const VideoExporter::ExportSettings& settings,
                                         const CrtParams& crtParams)
{
    return exporter.armExport(settings, lyricManager, crtParams, getSampleRate());
}

CrtParams LyricVSTAudioProcessor::getCurrentCrtParams() const
{
    auto value = [this](const char* id, float fallback)
    {
        if (auto* parameter = parameters.getRawParameterValue(id))
            return parameter->load();
        return fallback;
    };

    CrtParams result;
    result.glow = value("glow", result.glow);
    result.bloom = value("bloom", result.bloom);
    result.scanlines = value("scanlines", result.scanlines);
    result.warp = value("warp", result.warp);
    result.noise = value("noise", result.noise);
    result.chromatic = value("chromatic", result.chromatic);
    result.bgBrightness = value("bg_brightness", result.bgBrightness);
    result.textSize = value("text_size", result.textSize);
    result.textBrightness = value("text_brightness", result.textBrightness);
    result.opacity = value("opacity", result.opacity);
    result.shake = value("shake", result.shake);
    result.sensitivity = value("sensitivity", result.sensitivity);
    result.crtStatic = value("crt_static", result.crtStatic);
    result.staticBrightness = value("static_brightness", result.staticBrightness);
    result.fontChoice = (int)std::lround(value("font_choice", (float)result.fontChoice));
    result.textHue = value("text_hue", result.textHue);
    result.textSaturation = value("text_saturation", result.textSaturation);
    result.bgRotation = value("bg_rotation", result.bgRotation);
    result.bgScale = value("bg_scale", result.bgScale);
    result.bgBlur = value("bg_blur", result.bgBlur);
    result.tracking = value("tracking", result.tracking);
    result.cameraZoom = value("camera_zoom", result.cameraZoom);
    result.cameraRotation = value("camera_rotation", result.cameraRotation);
    result.spectrumInfluence = value("spectrum_influence", result.spectrumInfluence);
    result.bassSens = value("bass_sens", result.bassSens);
    result.midSens = value("mid_sens", result.midSens);
    result.trebleSens = value("treble_sens", result.trebleSens);
    result.colorTint = value("color_tint", result.colorTint);
    result.shadowOffsetX = value("shadow_offset_x", result.shadowOffsetX);
    result.shadowOffsetY = value("shadow_offset_y", result.shadowOffsetY);
    result.shadowBlur = value("shadow_blur", result.shadowBlur);
    result.shadowBrightness = value("shadow_brightness", result.shadowBrightness);
    result.filmGrain = value("film_grain", result.filmGrain);
    result.lightLeak = value("light_leak", result.lightLeak);
    result.lightLeakHue = value("light_leak_hue", result.lightLeakHue);
    result.lineSpacing = value("line_spacing", result.lineSpacing);
    for (const auto& effect : creativeEffectDefinitions)
        result.effects.*(effect.member) = value(effect.id, effect.defaultValue);
    return result;
}

// Static instantiation for JUCE
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LyricVSTAudioProcessor();
}
