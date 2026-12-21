#include "SafeFiles.h"
#include "SharedAssets.h"
#include "PluginProcessor.h"
#include "LyricFrameSource.h"
#include "LyricText.h"
#include "FontLibrary.h"
#include "PluginEditor.h"
#include "StartupDefaults.h"
#include "LookControls.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <iterator>

namespace
{
float numberOr(float value, float fallback = 0.0f) { return std::isfinite(value) ? value : fallback; }

juce::ValueTree restoreParameterTree(const juce::XmlElement& xml, juce::AudioProcessorValueTreeState& parameters)
{
    auto state = juce::ValueTree::fromXml(xml);
    // A value that is not a number (a damaged or hand-made project: "nan",
    // "inf") is the parameter's default. JUCE would set the parameter to it:
    // the host was shown NaN, the next save wrote it back, and Blend and the
    // content revisions were rounded from it.
    for (auto child : state)
        if (child.hasType("PARAM") && child.hasProperty("value") && !std::isfinite((double)child.getProperty("value")))
            if (auto* parameter = parameters.getParameter(child.getProperty("id").toString()))
                child.setProperty("value", parameter->convertFrom0to1(parameter->getDefaultValue()), nullptr);
    // JUCE retains the current value when a parameter is absent from a saved
    // tree. A project must not inherit a look loaded previously.
    for (const auto& control : lookControls)
        if (!state.getChildWithProperty("id", control.id).isValid())
        {
            juce::ValueTree parameter("PARAM");
            parameter.setProperty("id", control.id, nullptr);
            parameter.setProperty("value", control.defaultValue, nullptr);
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
    for (const auto& control : lookControls)
    {
        rawControls.push_back({ &control, parameters.getRawParameterValue(control.id) });
        layerControls.push_back({ &control, std::make_unique<std::atomic<float>>(0.0f) });
        layerById[control.id] = layerControls.back().value.get();
    }
    rawFontChoice = parameters.getRawParameterValue("font_choice");
    rawBlend = parameters.getRawParameterValue("preset_blend");
    layerById["font_choice"] = &layerFontChoice;
    defaultLook = readHostLook();
    loadLayer(defaultLook);
    for (const auto& [id, value] : layerById)
    {
        parameters.addParameterListener(id, this);
        if (auto* parameter = parameters.getParameter(id))
        {
            lookParameterIds[parameter->getParameterIndex()] = id;
            parameter->addListener(this); // (Gestures: see routeLookChange.)
        }
    }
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
    {
        parameters.removeParameterListener(id, this);
        if (auto* parameter = parameters.getParameter(id)) parameter->removeListener(this);
    }
    lyricManager.onBeforeEdit = lyricManager.onEditEnd = nullptr;
    lyricManager.onEditBegin = nullptr;
}

LyricVSTAudioProcessor::ContentSnapshot LyricVSTAudioProcessor::captureContent(bool withLayer) const
{
    return { lyricManager.state, withLayer ? blendBankWithLayer() : blendBankState,
             parameters.state.getProperty("custom_font_path"), {} };
}

namespace
{
constexpr int maxChangedRows = 16;
}

void LyricVSTAudioProcessor::ContentSnapshot::compactAgainst(const juce::ValueTree& checkpoint)
{
    // Keep small scripts, insertions, large edits and unfamiliar root
    // metadata intact. A new full tree becomes the next checkpoint.
    const int size = lyrics.getNumChildren();
    if (size < 32 || size != checkpoint.getNumChildren() || lyrics == checkpoint
        || lyrics.getNumProperties() != 0 || checkpoint.getNumProperties() != 0) return;
    juce::ValueTree rows("LyricRows");
    for (int i = 0; i < size; ++i)
    {
        const auto row = lyrics.getChild(i);
        if (row.isEquivalentTo(checkpoint.getChild(i))) continue;
        if (rows.getNumChildren() >= maxChangedRows || row.getNumChildren() != 0) return;
        juce::ValueTree replacement("Replace");
        replacement.setProperty("at", i, nullptr);
        replacement.appendChild(row.createCopy(), nullptr);
        rows.appendChild(replacement, nullptr);
    }
    lyrics = checkpoint;
    if (rows.getNumChildren() != 0) changedRows = rows;
}

bool LyricVSTAudioProcessor::ContentSnapshot::validRows() const
{
    if (!changedRows.hasType("LyricRows") || changedRows.getNumChildren() < 1
        || changedRows.getNumChildren() > maxChangedRows) return false;
    int previous = -1;
    for (const auto& change : changedRows)
    {
        const int at = change.getProperty("at", -1);
        if (!change.hasType("Replace") || change.getNumChildren() != 1 || change.getChild(0).getNumChildren() != 0
            || at <= previous || at >= lyrics.getNumChildren() || change["at"].toString() != juce::String(at)) return false;
        previous = at;
    }
    return true;
}

juce::ValueTree LyricVSTAudioProcessor::ContentSnapshot::restoredLyrics() const
{
    if (!changedRows.isValid()) return lyrics;
    auto restored = lyrics.createCopy();
    for (const auto& change : changedRows)
    {
        const int at = change["at"];
        restored.removeChild(at, nullptr);
        restored.addChild(change.getChild(0).createCopy(), at, nullptr);
    }
    return restored;
}

juce::ValueTree LyricVSTAudioProcessor::blendBankWithLayer() const
{
    // The entered snapshot's live look is the layer, not the published bank
    // (it is written into the bank only when another snapshot is entered).
    const auto bank = getBlendBank();
    if (bank == nullptr || bank->slots.empty()) return blendBankState;
    const auto active = (size_t)juce::jlimit(0, (int)bank->slots.size() - 1, bank->activeSlot);
    auto live = getRawLook();
    live.customFont.reset();
    const auto sameLook = [this](const LookParams& a, const LookParams& b)
    {
        if (a.fontChoice != b.fontChoice) return false;
        for (const auto& layer : layerControls)
            if (layer.control->get(a) != layer.control->get(b)) return false;
        return true;
    };
    // Shared trees: history keeps one copy of each (getStateInformation's pool).
    if (sameLook(live, bank->slots[active].look)) return blendBankState;
    if (flushedFrom == blendBankState && sameLook(live, flushedLook)) return flushedState;
    auto flushed = *bank;
    flushed.slots[active].look = live;
    flushedFrom = blendBankState;
    flushedLook = live;
    flushedState = PresetBlend::toState(flushed);
    return flushedState;
}

void LyricVSTAudioProcessor::keepLeftRevision()
{
    // The revision being left keeps the content as it is now: the snapshots'
    // looks (the entered one's from the layer) and script, edited since it
    // was made by look edits that are no content revision of their own. Undo
    // and redo then come back to exactly this, not to how it was when the
    // revision began (which lost those edits).
    const juce::ScopedLock lock(contentLock);
    auto snapshot = captureContent();
    const auto here = contentHistory.lower_bound(currentContentRevision);
    if (here != contentHistory.begin())
        snapshot.compactAgainst(std::prev(here)->second.lyrics);
    contentHistory[currentContentRevision] = std::move(snapshot);
}

int LyricVSTAudioProcessor::readContentRevision() const
{
    return juce::roundToInt(juce::jmax(parameters.getRawParameterValue("content_revision")->load(),
                                      parameters.getRawParameterValue("script_revision")->load()));
}

void LyricVSTAudioProcessor::beginContentEdit(bool scriptEdit)
{
    initialContent.store(false);
    keepLeftRevision(); // (Before the edit: the content is still as it was.)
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
        // (The published bank as it is: the layer may still hold the look of
        // a snapshot the edit removed, loaded afterwards. The revision is
        // written again with the layer when it is left: keepLeftRevision.)
        contentHistory.emplace(currentContentRevision, captureContent(false));
        // The last few hundred edits can be undone; older ones go, so a
        // session's saved state stops growing (each revision is saved with it).
        while (contentHistory.size() > maximumKeptRevisions && contentHistory.begin()->first != currentContentRevision)
            contentHistory.erase(contentHistory.begin());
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
        // A real parameter change edits the entered snapshot; an undo or redo
        // of one made in another goes back to that one (routeLookChange: on
        // the message thread, where undo comes; automation, on the audio
        // thread, and a state being restored edit the entered snapshot).
        const auto* messages = juce::MessageManager::getInstanceWithoutCreating();
        if (messages == nullptr || !messages->isThisTheMessageThread() || publishingContent.load())
            layer->second->store(value);
        else
            routeLookChange(id, value, *layer->second);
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

void LyricVSTAudioProcessor::remember(const juce::String& id, LookPoint point)
{
    auto& points = lookHistory[id];
    points.push_back(point);
    if (points.size() > 64) points.erase(points.begin());
}

void LyricVSTAudioProcessor::parameterGestureChanged(int parameterIndex, bool gestureIsStarting)
{
    const auto found = lookParameterIds.find(parameterIndex);
    if (found == lookParameterIds.end()) return;
    const auto* messages = juce::MessageManager::getInstanceWithoutCreating();
    if (messages == nullptr || !messages->isThisTheMessageThread()) return;
    auto& open = openGestures[found->second];
    if (!gestureIsStarting)
    {
        open = juce::jmax(0, open - 1);
        return;
    }
    ++open;
    if (replayingUndo.load()) return;
    // An edit begins in the entered snapshot: the host's value now is what
    // its undo will set again, and the snapshot's own value now is what that
    // undo means (another snapshot's value may still be the host's).
    if (auto* parameter = parameters.getParameter(found->second))
        remember(found->second, { parameter->convertFrom0to1(parameter->getValue()), getBlendBank()->activeSlot,
                                  getLayerValue(found->second) });
}

void LyricVSTAudioProcessor::routeLookChange(const juce::String& id, float value, std::atomic<float>& layer)
{
    const auto bank = getBlendBank();
    const int active = bank->activeSlot;
    const bool fromHere = openGestures[id] > 0 && !replayingUndo.load();
    if (!fromHere)
    {
        // An undo, a redo, or the host's own control: a value the host held
        // before is the look it stood for, in the snapshot it was made in.
        auto& points = lookHistory[id];
        for (auto point = points.rbegin(); point != points.rend(); ++point)
        {
            if (point->host != value) continue;
            const LookPoint now = *point;
            if (now.slot != active && now.slot >= 0 && now.slot < (int)bank->slots.size())
            {
                remember(id, now);
                auto edited = *bank;
                auto& look = edited.slots[(size_t)now.slot].look;
                if (id == "font_choice") look.fontChoice = FontLibrary::clampChoice((int)std::lround(now.look));
                else if (const auto* control = findControl(id)) control->ref(look) = now.look;
                setBlendBank(std::move(edited), false); // (Not a content edit: the host's undo is the step.)
                return;
            }
            layer.store(now.look);
            remember(id, { value, active, now.look });
            return;
        }
    }
    layer.store(value);
    remember(id, { value, active, value });
}

void LyricVSTAudioProcessor::applyPendingContentEdit()
{
    if (publishingContent.load()) return;
    const int revision = requestedContentRevision.exchange(-1);
    if (revision < 0) return;
    const juce::ScopedLock lock(contentLock);
    const auto entry = contentHistory.find(revision);
    if (entry == contentHistory.end() || revision == currentContentRevision) return;
    const auto target = entry->second;
    keepLeftRevision();
    currentContentRevision = revision;
    lyricManager.state = target.restoredLyrics();
    lyricManager.syncFromState();
    parameters.state.setProperty("custom_font_path", target.customFontPath, nullptr);
    refreshCustomFont();
    // Snapshot node transitions and the entered snapshot are not part of the
    // undo history: keep the current ones over the restored snapshot list.
    const auto current = getBlendBank();
    restoreBlendBank(target.blend);
    auto restored = *getBlendBank();
    for (size_t i = 0; i < juce::jmin(restored.slots.size(), current->slots.size()); ++i)
    {
        restored.slots[i].transition = current->slots[i].transition;
        restored.slots[i].transitionAmount = current->slots[i].transitionAmount;
    }
    // When the undo adds or removes snapshots, the one entered at that point
    // in the history is entered again (the same index would be another one).
    const int entered = restored.slots.size() == current->slots.size() ? current->activeSlot : restored.activeSlot;
    restored.activeSlot = juce::jlimit(0, (int)restored.slots.size() - 1, entered);
    const auto look = restored.slots[(size_t)restored.activeSlot].look;
    publishBlendBank(std::move(restored));
    // The layer is the entered snapshot's look. Left as it was, it still held
    // the look of the snapshot entered before the undo, and the next save,
    // snapshot click or Blend move wrote that look over the restored one.
    loadLayer(look);
}

void LyricVSTAudioProcessor::publishBlendBank(PresetBlendBank bank)
{
    if (blendBank != nullptr) initialContent.store(false);
    // Snapshots added or removed: the snapshots the look history names have
    // moved, so it is forgotten (an undo then edits the entered snapshot).
    if (blendBank == nullptr || blendBank->slots.size() != bank.slots.size()) lookHistory.clear();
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
            slot.look = getRawLook();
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

void LyricVSTAudioProcessor::loadLayer(const LookParams& look)
{
    for (auto& layer : layerControls)
        layer.value->store(layer.control->get(look));
    layerFontChoice.store((float)look.fontChoice);
    ++layerVersion;
}

float LyricVSTAudioProcessor::getLayerValue(const juce::String& parameterID) const
{
    const auto found = layerById.find(parameterID);
    return found != layerById.end() ? found->second->load() : std::numeric_limits<float>::quiet_NaN();
}

void LyricVSTAudioProcessor::setLayerValue(const juce::String& parameterID, float value)
{
    const auto found = layerById.find(parameterID);
    if (found == layerById.end() || !std::isfinite(value)) return;
    // Stored exactly as the parameter would hold it (range and step).
    if (auto* parameter = parameters.getParameter(parameterID))
        value = parameter->convertFrom0to1(parameter->convertTo0to1(value));
    found->second->store(value);
}

void LyricVSTAudioProcessor::enterBlendSlot(int index)
{
    applyPendingContentEdit();
    auto bank = *getBlendBank();
    if (index < 0 || index >= (int)bank.slots.size() || index == bank.activeSlot) return;
    auto& previous = bank.slots[(size_t)bank.activeSlot];
    previous.look = getRawLook();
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

void LyricVSTAudioProcessor::removeSnapshot(int index) { removeSnapshots({ index }); }

void LyricVSTAudioProcessor::removeSnapshots(std::vector<int> indices)
{
    applyPendingContentEdit();
    auto bank = *getBlendBank();
    std::sort(indices.begin(), indices.end());
    indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
    indices.erase(std::remove_if(indices.begin(), indices.end(),
                                 [&](int i) { return i < 0 || i >= (int)bank.slots.size(); }), indices.end());
    // At least one snapshot always stays.
    if (indices.empty() || indices.size() >= bank.slots.size()) return;
    const bool entered = std::find(indices.begin(), indices.end(), bank.activeSlot) != indices.end();
    const int before = (int)std::count_if(indices.begin(), indices.end(), [&](int i) { return i < bank.activeSlot; });
    for (auto i = indices.rbegin(); i != indices.rend(); ++i)
        bank.slots.erase(bank.slots.begin() + *i);
    bank.activeSlot -= before;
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

void LyricVSTAudioProcessor::applySnapshotBank(PresetBlendBank bank, float blend)
{
    applyPendingContentEdit();
    if (bank.slots.empty()) return;
    bank.activeSlot = juce::jlimit(0, (int)bank.slots.size() - 1, bank.activeSlot);
    const auto look = bank.slots[(size_t)bank.activeSlot].look;
    setBlendBank(std::move(bank));
    loadLayer(look);
    if (auto* parameter = parameters.getParameter("preset_blend"))
    {
        // A project from someone else can say anything ("nan": clamping
        // keeps a NaN, which then reached the host).
        const float value = std::isfinite(blend) ? juce::jlimit(0.0f, 1.0f, blend) : 0.0f;
        if (parameter->getValue() != value)
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(value);
            parameter->endChangeGesture();
        }
    }
    // The imported entered snapshot stays entered until Blend moves.
    blendAtEnter = rawBlend->load();
}

float LyricVSTAudioProcessor::getEffectiveBlendAt(double time) const
{
    const auto current = getArrangement();
    if (current->followBlendLane && !current->blendLane.empty())
        return juce::jlimit(0.0f, 1.0f, blendLaneValueAt(current->blendLane, time));
    return numberOr(rawBlend->load());
}

float LyricVSTAudioProcessor::getEffectiveBlend() const
{
    return getEffectiveBlendAt(transportSeconds.load());
}

void LyricVSTAudioProcessor::refreshArrangement()
{
    const int version = lyricManager.stateVersion.load();
    if (version == arrangementVersion) return;
    arrangementVersion = version;
    auto next = std::make_shared<Arrangement>();
    next->drops = lyricManager.getDrops();
    next->blendLane = lyricManager.getBlendLane();
    next->followBlendLane = lyricManager.isFollowingBlendLane();
    const juce::SpinLock::ScopedLockType lock(snapshotLock);
    arrangement = std::move(next);
}

int LyricVSTAudioProcessor::getHomeSnapshot() const
{
    const auto count = (int)getBlendBank()->slots.size();
    const float blend = getEffectiveBlend();
    return juce::jlimit(0, count - 1, juce::roundToInt(blend * (float)(count - 1)));
}

void LyricVSTAudioProcessor::followBlendHome()
{
    const float blend = getEffectiveBlend();
    if (blend == blendAtEnter) return;
    blendAtEnter = blend;
    const int home = getHomeSnapshot();
    if (getBlendBank()->activeSlot != home) enterBlendSlot(home);
}

LookParams LyricVSTAudioProcessor::getPreviewLook() const
{
    // While a snapshot other than home is entered, the preview shows it alone
    // so its edits are visible. Export and automation use the full bank.
    // Only until Blend moves: then the home changes at once but the entered
    // snapshot follows on the next timer tick, and showing it alone in
    // between flashed the other snapshot's look (light for dark) mid-blend.
    if (getBlendBank()->activeSlot != getHomeSnapshot() && getEffectiveBlend() == blendAtEnter) return getRawLook();
    return getCurrentLook();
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
    if (parameters.state.getProperty("custom_font_path").toString() == path)
    {
        if (SafeFiles::isNetworkPath(path)) refreshCustomFont(true);
        return;
    }
    beginContentEdit();
    parameters.state.setProperty("custom_font_path", path, nullptr);
    endContentEdit();
    refreshCustomFont(true);
}

juce::String LyricVSTAudioProcessor::setLutPath(const juce::String& path)
{
    std::shared_ptr<const ColourLut> loaded;
    juce::String error;
    if (path.isNotEmpty())
    {
        loaded = ColourLut::load(juce::File(path), error);
        if (loaded == nullptr) return error;
    }
    const bool changed = parameters.state.getProperty("lut_path").toString() != path;
    parameters.state.setProperty("lut_path", path, nullptr);
    loadedLutPath = path;
    {
        const juce::SpinLock::ScopedLockType lock(snapshotLock);
        lut = std::move(loaded);
    }
    if (changed) projectSettingChanged();
    return {};
}

void LyricVSTAudioProcessor::refreshLut()
{
    const auto path = parameters.state.getProperty("lut_path").toString();
    if (path == loadedLutPath) return;
    loadedLutPath = path;
    juce::String error;
    auto loaded = SafeFiles::localAsset(path) ? ColourLut::load(juce::File(path), error) : nullptr;
    const juce::SpinLock::ScopedLockType lock(snapshotLock);
    lut = std::move(loaded);
}

void LyricVSTAudioProcessor::refreshCustomFont(bool userSelected)
{
    const auto path = parameters.state.getProperty("custom_font_path").toString();
    if (!userSelected && path == loadedCustomFontPath) return;
    loadedCustomFontPath = path;
    const auto file = (userSelected || SafeFiles::localAsset(path)) && path.isNotEmpty() ? juce::File(path) : juce::File();
    auto loaded = file.existsAsFile() ? LyricText::loadCustomFont(file) : nullptr;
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
                if (entry.hasProperty("checkpoint_ref"))
                {
                    snapshot.changedRows = snapshot.lyrics;
                    snapshot.lyrics = pooled(entry, "checkpoint_ref");
                    if (!snapshot.validRows()) continue;
                }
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
    refreshLut();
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
    // Visualizer analysis only while a snapshot shows one (see timerCallback).
    if (buffer.getNumChannels() > 0 && visualsShown.load(std::memory_order_relaxed))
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
            if (std::isfinite(timelineStart)) transportSeconds.store(timelineStart);
            // The project's grid, kept still against the jitter of each
            // block's position (a tenth of a millisecond).
            if (const auto grid = BeatGrid::fromHost(*position); grid.isValid())
            {
                hostBpm.store(grid.bpm);
                hostBeatsPerBar.store(grid.beatsPerBar);
                hostBeatUnit.store(grid.beatUnit);
                const double bar = grid.barLength(), was = hostBeatOffset.load();
                double moved = std::abs(grid.offset - was);
                if (bar > 0.0) moved = juce::jmin(moved, bar - moved); // Wrapping round a bar.
                if (moved > 1.0e-4) hostBeatOffset.store(grid.offset);
            }
            else
                hostBpm.store(0.0);
        }

    // Hosts mark their accelerated bounce path as non-realtime. Once armed,
    // each of those blocks is streamed to the video worker. The bounded queue
    // may slow the host's bounce, which keeps video and audio frame-accurate.
    if (exporter.isActive())
    {
        const bool offline = isNonRealtime();
        const auto renderParams = offline ? getCurrentLook() : LookParams{};
        exporter.processAudioBlock(buffer, timelineStart, offline,
                                   analyzer.getBassLevel(), analyzer.getMidLevel(),
                                   analyzer.getTrebleLevel(), renderParams, ppqStart, bpm, getSampleRate());
    }
}

BeatGrid LyricVSTAudioProcessor::getBeatGrid() const
{
    BeatGrid grid;
    if (appHost != nullptr)
    {
        if (appHost->getTempo() > 0.0)
        {
            grid.bpm = appHost->getTempo();
            grid.offset = appHost->getBeatOffset();
        }
        return grid;
    }
    grid.bpm = hostBpm.load();
    grid.offset = hostBeatOffset.load();
    grid.beatsPerBar = hostBeatsPerBar.load();
    grid.beatUnit = hostBeatUnit.load();
    return grid.isValid() ? grid : BeatGrid {};
}

juce::AudioProcessorEditor* LyricVSTAudioProcessor::createEditor()
{
    applyPendingContentEdit();
    return new LyricVSTAudioProcessorEditor(*this);
}

void LyricVSTAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    captureState()(destData);
}

LyricVSTAudioProcessor::StateEncoder LyricVSTAudioProcessor::captureState(bool sharing)
{
    // Some hosts save from a thread of their own. An undo still to be applied
    // changes the script and the snapshots the editor is showing, so it is
    // applied on the message thread only (the timer does, within a tick).
    if (const auto* messages = juce::MessageManager::getInstanceWithoutCreating();
        messages == nullptr || messages->isThisTheMessageThread())
        applyPendingContentEdit();
    const juce::ScopedLock lock(contentLock);
    // State the host gave from a thread of its own, still waiting for the
    // message thread: that is the state to save.
    if (deferredState.getSize() > 0)
    {
        // A pending host restore can still contain private history.
        if (sharing) return [](juce::MemoryBlock& destData) { destData.reset(); };
        return [state = deferredState](juce::MemoryBlock& destData) { destData = state; };
    }

    auto apvtsTree = parameters.copyState();
    if (sharing)
    {
        // Legacy imports may carry a second script inside the parameter
        // tree. Only the live script below belongs in this copy.
        for (int i = apvtsTree.getNumChildren(); --i >= 0;)
        {
            auto child = apvtsTree.getChild(i);
            if (!child.hasType("PARAM")) apvtsTree.removeChild(i, nullptr);
            else if (child["id"] == "content_revision" || child["id"] == "script_revision") child.setProperty("value", 0, nullptr);
        }
        for (const auto* key : { "custom_font_path", "lut_path" })
        {
            const auto name = SharedAssets::filename(apvtsTree[key].toString());
            apvtsTree.removeProperty(key, nullptr);
            const juce::Identifier field(juce::String(key) + "_relative");
            apvtsTree.removeProperty(field, nullptr);
            if (name.isNotEmpty()) apvtsTree.setProperty(field, name, nullptr);
        }
    }
    // Save the entered snapshot's live layer into an independent bank.
    auto bank = *getBlendBank();
    auto& entered = bank.slots[(size_t)bank.activeSlot].look;
    entered = getRawLook();
    entered.customFont.reset();
    auto bankState = PresetBlend::toState(bank);
    bankState.setProperty("layer", true, nullptr);

    // Only immutable trees are shared with the encoder. In particular the
    // live APVTS was copied above, and no processor pointer escapes.
    return [apvtsTree, lyrics = lyricManager.state, bankState, sharing,
            revisions = sharing ? decltype(contentHistory){} : contentHistory](juce::MemoryBlock& destData)
    {
        auto wrapper = std::make_unique<juce::XmlElement>("LyricVSTWrapper");
        wrapper->addChildElement(apvtsTree.createXml().release());
        wrapper->addChildElement(lyrics.createXml().release());
        wrapper->addChildElement(bankState.createXml().release());
        if (sharing)
        {
            copyXmlToBinary(*wrapper, destData);
            return;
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
        for (const auto& [revision, snapshot] : revisions)
        {
            auto* entry = history->createNewChildElement("Content");
            entry->setAttribute("custom_font_path", snapshot.customFontPath.toString());
            entry->setAttribute("revision", revision);
            // Older readers skip an unfamiliar row set instead of applying its
            // checkpoint as if it were the requested edit. Live lyrics stay full.
            if (snapshot.changedRows.isValid())
            {
                entry->setAttribute("checkpoint_ref", poolId(snapshot.lyrics));
                entry->setAttribute("lyrics_ref", poolId(snapshot.changedRows));
            }
            else entry->setAttribute("lyrics_ref", poolId(snapshot.lyrics));
            if (snapshot.blend.isValid())
                entry->setAttribute("blend_ref", poolId(snapshot.blend));
        }

        copyXmlToBinary(*wrapper, destData);
    };
}

void LyricVSTAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (!SafeFiles::validHostStateSize(data, sizeInBytes)) return;
    // A host restore may still be queued when the first-launch timer fires.
    initialContent.store(false);
    // The script, the snapshots and the parameters' tree belong to the message
    // thread (the editor reads and edits them with no lock). Some hosts (AU
    // hosts, autosave and session-restore threads) call this from another
    // thread: the state is then kept and restored on the message thread.
    if (const auto* messages = juce::MessageManager::getInstanceWithoutCreating();
        messages != nullptr && !messages->isThisTheMessageThread())
    {
        {
            const juce::ScopedLock lock(contentLock);
            deferredState.replaceAll(data, (size_t)sizeInBytes);
        }
        juce::MessageManager::callAsync([alive = std::weak_ptr<int>(aliveToken), this]
        {
            if (alive.expired()) return;
            juce::MemoryBlock state;
            {
                const juce::ScopedLock lock(contentLock);
                state.swapWith(deferredState);
            }
            if (state.getSize() > 0) setStateInformation(state.getData(), (int)state.getSize());
        });
        return;
    }
    const juce::ScopedLock lock(contentLock);
    deferredState.reset(); // Newer state replaces any still waiting.
    struct RestoreScope
    {
        std::atomic<bool>& flag;
        explicit RestoreScope(std::atomic<bool>& value) : flag(value) { flag.store(true); }
        ~RestoreScope() { flag.store(false); }
    } restoreScope(publishingContent);
    if (SafeFiles::stateHasDocumentType(data, (size_t)sizeInBytes)) return;
    std::unique_ptr<juce::XmlElement> wrapper(getXmlFromBinary(data, sizeInBytes));
    if (wrapper == nullptr || !wrapper->hasTagName("LyricVSTWrapper"))
    {
        // Legacy format: try old approach where APVTS state was the root
        if (wrapper != nullptr && wrapper->hasTagName(parameters.state.getType()))
        {
            parameters.replaceState(restoreParameterTree(*wrapper, parameters));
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
        parameters.replaceState(restoreParameterTree(*apvtsXml, parameters));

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
    refreshArrangement();
}

juce::AudioProcessorValueTreeState::ParameterLayout LyricVSTAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;
    // Blend first: it is the one control most projects automate.
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "preset_blend", 1 }, "Blend", juce::NormalisableRange<float> { 0.0f, 1.0f }, 0.0f));

    // Every look control, in the look stack's order. Host names carry the
    // page for effect controls ("Watercolor Edge bleed", "Beat 2 Depth").
    for (const auto& control : lookControls)
    {
        if (juce::String(control.id) == "text_size")
            // 0-5 the system typefaces, 6 the project's custom font, then the
            // bundled fonts (FontLibrary.h).
            params.push_back(std::make_unique<juce::AudioParameterInt>(juce::ParameterID { "font_choice", 1 }, "Typeface",
                                                                       0, FontLibrary::lastChoice, 0));
        const auto& page = pageInfo(control.page);
        juce::String name = control.name;
        const juce::String id = control.id;
        if (id.startsWith("beat") && id.length() > 5 && juce::CharacterFunctions::isDigit(id[4]))
            name = "Beat " + juce::String::charToString(id[4]) + " " + name;
        else if (page.bypassId != nullptr && !id.startsWith("byp_"))
            name = juce::String(page.name) + " " + name;
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            // (Controls added after release are a later version: hosts keep the others' automation.)
            juce::ParameterID { control.id, id == "blur" || id == "sharpen" ? 2 : 1 }, name,
            juce::NormalisableRange<float> { control.minimum, control.maximum, control.stepped() ? 1.0f : 0.0f },
            startupDefaultValue(control.id, control.defaultValue),
            // Font spam's list is ticked on its page (Fonts in the cycle), not automated.
            juce::AudioParameterFloatAttributes().withAutomatable(!id.startsWith("fsp_skip_"))));
    }

    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "render_scale", 1 }, "Preview Quality",
                                                                 0.2f, 1.0f, startupDefaultValue("render_scale", 0.5f)));
    // Discrete values select persisted content snapshots for host undo/redo.
    params.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID { "content_revision", 1 }, "Content edit", 0, maximumContentRevision, 0));
    params.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID { "script_revision", 1 }, "Script edit", 0, maximumContentRevision, 0));
    return { params.begin(), params.end() };
}

bool LyricVSTAudioProcessor::armDawExport(const VideoExporter::ExportSettings& settings,
                                         const LookParams& crtParams)
{
    return exporter.armExport(settings, std::make_unique<LyricFrameSource>(lyricManager, crtParams), getSampleRate());
}

LookParams LyricVSTAudioProcessor::getCurrentLook() const
{
    auto result = getRawLook();
    result.blendBank = getBlendBank();
    result.blendPosition = getEffectiveBlend();
    return result;
}

bool LyricVSTAudioProcessor::isPristineForDemo() const
{
    return initialContent.load() && lyricManager.stateVersion.load() == 0
        && lyricManager.getEvents().empty() && getRawLook() == defaultLook
        && (appHost == nullptr || (!appHost->hasAudio() && appHost->getTempo() == 0.0));
}

LookParams LyricVSTAudioProcessor::getRawLook() const
{
    LookParams result;
    for (const auto& layer : layerControls)
    {
        // (A host can set a parameter to NaN: the control's default then.)
        const float value = layer.value->load();
        layer.control->ref(result) = std::isfinite(value) ? value : layer.control->defaultValue;
    }
    result.fontChoice = FontLibrary::clampChoice((int)std::lround(numberOr(layerFontChoice.load()))); // (As a snapshot stores it.)
    result.customFont = getCustomFont();
    result.lut = getLut();
    return result;
}

LookParams LyricVSTAudioProcessor::readHostLook() const
{
    LookParams result;
    for (const auto& [control, value] : rawControls)
    {
        const float read = value->load();
        control->ref(result) = std::isfinite(read) ? read : control->defaultValue;
    }
    // Audio Playground has no typeface parameter (no text).
    result.fontChoice = rawFontChoice != nullptr ? FontLibrary::clampChoice((int)std::lround(numberOr(rawFontChoice->load()))) : 0;
    result.customFont = getCustomFont();
    result.lut = getLut();
    return result;
}

std::unique_ptr<LyricVSTAudioProcessor> LyricVSTAudioProcessor::createForApp()
{
    juce::PluginHostType::jucePlugInClientCurrentWrapperType = juce::AudioProcessor::wrapperType_Standalone;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    auto processor = std::make_unique<LyricVSTAudioProcessor>();
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    return processor;
}

// Static instantiation for JUCE
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LyricVSTAudioProcessor();
}
