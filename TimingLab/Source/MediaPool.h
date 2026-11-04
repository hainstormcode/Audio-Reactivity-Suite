#pragma once

#include "TimingWindow.h"

// The media pool: every video file the project has, as a tile with a still
// of it. Files come in by Import (or File > Import Media), by dropping them
// here or anywhere on the window; a tile is dragged into the media script's
// order slots or onto a video layer of the timeline (a double-click puts it
// at the end of the media script). Right-click: put it in the script, show
// the file, find a missing file, remove it from the project.
class MediaPool final : public juce::Component,
                        public juce::FileDragAndDropTarget,
                        private juce::ChangeListener
{
public:
    explicit MediaPool(TimingContext& context);
    ~MediaPool() override;

    // The Import button: the window's chooser.
    std::function<void()> onImport;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    static constexpr int headerHeight = 40;

private:
    class Tiles;
    TimingContext& context;
    juce::TextButton importButton { "Import" };
    juce::Viewport viewport;
    std::unique_ptr<Tiles> tiles;
    bool fileDragOver = false;

    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MediaPool)
};
