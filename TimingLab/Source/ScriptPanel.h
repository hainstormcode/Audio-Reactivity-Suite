#pragma once

#include "TimingWindow.h"
#include "LyricLineEditor.h"
#include "MediaScript.h"

// The script window: two tabs over one place, the lyric script (a text
// layer's lines, Lyric Video Maker's script editor) and the media script (a
// video layer's clips in their order slots). Each is timed the same way:
// Start timing, then Down Arrow at each moment the next line or clip starts.
// Beside the tabs, the layer the script is for (a project has as many text
// and video layers as it needs).
class ScriptPanel final : public juce::Component, private juce::ChangeListener
{
public:
    ScriptPanel(TimingContext& context, LyricManager& lyrics);
    ~ScriptPanel() override;

    enum Tab { lyricTab = 0, mediaTab = 1 };
    int getTab() const { return tabs.getCurrent(); }
    void showTab(int tab);
    std::function<void(int)> onTabChanged;

    LyricLineEditorComponent& getLyricEditor() { return lyricEditor; }
    MediaScriptEditor& getMediaEditor() { return mediaEditor; }
    // The lyric script changed outside it (undo, the timeline): show it again.
    void lyricsChangedElsewhere();

    void paint(juce::Graphics& g) override;
    void resized() override;

    static constexpr int headerHeight = 40;

private:
    TimingContext& context;
    LyricManager& lyrics;
    TimingUI::TabStrip tabs { { "Lyric script", "Media script" },
                              { "The words: one line a lyric chunk on a text layer, timed with Down Arrow",
                                "The video clips in order: drop video files into its slots (or click one), then time them with Down Arrow" } };
    juce::TextButton layerButton;
    LyricLineEditorComponent lyricEditor;
    MediaScriptEditor mediaEditor;
    int lastLyricVersion = -1;

    void showLayerMenu();
    void update();
    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ScriptPanel)
};
