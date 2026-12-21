#include "TimingWindow.h"
#include "HoverHelp.h"
#include "LookAdvice.h"
#include "MediaService.h"
#include "PluginProcessor.h"

using namespace TimingIds;

// --- The context ---------------------------------------------------------------------------------------

TimingContext::TimingContext(LyricVSTAudioProcessor& owner, MediaService& mediaService, HoverHelp& helpLine)
    : processor(owner), project(owner.getProject()), media(mediaService), help(helpLine)
{
}

AppHost* TimingContext::host() const { return processor.getAppHost(); }

void TimingContext::selectClips(const juce::StringArray& clipIds)
{
    juce::StringArray kept;
    for (const auto& id : clipIds)
        if (project.findClip(id).isValid() && !kept.contains(id)) kept.add(id);
    // Linked clips are selected together (after those asked for: the first stays the one shown).
    for (int i = 0; i < kept.size(); ++i)
        for (const auto& other : project.linkedClips(kept[i])) kept.addIfNotAlreadyThere(other);
    juce::StringArray chosen;
    for (const auto& id : clipIds)
        if (kept.contains(id)) chosen.addIfNotAlreadyThere(id);
    if (kept == selectedClips && chosen == chosenClips && selectedTransition.isEmpty()) return;
    selectedClips = kept;
    chosenClips = chosen;
    selectedTransition.clear();
    processor.setEditingClips(chosenClips);
    changed();
}

void TimingContext::clickClip(const juce::String& clipId, const juce::ModifierKeys& mods, const juce::StringArray& range)
{
    if (mods.isCommandDown())
    {
        auto next = selectedClips;
        if (next.contains(clipId))
        {
            // Its linked clips go with it.
            next.removeString(clipId);
            for (const auto& other : project.linkedClips(clipId)) next.removeString(other);
        }
        else next.add(clipId);
        selectClips(next);
        anchorClip = clipId;
        return;
    }
    const auto from = range.contains(anchorClip) ? anchorClip : selectedClips[0];
    if (mods.isShiftDown() && from.isNotEmpty() && range.contains(from) && range.contains(clipId))
    {
        // The range, from the clip clicked last (it stays the one shown).
        const int a = range.indexOf(from), b = range.indexOf(clipId);
        juce::StringArray next { from };
        for (int i = juce::jmin(a, b); i <= juce::jmax(a, b); ++i)
            if (range[i] != from) next.add(range[i]);
        selectClips(next);
        anchorClip = from;
        return;
    }
    selectClips({ clipId });
    anchorClip = clipId;
}

void TimingContext::selectTransition(const juce::String& transitionId)
{
    if (transitionId == selectedTransition) return;
    selectedTransition = project.findTransition(transitionId).isValid() ? transitionId : juce::String();
    changed();
}

void TimingContext::clearSelection()
{
    if (selectedClips.isEmpty() && selectedTransition.isEmpty()) return;
    selectedClips.clear();
    chosenClips.clear();
    selectedTransition.clear();
    processor.setEditingClips({});
    changed();
}

void TimingContext::selectExactly(const juce::StringArray& clipIds)
{
    juce::StringArray kept;
    for (const auto& id : clipIds)
        if (project.findClip(id).isValid()) kept.addIfNotAlreadyThere(id);
    if (kept == selectedClips && kept == chosenClips && selectedTransition.isEmpty()) return;
    selectedClips = kept;
    chosenClips = kept;
    selectedTransition.clear();
    processor.setEditingClips(chosenClips);
    changed();
}

void TimingContext::pruneSelection()
{
    juce::StringArray kept;
    for (const auto& id : selectedClips)
        if (project.findClip(id).isValid()) kept.add(id);
    const bool transitionGone = selectedTransition.isNotEmpty() && !project.findTransition(selectedTransition).isValid();
    if (kept == selectedClips && !transitionGone) return;
    selectedClips = kept;
    juce::StringArray chosen;
    for (const auto& id : chosenClips)
        if (project.findClip(id).isValid()) chosen.add(id);
    chosenClips = chosen;
    if (transitionGone) selectedTransition.clear();
    processor.setEditingClips(chosenClips);
    changed();
}

juce::String TimingContext::getMediaLayer() const
{
    const auto layer = project.findLayer(mediaLayer);
    if (layer.isValid() && TimingProject::kindOf(layer) == LayerKind::video) return mediaLayer;
    const auto first = project.firstLayerOf(LayerKind::video);
    return first.isValid() ? first[id].toString() : juce::String();
}

void TimingContext::setMediaLayer(const juce::String& layerId)
{
    if (layerId == mediaLayer) return;
    mediaLayer = layerId;
    changed();
}

juce::String TimingContext::getPasteLayer() const
{
    // (A layer removed since: none.)
    return project.findLayer(pasteLayer).isValid() ? pasteLayer : juce::String();
}

void TimingContext::setPasteLayer(const juce::String& layerId)
{
    if (layerId == pasteLayer) return;
    pasteLayer = layerId;
    changed();
}

juce::String TimingContext::getLyricLayer() const { return processor.getLyricLayer(); }

void TimingContext::setLyricLayer(const juce::String& layerId)
{
    if (layerId == processor.getLyricLayer()) return;
    processor.showLyricLayer(layerId);
    changed();
}

double TimingContext::getPlayhead() const
{
    if (auto* app = host()) return app->getPlayPosition();
    return processor.getTransportSeconds();
}

void TimingContext::seek(double seconds)
{
    if (auto* app = host(); app != nullptr && !app->isRenderingExport())
        app->setPlayPosition(juce::jlimit(0.0, juce::jmax(0.0, app->getTimelineLength()), seconds));
    processor.setPreviewTime(seconds);
}

bool TimingContext::isPlaying() const
{
    auto* app = host();
    return app != nullptr && app->isPlaying();
}

double TimingContext::getLength() const
{
    if (auto* app = host()) return app->getTimelineLength();
    return processor.getSnapshot()->duration;
}

juce::String TimingContext::clipName(const juce::ValueTree& clip) const
{
    if (!clip.isValid()) return {};
    switch (TimingProject::kindOf(clip.getParent()))
    {
        case LayerKind::text:
        {
            const auto words = clip[text].toString().trim();
            return words.isNotEmpty() ? words : juce::String("(empty line)");
        }
        case LayerKind::visualizer:
        {
            // The visualizers it shows ("Spectrum + Level meters").
            const auto look = project.clipLook(clip);
            const auto value = LookAdvice::valuesOf(look);
            juce::StringArray shown;
            for (const auto& page : lookPages)
                if (TimingLooks::isVisualizerPage(page.page) && LookAdvice::pageOn(page, value) && !LookAdvice::pageBypassed(page, value))
                    shown.add(page.name);
            return shown.isEmpty() ? juce::String("Visualizer (none turned up)") : shown.joinIntoString(" + ");
        }
        case LayerKind::video:
        default:
        {
            const auto item = mediaOf(clip);
            const auto media = item.isValid() ? item[name].toString() : juce::String("(missing media)");
            return TimingProject::isCutout(clip) ? "Cut-out of " + media : media;
        }
    }
}

juce::ValueTree TimingContext::sourceOf(const juce::ValueTree& clip) const
{
    return clip;
}

juce::ValueTree TimingContext::mediaOf(const juce::ValueTree& clip) const
{
    const auto from = sourceOf(clip);
    if (!from.isValid()) return {};
    if (const auto kind = TimingProject::kindOf(from.getParent()); kind != LayerKind::video && kind != LayerKind::audio) return {};
    return project.findMedia(from[TimingIds::media].toString());
}

void TimingContext::notice(const juce::String& text) { help.showNotice(text); }

// --- Drawing -----------------------------------------------------------------------------------------------

namespace TimingUI
{
void drawKindMark(juce::Graphics& g, LayerKind kind, juce::Rectangle<float> box, juce::Colour colour)
{
    box = box.withSizeKeepingCentre(juce::jmin(box.getWidth(), box.getHeight()), juce::jmin(box.getWidth(), box.getHeight()));
    const float s = box.getWidth();
    g.setColour(colour);
    if (kind == LayerKind::text)
    {
        g.setFont(LyricTheme::ui(s * 0.9f, true));
        g.drawText("T", box, juce::Justification::centred, false);
        return;
    }
    if (kind == LayerKind::visualizer)
    {
        // A spectrum: bars rising from a baseline.
        const float heights[] { 0.45f, 0.8f, 1.0f, 0.65f, 0.35f };
        const float bar = s / 9.0f, base = box.getY() + s * 0.86f;
        for (int i = 0; i < 5; ++i)
        {
            const float h = s * 0.7f * heights[i];
            g.fillRect(box.getX() + s * 0.06f + (float)i * bar * 1.8f, base - h, bar, h);
        }
        g.fillRect(box.getX() + s * 0.02f, base + s * 0.04f, s * 0.96f, juce::jmax(1.0f, s * 0.06f));
        return;
    }
    if (kind == LayerKind::audio)
    {
        const float heights[] { 0.35f, 0.75f, 1.0f, 0.55f, 0.8f };
        const float bar = s / 9.0f;
        for (int i = 0; i < 5; ++i)
        {
            const float h = s * 0.8f * heights[i];
            g.fillRoundedRectangle(box.getX() + s * 0.06f + (float)i * bar * 1.8f, box.getCentreY() - h * 0.5f, bar, h, bar * 0.5f);
        }
        return;
    }
    const auto frame = box.reduced(s * 0.08f, s * 0.2f);
    if (kind == LayerKind::subject)
    {
        juce::Path outline;
        outline.addEllipse(frame.reduced(s * 0.06f, 0.0f));
        const float dashes[] { s * 0.16f, s * 0.11f };
        juce::Path dashed;
        juce::PathStrokeType(1.3f).createDashedStroke(dashed, outline, dashes, 2);
        g.fillPath(dashed);
        g.fillEllipse(juce::Rectangle<float>(s * 0.22f, s * 0.22f).withCentre(frame.getCentre()));
        return;
    }
    // A film frame: an outline with sprocket holes along its top and bottom.
    g.drawRoundedRectangle(frame, s * 0.08f, 1.3f);
    for (int i = 0; i < 3; ++i)
    {
        const float x = frame.getX() + frame.getWidth() * (0.2f + 0.3f * (float)i);
        g.fillRect(juce::Rectangle<float>(x - s * 0.04f, frame.getY() + s * 0.07f, s * 0.08f, s * 0.08f));
        g.fillRect(juce::Rectangle<float>(x - s * 0.04f, frame.getBottom() - s * 0.15f, s * 0.08f, s * 0.08f));
    }
}

// --- Tabs ------------------------------------------------------------------------------------------------

TabStrip::TabStrip(juce::StringArray tabTitles, juce::StringArray tabTips) : titles(std::move(tabTitles)), tips(std::move(tabTips))
{
    for (int i = 0; i < titles.size(); ++i)
    {
        details.add({});
        detailColours.add(LyricTheme::subtle);
    }
    setTitle(titles.joinIntoString(" / "));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setRepaintsOnMouseActivity(true);
}

void TabStrip::setCurrent(int index, bool notify)
{
    index = juce::jlimit(0, juce::jmax(0, titles.size() - 1), index);
    if (index == current) return;
    current = index;
    repaint();
    if (notify && onChange) onChange(current);
}

void TabStrip::setDetail(int index, const juce::String& text, juce::Colour colour)
{
    if (index < 0 || index >= details.size()) return;
    if (details[index] == text && detailColours[index] == colour) return;
    details.set(index, text);
    detailColours.set(index, colour);
    repaint();
}

namespace
{
juce::FontOptions tabFont(int level) { return level == 0 ? LyricTheme::Type::panelTitle() : LyricTheme::ui(level == 1 ? 12.0f : 11.0f, true); }
int tabGap(int level, bool group) { return (level == 0 ? 18 : level == 1 ? 12 : 8) + (group ? (level == 0 ? 16 : level == 1 ? 10 : 6) : 0); }
int tabStart(int level) { return level == 0 ? 14 : level == 1 ? 10 : 7; }
}

juce::String TabStrip::titleOf(int index, int atLevel) const
{
    return atLevel >= 3 && shortTitles[index].isNotEmpty() ? shortTitles[index] : titles[index];
}

int TabStrip::widthFor(int atLevel) const
{
    const auto font = tabFont(atLevel);
    int width = tabStart(atLevel);
    for (int i = 0; i < titles.size(); ++i)
    {
        width += juce::GlyphArrangement::getStringWidthInt(font, titleOf(i, atLevel)) + 4;
        if (details[i].isNotEmpty()) width += juce::GlyphArrangement::getStringWidthInt(LyricTheme::Type::caption(), details[i]) + 8;
        if (i + 1 < titles.size()) width += tabGap(atLevel, i + 1 == groupStart);
    }
    return width + 8;
}

int TabStrip::getIdealWidth() const { return widthFor(0); }

int TabStrip::level() const
{
    if (getWidth() <= 0) return 0;
    for (int atLevel = 0; atLevel < 3; ++atLevel)
        if (widthFor(atLevel) <= getWidth()) return atLevel;
    return shortTitles.isEmpty() ? 2 : 3;
}

juce::FontOptions TabStrip::titleFont() const { return tabFont(level()); }

int TabStrip::gap(int beforeTab) const { return tabGap(level(), beforeTab == groupStart); }

std::vector<juce::Rectangle<int>> TabStrip::tabAreas() const
{
    std::vector<juce::Rectangle<int>> areas;
    const auto font = titleFont();
    const int atLevel = level();
    int x = tabStart(atLevel);
    for (int i = 0; i < titles.size(); ++i)
    {
        int width = juce::GlyphArrangement::getStringWidthInt(font, titleOf(i, atLevel)) + 4;
        if (details[i].isNotEmpty()) width += juce::GlyphArrangement::getStringWidthInt(LyricTheme::Type::caption(), details[i]) + 8;
        areas.emplace_back(x - 6, 0, width + 12, getHeight());
        x += width + (i + 1 < titles.size() ? gap(i + 1) : 0);
    }
    return areas;
}

int TabStrip::tabAt(juce::Point<int> point) const
{
    const auto areas = tabAreas();
    for (size_t i = 0; i < areas.size(); ++i)
        if (areas[i].contains(point)) return (int)i;
    return -1;
}

void TabStrip::paint(juce::Graphics& g)
{
    const auto areas = tabAreas();
    for (int i = 0; i < titles.size(); ++i)
    {
        auto area = areas[(size_t)i].reduced(6, 0);
        const bool shown = i == current;
        g.setColour(shown ? LyricTheme::text : i == hover ? LyricTheme::text.withAlpha(0.85f) : LyricTheme::muted);
        const auto font = titleFont();
        g.setFont(font);
        const auto title = titleOf(i, level());
        const int titleWidth = juce::GlyphArrangement::getStringWidthInt(font, title) + 4;
        g.drawText(title, area.removeFromLeft(titleWidth), juce::Justification::centredLeft, false);
        if (details[i].isNotEmpty())
        {
            area.removeFromLeft(6);
            g.setColour(detailColours[i]);
            g.setFont(LyricTheme::Type::caption());
            g.drawText(details[i], area, juce::Justification::centredLeft, false);
        }
        if (shown)
        {
            g.setColour(LyricTheme::accent);
            const auto line = areas[(size_t)i].reduced(6, 0);
            g.fillRoundedRectangle((float)line.getX(), (float)getHeight() - 3.0f, (float)line.getWidth(), 2.0f, 1.0f);
        }
        // Between the tabs, a hair (between windows' tabs, a taller one).
        if (i + 1 < titles.size())
        {
            const bool group = i + 1 == groupStart;
            const int x = (areas[(size_t)i].getRight() + areas[(size_t)i + 1].getX()) / 2;
            g.setColour(group ? LyricTheme::borderStrong : LyricTheme::border);
            g.fillRect(x, getHeight() / 2 - (group ? 10 : 7), group ? 2 : 1, group ? 20 : 14);
        }
    }
}

void TabStrip::mouseMove(const juce::MouseEvent& e)
{
    const int over = tabAt(e.getPosition());
    if (over != hover)
    {
        hover = over;
        repaint();
    }
}

void TabStrip::mouseExit(const juce::MouseEvent&)
{
    hover = -1;
    repaint();
}

void TabStrip::mouseUp(const juce::MouseEvent& e)
{
    if (const int tab = tabAt(e.getPosition()); tab >= 0 && !e.mouseWasDraggedSinceMouseDown())
    {
        if (tab == current) return;
        current = tab;
        repaint();
        if (onChange) onChange(current);
    }
}

juce::String TabStrip::getTooltip()
{
    const auto mouse = getMouseXYRelative();
    const int tab = tabAt(mouse);
    return tab >= 0 && tab < tips.size() ? tips[tab] : juce::String();
}
}
