#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Edition.h"
#include "LyricLookAndFeel.h"
#include "LegalNoticesData.h"
#include "TimingLabNoticesData.h"

// The About box: version and credits, with the third-party notices and the
// licence agreement one click away. Both texts are compiled in from
// THIRD_PARTY_NOTICES.md and installer/EULA.txt (juce_add_binary_data in
// CMakeLists.txt), so the apps and plug-ins always show the same text as the
// files in the repository. The notices end with the full text of the LGPL
// (licenses/FFmpeg_LGPL.txt), which must accompany the ffmpeg program, then the
// licences of the bundled fonts (licenses/OFL-1.1.txt, licenses/Apache-2.0.txt),
// then those of the libraries inside JUCE (licenses/JUCE_components.txt).
// The same box serves the apps' Help > About and the plug-in's About button in the status bar.
namespace AboutNotices
{
enum class Document { thirdPartyNotices, licence };

inline juce::String textOf(Document document)
{
    if (document == Document::licence)
        return juce::String::fromUTF8(LegalNotices::EULA_txt, LegalNotices::EULA_txtSize);
    // The suite's notices, then Timing Lab's own (its masking model, SAM 2,
    // ONNX Runtime, which runs it, and whisper.cpp for subtitles:
    // TimingLab/THIRD_PARTY_NOTICES.md) and
    // their licences, then FFmpeg's.
    using namespace TimingLabNotices;
    return juce::String::fromUTF8(LegalNotices::THIRD_PARTY_NOTICES_md, LegalNotices::THIRD_PARTY_NOTICES_mdSize)
         + "\n\n---\n\n" + juce::String::fromUTF8(TimingLabNotices_md, TimingLabNotices_mdSize)
         + "\n\n---\n\n# SAM 2's license (Apache License 2.0)\n\n" + juce::String::fromUTF8(SAM2_LICENSE_txt, SAM2_LICENSE_txtSize)
         + "\n\n---\n\n# ONNX Runtime's license\n\n" + juce::String::fromUTF8(ONNXRuntime_LICENSE_txt, ONNXRuntime_LICENSE_txtSize)
         + "\n\n---\n\n# ONNX Runtime's third-party notices\n\n"
         + juce::String::fromUTF8(ONNXRuntime_ThirdPartyNotices_txt, ONNXRuntime_ThirdPartyNotices_txtSize)
         + "\n\n---\n\n# whisper.cpp's license (MIT)\n\n" + juce::String::fromUTF8(Whisper_LICENSE_txt, Whisper_LICENSE_txtSize)
         + "\n\n---\n\n# FFmpeg's license\n\n"
         + juce::String::fromUTF8(LegalNotices::FFmpeg_LGPL_txt, LegalNotices::FFmpeg_LGPL_txtSize)
         + "\n\n---\n\n# The bundled fonts' licenses\n\n## SIL Open Font License 1.1\n\n"
         + juce::String::fromUTF8(LegalNotices::OFL1_1_txt, LegalNotices::OFL1_1_txtSize)
         + "\n\n## Apache License 2.0\n\n"
         + juce::String::fromUTF8(LegalNotices::Apache2_0_txt, LegalNotices::Apache2_0_txtSize)
         + "\n\n---\n\n# The licenses of the libraries inside JUCE\n\n"
         + juce::String::fromUTF8(LegalNotices::JUCE_components_txt, LegalNotices::JUCE_components_txtSize);
}

// A scrolling, read-only copy of one document, in its own window.
class DocumentWindow final : public juce::DialogWindow
{
public:
    DocumentWindow(const juce::String& title, const juce::String& text)
        : juce::DialogWindow(title, LyricTheme::panel, true, false)
    {
        viewer.setMultiLine(true, true);
        viewer.setReadOnly(true);
        viewer.setCaretVisible(false);
        viewer.setScrollbarsShown(true);
        viewer.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 12.5f, juce::Font::plain));
        viewer.setColour(juce::TextEditor::backgroundColourId, LyricTheme::raised);
        viewer.setColour(juce::TextEditor::textColourId, LyricTheme::text);
        viewer.setColour(juce::TextEditor::outlineColourId, LyricTheme::border);
        viewer.setColour(juce::TextEditor::focusedOutlineColourId, LyricTheme::accent);
        viewer.setText(text, false);
        viewer.setSize(760, 560);
        setContentNonOwned(&viewer, true);
        setUsingNativeTitleBar(true);
        setResizable(true, true);
        setResizeLimits(420, 260, 1400, 1000);
        centreWithSize(getWidth(), getHeight());
    }

    void closeButtonPressed() override { delete this; }

private:
    juce::TextEditor viewer;
};

inline void showDocument(Document document)
{
    const auto title = document == Document::thirdPartyNotices ? juce::String("Third-Party Notices")
                                                                : juce::String("License Agreement");
    auto* window = new DocumentWindow(juce::String(Edition::productName) + " - " + title, textOf(document));
    window->setVisible(true);
    window->toFront(true);
}

// The About box itself.
class AboutContent final : public juce::Component
{
public:
    AboutContent()
    {
        title.setText(juce::String(Edition::productName) + " " + JucePlugin_VersionString, juce::dontSendNotification);
        title.setFont(LyricTheme::ui(20.0f, true));
        title.setColour(juce::Label::textColourId, LyricTheme::text);
        // (Timing Lab keeps Lyric Video Maker's lyrics, but is its own app: music videos and video projects.)
        const auto about = juce::String(Edition::timingLab ? "Music videos and video projects: clips, lyrics and transitions, timed to your song."
                                        : Edition::lyrics  ? "Lyric videos, rendered from your song."
                                                           : "Audio visualizer videos, rendered from your song.");
        credits.setText("By Hainstorm.\n\n" + about + "\n\n"
                        "Built with JUCE, FFmpeg, ONNX Runtime with Meta's SAM 2, and whisper.cpp with OpenAI's Whisper. "
                        "These and other open-source and third-party components are used under their own licenses: "
                        "see the notices below.\n\n(c) Hainstorm. All rights reserved.",
                        juce::dontSendNotification);
        credits.setJustificationType(juce::Justification::topLeft);
        credits.setColour(juce::Label::textColourId, LyricTheme::muted);
        credits.setFont(LyricTheme::ui(13.0f));
        for (auto* label : { &title, &credits }) addAndMakeVisible(*label);

        noticesButton.onClick = [] { showDocument(Document::thirdPartyNotices); };
        licenceButton.onClick = [] { showDocument(Document::licence); };
        for (auto* button : { &noticesButton, &licenceButton })
        {
            addAndMakeVisible(*button);
            button->setColour(juce::TextButton::buttonColourId, LyricTheme::elevated);
            button->setColour(juce::TextButton::textColourOffId, LyricTheme::text);
        }
        setSize(460, 340);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(22, 18);
        title.setBounds(area.removeFromTop(32));
        auto buttons = area.removeFromBottom(34);
        noticesButton.setBounds(buttons.removeFromLeft(buttons.getWidth() / 2 - 4));
        buttons.removeFromLeft(8);
        licenceButton.setBounds(buttons);
        area.removeFromBottom(10);
        credits.setBounds(area);
    }

private:
    juce::Label title, credits;
    juce::TextButton noticesButton { "Third-Party Notices" }, licenceButton { "License Agreement" };
};

inline void showAbout()
{
    static juce::Component::SafePointer<juce::Component> open;
    if (open != nullptr)
    {
        open->toFront(true);
        return;
    }
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned(new AboutContent());
    options.dialogTitle = juce::String("About ") + Edition::productName;
    options.dialogBackgroundColour = LyricTheme::panel;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    open = options.launchAsync();
}
}
