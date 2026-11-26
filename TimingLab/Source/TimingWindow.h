#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "LyricLookAndFeel.h"
#include "TimingProject.h"

class LyricVSTAudioProcessor;
class MediaService;
class HoverHelp;
class AppHost;

// The parts of Timing Lab's window (TIMING_LAB.md, "The window") share one
// TimingContext: the processor and its project, the media service (facts
// and thumbnails of the video files), the help line, and what is selected:
// the clips Clip Effects edits, the transition the Transitions tab shows,
// and the layers the two scripts show. A selection change is told to every
// part at once (a change message, sent synchronously); the project's own
// edits come from the project (TimingProject is a ChangeBroadcaster).
class TimingContext : public juce::ChangeBroadcaster
{
public:
    TimingContext(LyricVSTAudioProcessor& owner, MediaService& mediaService, HoverHelp& helpLine);

    LyricVSTAudioProcessor& processor;
    TimingProject& project;
    MediaService& media;
    HoverHelp& help;
    AppHost* host() const;

    // --- The selection -------------------------------------------------------------------
    // Clips, the first the one whose values the controls show.
    const juce::StringArray& getSelectedClips() const { return selectedClips; }
    juce::String getPrimaryClip() const { return selectedClips[0]; }
    bool isSelected(const juce::String& clipId) const { return selectedClips.contains(clipId); }
    // (Linked clips come with them: an audio clip and its video, a cut-out
    // and its clip. They move and trim together, but effects, looks and
    // Delete go to the clips chosen.)
    void selectClips(const juce::StringArray& clipIds);
    // The clips chosen, without the linked ones that came with them.
    const juce::StringArray& getChosenClips() const { return chosenClips; }
    // A click on a clip: alone; with Command (Ctrl on Windows), added or
    // taken out; with Shift, the clips of `range` (its layer's, in order)
    // from the clip clicked last to it.
    void clickClip(const juce::String& clipId, const juce::ModifierKeys& mods, const juce::StringArray& range = {});
    juce::String getSelectedTransition() const { return selectedTransition; }
    void selectTransition(const juce::String& transitionId);
    void clearSelection();
    // Lets go of what is gone (an undo took it away).
    void pruneSelection();
    // Exactly these clips selected and chosen (no linked clips added): what
    // is left selected after a delete, so Delete again takes it.
    void selectExactly(const juce::StringArray& clipIds);

    // --- The layers the scripts show -----------------------------------------------------
    // The media script's video layer (the first video layer, when none is chosen).
    juce::String getMediaLayer() const;
    void setMediaLayer(const juce::String& layerId);
    // The lyric script's text layer (the processor shows its script).
    juce::String getLyricLayer() const;
    void setLyricLayer(const juce::String& layerId);
    // The track pasted clips go onto (its name clicked on the timeline):
    // copies of its kind paste there. None: each onto its own layer.
    juce::String getPasteLayer() const;
    void setPasteLayer(const juce::String& layerId);

    // --- The playhead ----------------------------------------------------------------------
    double getPlayhead() const;
    void seek(double seconds);
    bool isPlaying() const;
    // The timeline's length: the song's, or to the last clip's end.
    double getLength() const;

    // --- What a clip is ----------------------------------------------------------------------
    // What the window calls a clip: its media's name (a cut-out's: "Cut-out of" it) or its words.
    juce::String clipName(const juce::ValueTree& clip) const;
    // A video or audio clip's media item.
    juce::ValueTree mediaOf(const juce::ValueTree& clip) const;
    // (Projects from before cut-outs had subject clips of other clips: now each clip is its own.)
    juce::ValueTree sourceOf(const juce::ValueTree& clip) const;

    // --- Asked of the window (TimingEditor sets these) ------------------------------------
    // Video files into a media script: the layer's (the one shown, without one) at
    // `index` (-1: the end); from `start` on the timeline, one after
    // another, when it is not below 0 (dropped on the timeline).
    std::function<void(const juce::Array<juce::File>& files, const juce::String& layerId, int index, double start)> importVideos;
    // A file chooser for videos, to go into a layer's script at `index`.
    std::function<void(const juce::String& layerId, int index)> chooseVideos;
    // Shows a tab of the Clip window (0 Clip Effects, 1 Transitions) or the
    // Project window (0 Project Design, 1 Masking).
    std::function<void(int)> showClipTab, showProjectTab;
    // The frame of its file a cut-out shows on the preview now (at the
    // timeline's moment `time`), when the preview has drawn that moment.
    std::function<bool(const juce::String& clipId, double time, juce::int64& frame)> shownFrameOf;
    // Masking: cuts a video clip's subject out (a cut-out: paints it) and opens Masking on it.
    std::function<void(const juce::String& clipId)> maskClip;
    // Key's eyedropper: the next click on the preview picks the selected
    // video clips' key colour from the clip there (Escape: not).
    std::function<void()> pickKeyColour;
    // The Looks library (applies to the selected clips; `save`: names and keeps the primary one's look).
    std::function<void(bool save)> openLooks;
    // Shows a script (0 lyric, 1 media).
    std::function<void(int)> showScript;
    // The media script's Subdivide Clips (on the selected clips).
    std::function<void()> openSubdivide;
    // A clip's settings copied (Copy settings), to paste onto others: a copy
    // of the clip's tree as it was, and its kind (invalid: none copied).
    juce::ValueTree copiedSettings;
    LayerKind copiedSettingsKind = LayerKind::video;
    juce::String copiedSettingsName;
    // Edit's clip commands: "cut", "copy", "paste", "duplicate", "quantize",
    // "split", "copySettings", "pasteSettings".
    std::function<void(const juce::String& command)> editClips;
    void notice(const juce::String& text);

private:
    juce::StringArray selectedClips, chosenClips;
    juce::String selectedTransition, pasteLayer;
    juce::String mediaLayer;
    juce::String anchorClip; // Where a Shift-click's range starts: the clip clicked last.
    void changed() { sendSynchronousChangeMessage(); }
};

// Drawing and wording shared by the window's parts.
namespace TimingUI
{
// What is dragged inside the window (DragAndDropContainer descriptions).
inline juce::String clipDrag(const juce::String& clipId) { return "clip:" + clipId; }
inline juce::String transitionDrag(TransitionKind kind) { return "transition:" + TimingNames::transitionKind(kind); }
// The id in a description of that kind ("clip", "transition"), or empty.
inline juce::String dragged(const juce::var& description, const juce::String& kind)
{
    const auto text = description.toString();
    return text.startsWith(kind + ":") ? text.fromFirstOccurrenceOf(":", false, false) : juce::String();
}

// 1:23.4 (or 1:23); hours when it is that long.
inline juce::String clock(double seconds, bool tenths = true)
{
    if (!std::isfinite(seconds)) seconds = 0.0;
    seconds = juce::jmax(0.0, seconds);
    const int whole = (int)seconds;
    juce::String text;
    if (whole >= 3600) text << whole / 3600 << ":" << juce::String((whole / 60) % 60).paddedLeft('0', 2);
    else text << whole / 60;
    text << ":" << juce::String(whole % 60).paddedLeft('0', 2);
    if (tenths) text << "." << juce::jlimit(0, 9, (int)((seconds - whole) * 10.0));
    return text;
}

// "2.5 s", or a clock past a minute.
inline juce::String length(double seconds)
{
    if (!std::isfinite(seconds) || seconds < 0.0) return "-";
    if (seconds >= 60.0) return clock(seconds, true);
    return juce::String(seconds, seconds < 10.0 ? 1 : 0) + " s";
}

// A panel's title (and a detail on the right) in a header row.
inline void drawPanelTitle(juce::Graphics& g, juce::Rectangle<int> header, const juce::String& title,
                           const juce::String& detail = {}, juce::Colour detailColour = LyricTheme::subtle)
{
    header = header.reduced(14, 0);
    const auto titleFont = LyricTheme::Type::panelTitle();
    g.setColour(LyricTheme::text);
    g.setFont(titleFont);
    const int titleWidth = juce::GlyphArrangement::getStringWidthInt(titleFont, title) + 12;
    g.drawText(title, header.removeFromLeft(titleWidth), juce::Justification::centredLeft, true);
    if (detail.isNotEmpty())
    {
        g.setColour(detailColour);
        g.setFont(LyricTheme::Type::caption());
        g.drawText(detail, header, juce::Justification::centredRight, true);
    }
}

// A picture drawn to fill `area` (cropped to its shape), rounded.
inline void drawPicture(juce::Graphics& g, const juce::Image& picture, juce::Rectangle<float> area, float corner = 4.0f)
{
    g.setColour(LyricTheme::canvas);
    g.fillRoundedRectangle(area, corner);
    if (!picture.isValid()) return;
    juce::Graphics::ScopedSaveState save(g);
    juce::Path clip;
    clip.addRoundedRectangle(area, corner);
    g.reduceClipRegion(clip);
    g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
    g.drawImage(picture, area, juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination);
}

// The kind of a layer, as a small mark: a film frame (video), "T" (text), a
// dashed outline (a subject), a waveform's bars (audio) or a spectrum's bars
// on a baseline (a visualizer).
void drawKindMark(juce::Graphics& g, LayerKind kind, juce::Rectangle<float> box, juce::Colour colour);

// A colour per layer kind (the timeline's clips, the scripts' marks).
inline juce::Colour kindColour(LayerKind kind)
{
    switch (kind)
    {
        case LayerKind::text: return juce::Colour(0xffe6e9f0);
        case LayerKind::subject: return juce::Colour(0xff9ce0b8);
        case LayerKind::audio: return juce::Colour(0xfff2a65a); // Apart from the song's blue.
        case LayerKind::visualizer: return juce::Colour(0xffd944da); // Audio Playground's own.
        case LayerKind::video:
        default: return LyricTheme::info;
    }
}

// A window's tabs, joined as one strip (a panel header): each a title, the
// one on show underlined in the accent. Tabs are also reached by Command-1..
// from the window (TimingEditor).
class TabStrip final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit TabStrip(juce::StringArray tabTitles, juce::StringArray tabTips = {});

    int getCurrent() const { return current; }
    // Shows a tab (onChange is told when `notify`).
    void setCurrent(int index, bool notify = false);
    // A small count or state beside a tab's title ("3 / 7 timed").
    void setDetail(int index, const juce::String& text, juce::Colour colour = LyricTheme::subtle);
    std::function<void(int)> onChange;
    // The width the titles take.
    int getIdealWidth() const;
    // Tabs from `index` on are another window's: a wider gap before them.
    void setGroupStart(int index) { groupStart = index; repaint(); }
    // Shorter titles for when even the narrow ones do not fit (empty: the same).
    void setShortTitles(juce::StringArray shorter) { shortTitles = std::move(shorter); repaint(); }

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent& e) override;
    juce::String getTooltip() override;

private:
    juce::StringArray titles, tips, details, shortTitles;
    juce::Array<juce::Colour> detailColours;
    int current = 0, hover = -1, groupStart = -1;
    // How tight it is (0: as it is; 1: smaller titles, closer together;
    // 2: smaller and closer still; 3: and the short titles).
    int level() const;
    bool narrow() const { return level() > 0; }
    juce::String titleOf(int index, int atLevel) const;
    juce::FontOptions titleFont() const;
    int gap(int beforeTab) const;
    int widthFor(int atLevel) const;
    std::vector<juce::Rectangle<int>> tabAreas() const;
    int tabAt(juce::Point<int> point) const;
};
}
