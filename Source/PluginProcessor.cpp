#include "PluginProcessor.h"
#include "PluginEditor.h"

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

    {
        int numSamples = buffer.getNumSamples();
        int numChannels = buffer.getNumChannels();
        std::lock_guard<std::mutex> lock(rawAudioMutex);
        rawAudioBuffer.reserve(rawAudioBuffer.size() + numSamples);
        for (int i = 0; i < numSamples; ++i)
        {
            float mix = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
                mix += buffer.getSample(ch, i);
            rawAudioBuffer.push_back(mix / (float)numChannels);
        }
    }
    
    // Playhead tracking for lyric highlighting
    if (auto* playHead = getPlayHead())
    {
        if (auto position = playHead->getPosition())
        {
            auto timeInSeconds = position->getTimeInSeconds();
            if (timeInSeconds.hasValue())
            {
                int index = lyricManager.getActiveLyricIndex(*timeInSeconds);
                if (index != lastLyricIndex)
                {
                    lastLyricIndex = index;
                    // Potential trigger for visuals
                }
            }
        }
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
            parameters.replaceState(juce::ValueTree::fromXml(*wrapper));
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
        parameters.replaceState(juce::ValueTree::fromXml(*apvtsXml));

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

    // Font selection (0-5 maps to different fonts)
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

    // Resonance Animation
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"resonance_amount", 1}, "Resonance Amount", 0.0f, 1.0f, 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"resonance_node_size", 1}, "Node Size", 1.0f, 20.0f, 4.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"resonance_line_width", 1}, "Line Width", 0.5f, 5.0f, 1.5f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"resonance_spring", 1}, "Spring Stiffness", 0.0f, 1.0f, 0.5f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"resonance_damping", 1}, "Spring Damping", 0.0f, 1.0f, 0.3f));

    return { params.begin(), params.end() };
}

std::vector<float> LyricVSTAudioProcessor::getAndClearRawAudio()
{
    std::lock_guard<std::mutex> lock(rawAudioMutex);
    auto result = std::move(rawAudioBuffer);
    rawAudioBuffer.clear();
    return result;
}

void LyricVSTAudioProcessor::clearRawAudio()
{
    std::lock_guard<std::mutex> lock(rawAudioMutex);
    rawAudioBuffer.clear();
}

void LyricVSTAudioProcessor::startAudioCache()
{
    audioCache.clear();
    audioRawSamples.clear();
    audioCacheStartTime = 0.0;
    audioCacheEndTime = 0.0;
}

void LyricVSTAudioProcessor::feedAudioCache(double time, float bass, float mid, float treble, float rms)
{
    audioCache.push_back({ time, bass, mid, treble, rms });
    if (audioCache.size() == 1)
        audioCacheStartTime = time;
    audioCacheEndTime = time;
}

void LyricVSTAudioProcessor::feedRawAudioSamples(const std::vector<float>& samples)
{
    audioRawSamples.insert(audioRawSamples.end(), samples.begin(), samples.end());
}

void LyricVSTAudioProcessor::clearAudioCache()
{
    audioCache.clear();
    audioRawSamples.clear();
    audioCacheStartTime = 0.0;
    audioCacheEndTime = 0.0;
}

bool LyricVSTAudioProcessor::hasAudioCache() const
{
    return !audioCache.empty() || !audioRawSamples.empty();
}

double LyricVSTAudioProcessor::getCacheStartTime() const
{
    return audioCacheStartTime;
}

double LyricVSTAudioProcessor::getCacheEndTime() const
{
    return audioCacheEndTime;
}

const std::vector<CachedAudioSample>& LyricVSTAudioProcessor::getAudioCache() const
{
    return audioCache;
}

void LyricVSTAudioProcessor::startExport(const VideoExporter::ExportSettings& settings,
                                         const CrtParams& crtParams,
                                         double audioSampleRate)
{
    exporter.startExport(settings, lyricManager, crtParams, audioCache,
                         audioRawSamples, audioCacheStartTime, audioCacheEndTime,
                         audioSampleRate);
}

// Static instantiation for JUCE
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LyricVSTAudioProcessor();
}
