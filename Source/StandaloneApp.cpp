// The Lyric Video Maker / Audio Playground app: the plug-in as its own application (the
// Standalone target, with JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP). It plays the
// project's song through the plug-in, saves projects, keeps an undo history
// and exports without a DAW.
#include "Autosave.h"
#include "SafeFiles.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "AppEngine.h"
#include "AppProject.h"
#include "AppUndo.h"
#include "AboutNotices.h"
#include "Edition.h"
#include "LyricLookAndFeel.h"

#if JucePlugin_Build_Standalone

namespace
{
enum CommandIds
{
    newProject = 0x3001,
    openProject,
    saveProject,
    saveProjectAs,
    chooseAudio,
    removeAudio,
    exportVideo,
    audioSettings,
    undoCommand,
    redoCommand,
    quantizeCues,
    playPause,
    goToStart,
    showAbout,
    shareProject
};

constexpr int recentFilesBaseId = 0x4000;

// One open project: the plug-in, the engine that plays and exports it, and
// its undo history. A new or opened project gets a fresh session, so no state
// carries over from the previous one.
struct AppSession
{
    AppSession()
    {
        processor = LyricVSTAudioProcessor::createForApp();
        engine = std::make_unique<AppEngine>(*processor);
        undo = std::make_unique<AppUndo>(*processor);
        undo->onReplaying = [p = processor.get()](bool replaying) { p->setReplayingUndo(replaying); };
    }

    std::unique_ptr<LyricVSTAudioProcessor> processor;
    std::unique_ptr<AppEngine> engine;
    std::unique_ptr<AppUndo> undo;
};

// The window's content: the plug-in's editor, filling it. Space plays and
// pauses, Home returns to the start and Left / Right step one video frame
// (Shift: ten) when no text field takes the key.
class MainContent final : public juce::Component
{
public:
    MainContent(std::unique_ptr<juce::AudioProcessorEditor> ownedEditor, AppHost& appHost)
        : editor(std::move(ownedEditor)), host(appHost)
    {
        addAndMakeVisible(*editor);
        setSize(editor->getWidth(), editor->getHeight());
        setWantsKeyboardFocus(true);
    }

    void resized() override { editor->setBounds(getLocalBounds()); }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::spaceKey)
        {
            if (!host.hasAudio()) host.chooseAudioFile();
            else host.setPlaying(!host.isPlaying());
            return true;
        }
        if (key == juce::KeyPress::homeKey)
        {
            host.setPlayPosition(0.0);
            return true;
        }
        // Left and Right step the playhead one video frame (Shift: ten),
        // when no text field, menu or slider takes the arrows.
        if (key.isKeyCode(juce::KeyPress::leftKey) || key.isKeyCode(juce::KeyPress::rightKey))
        {
            const int frames = (key.isKeyCode(juce::KeyPress::leftKey) ? -1 : 1) * (key.getModifiers().isShiftDown() ? 10 : 1);
            if (auto* lyricEditor = getEditor(); lyricEditor != nullptr && !key.getModifiers().isCommandDown()
                                                 && !key.getModifiers().isAltDown())
                return lyricEditor->stepFrames(frames);
        }
        return false;
    }

    LyricVSTAudioProcessorEditor* getEditor() const { return dynamic_cast<LyricVSTAudioProcessorEditor*>(editor.get()); }

private:
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    AppHost& host;
};

class MainWindow final : public juce::DocumentWindow
{
public:
    explicit MainWindow(const juce::String& name)
        : DocumentWindow(name, LyricTheme::canvas, DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar(true);
        setResizable(true, false);
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};
}

class StandaloneApp final : public juce::JUCEApplication,
                            private juce::MenuBarModel,
                            private juce::ChangeListener,
                            private juce::Timer
{
public:
    StandaloneApp() = default;

    const juce::String getApplicationName() override { return Edition::productName; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override { return false; } // A second launch opens its file here.

    void initialise(const juce::String& commandLine) override
    {
        AppMode::setStandalone(true);
        juce::LookAndFeel::setDefaultLookAndFeel(&lookAndFeel);

        juce::PropertiesFile::Options options;
        options.applicationName = Edition::productName;
        options.folderName = juce::String("Hainstorm/") + Edition::libraryFolder;
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
        properties.setStorageParameters(options);
        autosave = std::make_unique<Autosave>(properties.getUserSettings()->getFile().getParentDirectory().getChildFile("Recovery"),
                                              AppProject::fileExtension());
        recentFiles.restoreFromString(settings().getValue("recentProjects"));
        recentFiles.setMaxNumberOfItems(12);

        // Output only: the song comes from its file, never the microphone.
        const auto savedDevice = settings().getXmlValue("audioDevice");
        deviceManager.initialise(0, 2, savedDevice.get(), true);
        followSystemOutput();

        document.addChangeListener(this);
        commandManager.registerAllCommandsForTarget(this);
        setApplicationCommandManagerToWatch(&commandManager);

        window = std::make_unique<MainWindow>(Edition::title);
        window->addKeyListener(commandManager.getKeyMappings());
       #if JUCE_MAC
        juce::PopupMenu appleMenu;
        appleMenu.addCommandItem(&commandManager, showAbout);
        appleMenu.addSeparator();
        appleMenu.addCommandItem(&commandManager, audioSettings);
        juce::MenuBarModel::setMacMainMenu(this, &appleMenu);
       #else
        window->setMenuBar(this);
       #endif

        installSession(std::make_unique<AppSession>());
        if (const auto state = settings().getValue("windowState"); state.isNotEmpty())
            window->restoreWindowStateFromString(state);
        else
            window->centreWithSize(window->getWidth(), window->getHeight());
        window->setVisible(true);

        openFromCommandLine(commandLine);
        offerRecovery();
        startTimerHz(4);
    }

    void shutdown() override
    {
        stopTimer();
        // (A normal quit: its changes were saved, or the person chose not to.)
        if (autosave != nullptr && !recovering) autosave->clear();
        if (window != nullptr)
            settings().setValue("windowState", window->getWindowStateAsString());
        if (auto state = deviceManager.createStateXml())
            settings().setValue("audioDevice", state.get());
        settings().setValue("recentProjects", recentFiles.toString());
        properties.saveIfNeeded();

       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu(nullptr);
       #endif
        document.removeChangeListener(this);
        removeSession();
        window.reset();
        deviceManager.closeAudioDevice();
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }

    void systemRequestedQuit() override
    {
        if (quitting) return;
        if (session != nullptr && session->engine->isRenderingExport())
        {
            juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "An export is running",
                "Quitting stops the export and deletes the unfinished video.", "Stop and quit", "Keep exporting", nullptr,
                juce::ModalCallbackFunction::create([this](int result)
                {
                    if (result == 0) return;
                    session->engine->cancelExport();
                    systemRequestedQuit();
                }));
            return;
        }
        quitting = true;
        commitPendingEdits();
        document.saveIfNeededAndUserAgreesAsync([this](juce::FileBasedDocument::SaveResult result)
        {
            quitting = false;
            if (result == juce::FileBasedDocument::savedOk) quit();
        });
    }

    void anotherInstanceStarted(const juce::String& commandLine) override
    {
        // A project double-clicked while the app runs (and, on the Mac, at launch).
        openFromCommandLine(commandLine);
    }

    // --- Projects -----------------------------------------------------------------

    juce::Result loadProjectFile(const juce::File& file)
    {
        if (isExporting()) return juce::Result::fail("Wait for the export to finish before opening another project.");
        auto next = std::make_unique<AppSession>();
        juce::File missingAudio;
        const auto result = AppProject::load(file, *next->processor, *next->engine, missingAudio);
        if (result.failed()) return result;
        installSession(std::move(next));
        recentFiles.addFile(file);
        if (missingAudio != juce::File()) askForMissingAudio(missingAudio);
        return result;
    }

    // Save, New, Open and Quit may all run before the next timer tick.
    void commitPendingEdits()
    {
        if (session == nullptr) return;
        auto& lyrics = session->processor->getLyricManager();
        const int before = lyrics.stateVersion.load();
        if (auto* editor = currentEditor()) editor->commitPendingEdits();
        session->undo->flushForSave();
        const bool changed = sessionChanged.exchange(false) || lyrics.stateVersion.load() != before;
        if (changed && !document.hasChangedSinceSaved())
        {
            document.changed();
            updateTitle();
        }
    }

    juce::Result saveProjectFile(const juce::File& file)
    {
        if (session == nullptr) return juce::Result::fail("Nothing to save.");
        commitPendingEdits(); // (A line still being typed is part of what is saved.)
        const auto result = AppProject::save(file, *session->processor, *session->engine);
        if (result.wasOk())
        {
            recentFiles.addFile(file);
            if (autosave != nullptr && !recovering) autosave->clear();
        }
        return result;
    }

    void saveShareableCopy()
    {
        if (session == nullptr) return;
        const auto start = lastProjectFolder().getNonexistentChildFile(document.getDocumentTitle() + " Shared", AppProject::fileExtension());
        shareChooser = std::make_unique<juce::FileChooser>("Save Shareable Copy Without Undo History", start, "*" + AppProject::fileExtension());
        shareChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                      | juce::FileBrowserComponent::warnAboutOverwriting,
            [this, original = session.get()](const juce::FileChooser& chooser)
            {
                auto file = chooser.getResult();
                if (file == juce::File() || session.get() != original) return;
                const bool addedExtension = !AppProject::isProjectFile(file);
                if (addedExtension) file = file.withFileExtension(AppProject::fileExtension());
                if (file == document.getFile() || (addedExtension && file.exists()))
                {
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                        "Choose a different name", "Save the shared copy separately from the existing project.");
                    return;
                }
                commitPendingEdits();
                const auto result = AppProject::saveShareableCopy(file, *session->processor, session->engine.get());
                if (result.failed())
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Could not save copy", result.getErrorMessage());
                else
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Shareable copy saved",
                        "This copy omits undo history. Place any song, custom font and LUT beside the copy before sharing. These files are not embedded.");
            });
    }

    // Where new projects are saved: "Lyric Video Maker Saves" / "Audio Playground Saves" on the
    // Desktop, made on the first save.
    static juce::File savesFolder()
    {
        return juce::File::getSpecialLocation(juce::File::userDesktopDirectory)
            .getChildFile(juce::String(Edition::productName) + " Saves");
    }

    // Where Open starts: the folder of the last project opened or saved.
    juce::File lastProjectFolder()
    {
        const juce::File folder(settings().getValue("lastProjectFolder"));
        if (folder.isDirectory()) return folder;
        return savesFolder().isDirectory() ? savesFolder() : juce::File::getSpecialLocation(juce::File::userDesktopDirectory);
    }

    void rememberProjectFolder(const juce::File& file)
    {
        settings().setValue("lastProjectFolder", file.getParentDirectory().getFullPathName());
    }

private:
    class ProjectDocument final : public juce::FileBasedDocument
    {
    public:
        explicit ProjectDocument(StandaloneApp& owner)
            : FileBasedDocument(AppProject::fileExtension(), AppProject::fileWildcard(),
                                "Open a project", "Save the project"),
              app(owner) {}

        juce::String getDocumentTitle() override
        {
            return getFile() == juce::File() ? juce::String("Untitled") : getFile().getFileNameWithoutExtension();
        }
        juce::Result loadDocument(const juce::File& file) override { return app.loadProjectFile(file); }
        juce::Result saveDocument(const juce::File& file) override { return app.saveProjectFile(file); }
        juce::File getLastDocumentOpened() override { return app.lastProjectFolder(); }
        // A new project's first save goes to the Saves folder on the Desktop
        // (Save As of a saved project starts beside it).
        juce::File getSuggestedSaveAsFile(const juce::File& defaultFile) override
        {
            if (getFile() != juce::File()) return FileBasedDocument::getSuggestedSaveAsFile(defaultFile);
            const auto folder = savesFolder();
            folder.createDirectory();
            return folder.getChildFile(defaultFile.getFileName()).withFileExtension(AppProject::fileExtension())
                .getNonexistentSibling(true);
        }
        void setLastDocumentOpened(const juce::File& file) override { app.rememberProjectFolder(file); }

    private:
        StandaloneApp& app;
    };

    LyricLookAndFeel lookAndFeel;
    juce::ApplicationProperties properties;
    juce::AudioDeviceManager deviceManager;
    juce::ApplicationCommandManager commandManager;
    juce::RecentlyOpenedFilesList recentFiles;
    ProjectDocument document { *this };
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<AppSession> session;
    std::unique_ptr<juce::FileChooser> audioChooser, shareChooser;
    std::atomic<bool> sessionChanged { false };
    bool quitting = false;
    int lastMenuState = -1;
    int outputCheckTicks = 0; // The system's output is checked every 8 ticks (2 seconds).
    juce::String failedOutput;    // The system's output that would not open.
    bool followingOutput = false; // Moving to the system's output (not the user choosing one).

    juce::PropertiesFile& settings() { return *properties.getUserSettings(); }

    // Autosave and crash recovery (Autosave.h).
    std::unique_ptr<Autosave> autosave;
    std::atomic<int> edits { 0 };
    bool recovering = false; // Asking about a copy: none is written meanwhile.

    // A copy a crash left: offered at launch.
    void offerRecovery()
    {
        if (autosave == nullptr) return;
        const auto found = autosave->find();
        if (found.copy == juce::File()) return;
        recovering = true;
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "Recover your project?",
            juce::String(Edition::productName) + " closed before the changes to \"" + found.name + "\" were saved. A copy from "
                + found.saved.toString(true, true, false) + " was kept.",
            "Open the copy", "Discard it", nullptr,
            juce::ModalCallbackFunction::create([this, found](int result)
            {
                if (result == 0)
                {
                    recovering = false;
                    autosave->clear();
                    return;
                }
                const auto loaded = document.loadFrom(found.copy, false);
                if (loaded.failed())
                {
                    const auto kept = autosave->preserveFailedRecovery();
                    recovering = false;
                    auto message = loaded.getErrorMessage() + "\n\nRecovery file: " + kept.getFullPathName();
                    if (kept == found.copy)
                        message += "\nAutosave is paused to protect this copy. Save your work manually until you restart.";
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                          "Could not open recovery copy", message);
                    return;
                }
                recovering = false;
                recentFiles.removeFile(found.copy);
                // Saving puts it where the project was (Save As where it never was saved).
                document.setFile(found.original.existsAsFile() ? found.original : juce::File());
                document.changed();
                updateTitle();
            }));
    }
    bool isExporting() const { return session != nullptr && session->engine->isRenderingExport(); }

    void removeSession()
    {
        if (window != nullptr) window->clearContentComponent(); // The editor goes before its processor.
        if (session != nullptr)
        {
            session->engine->cancelExport();
            deviceManager.removeAudioCallback(session->engine.get());
        }
        session.reset();
    }

    void installSession(std::unique_ptr<AppSession> next)
    {
        if (session != nullptr && autosave != nullptr && !recovering) autosave->clear();
        removeSession();
        sessionChanged.store(false); // Drop notifications from the session just removed.
        session = std::move(next);
        session->undo->clear();
        session->undo->onChange = [this] { sessionChanged.store(true); ++edits; };
        session->engine->onSessionChanged = [this] { sessionChanged.store(true); ++edits; };
        // The monitor volume is the user's, kept across projects and launches.
        session->engine->setMonitorVolume((float)settings().getDoubleValue("monitorVolume", 1.0));
        session->engine->onMonitorVolumeChanged = [this](float volume) { settings().setValue("monitorVolume", (double)volume); };
        session->engine->onOpenProject = [this](const juce::File& file) { openProjectAfterAsking(file); };
        // Recent projects: Project > Load recent saves, and Import snapshots from a recent save.
        session->engine->recentProjects = [this]
        {
            juce::Array<juce::File> files;
            for (int i = 0; i < recentFiles.getNumFiles(); ++i) files.add(recentFiles.getFile(i));
            return files;
        };
        deviceManager.addAudioCallback(session->engine.get());

        std::unique_ptr<juce::AudioProcessorEditor> editor(session->processor->createEditorIfNeeded());
        auto content = std::make_unique<MainContent>(std::move(editor), *session->engine);
        const bool firstShow = window->getContentComponent() == nullptr && !window->isVisible();
        window->setContentOwned(content.release(), firstShow);
        window->setResizeLimits(760, 620, 8192, 8192);
        if (auto* main = window->getContentComponent()) main->grabKeyboardFocus();
        updateTitle();
        menuItemsChanged();
    }

    void updateTitle()
    {
        if (window == nullptr) return;
        auto title = document.getDocumentTitle();
        if (document.hasChangedSinceSaved()) title << " (edited)";
        window->setName(title + " - " + Edition::title);
    }

    void changeListenerCallback(juce::ChangeBroadcaster*) override { updateTitle(); }

    // --- The system's output ---------------------------------------------------------------
    // Following it (on unless turned off in Audio Settings), the song plays
    // through whatever the system plays through: headphones plugged in,
    // AirPods connected or another output chosen in the system's sound
    // settings, the app moves to it as it changes (checked every 2 seconds:
    // the Mac tells apps when outputs come and go, not when the chosen one
    // changes).
    bool followsSystemOutput() { return settings().getBoolValue("followSystemOutput", true); }
    void setFollowsSystemOutput(bool follow)
    {
        settings().setValue("followSystemOutput", follow);
        failedOutput = {};
        if (follow) followSystemOutput();
    }
    juce::String systemOutputName() const
    {
        auto* type = deviceManager.getCurrentDeviceTypeObject();
        if (type == nullptr) return {};
        const auto names = type->getDeviceNames(false);
        const int index = type->getDefaultDeviceIndex(false);
        return juce::isPositiveAndBelow(index, names.size()) ? names[index] : juce::String();
    }
    void followSystemOutput()
    {
        if (!followsSystemOutput()) return;
        const auto name = systemOutputName();
        if (name.isEmpty()) return;
        auto setup = deviceManager.getAudioDeviceSetup();
        if (setup.outputDeviceName == name && deviceManager.getCurrentAudioDevice() != nullptr)
        {
            failedOutput = {};
            return;
        }
        if (name == failedOutput) return; // Not again until the system's output changes.
        setup.outputDeviceName = name;
        setup.useDefaultOutputChannels = true;
        setup.inputDeviceName = {};
        setup.useDefaultInputChannels = false;
        setup.inputChannels.clear();
        followingOutput = true;
        const auto problem = deviceManager.setAudioDeviceSetup(setup, true);
        followingOutput = false;
        failedOutput = problem.isEmpty() ? juce::String() : name;
    }

    void timerCallback() override
    {
        // (Every 2 seconds: often enough to follow headphones or AirPods, and
        // asking the system for its outputs costs a little each time.)
        if (++outputCheckTicks >= 8)
        {
            outputCheckTicks = 0;
            followSystemOutput();
        }
        // Edits arrive from the plug-in (parameters, script, snapshots) and the
        // engine (the song, the tempo).
        if (sessionChanged.exchange(false) && !document.hasChangedSinceSaved())
            document.changed();
        // A copy of a project with unsaved changes, every minute (Autosave.h).
        if (autosave != nullptr && session != nullptr && !recovering)
            autosave->tickAsync(document.hasChangedSinceSaved(), edits.load(), isExporting(), document.getDocumentTitle(), document.getFile(),
                                [this](const juce::File& file) { return AppProject::prepareSave(file, *session->processor, *session->engine); });
        // Menu items follow the song, playback and exports.
        const int menuState = session == nullptr ? 0
            : 1 | (session->engine->hasOfflineSong() ? 32 : 0)
                | (session->engine->hasAudio() ? 2 : 0) | (session->engine->isPlaying() ? 4 : 0) | (isExporting() ? 8 : 0);
        if (menuState != lastMenuState)
        {
            lastMenuState = menuState;
            commandManager.commandStatusChanged();
            menuItemsChanged();
        }
    }

    void openFromCommandLine(const juce::String& commandLine)
    {
        for (auto argument : juce::StringArray::fromTokens(commandLine, true))
        {
            argument = argument.unquoted();
            if (juce::File::isAbsolutePath(argument) && juce::File(argument).hasFileExtension(AppProject::fileExtension() + ";" + AppProject::formerFileExtension()))
            {
                openProjectAfterAsking(juce::File(argument));
                return;
            }
        }
    }

    void openProjectAfterAsking(const juce::File& file)
    {
        if (isExporting())
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "An export is running",
                                                   "Open the project when the export has finished.");
            return;
        }
        commitPendingEdits();
        document.saveIfNeededAndUserAgreesAsync([this, file](juce::FileBasedDocument::SaveResult result)
        {
            if (result != juce::FileBasedDocument::savedOk) return;
            if (file == juce::File())
                document.loadFromUserSpecifiedFileAsync(true, [this](juce::Result) { updateTitle(); });
            else
                document.loadFromAsync(file, true, [this](juce::Result) { updateTitle(); });
        });
    }

    void newProjectAfterAsking()
    {
        if (isExporting()) return;
        commitPendingEdits();
        document.saveIfNeededAndUserAgreesAsync([this](juce::FileBasedDocument::SaveResult result)
        {
            if (result != juce::FileBasedDocument::savedOk) return;
            installSession(std::make_unique<AppSession>());
            document.setFile({});
            document.setChangedFlag(false);
            updateTitle();
        });
    }

    void askForMissingAudio(const juce::File& missing)
    {
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, "Where is the song?",
            "This project's song was not found:\n" + missing.getFullPathName() + "\n\nFind it to keep working with it.",
            "Find the song...", "Not now", nullptr,
            juce::ModalCallbackFunction::create([this, missing](int result)
            {
                if (result == 0 || session == nullptr) return;
                auto start = SafeFiles::isNetworkPath(missing.getFullPathName())
                                 ? juce::File::getSpecialLocation(juce::File::userMusicDirectory) : missing.getParentDirectory();
                while (!start.isDirectory() && start != start.getParentDirectory()) start = start.getParentDirectory();
                audioChooser = std::make_unique<juce::FileChooser>("Find " + missing.getFileName(), start,
                                                                   session->engine->getFormats().getWildcardForAllFormats());
                audioChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                          [this](const juce::FileChooser& chooser)
                                          {
                                              if (const auto file = chooser.getResult(); file.existsAsFile() && session != nullptr)
                                                  session->engine->loadAudioFile(file);
                                          });
            }));
    }

    // Audio Settings: following the system's output, or a device of the
    // user's choosing (choosing one stops following).
    class AudioSettings final : public juce::Component, private juce::ChangeListener
    {
    public:
        explicit AudioSettings(StandaloneApp& owner)
            : app(owner), selector(owner.deviceManager, 0, 0, 2, 2, false, false, true, false)
        {
            follow.setButtonText("Follow the system output (headphones, AirPods, the system's sound settings)");
            follow.setToggleState(app.followsSystemOutput(), juce::dontSendNotification);
            follow.onClick = [this] { app.setFollowsSystemOutput(follow.getToggleState()); };
            addAndMakeVisible(follow);
            addAndMakeVisible(selector);
            app.deviceManager.addChangeListener(this);
            setSize(520, 400);
        }
        ~AudioSettings() override { app.deviceManager.removeChangeListener(this); }
        void resized() override
        {
            auto area = getLocalBounds().reduced(12, 0);
            follow.setBounds(area.removeFromTop(40).reduced(0, 8));
            selector.setBounds(getLocalBounds().withTrimmedTop(40));
        }

    private:
        StandaloneApp& app;
        juce::ToggleButton follow;
        juce::AudioDeviceSelectorComponent selector;
        void changeListenerCallback(juce::ChangeBroadcaster*) override
        {
            // A device chosen here, other than the system's: the user's choice now.
            if (app.followingOutput || !follow.getToggleState()) return;
            const auto name = app.deviceManager.getAudioDeviceSetup().outputDeviceName;
            if (name.isNotEmpty() && name != app.systemOutputName())
            {
                follow.setToggleState(false, juce::dontSendNotification);
                app.setFollowsSystemOutput(false);
            }
        }
    };

    void showAudioSettings()
    {
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(new AudioSettings(*this));
        options.dialogTitle = "Audio Settings";
        options.dialogBackgroundColour = LyricTheme::panel;
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = true;
        options.resizable = false;
        options.launchAsync();
    }

    void showAboutBox() { AboutNotices::showAbout(); }

    LyricVSTAudioProcessorEditor* currentEditor() const
    {
        if (window == nullptr) return nullptr;
        if (auto* content = dynamic_cast<MainContent*>(window->getContentComponent())) return content->getEditor();
        return nullptr;
    }

    // --- Menus and commands ---------------------------------------------------------

    juce::StringArray getMenuBarNames() override { return { "File", "Edit", "Transport", "Help" }; }

    juce::PopupMenu getMenuForIndex(int index, const juce::String&) override
    {
        juce::PopupMenu menu;
        if (index == 0)
        {
            menu.addCommandItem(&commandManager, newProject);
            menu.addCommandItem(&commandManager, openProject);
            juce::PopupMenu recent;
            recentFiles.createPopupMenuItems(recent, recentFilesBaseId, true, true);
            menu.addSubMenu("Open Recent", recent, recent.getNumItems() > 0);
            menu.addSeparator();
            menu.addCommandItem(&commandManager, saveProject);
            menu.addCommandItem(&commandManager, saveProjectAs);
            menu.addCommandItem(&commandManager, shareProject);
            menu.addSeparator();
            menu.addCommandItem(&commandManager, chooseAudio);
            menu.addCommandItem(&commandManager, removeAudio);
            menu.addSeparator();
            menu.addCommandItem(&commandManager, exportVideo);
           #if ! JUCE_MAC
            menu.addSeparator();
            menu.addCommandItem(&commandManager, audioSettings);
            menu.addSeparator();
            menu.addCommandItem(&commandManager, juce::StandardApplicationCommandIDs::quit);
           #endif
        }
        else if (index == 1)
        {
            menu.addCommandItem(&commandManager, undoCommand);
            menu.addCommandItem(&commandManager, redoCommand);
            if (Edition::lyrics)
            {
                menu.addSeparator();
                menu.addCommandItem(&commandManager, quantizeCues);
            }
        }
        else if (index == 2)
        {
            menu.addCommandItem(&commandManager, playPause);
            menu.addCommandItem(&commandManager, goToStart);
        }
        else if (index == 3)
        {
            menu.addCommandItem(&commandManager, showAbout);
        }
        return menu;
    }

    void menuItemSelected(int itemId, int) override
    {
        if (itemId >= recentFilesBaseId && itemId < recentFilesBaseId + 100)
            openProjectAfterAsking(recentFiles.getFile(itemId - recentFilesBaseId));
    }

    void getAllCommands(juce::Array<juce::CommandID>& commands) override
    {
        juce::JUCEApplication::getAllCommands(commands);
        commands.addArray({ newProject, openProject, saveProject, saveProjectAs, shareProject, chooseAudio, removeAudio, exportVideo,
                            audioSettings, undoCommand, redoCommand, playPause, goToStart, showAbout });
        if (Edition::lyrics) commands.add(quantizeCues);
    }

    void getCommandInfo(juce::CommandID id, juce::ApplicationCommandInfo& info) override
    {
        const auto command = juce::ModifierKeys::commandModifier;
        const auto shift = juce::ModifierKeys::shiftModifier;
        const bool idle = session != nullptr && !isExporting();
        const bool hasSong = session != nullptr && session->engine->hasAudio();
        switch (id)
        {
            case newProject:
                info.setInfo("New Project", "Start a new project", "File", 0);
                info.addDefaultKeypress('n', command);
                info.setActive(idle);
                break;
            case openProject:
                info.setInfo("Open Project...", "Open a saved project", "File", 0);
                info.addDefaultKeypress('o', command);
                info.setActive(idle);
                break;
            case saveProject:
                info.setInfo("Save", "Save the project", "File", 0);
                info.addDefaultKeypress('s', command);
                info.setActive(session != nullptr);
                break;
            case saveProjectAs:
                info.setInfo("Save As...", "Save the project under a new name", "File", 0);
                info.addDefaultKeypress('s', command | shift);
                info.setActive(session != nullptr);
                break;
            case shareProject:
                info.setInfo("Save Shareable Copy...", "Save current content without undo history or absolute file paths", "File", 0);
                info.setActive(idle);
                break;
            case chooseAudio:
                info.setInfo(hasSong ? "Replace Song..." : "Add Song...", "Choose the project's audio file", "File", 0);
                info.addDefaultKeypress('i', command);
                info.setActive(idle);
                break;
            case removeAudio:
                info.setInfo("Remove Song", "Remove the project's audio file", "File", 0);
                info.setActive(idle && (hasSong || (session != nullptr && session->engine->hasOfflineSong())));
                break;
            case exportVideo:
                info.setInfo("Export Video...", "Render the video of the whole song", "File", 0);
                info.addDefaultKeypress('e', command);
                info.setActive(session != nullptr);
                break;
            case audioSettings:
               #if JUCE_MAC
                info.setInfo("Audio Settings...", "Choose the audio output", "App", 0);
                info.addDefaultKeypress(',', command);
               #else
                info.setInfo("Audio Settings...", "Choose the audio output", "File", 0);
               #endif
                break;
            case undoCommand:
                info.setInfo("Undo", "Undo the last change", "Edit", 0);
                info.addDefaultKeypress('z', command);
                info.setActive(session != nullptr);
                break;
            case redoCommand:
                info.setInfo("Redo", "Redo the change undone last", "Edit", 0);
                info.addDefaultKeypress('z', command | shift);
               #if ! JUCE_MAC
                info.addDefaultKeypress('y', command);
               #endif
                info.setActive(session != nullptr);
                break;
            case quantizeCues:
                info.setInfo("Quantize to the Beat", "Move the selected lines' cues (or every cue) onto the song's beats", "Edit", 0);
                info.addDefaultKeypress('u', command);
                info.setActive(session != nullptr && !isExporting());
                break;
            case playPause:
                info.setInfo(session != nullptr && session->engine->isPlaying() ? "Pause" : "Play",
                             "Play or pause the song (Space)", "Transport", 0);
                info.setActive(idle && hasSong);
                break;
            case goToStart:
                info.setInfo("Go to Start", "Move the playhead to the start (Home)", "Transport", 0);
                info.setActive(idle && hasSong);
                break;
            case showAbout:
                info.setInfo(juce::String("About ") + Edition::productName, "Version and credits", "Help", 0);
                break;
            default:
                juce::JUCEApplication::getCommandInfo(id, info);
                break;
        }
    }

    bool perform(const InvocationInfo& info) override
    {
        auto* focusedText = dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent());
        switch (info.commandID)
        {
            case newProject: newProjectAfterAsking(); return true;
            case openProject: openProjectAfterAsking({}); return true;
            case saveProject: document.saveAsync(true, true, [this](juce::FileBasedDocument::SaveResult) { updateTitle(); }); return true;
            case saveProjectAs:
                document.saveAsInteractiveAsync(true, [this](juce::FileBasedDocument::SaveResult) { updateTitle(); });
                return true;
            case shareProject: saveShareableCopy(); return true;
            case chooseAudio: if (session != nullptr) session->engine->chooseAudioFile(); return true;
            case removeAudio: if (session != nullptr) session->engine->removeAudio(); return true;
            case exportVideo: if (auto* editor = currentEditor()) editor->openExportPanel(); return true;
            case audioSettings: showAudioSettings(); return true;
            case undoCommand:
                // Text being typed has its own undo.
                if (focusedText != nullptr) focusedText->undo();
                else if (session != nullptr) session->undo->undo();
                return true;
            case redoCommand:
                if (focusedText != nullptr) focusedText->redo();
                else if (session != nullptr) session->undo->redo();
                return true;
            case quantizeCues: if (auto* editor = currentEditor()) editor->quantizeCues(); return true;
            case playPause:
                if (session != nullptr) session->engine->setPlaying(!session->engine->isPlaying());
                return true;
            case goToStart: if (session != nullptr) session->engine->setPlayPosition(0.0); return true;
            case showAbout: showAboutBox(); return true;
            default: return juce::JUCEApplication::perform(info);
        }
    }
};

START_JUCE_APPLICATION(StandaloneApp)

#endif
