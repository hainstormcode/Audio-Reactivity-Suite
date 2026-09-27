#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "StartupDefaults.h"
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
    for (const auto* id : { "content_revision", "script_revision", "preset_blend" })
    {
        if (!state.getChildWithProperty("id", id).isValid())
        {
            juce::ValueTree revision("PARAM");
            revision.setProperty("id", id, nullptr);
            revision.setProperty("value", 0, nullptr);
            state.appendChild(revision, nullptr);
        }
    }
    return state;
}
}

LyricVSTAudioProcessor::LyricVSTAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PARAMETERS", createParameterLayout())
{
    for (const auto& field : PresetBlend::fields)
        rawFields.emplace_back(field.member, parameters.getRawParameterValue(field.id));
    for (const auto& effect : creativeEffectDefinitions)
        rawEffects.emplace_back(effect.member, parameters.getRawParameterValue(effect.id));
    rawFontChoice = parameters.getRawParameterValue("font_choice");
    rawBlend = parameters.getRawParameterValue("preset_blend");
    for (const auto& field : PresetBlend::fields)
    {
        layerFields.emplace_back(field.member, std::make_unique<std::atomic<float>>(0.0f));
        layerById[field.id] = layerFields.back().second.get();
    }
    for (const auto& effect : creativeEffectDefinitions)
    {
        layerEffects.emplace_back(effect.member, std::make_unique<std::atomic<float>>(0.0f));
        layerById[effect.id] = layerEffects.back().second.get();
    }
    layerById["font_choice"] = &layerFontChoice;
    defaultLook = readHostLook();
    loadLayer(defaultLook);
    for (const auto& [id, value] : layerById)
        parameters.addParameterListener(id, this);
    restoreBlendBank({});
    contentHistory.emplace(0, captureContent());
    parameters.addParameterListener("content_revision", this);
    parameters.addParameterListener("script_revision", this);
    lyricManager.onBeforeEdit = [this] { applyPendingContentEdit(); };
    lyricManager.onEditBegin = [this](bool scriptChanged) { beginContentEdit(scriptChanged); };
    lyricManager.onEditEnd = [this] { endContentEdit(); };
    startTimerHz(30); // Host undo also works while the editor is closed.
}

LyricVSTAudioProcessor::~LyricVSTAudioProcessor()
{
    stopTimer();
    parameters.removeParameterListener("content_revision", this);
    parameters.removeParameterListener("script_revision", this);
    for (const auto& [id, value] : layerById)
        parameters.removeParameterListener(id, this);
    lyricManager.onBeforeEdit = lyricManager.onEditEnd = nullptr;
    lyricManager.onEditBegin = nullptr;
}

LyricVSTAudioProcessor::ContentSnapshot LyricVSTAudioProcessor::captureContent() const
{
    return { lyricManager.state, blendBankState, parameters.state.getProperty("custom_font_path") };
}

int LyricVSTAudioProcessor::readContentRevision() const
{
    return juce::roundToInt(juce::jmax(parameters.getRawParameterValue("content_revision")->load(),
                                      parameters.getRawParameterValue("script_revision")->load()));
}

void LyricVSTAudioProcessor::beginContentEdit(bool scriptEdit)
{
    publishingContent.store(true);
    // Some hosts merge adjacent edits to the same parameter even when each
    // has its own begin/end gesture. Alternate ONLY script commits between
    // two real revision channels, preserving all ordinary parameter gestures.
    const bool useScriptChannel = scriptEdit
        && parameters.getRawParameterValue("content_revision")->load()
             > parameters.getRawParameterValue("script_revision")->load();
    activeContentParameter = parameters.getParameter(useScriptChannel ? "script_revision" : "content_revision");
    activeContentParameter->beginChangeGesture();
}

void LyricVSTAudioProcessor::endContentEdit()
{
    const juce::ScopedLock lock(contentLock);
    auto* parameter = activeContentParameter;
    jassert(parameter != nullptr);
    if (nextContentRevision <= maximumContentRevision)
    {
        currentContentRevision = nextContentRevision++;
        contentHistory.emplace(currentContentRevision, captureContent());
        parameter->setValueNotifyingHost(parameter->convertTo0to1((float)currentContentRevision));
    }
    parameter->endChangeGesture();
    activeContentParameter = nullptr;
    publishingContent.store(false);
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
}

void LyricVSTAudioProcessor::parameterChanged(const juce::String& id, float value)
{
    // Host callbacks may arrive on the audio thread. Never parse XML, lock a
    // journal, mutate script widgets, or echo a gesture back from this callback.
    if (const auto layer = layerById.find(id); layer != layerById.end())
    {
        layer->second->store(value); // A real parameter change edits the entered snapshot.
        return;
    }
    if (!publishingContent.load())
    {
        // Undoing one channel exposes the previous revision in the other.
        // Use the callback's value because APVTS may still be updating its raw
        // value. The highest live revision always names the current snapshot.
        const auto other = parameters.getRawParameterValue(
            id == "content_revision" ? "script_revision" : "content_revision")->load();
        requestedContentRevision.store(juce::roundToInt(juce::jmax(value, other)));
    }
}

void LyricVSTAudioProcessor::applyPendingContentEdit()
{
    if (publishingContent.load()) return;
    const int revision = requestedContentRevision.exchange(-1);
    if (revision < 0) return;
    const juce::ScopedLock lock(contentLock);
    const auto entry = contentHistory.find(revision);
    if (entry == contentHistory.end() || revision == currentContentRevision) return;
    currentContentRevision = revision;
    lyricManager.state = entry->second.lyrics;
    lyricManager.syncFromState();
    parameters.state.setProperty("custom_font_path", entry->second.customFontPath, nullptr);
    refreshCustomFont();
    // Snapshot node transitions and the entered snapshot are not part of the
    // undo history: keep the current ones over the restored snapshot list.
    const auto current = getBlendBank();
    restoreBlendBank(entry->second.blend);
    auto restored = *getBlendBank();
    for (size_t i = 0; i < juce::jmin(restored.slots.size(), current->slots.size()); ++i)
    {
        restored.slots[i].transition = current->slots[i].transition;
        restored.slots[i].transitionAmount = current->slots[i].transitionAmount;
    }
    restored.activeSlot = juce::jlimit(0, (int)restored.slots.size() - 1, current->activeSlot);
    publishBlendBank(std::move(restored));
}

void LyricVSTAudioProcessor::publishBlendBank(PresetBlendBank bank)
{
    blendBankState = PresetBlend::toState(bank);
    auto published = std::make_shared<const PresetBlendBank>(std::move(bank));
    const juce::SpinLock::ScopedLockType lock(snapshotLock);
    blendBank = std::move(published);
}

void LyricVSTAudioProcessor::restoreBlendBank(const juce::ValueTree& state)
{
    auto bank = PresetBlend::fromState(state, parameters);
    for (auto& slot : bank.slots)
    {
        if (slot.legacyLive)
        {
            slot.look = getRawCrtParams();
            slot.look.customFont.reset();
            if (slot.name == "Live look") slot.name = "Custom look";
        }
        else if (slot.pendingDefault) slot.look = defaultLook;
        slot.legacyLive = slot.pendingDefault = false;
    }
    publishBlendBank(std::move(bank));
    // A restored non-first snapshot stays entered until Blend next moves.
    if (auto* blend = parameters.getRawParameterValue("preset_blend"))
        blendAtEnter = blend->load();
}

void LyricVSTAudioProcessor::loadLayer(const CrtParams& look)
{
    for (auto& [member, value] : layerFields)
        value->store(look.*member);
    for (auto& [member, value] : layerEffects)
        value->store(look.effects.*member);
    layerFontChoice.store((float)look.fontChoice);
    ++layerVersion;
}

float LyricVSTAudioProcessor::getLayerValue(const juce::String& parameterID) const
{
    const auto found = layerById.find(parameterID);
    return found != layerById.end() ? found->second->load() : std::numeric_limits<float>::quiet_NaN();
}

void LyricVSTAudioProcessor::enterBlendSlot(int index)
{
    applyPendingContentEdit();
    auto bank = *getBlendBank();
    if (index < 0 || index >= (int)bank.slots.size() || index == bank.activeSlot) return;
    auto& previous = bank.slots[(size_t)bank.activeSlot];
    previous.look = getRawCrtParams();
    previous.look.customFont.reset(); // Stored looks take the project font when rendered.
    if (previous.name == "Default" && !(previous.look == defaultLook)) previous.name = "Custom look";
    bank.activeSlot = index;
    const auto look = bank.slots[(size_t)index].look;
    // Entering never touches Blend or its automation. A snapshot other than
    // home (the one nearest Blend) is a temporary edit: any Blend movement
    // enters whichever snapshot is then nearest.
    blendAtEnter = parameters.getRawParameterValue("preset_blend")->load();
    setBlendBank(std::move(bank), false);
    loadLayer(look); // Silent: nothing is reported to the host.
}

void LyricVSTAudioProcessor::removeSnapshot(int index)
{
    applyPendingContentEdit();
    auto bank = *getBlendBank();
    if (index < 0 || index >= (int)bank.slots.size() || bank.slots.size() <= 1) return;
    const bool entered = index == bank.activeSlot;
    bank.slots.erase(bank.slots.begin() + index);
    if (index < bank.activeSlot) --bank.activeSlot;
    if (entered)
    {
        const float blend = parameters.getRawParameterValue("preset_blend")->load();
        bank.activeSlot = juce::jlimit(0, (int)bank.slots.size() - 1,
                                       juce::roundToInt(blend * (float)(bank.slots.size() - 1)));
    }
    const auto look = bank.slots[(size_t)bank.activeSlot].look;
    setBlendBank(std::move(bank));
    if (entered) loadLayer(look);
}

void LyricVSTAudioProcessor::applyTemplateBank(PresetBlendBank bank, float blend)
{
    applyPendingContentEdit();
    if (bank.slots.empty()) return;
    bank.activeSlot = juce::jlimit(0, (int)bank.slots.size() - 1, bank.activeSlot);
    const auto look = bank.slots[(size_t)bank.activeSlot].look;
    setBlendBank(std::move(bank));
    loadLayer(look);
    if (auto* parameter = parameters.getParameter("preset_blend"))
    {
        const float value = juce::jlimit(0.0f, 1.0f, blend);
        if (parameter->getValue() != value)
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(value);
            parameter->endChangeGesture();
        }
    }
    // The template's own entered snapshot stays entered until Blend moves.
    blendAtEnter = rawBlend->load();
}

int LyricVSTAudioProcessor::getHomeSnapshot() const
{
    const auto count = (int)getBlendBank()->slots.size();
    const float blend = parameters.getRawParameterValue("preset_blend")->load();
    return juce::jlimit(0, count - 1, juce::roundToInt(blend * (float)(count - 1)));
}

void LyricVSTAudioProcessor::followBlendHome()
{
    const float blend = parameters.getRawParameterValue("preset_blend")->load();
    if (blend == blendAtEnter) return;
    blendAtEnter = blend;
    const int home = getHomeSnapshot();
    if (getBlendBank()->activeSlot != home) enterBlendSlot(home);
}

CrtParams LyricVSTAudioProcessor::getPreviewCrtParams() const
{
    // While a snapshot other than home is entered, the preview shows it alone
    // so its edits are visible. Export and automation use the full bank.
    if (getBlendBank()->activeSlot != getHomeSnapshot()) return getRawCrtParams();
    return getCurrentCrtParams();
}

void LyricVSTAudioProcessor::setBlendBank(PresetBlendBank bank, bool undoable)
{
    applyPendingContentEdit();
    // Round-trip through validation; only immutable, non-recursive looks can
    // enter the render thread or the offline export's audio-block history.
    const auto state = PresetBlend::toState(bank);
    if (state.isEquivalentTo(blendBankState)) return;
    if (!undoable)
    {
        // Saved with the project, but no content revision (host undo/automation).
        restoreBlendBank(state);
        updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
        return;
    }
    beginContentEdit();
    restoreBlendBank(state);
    endContentEdit();
}

void LyricVSTAudioProcessor::setCustomFontPath(const juce::String& path)
{
    applyPendingContentEdit();
    if (parameters.state.getProperty("custom_font_path").toString() == path) return;
    beginContentEdit();
    parameters.state.setProperty("custom_font_path", path, nullptr);
    endContentEdit();
    refreshCustomFont();
}

void LyricVSTAudioProcessor::refreshCustomFont()
{
    const auto path = parameters.state.getProperty("custom_font_path").toString();
    if (path == loadedCustomFontPath) return;
    loadedCustomFontPath = path;
    const juce::File file = path.isNotEmpty() ? juce::File(path) : juce::File();
    auto loaded = file.existsAsFile() ? CrtRenderer::loadCustomFont(file) : nullptr;
    const juce::SpinLock::ScopedLockType lock(snapshotLock);
    customFont = std::move(loaded);
}

void LyricVSTAudioProcessor::restoreContentHistory(const juce::XmlElement* xml)
{
    contentHistory.clear();
    currentContentRevision = readContentRevision();
    nextContentRevision = currentContentRevision + 1;
    if (xml != nullptr)
    {
        const auto history = juce::ValueTree::fromXml(*xml);
        // Current format: each distinct lyric/bank tree is stored once in Pool
        // and entries refer to it. Legacy entries carry their own copies.
        std::map<int, juce::ValueTree> pool;
        for (const auto& child : history.getChildWithName("Pool"))
        {
            auto tree = child.createCopy();
            const int id = tree.getProperty("pool_id", -1);
            tree.removeProperty("pool_id", nullptr);
            if (id >= 0) pool[id] = tree;
        }
        const auto pooled = [&pool](const juce::ValueTree& entry, const char* property)
        {
            const auto found = pool.find((int)entry.getProperty(property, -1));
            return found != pool.end() ? found->second : juce::ValueTree{};
        };
        for (const auto& entry : history)
        {
            const int id = entry.getProperty("revision", -1);
            if (id < 0 || id > maximumContentRevision || !entry.hasType("Content")) continue;
            ContentSnapshot snapshot;
            snapshot.customFontPath = entry.getProperty("custom_font_path");
            if (entry.hasProperty("lyrics_ref"))
            {
                snapshot.lyrics = pooled(entry, "lyrics_ref");
                snapshot.blend = pooled(entry, "blend_ref");
            }
            else
            {
                snapshot.lyrics = entry.getChildWithName(LyricManager::StateId).createCopy();
                snapshot.blend = entry.getChildWithName("PresetBlend").createCopy();
            }
            if (!snapshot.lyrics.hasType(LyricManager::StateId)) continue;
            contentHistory.emplace(id, std::move(snapshot));
            nextContentRevision = juce::jmax(nextContentRevision, id + 1);
        }
    }
    contentHistory[currentContentRevision] = captureContent();
    requestedContentRevision.store(-1);
    refreshCustomFont(); // Every state restore passes through here.
}

void LyricVSTAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = samplesPerBlock;
    spec.numChannels = getTotalNumInputChannels();
    
    analyzer.prepare(spec);
    visualFeed.prepare(sampleRate);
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
    if (buffer.getNumChannels() > 0)
        visualFeed.process(buffer.getReadPointer(0),
                           buffer.getNumChannels() > 1 ? buffer.getReadPointer(1) : nullptr,
                           buffer.getNumSamples());

    // Only the block's timeline position is needed here. Never read the lyric
    // list on the audio thread: the message thread edits it concurrently.
    double timelineStart = std::numeric_limits<double>::quiet_NaN();
    double ppqStart = std::numeric_limits<double>::quiet_NaN(), bpm = 0.0;
    if (auto* playHead = getPlayHead())
        if (auto position = playHead->getPosition())
        {
            if (auto timeInSeconds = position->getTimeInSeconds(); timeInSeconds.hasValue())
                timelineStart = *timeInSeconds;
            // Musical time for beat choreography in export.
            if (auto ppq = position->getPpqPosition(); ppq.hasValue()) ppqStart = *ppq;
            if (auto tempo = position->getBpm(); tempo.hasValue()) bpm = *tempo;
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
                                   analyzer.getTrebleLevel(), renderParams, ppqStart, bpm);
    }
}

juce::AudioProcessorEditor* LyricVSTAudioProcessor::createEditor()
{
    applyPendingContentEdit();
    return new LyricVSTAudioProcessorEditor(*this);
}

void LyricVSTAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    applyPendingContentEdit();
    const juce::ScopedLock lock(contentLock);
    auto wrapper = std::make_unique<juce::XmlElement>("LyricVSTWrapper");

    auto apvtsTree = parameters.copyState();
    wrapper->addChildElement(apvtsTree.createXml().release());

    auto lyricsXml = lyricManager.state.createXml();
    wrapper->addChildElement(lyricsXml.release());
    {
        // The entered snapshot's look lives in the layer; save it into the bank.
        auto bank = *getBlendBank();
        auto& entered = bank.slots[(size_t)bank.activeSlot].look;
        entered = getRawCrtParams();
        entered.customFont.reset();
        auto bankState = PresetBlend::toState(bank);
        bankState.setProperty("layer", true, nullptr);
        wrapper->addChildElement(bankState.createXml().release());
    }

    // Revisions share unchanged lyric and bank trees, so each distinct tree
    // is written once and entries refer to it by id.
    auto* history = wrapper->createNewChildElement("ContentHistory");
    auto* poolXml = history->createNewChildElement("Pool");
    std::vector<juce::ValueTree> pool;
    const auto poolId = [&](const juce::ValueTree& tree)
    {
        for (size_t i = 0; i < pool.size(); ++i)
            if (pool[i] == tree) return (int)i; // Same shared tree.
        pool.push_back(tree);
        auto xml = tree.createXml();
        xml->setAttribute("pool_id", (int)pool.size() - 1);
        poolXml->addChildElement(xml.release());
        return (int)pool.size() - 1;
    };
    for (const auto& [revision, snapshot] : contentHistory)
    {
        auto* entry = history->createNewChildElement("Content");
        entry->setAttribute("custom_font_path", snapshot.customFontPath.toString());
        entry->setAttribute("revision", revision);
        entry->setAttribute("lyrics_ref", poolId(snapshot.lyrics));
        if (snapshot.blend.isValid())
            entry->setAttribute("blend_ref", poolId(snapshot.blend));
    }

    copyXmlToBinary(*wrapper, destData);
}

void LyricVSTAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    const juce::ScopedLock lock(contentLock);
    struct RestoreScope
    {
        std::atomic<bool>& flag;
        explicit RestoreScope(std::atomic<bool>& value) : flag(value) { flag.store(true); }
        ~RestoreScope() { flag.store(false); }
    } restoreScope(publishingContent);
    std::unique_ptr<juce::XmlElement> wrapper(getXmlFromBinary(data, sizeInBytes));
    if (wrapper == nullptr || !wrapper->hasTagName("LyricVSTWrapper"))
    {
        // Legacy format: try old approach where APVTS state was the root
        if (wrapper != nullptr && wrapper->hasTagName(parameters.state.getType()))
        {
            parameters.replaceState(restoreParameterTree(*wrapper));
            loadLayer(readHostLook());
            restoreBlendBank({});
            auto lyricsState = parameters.state.getChildWithName(LyricManager::StateId);
            if (lyricsState.isValid())
            {
                lyricManager.state = lyricsState.createCopy();
                lyricManager.syncFromState();
            }
            restoreContentHistory(nullptr);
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
    const auto* blendXml = wrapper->getChildByName("PresetBlend");
    const auto blendState = blendXml != nullptr ? juce::ValueTree::fromXml(*blendXml) : juce::ValueTree{};
    loadLayer(readHostLook());
    restoreBlendBank(blendState);
    // Newer projects store the edited look in the entered snapshot; older
    // ones kept it in the host parameters (loaded above).
    if (blendState.getProperty("layer", false))
    {
        const auto bank = getBlendBank();
        loadLayer(bank->slots[(size_t)bank->activeSlot].look);
    }
    restoreContentHistory(wrapper->getChildByName("ContentHistory"));
}

juce::AudioProcessorValueTreeState::ParameterLayout LyricVSTAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // Visual Parameters
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"glow", 1}, "Glow", 0.0f, 3.0f, startupDefaultValue("glow", 0.5f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"bloom", 1}, "Bloom", 0.0f, 1.0f, startupDefaultValue("bloom", 0.3f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"scanlines", 1}, "Scanline Amount", 0.0f, 1.0f, startupDefaultValue("scanlines", 0.2f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"warp", 1}, "CRT Warp", 0.0f, 1.0f, startupDefaultValue("warp", 0.1f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"noise", 1}, "Noise", 0.0f, 1.0f, startupDefaultValue("noise", 0.05f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"chromatic", 1}, "Chromatic Aberation", 0.0f, 1.0f, startupDefaultValue("chromatic", 0.1f)));
    
    // Background
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"bg_brightness", 1}, "Background Brightness", 0.0f, 1.0f, startupDefaultValue("bg_brightness", 0.1f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"bg_rotation", 1}, "Background Rotation", 0.0f, 360.0f, startupDefaultValue("bg_rotation", 0.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"bg_scale", 1}, "Background Scale", 0.1f, 2.0f, startupDefaultValue("bg_scale", 1.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"bg_blur", 1}, "Background Blur", 0.0f, 1.0f, startupDefaultValue("bg_blur", 0.0f)));
    
    // Typography
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"text_size", 1}, "Text Size", 30.0f, 400.0f, startupDefaultValue("text_size", 60.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"text_brightness", 1}, "Text Brightness", 0.0f, 2.0f, startupDefaultValue("text_brightness", 0.8f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"tracking", 1}, "Letter Spacing", -10.0f, 50.0f, startupDefaultValue("tracking", 0.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"opacity", 1}, "Opacity", 0.0f, 1.0f, startupDefaultValue("opacity", 1.0f)));
    
    // Movement/Vibration
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"shake", 1}, "Shake", 0.0f, 1.0f, startupDefaultValue("shake", 0.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"camera_zoom", 1}, "Camera Zoom", 0.5f, 2.0f, startupDefaultValue("camera_zoom", 1.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"camera_rotation", 1}, "Camera Rotation", -180.0f, 180.0f, startupDefaultValue("camera_rotation", 0.0f)));
    
    // Audio Reactivity
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"sensitivity", 1}, "Audio Sensitivity", 0.0f, 2.0f, startupDefaultValue("sensitivity", 1.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"spectrum_influence", 1}, "Spectrum Influence", 0.0f, 1.0f, startupDefaultValue("spectrum_influence", 0.5f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"bass_sens", 1}, "Bass Sensitivity", 0.0f, 2.0f, startupDefaultValue("bass_sens", 1.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"mid_sens", 1}, "Mid Sensitivity", 0.0f, 2.0f, startupDefaultValue("mid_sens", 1.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"treble_sens", 1}, "Treble Sensitivity", 0.0f, 2.0f, startupDefaultValue("treble_sens", 1.0f)));
    
    // Color
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"color_tint", 1}, "Color Tint", 0.0f, 1.0f, startupDefaultValue("color_tint", 0.0f)));

    // CRT Static background
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"crt_static", 1}, "CRT Static", 0.0f, 1.0f, startupDefaultValue("crt_static", 0.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"static_brightness", 1}, "Static Brightness", 0.0f, 1.0f, startupDefaultValue("static_brightness", 0.3f)));

    // 0-5 are built-in fonts; 6 is the persisted custom-font slot.
    // Keep the published range so saved host automation retains its normalized values.
    params.push_back(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{"font_choice", 1}, "Font", 0, 7, 0));

    // Text Color
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"text_hue", 1}, "Text Hue", 0.0f, 360.0f, startupDefaultValue("text_hue", 0.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"text_saturation", 1}, "Text Saturation", 0.0f, 1.0f, startupDefaultValue("text_saturation", 0.0f)));

    // Settings
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"render_scale", 1}, "Preview Quality", 0.2f, 1.0f, startupDefaultValue("render_scale", 0.5f)));

    // Text Shadow
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"shadow_offset_x", 1}, "Shadow Offset X", -20.0f, 20.0f, startupDefaultValue("shadow_offset_x", 2.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"shadow_offset_y", 1}, "Shadow Offset Y", -20.0f, 20.0f, startupDefaultValue("shadow_offset_y", 2.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"shadow_blur", 1}, "Shadow Blur", 0.0f, 20.0f, startupDefaultValue("shadow_blur", 4.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"shadow_brightness", 1}, "Shadow Brightness", 0.0f, 1.0f, startupDefaultValue("shadow_brightness", 0.3f)));

    // Film Grain
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"film_grain", 1}, "Film Grain", 0.0f, 1.0f, startupDefaultValue("film_grain", 0.0f)));

    // Light Leak
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"light_leak", 1}, "Light Leak", 0.0f, 1.0f, startupDefaultValue("light_leak", 0.0f)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"light_leak_hue", 1}, "Light Leak Hue", 0.0f, 360.0f, startupDefaultValue("light_leak_hue", 30.0f)));

    // Line Spacing
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"line_spacing", 1}, "Line Spacing", 0.5f, 3.0f, startupDefaultValue("line_spacing", 1.2f)));

    // Append new effects so all retained parameter IDs and indices stay stable.
    const auto appendCreativeParameter = [&params](const CreativeEffectDefinition& effect)
    {
        const juce::String group = effect.page == CreativeEffectPage::grade ? "Grade "
                                 : effect.page == CreativeEffectPage::prism ? "Prism "
                                 : effect.page == CreativeEffectPage::ink ? "Watercolor "
                                 : effect.page == CreativeEffectPage::palette
                                     ? (juce::String(effect.id).startsWith("foreground") ? "Foreground " : "Background ")
                                 : effect.page == CreativeEffectPage::cutPaper ? "Paper "
                                 : effect.page == CreativeEffectPage::combine ? "Mix "
                                 : effect.page == CreativeEffectPage::repetition ? "Repetition "
                                 : effect.page == CreativeEffectPage::melisma ? "Melisma "
                                 : effect.page == CreativeEffectPage::beat ? "Beat "
                                 : effect.page == CreativeEffectPage::decode ? "Decode "
                                 : effect.page == CreativeEffectPage::ransom ? "Ransom "
                                 : effect.page == CreativeEffectPage::living ? "Living "
                                 : effect.page == CreativeEffectPage::audioViz ? "Visualizer " : "Atmosphere ";
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { effect.id, 1 }, group + effect.name,
            juce::NormalisableRange<float> { effect.minimum, effect.maximum,
                                             isSteppedUnit(effect.unit) ? 1.0f : 0.0f },
            startupDefaultValue(effect.id, effect.defaultValue)));
    };
    for (size_t i = 0; i < originalCreativeEffectCount; ++i)
        appendCreativeParameter(creativeEffectDefinitions[i]);

    // Appended, never inserted among existing automation IDs. Discrete values
    // select persisted content snapshots for host undo/redo, not live typing.
    params.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID { "content_revision", 1 }, "Content edit", 0, maximumContentRevision, 0));
    params.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID { "script_revision", 1 }, "Script edit", 0, maximumContentRevision, 0));
    for (size_t i = originalCreativeEffectCount; i < preBlendCreativeEffectCount; ++i)
        appendCreativeParameter(creativeEffectDefinitions[i]);
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "preset_blend", 1 }, "Blend",
        juce::NormalisableRange<float> { 0.0f, 1.0f }, 0.0f));
    for (size_t i = preBlendCreativeEffectCount; i < creativeEffectDefinitions.size(); ++i)
        appendCreativeParameter(creativeEffectDefinitions[i]);
    return { params.begin(), params.end() };
}

bool LyricVSTAudioProcessor::armDawExport(const VideoExporter::ExportSettings& settings,
                                         const CrtParams& crtParams)
{
    return exporter.armExport(settings, lyricManager, crtParams, getSampleRate());
}

CrtParams LyricVSTAudioProcessor::getCurrentCrtParams() const
{
    auto result = getRawCrtParams();
    result.blendBank = getBlendBank();
    result.blendPosition = rawBlend->load();
    return result;
}

CrtParams LyricVSTAudioProcessor::getRawCrtParams() const
{
    CrtParams result;
    for (const auto& [member, value] : layerFields)
        result.*member = value->load();
    result.fontChoice = (int)std::lround(layerFontChoice.load());
    for (const auto& [member, value] : layerEffects)
        result.effects.*member = value->load();
    result.customFont = getCustomFont();
    return result;
}

CrtParams LyricVSTAudioProcessor::readHostLook() const
{
    CrtParams result;
    for (const auto& [member, value] : rawFields)
        result.*member = value->load();
    result.fontChoice = (int)std::lround(rawFontChoice->load());
    for (const auto& [member, value] : rawEffects)
        result.effects.*member = value->load();
    result.customFont = getCustomFont();
    return result;
}

// Static instantiation for JUCE
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LyricVSTAudioProcessor();
}
