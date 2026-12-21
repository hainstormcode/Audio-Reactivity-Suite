#include "TimingProject.h"
#include "SafeFiles.h"
#include "BeatGrid.h"
#include "SubjectModel.h"
#include "FontLibrary.h"
#include "PresetManager.h"
#include <algorithm>
#include <array>
#include <functional>
#include <limits>
#include <map>
#include <set>

using namespace TimingIds;

namespace
{
// Derived on every load. Only an explicit file selection brings an
// imported network item online, and approval never travels with the file.
const juce::Identifier networkOffline { "networkOffline" };
const juce::Identifier mediaStamp { "mediaStamp" };

// A bounded check for accidental substitutions. Sample at import/relink,
// never on each save. This is a hint for matching copies, not proof of
// byte equality. A moved file with a conflicting stamp needs manual relink.
juce::String sampleMedia(const juce::File& file)
{
    const auto size = file.getSize();
    if (size <= 0) return {};
    auto stream = file.createInputStream();
    if (stream == nullptr) return {};
    std::array<unsigned char, 4096> bytes;
    juce::uint64 hash = 14695981039346656037ULL;
    const auto count = (int)juce::jmin(size, (juce::int64)bytes.size());
    const auto last = size - count;
    for (const auto offset : { juce::int64(0), last / 2, last })
    {
        if (!stream->setPosition(offset) || stream->read(bytes.data(), count) != count) return {};
        for (int i = 0; i < count; ++i) hash = (hash ^ bytes[(size_t)i]) * 1099511628211ULL;
        if (last == 0) break;
    }
    return juce::String(size) + "-" + juce::String::toHexString(hash);
}

constexpr double infinite = std::numeric_limits<double>::infinity();

double timeOf(const juce::ValueTree& node, const juce::Identifier& name, double fallback = -1.0)
{
    const double value = node.getProperty(name, fallback);
    return std::isfinite(value) ? value : fallback;
}

// A setting's number as a project file has it: one that is not a number
// (a damaged or hand-edited file's "nan" or "inf") is the default, so it
// never reaches the speakers, the analysis or the picture.
float numberOf(const juce::ValueTree& node, const juce::Identifier& name, float fallback)
{
    const float value = (float)node.getProperty(name, fallback);
    return std::isfinite(value) ? value : fallback;
}

double numberOf(const juce::ValueTree& node, const juce::Identifier& name, double fallback)
{
    const double value = node.getProperty(name, fallback);
    return std::isfinite(value) ? value : fallback;
}

// A clip's media length, from its in to its out (out < 0: the media's end).
double clipSourceLength(double in, double out, double mediaDuration)
{
    const double last = out >= 0.0 ? juce::jmin(out, mediaDuration) : mediaDuration;
    return juce::jmax(0.0, last - in);
}
}

TimingProject::TimingProject() : tree(makeEmpty())
{
    tree.addListener(this);
}

TimingProject::~TimingProject()
{
    tree.removeListener(this);
    cancelPendingUpdate();
}

juce::String TimingProject::newId()
{
    return juce::Uuid().toString().substring(0, 12);
}

juce::ValueTree TimingProject::makeEmpty()
{
    juce::ValueTree root(TimingIds::TimingProject);
    root.setProperty(TimingIds::version, formatVersion, nullptr);
    root.appendChild(juce::ValueTree(Media), nullptr);
    juce::ValueTree layers(Layers);
    for (const auto& [kind, title] : { std::pair<LayerKind, const char*> { LayerKind::video, "Video 1" },
                                       std::pair<LayerKind, const char*> { LayerKind::text, "Lyrics" } })
    {
        juce::ValueTree layer(Layer);
        layer.setProperty(id, newId(), nullptr);
        layer.setProperty(TimingIds::kind, TimingNames::layerKind(kind), nullptr);
        layer.setProperty(name, title, nullptr);
        layer.setProperty(visible, true, nullptr);
        layer.setProperty(opacity, 1.0f, nullptr);
        layers.appendChild(layer, nullptr);
    }
    root.appendChild(layers, nullptr);
    root.appendChild(juce::ValueTree(Transitions), nullptr);
    root.appendChild(juce::ValueTree(Design), nullptr);
    root.appendChild(juce::ValueTree(Arrangement), nullptr);
    root.appendChild(juce::ValueTree(Settings), nullptr);
    return root;
}

void TimingProject::valueTreePropertyChanged(juce::ValueTree& node, const juce::Identifier& field)
{
    if (node.hasType(Clip) && node.getParent().hasType(Layer)
        && (field == flipX || field == flipY || Placement::find(field.toString()) != nullptr))
        changed(node);
    else
        changed();
}

void TimingProject::changed(juce::ValueTree placement)
{
    // Any structural change, non-placement edit, or second distinct clip
    // forces the ordinary rebuild, including during undo and redo.
    if (snapshotVersion == editVersion || placementEdit == placement) placementEdit = placement;
    else placementEdit = {};
    ++editVersion;
    sendChangeMessage();
    // The edits of this pass of the message loop make one undo step: the
    // next pass starts another (unless a gesture holds it open).
    triggerAsyncUpdate();
}

void TimingProject::handleAsyncUpdate()
{
    if (gestureDepth == 0) undo.beginNewTransaction();
}

void TimingProject::beginTransaction(const juce::String& name)
{
    undo.beginNewTransaction(name);
}

void TimingProject::beginGesture(const juce::String& name)
{
    if (gestureDepth++ == 0) undo.beginNewTransaction(name);
}

void TimingProject::endGesture()
{
    if (gestureDepth > 0 && --gestureDepth == 0) undo.beginNewTransaction();
}

juce::ValueTree TimingProject::findById(const juce::ValueTree& parent, const juce::Identifier& type, const juce::String& wanted) const
{
    if (wanted.isEmpty()) return {};
    for (const auto& child : parent)
        if (child.hasType(type) && child[id].toString() == wanted) return child;
    return {};
}

// --- Media -----------------------------------------------------------------------------------------

juce::ValueTree TimingProject::findMedia(const juce::String& wanted) const { return findById(getMedia(), Item, wanted); }

juce::ValueTree TimingProject::findMediaFor(const juce::File& file) const
{
    for (const auto& item : getMedia())
        if (juce::File(item[path].toString()) == file) return item;
    return {};
}

juce::String TimingProject::addMedia(const juce::File& file, const VideoInfo& info)
{
    auto item = findMediaFor(file);
    if (!item.isValid())
    {
        item = juce::ValueTree(Item);
        item.setProperty(id, newId(), &undo);
        item.setProperty(path, file.getFullPathName(), &undo);
        item.setProperty(name, file.getFileNameWithoutExtension(), &undo);
        getMedia().appendChild(item, &undo);
    }
    item.removeProperty(networkOffline, &undo);
    item.removeProperty(relative, &undo);
    item.setProperty(mediaStamp, sampleMedia(file), &undo);
    item.setProperty(duration, info.duration, &undo);
    item.setProperty(width, info.width, &undo);
    item.setProperty(height, info.height, &undo);
    item.setProperty(fps, info.frameRate, &undo);
    item.setProperty(rotation, info.rotation, &undo);
    item.setProperty(codec, info.codec, &undo);
    item.setProperty(audio, info.hasAudio, &undo);
    if (info.still) item.setProperty(still, true, &undo);
    else if (item.hasProperty(still)) item.removeProperty(still, &undo);
    return item[id].toString();
}

void TimingProject::removeMedia(const juce::String& mediaId)
{
    const auto item = findMedia(mediaId);
    if (!item.isValid()) return;
    juce::StringArray clips;
    for (const auto& layer : getLayers())
        for (const auto& clip : layer)
            if (clip[media].toString() == mediaId) clips.add(clip[id].toString());
    for (const auto& clip : clips) removeClip(clip);
    getMedia().removeChild(item, &undo);
}

void TimingProject::relinkMedia(const juce::String& mediaId, const juce::File& file, const VideoInfo& info)
{
    auto item = findMedia(mediaId);
    if (!item.isValid()) return;
    item.setProperty(path, file.getFullPathName(), &undo);
    item.removeProperty(networkOffline, &undo);
    item.removeProperty(relative, &undo);
    item.setProperty(mediaStamp, sampleMedia(file), &undo);
    item.setProperty(duration, info.duration, &undo);
    item.setProperty(width, info.width, &undo);
    item.setProperty(height, info.height, &undo);
    item.setProperty(fps, info.frameRate, &undo);
    item.setProperty(rotation, info.rotation, &undo);
    item.setProperty(codec, info.codec, &undo);
    item.setProperty(audio, info.hasAudio, &undo);
    if (info.still) item.setProperty(still, true, &undo);
    else if (item.hasProperty(still)) item.removeProperty(still, &undo);
}

int TimingProject::clipsUsing(const juce::String& mediaId) const
{
    int count = 0;
    for (const auto& layer : getLayers())
        for (const auto& clip : layer)
            if (clip[media].toString() == mediaId) ++count;
    return count;
}

VideoInfo TimingProject::mediaInfo(const juce::ValueTree& item)
{
    VideoInfo info;
    info.duration = juce::jmax(0.0, timeOf(item, duration, 0.0));
    info.width = juce::jmax(0, (int)item[width]);
    info.height = juce::jmax(0, (int)item[height]);
    info.frameRate = juce::jmax(0.0, timeOf(item, fps, 0.0));
    info.rotation = (int)item[rotation];
    info.codec = item[codec].toString();
    info.hasAudio = (bool)item[audio];
    info.still = (bool)item[still];
    return info;
}

juce::File TimingProject::mediaFile(const juce::ValueTree& item)
{
    if ((bool)item[networkOffline]) return {};
    const auto text = item[path].toString();
    return juce::File::isAbsolutePath(text) ? juce::File(text) : juce::File();
}

// --- Layers ----------------------------------------------------------------------------------------

juce::ValueTree TimingProject::findLayer(const juce::String& wanted) const { return findById(getLayers(), Layer, wanted); }

LayerKind TimingProject::kindOf(const juce::ValueTree& layer)
{
    return TimingNames::layerKind(layer[kind].toString());
}

juce::ValueTree TimingProject::firstLayerOf(LayerKind wanted) const
{
    for (const auto& layer : getLayers())
        if (kindOf(layer) == wanted) return layer;
    return {};
}

juce::String TimingProject::uniqueLayerName(const juce::String& wanted) const
{
    const auto taken = [this](const juce::String& candidate)
    {
        for (const auto& layer : getLayers())
            if (layer[name].toString().equalsIgnoreCase(candidate)) return true;
        return false;
    };
    if (!taken(wanted)) return wanted;
    // "Video 1" -> "Video 2"; "Lyrics" -> "Lyrics 2".
    auto stem = wanted.trimEnd();
    if (stem.containsChar(' ') && stem.fromLastOccurrenceOf(" ", false, false).containsOnly("0123456789"))
        stem = stem.upToLastOccurrenceOf(" ", false, false);
    for (int n = 2; n < 1000; ++n)
        if (const auto candidate = stem + " " + juce::String(n); !taken(candidate)) return candidate;
    return stem + " " + newId().substring(0, 4);
}

juce::String TimingProject::addLayer(LayerKind layerKind, const juce::String& wantedName, int index)
{
    juce::ValueTree layer(Layer);
    const auto layerId = newId();
    layer.setProperty(id, layerId, &undo);
    layer.setProperty(kind, TimingNames::layerKind(layerKind), &undo);
    const auto fallback = layerKind == LayerKind::text ? "Text 1" : layerKind == LayerKind::audio ? "Audio 1"
                        : layerKind == LayerKind::visualizer ? "Visualizer 1" : "Video 1";
    layer.setProperty(name, uniqueLayerName(wantedName.isNotEmpty() ? wantedName : juce::String(fallback)), &undo);
    layer.setProperty(visible, true, &undo);
    layer.setProperty(opacity, 1.0f, &undo);
    auto layers = getLayers();
    layers.addChild(layer, index < 0 || index > layers.getNumChildren() ? -1 : index, &undo);
    return layerId;
}

void TimingProject::removeLayer(const juce::String& layerId)
{
    auto layer = findLayer(layerId);
    if (!layer.isValid()) return;
    juce::StringArray clips;
    for (const auto& clip : layer) clips.add(clip[id].toString());
    for (const auto& clip : clips) removeClip(clip);
    for (int i = getTransitions().getNumChildren(); --i >= 0;)
        if (getTransitions().getChild(i)[TimingIds::layer].toString() == layerId)
            getTransitions().removeChild(i, &undo);
    getLayers().removeChild(layer, &undo);
}

void TimingProject::moveLayer(const juce::String& layerId, int newIndex)
{
    auto layers = getLayers();
    const int current = layers.indexOf(findLayer(layerId));
    if (current < 0) return;
    newIndex = juce::jlimit(0, layers.getNumChildren() - 1, newIndex);
    if (newIndex != current) layers.moveChild(current, newIndex, &undo);
}

void TimingProject::setLayerName(const juce::String& layerId, const juce::String& newName)
{
    auto layer = findLayer(layerId);
    const auto trimmed = newName.trim();
    if (layer.isValid() && trimmed.isNotEmpty() && trimmed != layer[name].toString())
        layer.setProperty(name, uniqueLayerName(trimmed), &undo);
}

void TimingProject::setLayerVisible(const juce::String& layerId, bool shown)
{
    if (auto layer = findLayer(layerId); layer.isValid()) layer.setProperty(visible, shown, &undo);
}

void TimingProject::setLayerSolo(const juce::String& layerId, bool soloed)
{
    auto layer = findLayer(layerId);
    if (!layer.isValid()) return;
    // Not an undo step: solo is for listening and looking while working (as
    // a track's height is), so Undo never turns a solo back on or off.
    if (soloed) layer.setProperty(solo, true, nullptr);
    else layer.removeProperty(solo, nullptr);
}

void TimingProject::setLayerLocked(const juce::String& layerId, bool isLocked)
{
    auto layer = findLayer(layerId);
    if (!layer.isValid()) return;
    if (isLocked) layer.setProperty(locked, true, &undo);
    else layer.removeProperty(locked, &undo);
}

bool TimingProject::isLayerLocked(const juce::String& layerId) const
{
    return (bool)findLayer(layerId).getProperty(locked, false);
}

void TimingProject::setLayerHeight(const juce::String& layerId, int height)
{
    auto layer = findLayer(layerId);
    if (!layer.isValid()) return;
    if (height > 0) layer.setProperty(trackHeight, height, nullptr);
    else layer.removeProperty(trackHeight, nullptr);
}

void TimingProject::setLayerOpacity(const juce::String& layerId, float value)
{
    if (auto layer = findLayer(layerId); layer.isValid()) layer.setProperty(opacity, juce::jlimit(0.0f, 1.0f, value), &undo);
}

// --- Clips -----------------------------------------------------------------------------------------

juce::ValueTree TimingProject::findClip(const juce::String& wanted) const
{
    if (wanted.isEmpty()) return {};
    for (const auto& layer : getLayers())
        if (auto clip = findById(layer, Clip, wanted); clip.isValid()) return clip;
    return {};
}

LookParams TimingProject::defaultLookFor(LayerKind layerKind)
{
    switch (layerKind)
    {
        case LayerKind::text: return TimingLooks::defaultTextLook();
        case LayerKind::visualizer: return TimingLooks::defaultVisualizerLook();
        default: return TimingLooks::defaultVideoLook();
    }
}

juce::String TimingProject::addVideoClip(const juce::String& layerId, const juce::String& mediaId, double in, double out, int index)
{
    auto layer = findLayer(layerId);
    if (!layer.isValid() || kindOf(layer) != LayerKind::video || !findMedia(mediaId).isValid()) return {};
    juce::ValueTree clip(Clip);
    const auto clipId = newId();
    clip.setProperty(id, clipId, &undo);
    clip.setProperty(media, mediaId, &undo);
    clip.setProperty(TimingIds::in, juce::jmax(0.0, in), &undo);
    clip.setProperty(TimingIds::out, out, &undo);
    clip.setProperty(start, -1.0, &undo);
    clip.setProperty(end, -1.0, &undo);
    clip.setProperty(speed, 1.0, &undo);
    clip.setProperty(loop, false, &undo);
    clip.setProperty(fit, "fill", &undo);
    clip.setProperty(scale, 1.0f, &undo);
    clip.setProperty(x, 0.0f, &undo);
    clip.setProperty(y, 0.0f, &undo);
    clip.setProperty(angle, 0.0f, &undo);
    clip.appendChild(juce::ValueTree(Look), &undo);
    layer.addChild(clip, index < 0 || index > layer.getNumChildren() ? -1 : index, &undo);
    return clipId;
}

juce::String TimingProject::addAudioClip(const juce::String& layerId, const juce::String& mediaId, double in, double out, int index)
{
    auto layer = findLayer(layerId);
    if (!layer.isValid() || kindOf(layer) != LayerKind::audio || !findMedia(mediaId).isValid()) return {};
    juce::ValueTree clip(Clip);
    const auto clipId = newId();
    clip.setProperty(id, clipId, &undo);
    clip.setProperty(media, mediaId, &undo);
    clip.setProperty(TimingIds::in, juce::jmax(0.0, in), &undo);
    clip.setProperty(TimingIds::out, out, &undo);
    clip.setProperty(start, -1.0, &undo);
    clip.setProperty(end, -1.0, &undo);
    clip.setProperty(speed, 1.0, &undo);
    clip.setProperty(loop, false, &undo);
    clip.setProperty(gain, 1.0f, &undo);
    layer.addChild(clip, index < 0 || index > layer.getNumChildren() ? -1 : index, &undo);
    return clipId;
}

juce::String TimingProject::useClipAudio(const juce::String& videoClipId, double shownEnd)
{
    const auto video = findClip(videoClipId);
    if (!video.isValid() || kindOf(video.getParent()) != LayerKind::video) return {};
    auto track = firstLayerOf(LayerKind::audio);
    if (!track.isValid()) track = findLayer(addLayer(LayerKind::audio, {}, 0)); // At the bottom, by the song.
    const double clipStart = timeOf(video, start);
    const auto clipId = addAudioClip(track[id].toString(), video[media].toString(), timeOf(video, TimingIds::in, 0.0),
                                     timeOf(video, TimingIds::out, -1.0), timeOrderIndex(track, clipStart));
    if (clipId.isEmpty()) return {};
    setClipProperty(clipId, speed, video.getProperty(speed, 1.0));
    setClipProperty(clipId, loop, video.getProperty(loop, false));
    setClipProperty(clipId, partner, videoClipId);
    setClipProperty(clipId, linked, true);
    if (clipStart >= 0.0) setClipTiming(clipId, clipStart, shownEnd > clipStart ? shownEnd : -1.0);
    return clipId;
}

juce::StringArray TimingProject::partnerClips(const juce::String& clipId) const
{
    juce::StringArray found;
    const auto clip = findClip(clipId);
    if (!clip.isValid()) return found;
    if (const auto other = clip[partner].toString(); other.isNotEmpty() && findClip(other).isValid()) found.add(other);
    // (Audio clips name the video clip their sound came from; cut-outs, the clip they were cut from.)
    for (const auto& layer : getLayers())
        for (const auto& other : layer)
            if (other[partner].toString() == clipId) found.addIfNotAlreadyThere(other[id].toString());
    return found;
}

juce::StringArray TimingProject::linkedClips(const juce::String& clipId) const
{
    juce::StringArray found;
    const auto clip = findClip(clipId);
    for (const auto& other : partnerClips(clipId))
    {
        // The link is the clip's that names its partner (the audio clip, the cut-out).
        const auto audioSide = (bool)clip[linked] && clip[partner].toString() == other ? clip : findClip(other);
        if ((bool)audioSide[linked]) found.add(other);
    }
    return found;
}

void TimingProject::setLinked(const juce::String& clipId, bool link)
{
    const auto clip = findClip(clipId);
    if (!clip.isValid()) return;
    if (clip[partner].toString().isNotEmpty()) setClipProperty(clipId, linked, link);
    for (const auto& other : partnerClips(clipId))
        if (findClip(other)[partner].toString() == clipId) setClipProperty(other, linked, link);
}

const LookParams& TimingProject::firstLyricLook()
{
    // The factory look Tuff's clip settings (its scene and frame are the project's).
    static const LookParams look = []
    {
        const auto base = TimingLooks::defaultTextLook();
        for (const auto& preset : PresetManager::getBuiltInPresets())
            if (preset.name == "Tuff") return TimingLooks::appliedTo(base, preset.look, LayerKind::text);
        return base;
    }();
    return look;
}

juce::String TimingProject::addVisualizerClip(const juce::String& layerId, double clipStart, double clipEnd)
{
    auto layer = findLayer(layerId);
    if (!layer.isValid() || kindOf(layer) != LayerKind::visualizer) return {};
    clipStart = std::isfinite(clipStart) ? juce::jmax(0.0, clipStart) : 0.0;
    juce::ValueTree clip(Clip);
    const auto clipId = newId();
    clip.setProperty(id, clipId, &undo);
    clip.setProperty(start, clipStart, &undo);
    const bool ends = std::isfinite(clipEnd) && clipEnd > clipStart;
    clip.setProperty(end, ends ? juce::jmax(clipEnd, clipStart + 0.01) : -1.0, &undo);
    clip.setProperty(endSet, ends, &undo);
    const int at = timeOrderIndex(layer, clipStart);
    // The look of the clip before it, so a track keeps its look as it grows.
    const auto before = at > 0 ? layer.getChild(at - 1).getChildWithName(Look) : juce::ValueTree();
    clip.appendChild(before.isValid() ? before.createCopy() : juce::ValueTree(Look), &undo);
    layer.addChild(clip, at, &undo);
    return clipId;
}

juce::String TimingProject::addTextClip(const juce::String& layerId, const juce::String& words, int index)
{
    auto layer = findLayer(layerId);
    if (!layer.isValid() || kindOf(layer) != LayerKind::text) return {};
    juce::ValueTree clip(Clip);
    const auto clipId = newId();
    clip.setProperty(id, clipId, &undo);
    clip.setProperty(text, words, &undo);
    clip.setProperty(start, -1.0, &undo);
    clip.setProperty(end, -1.0, &undo);
    const int at = index < 0 || index > layer.getNumChildren() ? layer.getNumChildren() : index;
    // The look of the chunk before it, so a styled lyric stays styled as it
    // grows; the first starts with the factory look Tuff.
    const auto before = at > 0 ? layer.getChild(at - 1).getChildWithName(Look) : juce::ValueTree();
    if (before.isValid())
        clip.appendChild(before.createCopy(), &undo);
    else
    {
        juce::ValueTree look(Look);
        TimingLooks::write(look, firstLyricLook(), defaultLookFor(LayerKind::text), nullptr,
                           [](const LookControl& control) { return TimingLooks::isClipControl(control); });
        clip.appendChild(look, &undo);
    }
    layer.addChild(clip, at, &undo);
    return clipId;
}

void TimingProject::removeTransitionsTouching(const juce::String& clipId)
{
    auto transitions = getTransitions();
    for (int i = transitions.getNumChildren(); --i >= 0;)
    {
        const auto transition = transitions.getChild(i);
        if (transition[from].toString() == clipId || transition[to].toString() == clipId)
            transitions.removeChild(i, &undo);
    }
}

void TimingProject::removeClip(const juce::String& clipId)
{
    auto clip = findClip(clipId);
    if (!clip.isValid()) return;
    removeTransitionsTouching(clipId);
    const auto mediaId = clip[media].toString();
    auto layer = clip.getParent();
    layer.removeChild(clip, &undo);
    // A video file no clip uses any more leaves the project with its last clip
    // (there is no pool to keep it in).
    if (mediaId.isNotEmpty() && clipsUsing(mediaId) == 0)
        if (auto item = findMedia(mediaId); item.isValid()) getMedia().removeChild(item, &undo);
}

// --- Copy and paste ------------------------------------------------------------------------------------------

std::vector<TimingProject::ClipCopy> TimingProject::copyClips(const juce::StringArray& clipIds, const TimingSnapshot& snapshot) const
{
    std::vector<ClipCopy> copies;
    for (const auto& clipId : clipIds)
    {
        const auto clip = findClip(clipId);
        if (!clip.isValid()) continue;
        const auto layer = clip.getParent();
        const auto layerKind = kindOf(layer);
        ClipCopy copy;
        copy.clip = clip.createCopy();
        copy.layerId = layer[id].toString();
        copy.kind = layerKind;
        if (const auto item = findMedia(clip[media].toString()); item.isValid()) copy.mediaItem = item.createCopy();
        copy.start = timeOf(clip, start);
        if (copy.start >= 0.0)
        {
            copy.duration = 1.0;
            for (const auto& view : snapshot.layers)
                for (const auto& shown : view.clips)
                    if (shown.id == clipId) copy.duration = juce::jmax(0.01, shown.end - shown.start);
            if ((bool)clip[endSet]) copy.duration = juce::jmax(0.01, timeOf(clip, end) - copy.start);
            // A lyric line (or a visualizer clip) that shows to the project's end (the last): a line's usual length, for spacing.
            else if (TimingNames::runsOn(layerKind))
            {
                bool later = false;
                for (const auto& other : layer)
                    later = later || timeOf(other, start) > copy.start;
                if (!later) copy.duration = 2.0;
            }
        }
        copies.push_back(std::move(copy));
    }
    std::stable_sort(copies.begin(), copies.end(), [](const ClipCopy& a, const ClipCopy& b)
    {
        if ((a.start < 0.0) != (b.start < 0.0)) return a.start >= 0.0;
        return a.start < b.start;
    });
    return copies;
}

std::map<juce::String, juce::String> TimingProject::pasteTargets(const std::vector<ClipCopy>& copies, const juce::String& intoLayer, bool make)
{
    std::map<juce::String, juce::String> targets;
    const auto chosen = findLayer(intoLayer);
    // The tracks copied from, and the kind of each.
    std::map<juce::String, LayerKind> sources;
    for (const auto& copy : copies)
        if (copy.clip.isValid()) sources.emplace(copy.layerId, copy.kind);
    if (!chosen.isValid())
    {
        for (const auto& [layerId, layerKind] : sources)
            if (const auto own = findLayer(layerId); own.isValid() && kindOf(own) == layerKind) targets[layerId] = layerId;
        return targets;
    }
    const auto layers = getLayers();
    const auto indexOf = [&layers, this](const juce::String& layerId) { return layers.indexOf(findLayer(layerId)); };
    // Top first (a higher index is higher on the timeline); a track no longer there, last.
    std::vector<std::pair<juce::String, LayerKind>> order(sources.begin(), sources.end());
    std::stable_sort(order.begin(), order.end(), [&](const auto& a, const auto& b) { return indexOf(a.first) > indexOf(b.first); });
    const int top = order.empty() ? -1 : indexOf(order.front().first);
    juce::StringArray used;
    int cursor = layers.indexOf(chosen); // Where the last one went: the next goes below it.
    bool first = true;
    for (const auto& [layerId, layerKind] : order)
    {
        const int own = indexOf(layerId);
        // As far below the chosen track as it was below the topmost copied from.
        int wanted = first ? layers.indexOf(chosen) : (own >= 0 && top >= 0 ? layers.indexOf(chosen) - (top - own) : cursor - 1);
        if (!first) wanted = juce::jmin(wanted, cursor - 1);
        first = false;
        juce::String found;
        for (int i = juce::jmin(wanted, layers.getNumChildren() - 1); i >= 0 && found.isEmpty(); --i)
        {
            const auto layer = layers.getChild(i);
            const auto candidate = layer[id].toString();
            if (kindOf(layer) == layerKind && !used.contains(candidate))
            {
                found = candidate;
                cursor = i;
            }
        }
        if (found.isEmpty() && make)
        {
            // None of its kind further down: one made below the last placed (audio: at the bottom).
            const int at = layerKind == LayerKind::audio ? 0 : juce::jmax(0, cursor);
            found = addLayer(layerKind, {}, at);
            cursor = getLayers().indexOf(findLayer(found));
        }
        if (found.isEmpty()) continue;
        used.add(found);
        targets[layerId] = found;
    }
    return targets;
}

std::vector<juce::String> TimingProject::pasteClips(const std::vector<ClipCopy>& copies, double at, const juce::String& intoLayer)
{
    // Where each track's copies go (from the chosen track down, keeping their order).
    const auto targets = pasteTargets(copies, intoLayer, true);
    std::map<juce::String, juce::String> renamed; // A copied clip's id: its copy's.
    std::vector<juce::String> pasted;
    double first = -1.0;
    for (const auto& copy : copies)
        if (copy.start >= 0.0) first = first < 0.0 ? copy.start : juce::jmin(first, copy.start);
    at = juce::jmax(0.0, at);
    for (const auto& copy : copies)
    {
        if (!copy.clip.isValid()) continue;
        // Its layer: as pasteTargets placed its track, else its own.
        const auto placed = targets.find(copy.layerId);
        auto layer = placed != targets.end() ? findLayer(placed->second) : findLayer(copy.layerId);
        if (!layer.isValid() || kindOf(layer) != copy.kind)
        {
            layer = firstLayerOf(copy.kind);
            if (!layer.isValid() && (copy.kind == LayerKind::video || copy.kind == LayerKind::audio || copy.kind == LayerKind::visualizer))
                layer = findLayer(addLayer(copy.kind, {}, copy.kind == LayerKind::audio ? 0 : -1));
            if (!layer.isValid()) continue;
        }
        // Its video file: the project's item of it.
        juce::String mediaId;
        if (TimingNames::usesMedia(copy.kind))
        {
            auto item = copy.mediaItem.isValid() ? findMedia(copy.mediaItem[id].toString()) : juce::ValueTree();
            if (item.isValid() && item[path] != copy.mediaItem[path]) item = {};
            if (!item.isValid() && copy.mediaItem.isValid()) item = findMediaFor(juce::File(copy.mediaItem[path].toString()));
            if (!item.isValid() && copy.mediaItem.isValid())
            {
                item = copy.mediaItem.createCopy();
                if (findMedia(item[id].toString()).isValid()) item.setProperty(id, newId(), nullptr);
                getMedia().appendChild(item, &undo);
            }
            if (!item.isValid()) continue;
            mediaId = item[id].toString();
        }
        auto clip = copy.clip.createCopy();
        const auto clipId = newId();
        clip.setProperty(id, clipId, nullptr);
        if (mediaId.isNotEmpty()) clip.setProperty(media, mediaId, nullptr);
        const bool timed = copy.start >= 0.0 && first >= 0.0;
        const double clipStart = timed ? at + (copy.start - first) : -1.0;
        // A video clip keeps the length it showed; a lyric line (or a
        // visualizer clip), as lines do, shows until the next starts (unless
        // its end was set).
        const bool ends = timed && (!TimingNames::runsOn(copy.kind) || (bool)copy.clip[endSet]);
        clip.setProperty(start, clipStart, nullptr);
        clip.setProperty(end, ends ? clipStart + copy.duration : -1.0, nullptr);
        clip.setProperty(endSet, ends, nullptr);
        layer.addChild(clip, timeOrderIndex(layer, clipStart), &undo);
        pasted.push_back(clipId);
        renamed[copy.clip[id].toString()] = clipId;
    }
    // Links between clips pasted together stay (to the copies); to a clip
    // left behind, they go.
    for (const auto& clipId : pasted)
    {
        auto clip = findClip(clipId);
        const auto other = clip[partner].toString();
        if (other.isEmpty()) continue;
        if (const auto found = renamed.find(other); found != renamed.end()) setClipProperty(clipId, partner, found->second);
        else
        {
            clip.removeProperty(partner, &undo);
            clip.removeProperty(linked, &undo);
        }
    }
    return pasted;
}

// --- Copy and paste settings -------------------------------------------------------------------------------

bool TimingProject::pasteClipSettings(const juce::ValueTree& source, LayerKind sourceKind, const juce::String& targetId)
{
    auto target = findClip(targetId);
    if (!target.isValid() || !source.isValid() || target[id] == source[id]) return false;
    const auto targetKind = kindOf(target.getParent());
    const bool pictures = sourceKind != LayerKind::audio && targetKind != LayerKind::audio;
    juce::StringArray pasted; // The settings pasted (their keyframes go with them).
    // Clip Effects: the settings both kinds have.
    {
        const auto from = TimingLooks::read(source.getChildWithName(Look), defaultLookFor(sourceKind));
        auto look = clipLook(target);
        bool any = false;
        for (const auto& control : lookControls)
            if (TimingLooks::appliesTo(control, targetKind) && TimingLooks::appliesTo(control, sourceKind))
            {
                control.ref(look) = control.get(from);
                pasted.add(control.id);
                any = true;
            }
        if (sourceKind == LayerKind::text && targetKind == LayerKind::text) look.fontChoice = from.fontChoice;
        if (any || targetKind == LayerKind::text) setClipLook(targetId, look);
    }
    const auto copyProperty = [&](const juce::Identifier& property, const juce::var& fallback)
    {
        const auto value = source.getProperty(property, fallback);
        if (target.getProperty(property, fallback) != value) target.setProperty(property, value, &undo);
    };
    // Position (any picture).
    if (pictures)
    {
        for (const auto& setting : Placement::settings())
        {
            copyProperty(juce::Identifier(setting.id), setting.neutral);
            pasted.add(setting.id);
        }
        copyProperty(flipX, false);
        copyProperty(flipY, false);
    }
    // Fades (any clip).
    copyProperty(fadeIn, 0.0);
    copyProperty(fadeOut, 0.0);
    // Video to video: the key and the fit.
    if (sourceKind == LayerKind::video && targetKind == LayerKind::video)
    {
        setClipChromaKey(targetId, clipChromaKey(source));
        pasted.addArray(ClipKeys::keySettings());
        copyProperty(fit, "fill");
    }
    // Audio to audio: the volume.
    if (sourceKind == LayerKind::audio && targetKind == LayerKind::audio) copyProperty(gain, 1.0f);
    // The keyframes of what was pasted: the source's (none: the target's go too).
    auto keys = target.getChildWithName(Keys);
    if (keys.isValid())
        for (int i = keys.getNumChildren(); --i >= 0;)
            if (pasted.contains(keys.getChild(i)[param].toString())) keys.removeChild(i, &undo);
    for (const auto& track : source.getChildWithName(Keys))
    {
        if (!pasted.contains(track[param].toString())) continue;
        if (!keys.isValid())
        {
            keys = juce::ValueTree(Keys);
            target.appendChild(keys, &undo);
        }
        keys.appendChild(track.createCopy(), &undo);
    }
    if (keys.isValid() && keys.getNumChildren() == 0) target.removeChild(keys, &undo);
    return true;
}

// --- Quantize -----------------------------------------------------------------------------------------------

int TimingProject::closeGap(const juce::String& layerId, double at)
{
    const auto layer = findLayer(layerId);
    if (!layer.isValid() || !(at >= 0.0)) return 0;
    double next = -1.0;
    for (const auto& clip : layer)
        if (const double s = timeOf(clip, start); s >= at - 1.0e-9 && (next < 0.0 || s < next)) next = s;
    const double delta = next - at;
    if (next < 0.0 || delta < 1.0e-9) return 0;
    juce::StringArray following;
    for (const auto& clip : layer)
        if (timeOf(clip, start) >= next - 1.0e-9) following.add(clip[id].toString());
    std::set<juce::String> followed;
    int moved = 0;
    const auto shift = [&](const juce::String& clipId)
    {
        const auto clip = findClip(clipId);
        const double s = timeOf(clip, start);
        if (s < 0.0) return;
        const bool ends = (bool)clip[endSet] && timeOf(clip, end) >= 0.0;
        setClipTiming(clipId, juce::jmax(0.0, s - delta), ends ? timeOf(clip, end) - delta : -1.0);
        ++moved;
    };
    for (const auto& clipId : following)
    {
        shift(clipId);
        // Its linked clips (a video's sound) move with it.
        for (const auto& other : linkedClips(clipId))
            if (!following.contains(other) && followed.insert(other).second) shift(other);
    }
    return moved;
}

int TimingProject::quantizeClips(const juce::StringArray& clipIds, double offset, double step)
{
    if (!(step > 0.0) || !std::isfinite(offset)) return 0;
    BeatGrid grid; // Core/BeatGrid.h: the same snap as every product's.
    grid.bpm = 60.0 / step;
    grid.offset = offset;
    const auto toGrid = [&](double t) { return grid.snap(t, step); };
    int moved = 0;
    std::set<juce::String> followed;
    for (const auto& clipId : clipIds)
    {
        const auto clip = findClip(clipId);
        if (!clip.isValid()) continue;
        const double clipStart = timeOf(clip, start);
        if (clipStart < 0.0) continue;
        const double newStart = toGrid(clipStart);
        double newEnd = -1.0;
        if ((bool)clip[endSet] && timeOf(clip, end) >= 0.0)
        {
            newEnd = toGrid(timeOf(clip, end));
            if (newEnd <= newStart + 1.0e-6) newEnd = newStart + step;
        }
        if (std::abs(newStart - clipStart) < 1.0e-9 && (newEnd < 0.0 || std::abs(newEnd - timeOf(clip, end)) < 1.0e-9)) continue;
        setClipTiming(clipId, newStart, newEnd);
        ++moved;
        // Its linked clips move with it (by as much as it moved).
        for (const auto& other : linkedClips(clipId))
        {
            if (clipIds.contains(other) || !followed.insert(other).second) continue;
            const auto partnerClip = findClip(other);
            const double otherStart = timeOf(partnerClip, start);
            if (otherStart < 0.0) continue;
            const double delta = newStart - clipStart;
            const bool ends = (bool)partnerClip[endSet];
            setClipTiming(other, juce::jmax(0.0, otherStart + delta), ends ? timeOf(partnerClip, end) + delta : -1.0);
        }
    }
    return moved;
}

int TimingProject::timeOrderIndex(const juce::ValueTree& layer, double clipStart) const
{
    // Before the first clip that starts later (or is untimed); untimed: at the end.
    if (clipStart < 0.0) return layer.getNumChildren();
    for (int i = 0; i < layer.getNumChildren(); ++i)
        if (const double other = timeOf(layer.getChild(i), start); other < 0.0 || other > clipStart) return i;
    return layer.getNumChildren();
}

bool TimingProject::moveClipToLayer(const juce::String& clipId, const juce::String& layerId)
{
    return moveClipsToLayer({ clipId }, layerId);
}

bool TimingProject::moveClipsToLayer(const juce::StringArray& clipIds, const juce::String& layerId)
{
    auto target = findLayer(layerId);
    if (!target.isValid()) return false;
    // The clips that can go: on another layer of the target's kind.
    juce::StringArray going;
    for (const auto& clipId : clipIds)
        if (const auto clip = findClip(clipId); clip.isValid() && clip.getParent() != target
                                                && kindOf(clip.getParent()) == kindOf(target))
            going.addIfNotAlreadyThere(clipId);
    // A transition goes with them when every clip it touches is going: a
    // clip's own entrance or exit, or the cut between two clips moved
    // together. Any other touching one stays behind, and is removed (its
    // other clip is still on the old layer).
    auto transitions = getTransitions();
    for (int i = transitions.getNumChildren(); --i >= 0;)
    {
        auto transition = transitions.getChild(i);
        const auto fromClip = transition[from].toString(), toClip = transition[to].toString();
        if (!going.contains(fromClip) && !going.contains(toClip)) continue;
        const bool fromGoes = fromClip.isEmpty() || going.contains(fromClip), toGoes = toClip.isEmpty() || going.contains(toClip);
        if (fromGoes && toGoes) transition.setProperty(TimingIds::layer, layerId, &undo);
        else transitions.removeChild(i, &undo);
    }
    for (const auto& clipId : going)
    {
        auto clip = findClip(clipId);
        clip.getParent().removeChild(clip, &undo);
        target.addChild(clip, timeOrderIndex(target, timeOf(clip, start)), &undo);
    }
    return going.size() == clipIds.size();
}

void TimingProject::moveClip(const juce::String& clipId, int newIndex)
{
    auto clip = findClip(clipId);
    if (!clip.isValid()) return;
    auto layer = clip.getParent();
    const int current = layer.indexOf(clip);
    newIndex = juce::jlimit(0, layer.getNumChildren() - 1, newIndex);
    if (newIndex != current) layer.moveChild(current, newIndex, &undo);
}

void TimingProject::setClipTiming(const juce::String& clipId, double newStart, double newEnd)
{
    auto clip = findClip(clipId);
    if (!clip.isValid()) return;
    if (!std::isfinite(newStart) || newStart < 0.0) newStart = -1.0;
    if (!std::isfinite(newEnd) || newEnd < 0.0 || newStart < 0.0) newEnd = -1.0;
    if (newEnd >= 0.0) newEnd = juce::jmax(newEnd, newStart + 0.01);
    if ((double)clip[start] != newStart) clip.setProperty(start, newStart, &undo);
    if ((double)clip[end] != newEnd) clip.setProperty(end, newEnd, &undo);
    if ((bool)clip[endSet] != (newEnd >= 0.0)) clip.setProperty(endSet, newEnd >= 0.0, &undo);
}

void TimingProject::setClipProperty(const juce::String& clipId, const juce::Identifier& property, const juce::var& value)
{
    if (auto clip = findClip(clipId); clip.isValid() && clip[property] != value) clip.setProperty(property, value, &undo);
}

LookParams TimingProject::clipLook(const juce::ValueTree& clip) const
{
    const auto layerKind = kindOf(clip.getParent());
    const auto look = TimingLooks::read(clip.getChildWithName(Look), defaultLookFor(layerKind));
    // Visualizers are a visualizer track's: a lyric chunk or a video clip
    // from before visualizer tracks no longer draws them.
    return layerKind == LayerKind::visualizer ? look : TimingLooks::withoutVisualizers(look);
}

void TimingProject::setClipLook(const juce::String& clipId, const LookParams& look)
{
    auto clip = findClip(clipId);
    if (!clip.isValid()) return;
    auto node = clip.getChildWithName(Look);
    if (!node.isValid())
    {
        node = juce::ValueTree(Look);
        clip.appendChild(node, &undo);
    }
    // (A video or visualizer clip's own grade too.)
    const bool graded = TimingLooks::hasOwnGrade(kindOf(clip.getParent()));
    TimingLooks::write(node, look, defaultLookFor(kindOf(clip.getParent())), &undo, [graded](const LookControl& control)
    {
        return TimingLooks::isClipControl(control) || (graded && TimingLooks::isClipGradeControl(control));
    });
}

void TimingProject::setClipControl(const juce::String& clipId, const LookControl& control, float value)
{
    auto clip = findClip(clipId);
    if (!clip.isValid()) return;
    if (!TimingLooks::isClipControl(control)
        && !(TimingLooks::isClipGradeControl(control) && TimingLooks::hasOwnGrade(kindOf(clip.getParent()))))
        return;
    auto look = clipLook(clip);
    control.ref(look) = value;
    setClipLook(clipId, look);
}

void TimingProject::setClipFont(const juce::String& clipId, int fontChoice)
{
    auto clip = findClip(clipId);
    if (!clip.isValid()) return;
    auto look = clipLook(clip);
    look.fontChoice = FontLibrary::clampChoice(fontChoice);
    setClipLook(clipId, look);
}

juce::StringArray TimingProject::splitClips(const juce::StringArray& ids, const TimingSnapshot& snapshot, double time)
{
    juce::StringArray made;
    std::map<juce::String, juce::String> second; // A clip's id: its second piece's.
    for (const auto& clipId : ids)
    {
        auto clip = findClip(clipId);
        if (!clip.isValid() || second.count(clipId) > 0) continue;
        const auto layerKind = kindOf(clip.getParent());
        if (!TimingNames::usesMedia(layerKind) && layerKind != LayerKind::visualizer) continue;
        const ClipView* view = nullptr;
        for (const auto& layer : snapshot.layers)
            if (const int index = layer.clipIndex(clipId); index >= 0) view = &layer.clips[(size_t)index];
        if (view == nullptr || time <= view->start + 0.02 || time >= view->end - 0.02) continue;
        const auto* mediaView = snapshot.mediaOf(*view);
        const double mediaDuration = mediaView != nullptr ? mediaView->info.duration : 0.0;
        const double into = mediaDuration > 0.0 ? view->sourceTimeAt(time, mediaDuration) : view->in + (time - view->start) * view->speed;
        const double local = time - view->start;
        // The second piece: a copy, from here on.
        auto piece = clip.createCopy();
        const auto pieceId = newId();
        piece.setProperty(id, pieceId, nullptr);
        if (TimingNames::usesMedia(layerKind)) piece.setProperty(TimingIds::in, into, nullptr);
        piece.setProperty(start, time, nullptr);
        // It ends where the clip ended (a set end, even if the clip's followed the next clip).
        piece.setProperty(end, view->end, nullptr);
        piece.setProperty(endSet, true, nullptr);
        piece.removeProperty(fadeIn, nullptr);
        // Its keyframes from here (the value here becomes its first key).
        if (auto keys = piece.getChildWithName(Keys); keys.isValid())
        {
            const auto tracks = clipKeys(clip);
            for (auto track : keys)
            {
                float here = 0.0f;
                for (const auto& known : tracks)
                    if (known.param == track[param].toString()) here = known.valueAt(local);
                for (int i = track.getNumChildren(); --i >= 0;)
                {
                    auto key = track.getChild(i);
                    const double moved = timeOf(key, TimingIds::time, 0.0) - local;
                    if (moved < 0.005) track.removeChild(i, nullptr);
                    else key.setProperty(TimingIds::time, moved, nullptr);
                }
                juce::ValueTree first(Key);
                first.setProperty(TimingIds::time, 0.0, nullptr);
                first.setProperty(value, here, nullptr);
                track.addChild(first, 0, nullptr);
            }
        }
        auto layer = clip.getParent();
        layer.addChild(piece, layer.indexOf(clip) + 1, &undo);
        // The first piece ends here (it no longer fades out: the second does).
        setClipTiming(clipId, view->start, time);
        if (clip.hasProperty(fadeOut)) clip.removeProperty(fadeOut, &undo);
        // A transition out of it goes with the second piece.
        for (auto transition : getTransitions())
            if (transition[from].toString() == clipId) transition.setProperty(from, pieceId, &undo);
        second[clipId] = pieceId;
        made.add(pieceId);
    }
    // Linked clips split together stay linked: the second pieces with each other.
    for (const auto& [original, pieceId] : second)
    {
        auto piece = findClip(pieceId);
        const auto partnerId = piece[partner].toString();
        if (const auto found = second.find(partnerId); found != second.end()) piece.setProperty(partner, found->second, &undo);
        juce::ignoreUnused(original);
    }
    return made;
}

std::vector<juce::String> TimingProject::subdivideClip(const juce::String& clipId, std::vector<double> cuts)
{
    auto clip = findClip(clipId);
    if (!clip.isValid() || kindOf(clip.getParent()) != LayerKind::video) return { clipId };
    const auto item = findMedia(clip[media].toString());
    const double mediaDuration = mediaInfo(item).duration;
    const double in = juce::jmax(0.0, timeOf(clip, TimingIds::in, 0.0));
    const double out = timeOf(clip, TimingIds::out, -1.0);
    const double last = out >= 0.0 ? juce::jmin(out, mediaDuration) : mediaDuration;
    // Cuts strictly inside the clip, in order, each piece at least a frame long.
    std::sort(cuts.begin(), cuts.end());
    std::vector<double> inside;
    for (const auto cut : cuts)
        if (std::isfinite(cut) && cut > in + 0.02 && cut < last - 0.02 && (inside.empty() || cut > inside.back() + 0.02))
            inside.push_back(cut);
    if (inside.empty()) return { clipId };

    auto layer = clip.getParent();
    const int index = layer.indexOf(clip);
    const double speedValue = juce::jmax(0.01, (double)clip.getProperty(speed, 1.0));
    const double clipStart = timeOf(clip, start);
    const bool timed = clipStart >= 0.0;
    const double clipEnd = timeOf(clip, end);
    std::vector<juce::String> pieces { clipId };
    std::vector<double> bounds { in };
    bounds.insert(bounds.end(), inside.begin(), inside.end());
    bounds.push_back(out >= 0.0 ? out : -1.0);
    // The clip itself becomes the first piece.
    clip.setProperty(TimingIds::out, bounds[1], &undo);
    if (timed && (bool)clip[endSet]) setClipTiming(clipId, clipStart, -1.0);
    for (size_t k = 1; k + 1 < bounds.size(); ++k)
    {
        auto piece = clip.createCopy();
        const auto pieceId = newId();
        piece.setProperty(id, pieceId, nullptr);
        piece.setProperty(TimingIds::in, bounds[k], nullptr);
        piece.setProperty(TimingIds::out, bounds[k + 1], nullptr);
        // Timed, the pieces follow on where the clip played them, so the
        // video looks as it did until it is timed again.
        const double pieceStart = timed ? clipStart + (bounds[k] - in) / speedValue : -1.0;
        piece.setProperty(start, pieceStart, nullptr);
        const bool lastPiece = k + 2 == bounds.size();
        piece.setProperty(end, lastPiece && timed ? clipEnd : -1.0, nullptr);
        piece.setProperty(endSet, lastPiece && timed && clipEnd >= 0.0, nullptr);
        layer.addChild(piece, index + (int)k, &undo);
        pieces.push_back(pieceId);
    }
    // A transition out of the clip (to the next, or to nothing) now leaves its last piece.
    for (auto transition : getTransitions())
        if (transition[from].toString() == clipId) transition.setProperty(from, pieces.back(), &undo);
    return pieces;
}

// --- Keyframes -----------------------------------------------------------------------------------------

std::vector<KeyTrack> TimingProject::clipKeys(const juce::ValueTree& clip)
{
    std::vector<KeyTrack> tracks;
    for (const auto& node : clip.getChildWithName(Keys))
    {
        if (!node.hasType(Track)) continue;
        KeyTrack track;
        track.param = node[param].toString();
        if (!ClipKeys::isClipSetting(track.param))
        {
            track.control = findControl(track.param);
            if (track.control == nullptr || !ClipKeys::keyable(*track.control)) continue;
        }
        // (A key whose value is not a number has the setting's default.)
        const float fallback = track.control != nullptr ? track.control->defaultValue : ClipKeys::neutral(track.param);
        for (const auto& key : node)
            if (key.hasType(Key))
                track.keys.push_back({ juce::jmax(0.0, timeOf(key, TimingIds::time, 0.0)), numberOf(key, value, fallback) });
        std::sort(track.keys.begin(), track.keys.end(), [](const Keyframe& a, const Keyframe& b) { return a.time < b.time; });
        if (!track.keys.empty()) tracks.push_back(std::move(track));
    }
    return tracks;
}

bool TimingProject::isKeyed(const juce::ValueTree& clip, const juce::String& wanted)
{
    for (const auto& node : clip.getChildWithName(Keys))
        if (node[param].toString() == wanted && node.getNumChildren() > 0) return true;
    return false;
}

void TimingProject::setClipKey(const juce::String& clipId, const juce::String& wanted, double time, float newValue)
{
    auto clip = findClip(clipId);
    if (!clip.isValid()) return;
    time = juce::jmax(0.0, time);
    auto keys = clip.getChildWithName(Keys);
    if (!keys.isValid())
    {
        keys = juce::ValueTree(Keys);
        clip.appendChild(keys, &undo);
    }
    juce::ValueTree track;
    for (auto node : keys)
        if (node[param].toString() == wanted) track = node;
    if (!track.isValid())
    {
        track = juce::ValueTree(Track);
        track.setProperty(param, wanted, nullptr);
        keys.appendChild(track, &undo);
    }
    for (auto key : track)
        if (std::abs(timeOf(key, TimingIds::time, -1.0) - time) < 0.01)
        {
            key.setProperty(value, newValue, &undo);
            return;
        }
    // In time order.
    int index = track.getNumChildren();
    for (int i = 0; i < track.getNumChildren(); ++i)
        if (timeOf(track.getChild(i), TimingIds::time, 0.0) > time) { index = i; break; }
    juce::ValueTree key(Key);
    key.setProperty(TimingIds::time, time, nullptr);
    key.setProperty(value, newValue, nullptr);
    track.addChild(key, index, &undo);
}

void TimingProject::removeClipKey(const juce::String& clipId, const juce::String& wanted, double time)
{
    auto keys = findClip(clipId).getChildWithName(Keys);
    for (auto track : keys)
        if (track[param].toString() == wanted)
            for (int i = track.getNumChildren(); --i >= 0;)
                if (std::abs(timeOf(track.getChild(i), TimingIds::time, -1.0) - time) < 0.01) track.removeChild(i, &undo);
}

void TimingProject::stopKeying(const juce::String& clipId, const juce::String& wanted, float keptValue)
{
    auto clip = findClip(clipId);
    auto keys = clip.getChildWithName(Keys);
    for (int i = keys.getNumChildren(); --i >= 0;)
        if (keys.getChild(i)[param].toString() == wanted) keys.removeChild(i, &undo);
    if (ClipKeys::isClipSetting(wanted)) setClipProperty(clipId, juce::Identifier(wanted), keptValue);
    else if (const auto* control = findControl(wanted)) setClipControl(clipId, *control, keptValue);
}

void TimingProject::moveKeysAt(const juce::String& clipId, double from, double to)
{
    if (std::abs(juce::jmax(0.0, to) - from) < 1.0e-9) return;
    moveKeys(keysAt(clipId, from), to, true);
}

std::vector<juce::ValueTree> TimingProject::keysAt(const juce::String& clipId, double time) const
{
    std::vector<juce::ValueTree> found;
    for (const auto& track : findClip(clipId).getChildWithName(Keys))
    {
        juce::ValueTree nearest;
        double distance = 0.01;
        for (const auto& key : track)
            if (const double d = std::abs(timeOf(key, TimingIds::time, -1.0) - time); d < distance)
            {
                distance = d;
                nearest = key;
            }
        if (nearest.isValid()) found.push_back(nearest);
    }
    return found;
}

void TimingProject::moveKeys(const std::vector<juce::ValueTree>& keys, double to, bool replacing)
{
    to = juce::jmax(0.0, to);
    for (auto moving : keys)
    {
        auto track = moving.getParent();
        if (!track.isValid()) continue;
        if (replacing)
            for (int i = track.getNumChildren(); --i >= 0;)
                if (track.getChild(i) != moving && std::abs(timeOf(track.getChild(i), TimingIds::time, -1.0) - to) < 0.01)
                    track.removeChild(i, &undo);
        moving.setProperty(TimingIds::time, to, &undo);
        // Kept in time order.
        int index = track.getNumChildren() - 1;
        for (int i = 0; i < track.getNumChildren(); ++i)
            if (track.getChild(i) != moving && timeOf(track.getChild(i), TimingIds::time, 0.0) > to)
            {
                index = i;
                break;
            }
        const int now = track.indexOf(moving);
        if (index > now) --index; // (Counted with it still there.)
        if (index != now) track.moveChild(now, juce::jlimit(0, track.getNumChildren() - 1, index), &undo);
    }
}

void TimingProject::retimeClipKeys(const juce::String& clipId, const std::vector<KeyTrack>& original, double shift, double scale)
{
    if (scale <= 0.0) return;
    for (auto track : findClip(clipId).getChildWithName(Keys))
    {
        const auto known = std::find_if(original.begin(), original.end(), [&](const KeyTrack& k) { return k.param == track[param].toString(); });
        if (known == original.end() || known->keys.empty()) continue;
        std::vector<Keyframe> wanted;
        bool cut = false;
        for (const auto& key : known->keys)
        {
            const double at = key.time * scale - shift;
            if (at < 0.005) cut = true;
            else wanted.push_back({ at, key.value });
        }
        // Trimmed past its first keys: the value where it now starts is its first.
        if (cut) wanted.insert(wanted.begin(), Keyframe { 0.0, known->valueAt(shift / scale) });
        if (wanted.size() == (size_t)track.getNumChildren())
        {
            // As many as there are: each takes its new moment (nothing changes where they are already).
            for (int i = 0; i < track.getNumChildren(); ++i)
            {
                auto key = track.getChild(i);
                key.setProperty(TimingIds::time, wanted[(size_t)i].time, &undo);
                key.setProperty(value, wanted[(size_t)i].value, &undo);
            }
            continue;
        }
        track.removeAllChildren(&undo);
        for (const auto& key : wanted)
        {
            juce::ValueTree node(Key);
            node.setProperty(TimingIds::time, key.time, nullptr);
            node.setProperty(value, key.value, nullptr);
            track.appendChild(node, &undo);
        }
    }
}

void TimingProject::removeKeysAt(const juce::String& clipId, double time)
{
    const auto clip = findClip(clipId);
    std::vector<std::pair<juce::String, float>> emptied;
    for (auto track : clip.getChildWithName(Keys))
    {
        float there = 0.0f;
        bool removed = false;
        for (int i = track.getNumChildren(); --i >= 0;)
            if (std::abs(timeOf(track.getChild(i), TimingIds::time, -1.0) - time) < 0.01)
            {
                there = (float)track.getChild(i).getProperty(value, 0.0f);
                track.removeChild(i, &undo);
                removed = true;
            }
        if (removed && track.getNumChildren() == 0) emptied.emplace_back(track[param].toString(), there);
    }
    for (const auto& [setting, kept] : emptied) stopKeying(clipId, setting, kept);
}

LookParams TimingProject::keyedLook(const juce::ValueTree& clip, double timelineTime) const
{
    auto look = clipLook(clip);
    const double local = timelineTime - juce::jmax(0.0, timeOf(clip, start, 0.0));
    for (const auto& track : clipKeys(clip))
        if (track.control != nullptr) track.control->ref(look) = track.valueAt(local);
    return look;
}

float TimingProject::keyedPlacement(const juce::ValueTree& clip, const juce::String& wanted, double timelineTime) const
{
    const double local = timelineTime - juce::jmax(0.0, timeOf(clip, start, 0.0));
    for (const auto& track : clipKeys(clip))
        if (track.param == wanted) return track.valueAt(local);
    return (float)clip.getProperty(juce::Identifier(wanted), ClipKeys::neutral(wanted));
}

// --- Cut-outs (Masking) --------------------------------------------------------------------------------

bool TimingProject::isCutout(const juce::ValueTree& clip)
{
    return clip.getChildWithName(TimingIds::Mask).isValid() || clip.getChildWithName(TimingIds::Roto).isValid();
}

ChromaKeySettings TimingProject::clipChromaKey(const juce::ValueTree& clip)
{
    ChromaKeySettings key;
    const auto number = [&clip](const juce::Identifier& property, float fallback)
    {
        const float value = (float)(double)clip.getProperty(property, fallback);
        return std::isfinite(value) ? juce::jlimit(0.0f, 1.0f, value) : fallback;
    };
    key.on = (bool)clip.getProperty(keyOn, false);
    key.invert = (bool)clip.getProperty(keyInvert, false);
    if (const auto hex = clip[keyColour].toString(); hex.isNotEmpty())
        key.colour = juce::Colour((juce::uint32)hex.getHexValue64()).withAlpha((juce::uint8)255);
    key.tolerance = number(keyTolerance, key.tolerance);
    key.softness = number(keySoftness, key.softness);
    key.spill = number(keySpill, key.spill);
    return key;
}

void TimingProject::setClipChromaKey(const juce::String& clipId, const ChromaKeySettings& key)
{
    auto clip = findClip(clipId);
    if (!clip.isValid() || kindOf(clip.getParent()) != LayerKind::video) return;
    const ChromaKeySettings plain;
    // (Only what differs from a key's defaults is kept.)
    const auto keep = [&](const juce::Identifier& property, const juce::var& value, bool same)
    {
        if (same) { if (clip.hasProperty(property)) clip.removeProperty(property, &undo); }
        else if (clip[property] != value) clip.setProperty(property, value, &undo);
    };
    keep(keyOn, key.on, !key.on);
    keep(keyInvert, key.invert, !key.invert);
    keep(keyColour, key.colour.withAlpha((juce::uint8)255).toString(), key.colour.withAlpha((juce::uint8)255) == plain.colour);
    keep(keyTolerance, juce::jlimit(0.0f, 1.0f, key.tolerance), std::abs(key.tolerance - plain.tolerance) < 1.0e-6f);
    keep(keySoftness, juce::jlimit(0.0f, 1.0f, key.softness), std::abs(key.softness - plain.softness) < 1.0e-6f);
    keep(keySpill, juce::jlimit(0.0f, 1.0f, key.spill), std::abs(key.spill - plain.spill) < 1.0e-6f);
}

bool TimingProject::inScript(const juce::ValueTree& clip)
{
    if (!clip.hasType(Clip)) return false;
    const auto kind = kindOf(clip.getParent());
    return kind == LayerKind::text || (kind == LayerKind::video && !isCutout(clip));
}

juce::String TimingProject::cutOutClip(const juce::String& videoClipId, double shownEnd)
{
    const auto clip = findClip(videoClipId);
    if (!clip.isValid() || kindOf(clip.getParent()) != LayerKind::video) return {};
    const auto sourceLayer = clip.getParent();
    const double clipStart = timeOf(clip, start);
    const double clipEnd = clipStart >= 0.0 && shownEnd > clipStart ? shownEnd : -1.0;
    // The track right above, made for the cut-outs of this one, when the
    // moment is free there; else a video track of its own, right above.
    auto layers = getLayers();
    const int index = layers.indexOf(sourceLayer);
    juce::ValueTree target;
    if (const auto above = layers.getChild(index + 1);
        above.isValid() && kindOf(above) == LayerKind::video && above[cutoutOf].toString() == sourceLayer[id].toString())
    {
        bool free = true;
        for (const auto& other : above)
        {
            const double otherStart = timeOf(other, start);
            const double otherEnd = (bool)other[endSet] ? timeOf(other, end) : otherStart + 1.0e9;
            if (clipStart >= 0.0 && otherStart >= 0.0 && otherStart < (clipEnd > 0.0 ? clipEnd : clipStart + 1.0e9) && otherEnd > clipStart)
                free = false;
        }
        if (free) target = above;
    }
    if (!target.isValid())
    {
        target = findLayer(addLayer(LayerKind::video, sourceLayer[name].toString() + " cut-out", index + 1));
        target.setProperty(cutoutOf, sourceLayer[id].toString(), &undo);
    }
    auto copy = clip.createCopy();
    const auto copyId = newId();
    copy.setProperty(id, copyId, nullptr);
    // Linked to its clip: they move and trim together until unlinked.
    copy.setProperty(partner, videoClipId, nullptr);
    copy.setProperty(linked, true, nullptr);
    for (const auto& part : { TimingIds::Mask, TimingIds::Roto })
        if (auto old = copy.getChildWithName(part); old.isValid()) copy.removeChild(old, nullptr);
    juce::ValueTree edge(TimingIds::Mask);
    edge.setProperty(feather, 0.0015f, nullptr);
    copy.appendChild(edge, nullptr);
    copy.appendChild(juce::ValueTree(TimingIds::Roto), nullptr);
    if (clipEnd > 0.0)
    {
        copy.setProperty(end, clipEnd, nullptr);
        copy.setProperty(endSet, true, nullptr);
    }
    target.addChild(copy, timeOrderIndex(target, clipStart), &undo);
    return copyId;
}

Roto::Brush TimingProject::clipBrush(const juce::ValueTree& clip)
{
    Roto::Brush brush;
    const auto node = clip.getChildWithName(TimingIds::Roto);
    if (!node.isValid()) return brush;
    brush.baseTime = timeOf(node, base, -1.0);
    brush.spread = juce::jlimit(0.0f, 1.0f, (float)node.getProperty(spread, 0.5f));
    for (const auto& keyNode : node)
    {
        if (!keyNode.hasType(Key)) continue;
        Roto::Key key;
        key.time = juce::jmax(0.0, timeOf(keyNode, TimingIds::time, 0.0));
        for (const auto& strokeNode : keyNode)
        {
            if (!strokeNode.hasType(Stroke)) continue;
            auto stroke = Roto::Brush::strokeFromString(strokeNode[points].toString());
            stroke.keep = (bool)strokeNode.getProperty(keep, true);
            stroke.radius = juce::jlimit(0.0005f, 0.5f, (float)strokeNode.getProperty(radius, 0.03f));
            if (!stroke.points.empty()) key.strokes.push_back(std::move(stroke));
        }
        // Its cut as painted, while it is still these strokes' (and this spread's).
        const int w = (int)keyNode.getProperty(cutWidth, 0), h = (int)keyNode.getProperty(cutHeight, 0);
        if (keyNode.hasProperty(cut) && !key.strokes.empty()
            && keyNode[cutFor].toString() == juce::String::toHexString((juce::int64)Roto::cutSignature(key.strokes, brush.spread, w, h)))
            if (auto kept = Roto::cutFromString(keyNode[cut].toString(), w, h))
            {
                key.cut = kept;
                key.cutWidth = w;
                key.cutHeight = h;
            }
        if (!key.strokes.empty()) brush.keys.push_back(std::move(key));
    }
    std::stable_sort(brush.keys.begin(), brush.keys.end(), [](const Roto::Key& a, const Roto::Key& b) { return a.time < b.time; });
    return brush;
}

void TimingProject::addRotoStroke(const juce::String& clipId, double keyTime, const Roto::Stroke& stroke)
{
    auto clip = findClip(clipId);
    if (!clip.isValid() || stroke.points.empty()) return;
    auto node = clip.getChildWithName(TimingIds::Roto);
    if (!node.isValid())
    {
        node = juce::ValueTree(TimingIds::Roto);
        clip.appendChild(node, &undo);
    }
    if (!clip.getChildWithName(TimingIds::Mask).isValid())
    {
        juce::ValueTree edge(TimingIds::Mask);
        edge.setProperty(feather, 0.0015f, nullptr);
        clip.appendChild(edge, &undo);
    }
    // Painting replaces an outline drawn point by point (before the masking brush).
    if (auto edge = clip.getChildWithName(TimingIds::Mask); edge.getNumChildren() > 0) edge.removeAllChildren(&undo);
    juce::ValueTree keyNode;
    for (auto child : node)
        if (child.hasType(Key) && std::abs(timeOf(child, TimingIds::time, -1.0) - keyTime) < 1.0e-3) keyNode = child;
    if (!keyNode.isValid())
    {
        keyNode = juce::ValueTree(Key);
        keyNode.setProperty(TimingIds::time, keyTime, nullptr);
        node.appendChild(keyNode, &undo);
    }
    juce::ValueTree strokeNode(Stroke);
    strokeNode.setProperty(keep, stroke.keep, nullptr);
    strokeNode.setProperty(radius, stroke.radius, nullptr);
    strokeNode.setProperty(points, Roto::Brush::strokeToString(stroke), nullptr);
    keyNode.appendChild(strokeNode, &undo);
    // The first frame painted with the subject in it is where tracking starts.
    if (timeOf(node, base, -1.0) < 0.0 && stroke.keep) node.setProperty(base, keyTime, &undo);
}

void TimingProject::setRotoCut(const juce::String& clipId, double keyTime, const std::vector<juce::uint8>& matte, int width, int height)
{
    auto clip = findClip(clipId);
    auto node = clip.getChildWithName(TimingIds::Roto);
    if (!node.isValid() || width <= 0 || height <= 0 || matte.size() != (size_t)width * (size_t)height) return;
    const float spreadNow = juce::jlimit(0.0f, 1.0f, (float)node.getProperty(spread, 0.5f));
    for (auto keyNode : node)
    {
        if (!keyNode.hasType(Key) || std::abs(timeOf(keyNode, TimingIds::time, -1.0) - keyTime) >= 1.0e-3) continue;
        std::vector<Roto::Stroke> strokes;
        for (const auto& strokeNode : keyNode)
        {
            if (!strokeNode.hasType(Stroke)) continue;
            auto stroke = Roto::Brush::strokeFromString(strokeNode[points].toString());
            stroke.keep = (bool)strokeNode.getProperty(keep, true);
            stroke.radius = juce::jlimit(0.0005f, 0.5f, (float)strokeNode.getProperty(radius, 0.03f));
            if (!stroke.points.empty()) strokes.push_back(std::move(stroke));
        }
        keyNode.setProperty(cutWidth, width, nullptr);
        keyNode.setProperty(cutHeight, height, nullptr);
        keyNode.setProperty(cutFor, juce::String::toHexString((juce::int64)Roto::cutSignature(strokes, spreadNow, width, height)), nullptr);
        keyNode.setProperty(cut, Roto::cutToString(matte), nullptr);
        return;
    }
}

void TimingProject::clearRotoKey(const juce::String& clipId, double keyTime)
{
    auto clip = findClip(clipId);
    auto node = clip.getChildWithName(TimingIds::Roto);
    if (!node.isValid()) return;
    for (int i = node.getNumChildren(); --i >= 0;)
        if (std::abs(timeOf(node.getChild(i), TimingIds::time, -1.0) - keyTime) < 1.0e-3) node.removeChild(i, &undo);
    // The base gone: the next key with the subject painted in it.
    if (std::abs(timeOf(node, base, -1.0) - keyTime) < 1.0e-3)
    {
        double next = -1.0;
        for (const auto& key : clipBrush(clip).keys)
            if (std::any_of(key.strokes.begin(), key.strokes.end(), [](const Roto::Stroke& st) { return st.keep; }))
            {
                next = key.time;
                break;
            }
        if (next >= 0.0) node.setProperty(base, next, &undo);
        else node.removeProperty(base, &undo);
    }
}

void TimingProject::setRotoSpread(const juce::String& clipId, float value)
{
    auto clip = findClip(clipId);
    if (!clip.isValid()) return;
    auto node = clip.getChildWithName(TimingIds::Roto);
    if (!node.isValid())
    {
        node = juce::ValueTree(TimingIds::Roto);
        clip.appendChild(node, &undo);
    }
    node.setProperty(spread, juce::jlimit(0.0f, 1.0f, value), &undo);
}

void TimingProject::clearRoto(const juce::String& clipId)
{
    auto clip = findClip(clipId);
    auto node = clip.getChildWithName(TimingIds::Roto);
    if (!node.isValid()) return;
    node.removeAllChildren(&undo);
    node.removeProperty(base, &undo);
}

::Mask TimingProject::clipMask(const juce::ValueTree& clip)
{
    ::Mask mask;
    const auto node = clip.getChildWithName(TimingIds::Mask);
    if (!node.isValid()) return mask;
    mask.feather = juce::jlimit(0.0f, 0.2f, (float)node.getProperty(feather, mask.feather));
    mask.expand = juce::jlimit(-0.2f, 0.2f, (float)node.getProperty(expand, mask.expand));
    mask.invert = (bool)node.getProperty(invert, false);
    mask.smooth = (bool)node.getProperty(smooth, true);
    for (const auto& key : node)
        if (key.hasType(Key))
            mask.keys.push_back({ juce::jmax(0.0, timeOf(key, TimingIds::time, 0.0)), ::Mask::pointsFromString(key[points].toString()) });
    std::sort(mask.keys.begin(), mask.keys.end(), [](const MaskKey& a, const MaskKey& b) { return a.time < b.time; });
    return mask;
}

void TimingProject::setClipMask(const juce::String& clipId, const ::Mask& mask)
{
    auto clip = findClip(clipId);
    if (!clip.isValid()) return;
    if (clipMask(clip) == mask) return;
    auto node = clip.getChildWithName(TimingIds::Mask);
    if (!node.isValid())
    {
        node = juce::ValueTree(TimingIds::Mask);
        clip.appendChild(node, &undo);
    }
    node.setProperty(feather, mask.feather, &undo);
    node.setProperty(expand, mask.expand, &undo);
    node.setProperty(invert, mask.invert, &undo);
    node.setProperty(smooth, mask.smooth, &undo);
    node.removeAllChildren(&undo);
    for (const auto& key : mask.keys)
    {
        juce::ValueTree child(Key);
        child.setProperty(TimingIds::time, key.time, nullptr);
        child.setProperty(points, ::Mask::pointsToString(key.points), nullptr);
        node.appendChild(child, &undo);
    }
}

// --- Transitions -----------------------------------------------------------------------------------

juce::ValueTree TimingProject::findTransition(const juce::String& wanted) const { return findById(getTransitions(), Transition, wanted); }

juce::ValueTree TimingProject::findTransitionAt(const juce::String& layerId, const juce::String& fromClip, const juce::String& toClip) const
{
    for (const auto& transition : getTransitions())
        if (transition[TimingIds::layer].toString() == layerId && transition[from].toString() == fromClip
            && transition[to].toString() == toClip)
            return transition;
    return {};
}

juce::String TimingProject::addTransition(const juce::String& layerId, const juce::String& fromClip, const juce::String& toClip,
                                          TransitionKind transitionKind, double length)
{
    if (!findLayer(layerId).isValid() || (fromClip.isEmpty() && toClip.isEmpty())) return {};
    auto transition = findTransitionAt(layerId, fromClip, toClip);
    if (!transition.isValid())
    {
        transition = juce::ValueTree(Transition);
        transition.setProperty(id, newId(), &undo);
        transition.setProperty(TimingIds::layer, layerId, &undo);
        transition.setProperty(from, fromClip, &undo);
        transition.setProperty(to, toClip, &undo);
        transition.setProperty(amount, 1.0f, &undo);
        transition.setProperty(direction, 0.0f, &undo);
        getTransitions().appendChild(transition, &undo);
    }
    transition.setProperty(kind, TimingNames::transitionKind(transitionKind), &undo);
    transition.setProperty(duration, juce::jlimit(0.04, 8.0, length), &undo);
    return transition[id].toString();
}

void TimingProject::removeTransition(const juce::String& transitionId)
{
    if (auto transition = findTransition(transitionId); transition.isValid()) getTransitions().removeChild(transition, &undo);
}

void TimingProject::restoreTransition(const juce::ValueTree& copy, int index)
{
    auto transitions = getTransitions();
    if (!transitions.isValid() || !copy.isValid() || findTransition(copy[id].toString()).isValid()) return;
    transitions.addChild(copy.createCopy(), juce::jlimit(0, transitions.getNumChildren(), index), &undo);
}

void TimingProject::setTransitionProperty(const juce::String& transitionId, const juce::Identifier& property, const juce::var& value)
{
    if (auto transition = findTransition(transitionId); transition.isValid() && transition[property] != value)
        transition.setProperty(property, value, &undo);
}

// --- Project Design ----------------------------------------------------------------------------------

LookParams TimingProject::getDesign() const
{
    return TimingLooks::read(tree.getChildWithName(Design), TimingLooks::defaultDesign());
}

void TimingProject::setDesignControl(const LookControl& control, float value)
{
    if (!TimingLooks::isProjectControl(control)) return;
    auto design = getDesign();
    control.ref(design) = value;
    setDesign(design);
}

void TimingProject::setDesign(const LookParams& design)
{
    TimingLooks::write(tree.getChildWithName(Design), design, TimingLooks::defaultDesign(), &undo,
                       [](const LookControl& control) { return TimingLooks::isProjectControl(control); }, false);
}

// --- Drops and settings ------------------------------------------------------------------------------

std::vector<DropMarker> TimingProject::getDrops() const
{
    std::vector<DropMarker> drops;
    for (const auto& drop : tree.getChildWithName(Arrangement))
        if (drop.hasType(Drop))
            drops.push_back({ juce::jmax(0.0, timeOf(drop, TimingIds::time, 0.0)), juce::jlimit(0, 3, (int)drop[kind]) });
    std::sort(drops.begin(), drops.end(), [](const DropMarker& a, const DropMarker& b) { return a.time < b.time; });
    return drops;
}

void TimingProject::setDrops(const std::vector<DropMarker>& drops)
{
    if (getDrops() == drops) return;
    auto arrangement = tree.getChildWithName(Arrangement);
    arrangement.removeAllChildren(&undo);
    for (const auto& drop : drops)
    {
        juce::ValueTree node(Drop);
        node.setProperty(TimingIds::time, drop.time, nullptr);
        node.setProperty(kind, drop.kind, nullptr);
        arrangement.appendChild(node, &undo);
    }
}

juce::var TimingProject::getSetting(const juce::Identifier& setting, const juce::var& fallback) const
{
    return tree.getChildWithName(Settings).getProperty(setting, fallback);
}

void TimingProject::setSetting(const juce::Identifier& setting, const juce::var& value, bool undoable)
{
    auto settings = tree.getChildWithName(Settings);
    if (settings[setting] != value) settings.setProperty(setting, value, undoable ? &undo : nullptr);
}

void TimingProject::setUnseenSetting(const juce::Identifier& setting, const juce::var& value)
{
    auto settings = tree.getChildWithName(Settings);
    if (settings[setting] == value) return;
    // (Changed, so saved; but the snapshot made before it still shows the
    // project as it is, so it stands rather than being made again.)
    const bool current = snapshot != nullptr && snapshotVersion == editVersion;
    settings.setProperty(setting, value, nullptr);
    if (current) snapshotVersion = editVersion;
}

// --- The snapshot ------------------------------------------------------------------------------------

static void readPlacement(ClipView& view, const juce::ValueTree& clip)
{
    for (const auto& setting : Placement::settings())
        view.setPlacement(setting.id, numberOf(clip, juce::Identifier(setting.id), setting.neutral));
    view.flipX = (bool)clip[flipX];
    view.flipY = (bool)clip[flipY];
}

std::shared_ptr<const TimingSnapshot> TimingProject::getSnapshot(double songLength, std::shared_ptr<const CustomFontState> font,
                                                                  std::shared_ptr<const ColourLut> lut) const
{
    // (Also made again once the masking model is known not to run: its
    // cut-outs' plans then track by colours and motion.)
    const bool model = Roto::Model::usable();
    const bool sameInputs = snapshot != nullptr && snapshotSongLength == songLength && snapshotFont == font.get()
                            && snapshotLut == lut.get() && snapshotModel == model;
    if (sameInputs && snapshotVersion == editVersion) return snapshot;
    if (sameInputs && placementEdit.isValid())
    {
        // A drag cannot affect timing, links, masks or inherited looks.
        // Preserve the immutable snapshot an export may still be using.
        const int layer = snapshot->layerIndex(placementEdit.getParent()[id].toString());
        const int index = layer >= 0 ? snapshot->layers[(size_t)layer].clipIndex(placementEdit[id].toString()) : -1;
        if (index >= 0)
        {
            auto updated = std::make_shared<TimingSnapshot>(*snapshot);
            readPlacement(updated->layers[(size_t)layer].clips[(size_t)index], placementEdit);
            updated->version = snapshotVersion = editVersion;
            placementEdit = {};
            snapshot = std::move(updated);
            return snapshot;
        }
    }
    placementEdit = {};
    auto result = std::make_shared<TimingSnapshot>();
    result->version = result->mixRevision = editVersion;
    std::map<juce::String, int> mediaIndex;
    for (const auto& item : getMedia())
    {
        mediaIndex[item[id].toString()] = (int)result->media.size();
        result->media.push_back({ item[id].toString(), mediaFile(item), mediaInfo(item) });
        result->fastestFrameRate = juce::jmax(result->fastestFrameRate, result->media.back().info.frameRate);
    }
    result->design = getDesign();
    result->design.customFont = font;
    result->design.lut = lut;
    result->drops = getDrops();
    const auto settings = tree.getChildWithName(Settings);
    result->songGain = juce::jlimit(0.0f, 2.0f, numberOf(settings, "songGain", 1.0f));
    result->songEnd = timeOf(settings, "songEnd", -1.0);
    result->songSolo = (bool)getSetting("songSolo", false);

    // The project runs to the song's end, or to where it was cut off.
    double lastEnd = juce::jmax(0.0, result->songEnd > 0.0 ? juce::jmin(songLength, result->songEnd) : songLength);
    std::vector<std::pair<juce::ValueTree, LayerView>> layers;
    // Partners may live on later layers and may be untimed.
    std::map<juce::String, juce::ValueTree> clipsById;
    for (const auto& layer : getLayers())
    {
        for (const auto& clip : layer)
            if (clip.hasType(Clip)) clipsById.emplace(clip[id].toString(), clip);
        LayerView view;
        view.id = layer[id].toString();
        view.name = layer[name].toString();
        view.kind = kindOf(layer);
        view.visible = (bool)layer.getProperty(visible, true);
        view.solo = (bool)layer.getProperty(solo, false);
        view.locked = (bool)layer.getProperty(locked, false);
        view.opacity = juce::jlimit(0.0f, 1.0f, numberOf(layer, opacity, 1.0f));
        layers.emplace_back(layer, std::move(view));
    }
    for (auto& [layer, view] : layers)
    {
        std::vector<ClipView> timed;
        timed.reserve((size_t)layer.getNumChildren());
        int scriptIndex = 0;
        for (const auto& clip : layer)
        {
            if (!clip.hasType(Clip)) continue;
            ClipView c;
            c.id = clip[id].toString();
            c.scriptIndex = scriptIndex++;
            c.start = timeOf(clip, start);
            c.endSet = (bool)clip[endSet] && timeOf(clip, end) >= 0.0;
            c.end = c.endSet ? timeOf(clip, end) : -1.0;
            c.fadeIn = juce::jmax(0.0, (double)clip.getProperty(fadeIn, 0.0));
            c.fadeOut = juce::jmax(0.0, (double)clip.getProperty(fadeOut, 0.0));
            c.look = clipLook(clip);
            c.keys = clipKeys(clip);
            // (Keys of visualizers on a lyric chunk or a video clip, from before
            // visualizer tracks: they no longer draw any.)
            if (view.kind != LayerKind::visualizer)
                c.keys.erase(std::remove_if(c.keys.begin(), c.keys.end(), [](const KeyTrack& track)
                             { return track.control != nullptr && TimingLooks::isVisualizerPage(track.control->page); }),
                             c.keys.end());
            // Its placement (any picture: a video clip, a cut-out, a lyric chunk).
            readPlacement(c, clip);
            if (view.kind == LayerKind::visualizer) {} // (Its look and placement: all it has.)
            else if (view.kind == LayerKind::text)
            {
                c.text = clip[text].toString();
                c.section = clip[section].toString();
                c.marks = clip[marks].toString();
                LyricEvent event;
                event.text = c.text;
                event.startTime = c.start;
                event.index = c.scriptIndex;
                event.section = c.section;
                event.marks = c.marks;
                view.script.push_back(event);
            }
            else
            {
                const auto found = mediaIndex.find(clip[media].toString());
                c.media = found != mediaIndex.end() ? found->second : -1;
                c.in = juce::jmax(0.0, timeOf(clip, TimingIds::in, 0.0));
                c.out = timeOf(clip, TimingIds::out, -1.0);
                c.speed = juce::jlimit(0.05, 16.0, numberOf(clip, speed, 1.0));
                c.loop = (bool)clip[loop];
                c.gain = juce::jlimit(0.0f, 4.0f, numberOf(clip, gain, 1.0f));
                c.linked = (bool)clip[linked] && clipsById.count(clip[partner].toString()) != 0;
                c.fit = TimingNames::fit(clip[fit].toString());
                if (view.kind == LayerKind::video) c.key = clipChromaKey(clip);
                if (view.kind == LayerKind::video && isCutout(clip))
                {
                    c.cutout = true;
                    c.mask = clipMask(clip);
                }
            }
            if (c.start >= 0.0) timed.push_back(std::move(c));
        }
        std::stable_sort(timed.begin(), timed.end(), [](const ClipView& a, const ClipView& b) { return a.start < b.start; });
        // Each clip ends where the next starts, where its end was set (not
        // past the next), or when its media runs out (a lyric or a visualizer: never).
        for (size_t i = 0; i < timed.size(); ++i)
        {
            auto& c = timed[i];
            const double next = i + 1 < timed.size() ? timed[i + 1].start : infinite;
            double natural = infinite;
            if (TimingNames::usesMedia(view.kind) && !c.loop)
            {
                const double mediaDuration = c.media >= 0 ? result->media[(size_t)c.media].info.duration : 0.0;
                natural = clipSourceLength(c.in, c.out, mediaDuration) / c.speed;
                if (natural <= 1.0e-3) natural = 1.0; // Media of unknown length: a second.
            }
            c.end = c.endSet ? juce::jmin(c.end, next) : juce::jmin(next, c.start + natural);
            if (std::isfinite(c.end)) lastEnd = juce::jmax(lastEnd, c.end);
            lastEnd = juce::jmax(lastEnd, c.start + 1.0);
        }
        view.clips = std::move(timed);
    }
    // (Where each clip ended before the pass below: its cut-out's tracking keeps to that.)
    std::map<juce::String, double> timedEnds;
    for (const auto& [layer, view] : layers)
        for (const auto& c : view.clips) if (c.cutout) timedEnds[c.id] = c.end;
    // Lyrics (and looping clips) last until the project's end.
    for (auto& [layer, view] : layers)
        for (auto& c : view.clips)
        {
            if (!std::isfinite(c.end)) c.end = juce::jmax(lastEnd, c.start + 1.0);
            else if (c.end <= c.start) c.end = c.start + 1.0e-3;
            // Its fades fit in it.
            c.fadeIn = juce::jmin(c.fadeIn, c.length());
            c.fadeOut = juce::jmin(c.fadeOut, c.length() - c.fadeIn);
        }
    for (auto& [layer, view] : layers) result->layers.push_back(std::move(view));
    result->duration = lastEnd;

    // Transitions: at meeting points that still meet (clips moved apart
    // leave theirs unused), never longer than the clips they join.
    for (const auto& node : getTransitions())
    {
        const int layerIndex = result->layerIndex(node[TimingIds::layer].toString());
        if (layerIndex < 0) continue;
        const auto& layer = result->layers[(size_t)layerIndex];
        TransitionView view;
        view.id = node[id].toString();
        view.layer = layer.id;
        view.kind = TimingNames::transitionKind(node[kind].toString());
        view.amount = juce::jlimit(0.0f, 2.0f, numberOf(node, amount, 1.0f));
        view.direction = numberOf(node, direction, 0.0f);
        // Its colours: "slot:AARRGGBB" pairs (the kind's own where none is set).
        for (const auto& pair : juce::StringArray::fromTokens(node[colours].toString(), " ", ""))
        {
            const int slot = pair.upToFirstOccurrenceOf(":", false, false).getIntValue();
            if (slot >= 0 && slot < (int)view.colours.size() && pair.containsChar(':'))
                view.colours[(size_t)slot] = juce::Colour((juce::uint32)pair.fromFirstOccurrenceOf(":", false, false).getHexValue64());
        }
        view.timing = (TimingNames::TransitionTiming)juce::jlimit(0, (int)std::size(TimingNames::transitionTimingNames) - 1,
                                                                 (int)node.getProperty(timing, 0));
        view.fromClip = layer.clipIndex(node[from].toString());
        view.toClip = layer.clipIndex(node[to].toString());
        const bool wantsFrom = node[from].toString().isNotEmpty(), wantsTo = node[to].toString().isNotEmpty();
        if ((wantsFrom && view.fromClip < 0) || (wantsTo && view.toClip < 0) || (!wantsFrom && !wantsTo)) continue;
        const double length = juce::jmin(juce::jlimit(0.04, 8.0, timeOf(node, duration, 0.5)),
                                         longestTransition(layer, view.fromClip, view.toClip));
        if (view.fromClip >= 0 && view.toClip >= 0)
        {
            const auto& a = layer.clips[(size_t)view.fromClip];
            const auto& b = layer.clips[(size_t)view.toClip];
            if (std::abs(a.end - b.start) > 1.0e-3) continue; // They no longer meet.
            view.begin = b.start - length * 0.5;
            view.finish = b.start + length * 0.5;
        }
        else if (view.toClip >= 0)
        {
            const auto& b = layer.clips[(size_t)view.toClip];
            view.begin = b.start;
            view.finish = b.start + length;
        }
        else
        {
            const auto& a = layer.clips[(size_t)view.fromClip];
            view.begin = a.end - length;
            view.finish = a.end;
        }
        result->transitions.push_back(view);
    }

    // A cut-out's tracking: only the frames the clip shows, from its in point
    // for as long as its picture is shown: on the timeline, and on into a
    // transition out of it, which plays its picture on past its end (up to
    // half the transition: ClipView::sourceTimeAt). Not to the end of its
    // file, which a clip without an out point would otherwise be.
    for (auto& layer : result->layers)
        for (size_t i = 0; i < layer.clips.size(); ++i)
        {
            auto& c = layer.clips[i];
            if (!c.cutout || c.media < 0) continue;
            const auto& mediaView = result->media[(size_t)c.media];
            double last = c.out >= 0.0 ? juce::jmin(c.out, mediaView.info.duration) : mediaView.info.duration;
            const double end = timedEnds[c.id];
            if (!c.loop && std::isfinite(end) && end > c.start)
            {
                double shownUntil = end;
                for (const auto& transition : result->transitions)
                    if (transition.layer == layer.id && transition.fromClip == (int)i) shownUntil = juce::jmax(shownUntil, transition.finish);
                last = juce::jmin(last, c.in + (shownUntil - c.start) * c.speed + 0.05);
            }
            c.roto = Roto::makePlan(mediaView.file, mediaView.info, clipBrush(clipsById.at(c.id)), c.in, last);
        }

    snapshot = result;
    snapshotVersion = editVersion;
    snapshotModel = model;
    snapshotSongLength = songLength;
    snapshotFont = font.get();
    snapshotLut = lut.get();
    return snapshot;
}

// --- Files -------------------------------------------------------------------------------------------

std::unique_ptr<juce::XmlElement> TimingProject::toXml(const juce::File& projectFile) const
{
    auto xml = tree.createXml();
    if (xml == nullptr) return xml;
    const auto folder = projectFile.getParentDirectory();
    if (auto* media = xml->getChildByName(Media.toString()))
        for (auto* item : media->getChildWithTagNameIterator(Item.toString()))
        {
            item->removeAttribute(networkOffline.toString());
            if (projectFile == juce::File() || SafeFiles::isNetworkPath(item->getStringAttribute(path.toString()))) continue;
            const auto file = juce::File::isAbsolutePath(item->getStringAttribute(path.toString()))
                                  ? juce::File(item->getStringAttribute(path.toString())) : juce::File();
            // Forward slashes: the project opens on the Mac and on Windows.
            if (file != juce::File()) item->setAttribute(relative.toString(), file.getRelativePathFrom(folder).replaceCharacter('\\', '/'));
        }
    return xml;
}

int TimingProject::relinkMissingMedia(const juce::File& projectFile)
{
    if (projectFile == juce::File()) return 0;
    const auto folder = projectFile.getParentDirectory();
    if (SafeFiles::isNetworkPath(folder.getFullPathName())) return 0;
    int found = 0;
    for (auto item : getMedia())
    {
        if ((bool)item[networkOffline]) continue;
        const auto saved = item[relative].toString();
        if (saved.isEmpty() || SafeFiles::isNetworkPath(saved)) continue;
        const auto candidate = folder.getChildFile(saved.replaceCharacter('\\', '/'));
        const auto original = mediaFile(item);
        if (candidate == original || SafeFiles::isNetworkPath(candidate.getFullPathName()) || !candidate.existsAsFile()) continue;

        // Prefer a matching relative copy even when the original still
        // exists. For older projects compare against the original if
        // available. Never guess from a basename in an unrelated folder.
        auto expected = item[mediaStamp].toString();
        if (expected.isEmpty() && original.existsAsFile())
        {
            expected = sampleMedia(original);
            if (expected.isEmpty()) continue;
        }
        const auto actual = sampleMedia(candidate);
        if (actual.isEmpty() || (expected.isNotEmpty() && expected != actual)) continue;
        item.setProperty(path, candidate.getFullPathName(), nullptr);
        item.setProperty(mediaStamp, actual, nullptr);
        ++found;
    }
    return found;
}

void TimingProject::migrateSubjects(juce::ValueTree& loaded)
{
    // Subject layers (Masking before the masking brush: a subject followed the clip
    // it was lifted from) become video tracks of cut-out clips: each its
    // source clip's media, placement and timing, with its own look and outline.
    auto layers = loaded.getChildWithName(Layers);
    const auto findIn = [&](const juce::String& wanted) -> juce::ValueTree
    {
        for (const auto& layer : layers)
            for (const auto& clip : layer)
                if (clip.hasType(Clip) && clip[id].toString() == wanted) return clip;
        return {};
    };
    const auto mediaDuration = [&](const juce::String& mediaId)
    {
        for (const auto& item : loaded.getChildWithName(Media))
            if (item[id].toString() == mediaId) return (double)item.getProperty(duration, 0.0);
        return 0.0;
    };
    for (auto layer : layers)
    {
        if (kindOf(layer) != LayerKind::subject) continue;
        layer.setProperty(kind, TimingNames::layerKind(LayerKind::video), nullptr);
        layer.setProperty(cutoutOf, layer[source].toString(), nullptr);
        layer.removeProperty(source, nullptr);
        for (int i = layer.getNumChildren(); --i >= 0;)
        {
            auto clip = layer.getChild(i);
            const auto from = findIn(clip[source].toString());
            if (!from.isValid() || TimingProject::kindOf(from.getParent()) == LayerKind::subject)
            {
                layer.removeChild(i, nullptr);
                continue;
            }
            for (const auto& property : { media, TimingIds::in, out, speed, loop, fit, scale, x, y, angle, alpha, fadeIn, fadeOut, start, end, endSet })
                if (from.hasProperty(property)) clip.setProperty(property, from[property], nullptr);
                else clip.removeProperty(property, nullptr);
            clip.removeProperty(source, nullptr);
            clip.setProperty(partner, from[id].toString(), nullptr);
            clip.setProperty(linked, true, nullptr);
            // Where its clip ended (the next on its track, or its media's end): set, as it has a track of its own now.
            const double clipStart = timeOf(from, start);
            if (clipStart >= 0.0 && !(bool)from[endSet])
            {
                double shown = clipStart + clipSourceLength(timeOf(from, TimingIds::in, 0.0), timeOf(from, out, -1.0),
                                                            mediaDuration(from[media].toString()))
                                               / juce::jlimit(0.05, 16.0, (double)from.getProperty(speed, 1.0));
                for (const auto& other : from.getParent())
                    if (const double otherStart = timeOf(other, start); otherStart > clipStart) shown = juce::jmin(shown, otherStart);
                if (std::isfinite(shown) && shown > clipStart)
                {
                    clip.setProperty(end, shown, nullptr);
                    clip.setProperty(endSet, true, nullptr);
                }
            }
            if (!clip.getChildWithName(TimingIds::Mask).isValid()) clip.appendChild(juce::ValueTree(TimingIds::Mask), nullptr);
        }
    }
}

juce::Result TimingProject::fromXml(const juce::XmlElement& xml)
{
    if (!xml.hasTagName(TimingIds::TimingProject.toString()))
        return juce::Result::fail("It is not a Timing Lab project.");
    if (xml.getIntAttribute(TimingIds::version.toString()) > formatVersion)
        return juce::Result::fail("It was saved by a newer version of Timing Lab.");
    auto loaded = juce::ValueTree::fromXml(xml);
    if (!loaded.isValid()) return juce::Result::fail("It is damaged.");
    // Every part a project has, whatever the file left out.
    for (const auto& part : { Media, Layers, Transitions, Design, Arrangement, Settings })
        if (!loaded.getChildWithName(part).isValid()) loaded.appendChild(juce::ValueTree(part), nullptr);
    // Ids it lacks, and only the kinds of children each part has.
    std::set<juce::String> seen;
    std::function<void(juce::ValueTree)> mendIds = [&](juce::ValueTree node)
    {
        if (node.hasType(Item) || node.hasType(Layer) || node.hasType(Clip) || node.hasType(Transition))
        {
            auto own = node[id].toString();
            if (own.isEmpty() || seen.count(own) > 0)
            {
                own = newId();
                node.setProperty(id, own, nullptr);
            }
            seen.insert(own);
        }
        for (auto child : node) mendIds(child);
    };
    mendIds(loaded);
    for (auto item : loaded.getChildWithName(Media))
    {
        if (SafeFiles::isNetworkPath(item[path].toString())) item.setProperty(networkOffline, true, nullptr);
        else item.removeProperty(networkOffline, nullptr);
    }
    migrateSubjects(loaded);
    tree.copyPropertiesAndChildrenFrom(loaded, nullptr);
    tree.setProperty(TimingIds::version, formatVersion, nullptr);
    undo.clearUndoHistory();
    changed();
    return juce::Result::ok();
}

void TimingProject::reset()
{
    tree.copyPropertiesAndChildrenFrom(makeEmpty(), nullptr);
    undo.clearUndoHistory();
    changed();
}
