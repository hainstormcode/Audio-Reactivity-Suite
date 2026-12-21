#include "SafeFiles.h"
#include "PluginProcessor.h"
#include "TimelineFrameSource.h"
#include "LookControls.h"
#include "FontLibrary.h"
#include <limits>
#include "LyricText.h"
#include "TimingEditor.h"
#include "TimingLooks.h"
#include <cmath>
#include <limits>
#include <set>

namespace
{
const std::map<juce::String, const LookControl*>& controlsById()
{
    static const auto map = []
    {
        std::map<juce::String, const LookControl*> controls;
        for (const auto& control : lookControls) controls[control.id] = &control;
        return controls;
    }();
    return map;
}

// A parameter set to a value (silently for the project: the caller holds
// loadingParameters), when it is not that already.
void setParameterValue(juce::AudioProcessorValueTreeState& parameters, const juce::String& id, float value)
{
    auto* parameter = parameters.getParameter(id);
    if (parameter == nullptr || !std::isfinite(value)) return;
    const auto& range = parameter->getNormalisableRange();
    value = juce::jlimit(range.start, range.end, value);
    if (std::abs(parameter->convertFrom0to1(parameter->getValue()) - value) <= 1.0e-6f) return;
    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}
}

const LookControl* LyricVSTAudioProcessor::controlFor(const juce::String& parameterId)
{
    const auto found = controlsById().find(parameterId);
    return found != controlsById().end() ? found->second : nullptr;
}

LyricVSTAudioProcessor::LyricVSTAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PARAMETERS", createParameterLayout())
{
    for (const auto& control : lookControls) parameters.addParameterListener(control.id, this);
    parameters.addParameterListener("font_choice", this);
    addListener(this);
    project.addChangeListener(this);
    lyrics.onEditEnd = [this] { if (!syncingLyrics) pushLyricsToProject(); };
    showLyricLayer({});
    loadEditingLook();
    // The project's change messages bring its edits here; this catches any
    // a closed editor's message loop let pass.
    startTimerHz(10);
}

LyricVSTAudioProcessor::~LyricVSTAudioProcessor()
{
    stopTimer();
    project.removeChangeListener(this);
    removeListener(this);
    for (const auto& control : lookControls) parameters.removeParameterListener(control.id, this);
    parameters.removeParameterListener("font_choice", this);
    if (exportCancelled != nullptr) exportCancelled->store(true); // (A frame waiting for tracking stops waiting.)
    exporter.cancelExport();
}

std::unique_ptr<LyricVSTAudioProcessor> LyricVSTAudioProcessor::createForApp()
{
    juce::PluginHostType::jucePlugInClientCurrentWrapperType = juce::AudioProcessor::wrapperType_Standalone;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    auto processor = std::make_unique<LyricVSTAudioProcessor>();
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    return processor;
}

juce::AudioProcessorValueTreeState::ParameterLayout LyricVSTAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;
    // 0-5 the system typefaces, 6 the project's custom font, then the bundled
    // fonts (FontLibrary.h).
    params.push_back(std::make_unique<juce::AudioParameterInt>(juce::ParameterID { "font_choice", 1 }, "Typeface", 0, FontLibrary::lastChoice, 0));
    for (const auto& control : lookControls)
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { control.id, 1 }, juce::String(control.name),
            juce::NormalisableRange<float> { control.minimum, control.maximum, control.stepped() ? 1.0f : 0.0f },
            control.defaultValue));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "render_scale", 1 }, "Preview Quality",
                                                                 0.2f, 1.0f, 0.5f));
    return { params.begin(), params.end() };
}

// --- Audio -------------------------------------------------------------------------------------------

void LyricVSTAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = (juce::uint32)juce::jmax(1, samplesPerBlock);
    spec.numChannels = (juce::uint32)juce::jmax(1, getTotalNumInputChannels());
    analyzer.prepare(spec);
    visualFeed.prepare(sampleRate);
}

void LyricVSTAudioProcessor::releaseResources() {}

void LyricVSTAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    for (auto i = getTotalNumInputChannels(); i < getTotalNumOutputChannels(); ++i)
        buffer.clear(i, 0, buffer.getNumSamples());

    analyzer.process(buffer);
    if (buffer.getNumChannels() > 0 && visualsShown.load(std::memory_order_relaxed))
        visualFeed.process(buffer.getReadPointer(0), buffer.getNumChannels() > 1 ? buffer.getReadPointer(1) : nullptr,
                           buffer.getNumSamples());

    double timelineStart = std::numeric_limits<double>::quiet_NaN();
    double ppqStart = std::numeric_limits<double>::quiet_NaN(), bpm = 0.0;
    if (auto* playHead = getPlayHead())
        if (auto position = playHead->getPosition())
        {
            if (auto seconds = position->getTimeInSeconds(); seconds.hasValue()) timelineStart = *seconds;
            if (auto ppq = position->getPpqPosition(); ppq.hasValue()) ppqStart = *ppq;
            if (auto tempo = position->getBpm(); tempo.hasValue()) bpm = *tempo;
            if (std::isfinite(timelineStart)) transportSeconds.store(timelineStart);
        }
    // The export's blocks (the app renders the song offline through here).
    if (exporter.isActive())
        exporter.processAudioBlock(buffer, timelineStart, isNonRealtime(), analyzer.getBassLevel(), analyzer.getMidLevel(),
                                   analyzer.getTrebleLevel(), LookParams {}, ppqStart, bpm, getSampleRate());
}

juce::AudioProcessorEditor* LyricVSTAudioProcessor::createEditor()
{
    projectChanged();
    return new TimingEditor(*this);
}

// --- The project file ----------------------------------------------------------------------------------

void LyricVSTAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    getStateForProjectFile(destData, {});
}

void LyricVSTAudioProcessor::getStateForProjectFile(juce::MemoryBlock& destData, const juce::File& projectFile)
{
    juce::XmlElement state("TimingLabState");
    if (auto* quality = parameters.getRawParameterValue("render_scale")) state.setAttribute("previewQuality", (double)quality->load());
    state.addChildElement(project.toXml(projectFile).release());
    copyXmlToBinary(state, destData);
}

void LyricVSTAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    stateProblem = "Its project data could not be read.";
    if (!SafeFiles::validHostStateSize(data, sizeInBytes)) return;
    if (SafeFiles::stateHasDocumentType(data, (size_t)sizeInBytes)) return;
    const auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr) return;
    if (xml->hasTagName("TimingLabState"))
    {
        // Nothing of the state is taken unless its project is: this one stays
        // as it was (a project file that cannot be read does not open).
        const auto* saved = xml->getChildByName(TimingIds::TimingProject.toString());
        if (saved == nullptr) return;
        if (const auto loaded = project.fromXml(*saved); loaded.failed())
        {
            stateProblem = loaded.getErrorMessage();
            return;
        }
        const juce::ScopedValueSetter<bool> guard(loadingParameters, true);
        setParameterValue(parameters, "render_scale", (float)xml->getDoubleAttribute("previewQuality", 0.5));
    }
    else if (xml->hasTagName("LyricVSTWrapper"))
        convertLyricVideoMakerState(*xml);
    else
        return;
    stateProblem.clear();
    editingClips.clear();
    lastProjectVersion = -1;
    refreshAssets();
    showLyricLayer({});
    projectChanged();
}

void LyricVSTAudioProcessor::convertLyricVideoMakerState(const juce::XmlElement& wrapper)
{
    project.reset();
    // The look: the snapshot that was being edited (Lyric Video Maker's
    // Design). Its clip settings go on each line, the rest is Project Design.
    auto look = TimingLooks::controlDefaults();
    const auto readInto = [&look](const juce::XmlElement& source, bool asParameters)
    {
        for (const auto& control : lookControls)
        {
            double value = std::numeric_limits<double>::quiet_NaN();
            if (asParameters)
            {
                for (const auto* child : source.getChildIterator())
                    if (child->hasTagName("PARAM") && child->getStringAttribute("id") == control.id)
                        value = child->getDoubleAttribute("value", value);
            }
            else if (source.hasAttribute(control.id))
                value = source.getDoubleAttribute(control.id);
            if (std::isfinite(value)) control.ref(look) = juce::jlimit(control.minimum, control.maximum, (float)value);
        }
    };
    const auto* settings = wrapper.getChildByName("PARAMETERS");
    if (const auto* bank = wrapper.getChildByName("PresetBlend"))
    {
        const int active = bank->getIntAttribute("active", 0);
        int index = 0;
        const juce::XmlElement* entered = nullptr;
        for (const auto* slot : bank->getChildWithTagNameIterator("Slot"))
        {
            if (entered == nullptr || index == active) entered = slot;
            ++index;
        }
        if (entered != nullptr)
        {
            readInto(*entered, false);
            look.fontChoice = FontLibrary::clampChoice(entered->getIntAttribute("font_choice", 0));
        }
    }
    else if (settings != nullptr)
        readInto(*settings, true);
    // (Its Medium, Watercolor or the Cut-Paper Stage, goes on each line, with the rest of its clip settings.)
    project.setDesign(TimingLooks::withoutMedium(look));
    if (settings != nullptr)
    {
        project.setSetting("frameFormat", settings->getIntAttribute("frame_format", 0), false);
        project.setSetting("safeAreas", settings->getBoolAttribute("safe_areas", false), false);
        if (const auto font = settings->getStringAttribute("custom_font_path"); font.isNotEmpty()) project.setSetting("fontPath", font, false);
        if (const auto table = settings->getStringAttribute("lut_path"); table.isNotEmpty()) project.setSetting("lutPath", table, false);
    }
    // The script: each line a lyric chunk on the lyric layer, timed as it was.
    if (const auto* script = wrapper.getChildByName(LyricManager::StateId.toString()))
    {
        LyricManager old;
        old.state = juce::ValueTree::fromXml(*script);
        old.syncFromState();
        const auto layerId = project.firstLayerOf(LayerKind::text)[TimingIds::id].toString();
        for (const auto& event : old.getEvents())
        {
            const auto clipId = project.addTextClip(layerId, event.text);
            project.setClipLook(clipId, look);
            project.setClipProperty(clipId, TimingIds::section, event.section);
            project.setClipProperty(clipId, TimingIds::marks, event.marks);
            project.setClipTiming(clipId, event.startTime);
        }
        project.setDrops(old.getDrops());
    }
    project.getUndoManager().clearUndoHistory();
}

// --- The look being edited --------------------------------------------------------------------------------

void LyricVSTAudioProcessor::setEditingClips(const juce::StringArray& clipIds)
{
    juce::StringArray kept;
    for (const auto& id : clipIds)
        if (project.findClip(id).isValid() && !kept.contains(id)) kept.add(id);
    editingClips = kept;
    loadEditingLook();
}

void LyricVSTAudioProcessor::setClipGradeShown(bool shown)
{
    if (shown == clipGradeShown) return;
    clipGradeShown = shown;
    loadEditingLook();
}

bool LyricVSTAudioProcessor::gradesClips() const
{
    if (!clipGradeShown) return false;
    for (const auto& clipId : editingClips)
        if (const auto clip = project.findClip(clipId); clip.isValid() && TimingLooks::hasOwnGrade(TimingProject::kindOf(clip.getParent())))
            return true;
    return false;
}

void LyricVSTAudioProcessor::loadEditingLook()
{
    const juce::ScopedValueSetter<bool> guard(loadingParameters, true);
    const auto primary = editingClips.isEmpty() ? juce::ValueTree() : project.findClip(editingClips[0]);
    const auto kind = primary.isValid() ? TimingProject::kindOf(primary.getParent()) : LayerKind::text;
    const auto clipLook = primary.isValid() ? project.keyedLook(primary, editPlayhead) : TimingProject::defaultLookFor(kind);
    const auto design = project.getDesign();
    // (The grade: the video clip's own while the Clip window shows it.)
    const bool clipGrade = clipGradeShown && TimingLooks::hasOwnGrade(kind);
    for (const auto& control : lookControls)
    {
        const bool fromDesign = TimingLooks::isProjectControl(control) && !(clipGrade && TimingLooks::isClipGradeControl(control));
        setParameterValue(parameters, control.id, fromDesign ? control.get(design) : control.get(clipLook));
    }
    setParameterValue(parameters, "font_choice", (float)clipLook.fontChoice);
}

void LyricVSTAudioProcessor::parameterChanged(const juce::String& parameterId, float value)
{
    if (loadingParameters || !juce::MessageManager::getInstanceWithoutCreating()
        || !juce::MessageManager::getInstance()->isThisTheMessageThread())
        return;
    if (parameterId == "font_choice")
    {
        for (const auto& clipId : editingClips)
            if (const auto clip = project.findClip(clipId); clip.isValid() && TimingProject::kindOf(clip.getParent()) == LayerKind::text)
                project.setClipFont(clipId, juce::roundToInt(value));
        return;
    }
    const auto* control = controlFor(parameterId);
    if (control == nullptr) return;
    if (TimingLooks::isProjectControl(*control) && !(TimingLooks::isClipGradeControl(*control) && gradesClips()))
    {
        project.setDesignControl(*control, value);
        return;
    }
    std::shared_ptr<const TimingSnapshot> shown; // (Taken before any key is set: the clips as they show now.)
    for (const auto& clipId : editingClips)
    {
        const auto clip = project.findClip(clipId);
        if (!clip.isValid()) continue;
        // A setting about words does nothing to a video clip (nor visualizers to either).
        if (!TimingLooks::appliesTo(*control, TimingProject::kindOf(clip.getParent()))) continue;
        // Keyframed: a key at the playhead.
        if (TimingProject::isKeyed(clip, control->id))
        {
            if (shown == nullptr) shown = shownSnapshot();
            project.setClipKey(clipId, control->id, keyTimeFor(clip, control->id, shown.get()), value);
        }
        else
            project.setClipControl(clipId, *control, value);
    }
}

void LyricVSTAudioProcessor::setEditPlayhead(double seconds)
{
    if (seconds == editPlayhead) return;
    editPlayhead = seconds;
    // The controls show the keyframed values here.
    const auto primary = editingClips.isEmpty() ? juce::ValueTree() : project.findClip(editingClips[0]);
    if (primary.getChildWithName(TimingIds::Keys).getNumChildren() > 0) loadEditingLook();
}

double LyricVSTAudioProcessor::keyTimeIn(const juce::ValueTree& clip, const TimingSnapshot* shown) const
{
    const double local = juce::jmax(0.0, editPlayhead - juce::jmax(0.0, (double)clip.getProperty(TimingIds::start, 0.0)));
    if (shown != nullptr)
        for (const auto& layer : shown->layers)
            if (const int index = layer.clipIndex(clip[TimingIds::id].toString()); index >= 0)
                return juce::jmin(local, juce::jmax(0.0, layer.clips[(size_t)index].length()));
    return local;
}

std::shared_ptr<const TimingSnapshot> LyricVSTAudioProcessor::shownSnapshot() const
{
    return project.getSnapshot(appHost != nullptr ? appHost->getAudioLength() : 0.0, getCustomFont(), getLut());
}

void LyricVSTAudioProcessor::setFrameRate(double framesPerSecond)
{
    if (std::isfinite(framesPerSecond) && framesPerSecond > 1.0) frameRate = framesPerSecond;
}

juce::int64 LyricVSTAudioProcessor::frameOf(double seconds) const
{
    // The first frame at or after it: where a key's value first shows whole.
    // (A thousandth of a frame's grace: a moment on a frame's start is that frame.)
    return (juce::int64)std::ceil(seconds * frameRate - 1.0e-3);
}

double LyricVSTAudioProcessor::keyInPlayheadFrame(const juce::ValueTree& clip, const juce::String& param) const
{
    const double start = juce::jmax(0.0, (double)clip.getProperty(TimingIds::start, 0.0));
    const auto here = frameOf(editPlayhead);
    double found = -1.0, nearest = std::numeric_limits<double>::max();
    for (const auto& track : TimingProject::clipKeys(clip))
        if (track.param == param)
            for (const auto& key : track.keys)
                if (frameOf(start + key.time) == here && std::abs(start + key.time - editPlayhead) < nearest)
                {
                    nearest = std::abs(start + key.time - editPlayhead);
                    found = key.time;
                }
    return found;
}

double LyricVSTAudioProcessor::keyTimeFor(const juce::ValueTree& clip, const juce::String& param, const TimingSnapshot* shown) const
{
    // A key already in this frame is the one changed (never a second beside it).
    if (const double there = keyInPlayheadFrame(clip, param); there >= 0.0) return there;
    return keyTimeIn(clip, shown);
}

int LyricVSTAudioProcessor::keyframeState(const juce::String& param) const
{
    const auto primary = editingClips.isEmpty() ? juce::ValueTree() : project.findClip(editingClips[0]);
    if (!primary.isValid()) return 0;
    if (!primary.getChildWithName(TimingIds::Keys).isValid()) return 0;
    // A key here: one whose value first shows whole on the frame the playhead is on.
    if (!TimingProject::isKeyed(primary, param)) return 0;
    return keyInPlayheadFrame(primary, param) >= 0.0 ? 2 : 1;
}

void LyricVSTAudioProcessor::clearKeyframes(const juce::String& param)
{
    const auto* control = ClipKeys::isClipSetting(param) ? nullptr : findControl(param);
    project.beginTransaction("Clear keyframes");
    for (const auto& clipId : editingClips)
    {
        const auto clip = project.findClip(clipId);
        if (!clip.isValid() || !TimingProject::isKeyed(clip, param)) continue;
        // It keeps the value it has at the playhead.
        const float now = control != nullptr ? control->get(project.keyedLook(clip, editPlayhead))
                                             : project.keyedPlacement(clip, param, editPlayhead);
        project.stopKeying(clipId, param, now);
    }
    loadEditingLook();
}

void LyricVSTAudioProcessor::toggleKeyframe(const juce::String& param)
{
    const auto state = keyframeState(param);
    const auto* control = ClipKeys::isClipSetting(param) ? nullptr : findControl(param);
    if (!ClipKeys::isClipSetting(param) && (control == nullptr || !ClipKeys::keyable(*control))) return;
    project.beginTransaction(state == 2 ? "Remove a keyframe" : "Add a keyframe");
    const auto shown = shownSnapshot(); // (Before any key is set: the clips as they show now.)
    for (const auto& clipId : editingClips)
    {
        const auto clip = project.findClip(clipId);
        if (!clip.isValid()) continue;
        if (control != nullptr && !TimingLooks::appliesTo(*control, TimingProject::kindOf(clip.getParent()))) continue;
        if (control == nullptr && TimingProject::kindOf(clip.getParent()) == LayerKind::audio) continue; // (Placement: any picture.)
        if (ClipKeys::isKeySetting(param) && TimingProject::kindOf(clip.getParent()) != LayerKind::video) continue; // (A key: video's.)
        const float now = control != nullptr ? control->get(project.keyedLook(clip, editPlayhead))
                                             : project.keyedPlacement(clip, param, editPlayhead);
        if (state == 2)
        {
            // The key in this frame (the one the diamond showed).
            if (const double there = keyInPlayheadFrame(clip, param); there >= 0.0) project.removeClipKey(clipId, param, there);
            // The last key gone: no longer keyframed (it keeps the value it had here).
            if (!TimingProject::isKeyed(project.findClip(clipId), param)) project.stopKeying(clipId, param, now);
        }
        else
            project.setClipKey(clipId, param, keyTimeFor(clip, param, shown.get()), now);
    }
    loadEditingLook();
}

void LyricVSTAudioProcessor::setPlacement(const juce::String& clipId, const juce::String& param, float value)
{
    const auto clip = project.findClip(clipId);
    if (!clip.isValid()) return;
    if (TimingProject::isKeyed(clip, param))
        project.setClipKey(clipId, param, keyTimeFor(clip, param, shownSnapshot().get()), value);
    else
        project.setClipProperty(clipId, juce::Identifier(param), value);
}

void LyricVSTAudioProcessor::audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int)
{
    project.beginGesture("Edit the look");
}

void LyricVSTAudioProcessor::audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int)
{
    project.endGesture();
}

void LyricVSTAudioProcessor::applyLookToEditingClips(const LookParams& look, const juce::String& name)
{
    project.beginTransaction("Apply " + name);
    for (const auto& clipId : editingClips)
    {
        const auto clip = project.findClip(clipId);
        if (!clip.isValid()) continue;
        project.setClipLook(clipId, TimingLooks::appliedTo(project.clipLook(clip), look, TimingProject::kindOf(clip.getParent())));
    }
    loadEditingLook();
}

// --- The lyric script on show ---------------------------------------------------------------------------

void LyricVSTAudioProcessor::showLyricLayer(const juce::String& layerId)
{
    auto layer = project.findLayer(layerId);
    if (!layer.isValid() || TimingProject::kindOf(layer) != LayerKind::text) layer = project.firstLayerOf(LayerKind::text);
    lyricLayer = layer.isValid() ? layer[TimingIds::id].toString() : juce::String();
    pullLyricsFromProject();
}

void LyricVSTAudioProcessor::pushLyricsToProject()
{
    auto layer = project.findLayer(lyricLayer);
    if (!layer.isValid() || TimingProject::kindOf(layer) != LayerKind::text) return;
    const juce::ScopedValueSetter<bool> guard(syncingLyrics, true);
    auto& events = lyrics.getEditableEvents();
    std::set<juce::String> kept;
    for (size_t k = 0; k < events.size(); ++k)
    {
        auto& event = events[k];
        // A line keeps its chunk (and so its look); a new line, or a line
        // split from another (it has the same id), gets a chunk of its own.
        auto clip = event.id.isNotEmpty() && kept.count(event.id) == 0 ? project.findClip(event.id) : juce::ValueTree();
        if (clip.isValid() && clip.getParent() != layer) clip = {};
        if (!clip.isValid())
        {
            event.id = project.addTextClip(lyricLayer, event.text, (int)k);
            clip = project.findClip(event.id);
        }
        kept.insert(event.id);
        if (layer.indexOf(clip) != (int)k) project.moveClip(event.id, (int)k);
        project.setClipProperty(event.id, TimingIds::text, event.text);
        project.setClipProperty(event.id, TimingIds::section, event.section);
        project.setClipProperty(event.id, TimingIds::marks, event.marks);
        const double start = event.startTime >= 0.0 ? event.startTime : -1.0;
        const double end = clip[TimingIds::end];
        const bool endSet = (bool)clip[TimingIds::endSet];
        project.setClipTiming(event.id, start, endSet && end > start + 0.01 ? end : -1.0);
    }
    juce::StringArray gone;
    for (const auto& clip : layer)
        if (kept.count(clip[TimingIds::id].toString()) == 0) gone.add(clip[TimingIds::id].toString());
    for (const auto& clipId : gone) project.removeClip(clipId);
    lyrics.syncToState(); // The ids the new lines got.
}

void LyricVSTAudioProcessor::pullLyricsFromProject()
{
    if (syncingLyrics) return;
    std::vector<LyricEvent> events;
    const auto layer = project.findLayer(lyricLayer);
    if (layer.isValid())
        for (const auto& clip : layer)
        {
            LyricEvent event;
            event.id = clip[TimingIds::id].toString();
            event.text = clip[TimingIds::text].toString();
            const double start = clip[TimingIds::start];
            event.startTime = std::isfinite(start) && start >= 0.0 ? start : -1.0;
            event.section = clip[TimingIds::section].toString();
            event.marks = clip[TimingIds::marks].toString();
            event.index = (int)events.size();
            events.push_back(event);
        }
    // How long each line shows (until the next timed line), as the script shows it.
    for (size_t i = 0; i < events.size(); ++i)
    {
        events[i].duration = 0.0;
        if (events[i].startTime < 0.0) continue;
        for (size_t j = i + 1; j < events.size(); ++j)
            if (events[j].startTime >= 0.0)
            {
                events[i].duration = juce::jmax(0.0, events[j].startTime - events[i].startTime);
                break;
            }
    }
    const auto& current = lyrics.getEvents();
    bool same = current.size() == events.size();
    for (size_t i = 0; same && i < events.size(); ++i)
        same = current[i].id == events[i].id && current[i].text == events[i].text && current[i].startTime == events[i].startTime
            && current[i].section == events[i].section && current[i].marks == events[i].marks;
    if (same) return;
    const juce::ScopedValueSetter<bool> guard(syncingLyrics, true);
    lyrics.getEditableEvents() = events;
    lyrics.syncToState();
}

void LyricVSTAudioProcessor::projectChanged()
{
    if (project.getVersion() == lastProjectVersion) return;
    lastProjectVersion = project.getVersion();
    juce::StringArray kept;
    for (const auto& id : editingClips)
        if (project.findClip(id).isValid()) kept.add(id);
    editingClips = kept;
    if (!project.findLayer(lyricLayer).isValid()) showLyricLayer({});
    refreshAssets();
    pullLyricsFromProject();
    loadEditingLook();
    // The song is analysed for visualizers only when a visualizer track shows one.
    visualsShown.store(getSnapshot()->showsVisualizers(), std::memory_order_relaxed);
}

// --- Typeface and LUT -------------------------------------------------------------------------------------

void LyricVSTAudioProcessor::refreshAssets(const juce::String& selectedFile)
{
    const auto fontPath = project.getSetting("fontPath").toString();
    const bool selectedFont = selectedFile.isNotEmpty() && selectedFile == fontPath;
    if (selectedFont || fontPath != loadedFontPath)
    {
        loadedFontPath = fontPath;
        const juce::File file = (selectedFont || SafeFiles::localAsset(fontPath)) ? juce::File(fontPath) : juce::File();
        auto loaded = file.existsAsFile() ? LyricText::loadCustomFont(file) : nullptr;
        const juce::SpinLock::ScopedLockType lock(assetLock);
        customFont = std::move(loaded);
    }
    const auto lutPath = project.getSetting("lutPath").toString();
    const bool selectedLut = selectedFile.isNotEmpty() && selectedFile == lutPath;
    if (selectedLut || lutPath != loadedLutPath)
    {
        loadedLutPath = lutPath;
        juce::String error;
        auto loaded = (selectedLut || SafeFiles::localAsset(lutPath)) ? ColourLut::load(juce::File(lutPath), error) : nullptr;
        const juce::SpinLock::ScopedLockType lock(assetLock);
        lut = std::move(loaded);
    }
}

void LyricVSTAudioProcessor::setCustomFontPath(const juce::String& path)
{
    project.setSetting("fontPath", path);
    refreshAssets(path);
}

std::shared_ptr<const CustomFontState> LyricVSTAudioProcessor::getCustomFont() const
{
    const juce::SpinLock::ScopedLockType lock(assetLock);
    return customFont;
}

juce::String LyricVSTAudioProcessor::setLutPath(const juce::String& path)
{
    if (path.isNotEmpty())
    {
        juce::String error;
        if (ColourLut::load(juce::File(path), error) == nullptr) return error.isNotEmpty() ? error : juce::String("It could not be read.");
    }
    project.setSetting("lutPath", path);
    refreshAssets(path);
    return {};
}

std::shared_ptr<const ColourLut> LyricVSTAudioProcessor::getLut() const
{
    const juce::SpinLock::ScopedLockType lock(assetLock);
    return lut;
}

// --- Rendering and export -----------------------------------------------------------------------------------

std::shared_ptr<const TimingSnapshot> LyricVSTAudioProcessor::getSnapshot()
{
    return project.getSnapshot(appHost != nullptr ? appHost->getAudioLength() : 0.0, getCustomFont(), getLut());
}

bool LyricVSTAudioProcessor::armDawExport(const VideoExporter::ExportSettings& settings, const LookParams&)
{
    auto snapshot = getSnapshot();
    if (snapshot == nullptr) return false;
    exportCancelled = std::make_shared<std::atomic<bool>>(false);
    return exporter.armExport(settings, std::make_unique<TimelineFrameSource>(std::move(snapshot), exportCancelled), getSampleRate());
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LyricVSTAudioProcessor();
}
