cmake_minimum_required(VERSION 3.22)
cmake_policy(SET CMP0177 NEW)

project(LyricVST VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(LYRICVST_COPY_PLUGIN_AFTER_BUILD "Copy the built plugin into the user's plug-in folders" ON)
option(LYRICVST_BUILD_TESTS "Build LyricVST integration smoke tests" OFF)
option(LYRICVST_BUILD_AUDIOLAB "Also build Audio Playground, the audio visualizer edition" ON)

# JUCE Setup
include(FetchContent)
FetchContent_Declare(
    juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    # 8.0.11 and later carry the VST3 SDK under the MIT licence (3.8), not the
    # GPLv3 / signed-agreement SDK of earlier releases.
    GIT_TAG 8.0.15
)
FetchContent_MakeAvailable(juce)


# AU is Mac only. Standalone is the app: the plug-in running on its own,
# playing the project's song and exporting without a DAW (Source/StandaloneApp.cpp).
set(LYRICVST_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND LYRICVST_FORMATS AU)
endif()

# App icons: the 1024 px artwork, on macOS in the system's icon shape
# (Resources/Icons/make-icons.swift makes those from the artwork).
if(APPLE)
    set(LYRICVST_ICON "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Icons/lyricVSTicon-mac.png")
    set(AUDIOLAB_ICON "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Icons/audioPLAYicon-mac.png")
else()
    set(LYRICVST_ICON "${CMAKE_CURRENT_SOURCE_DIR}/lyricVSTicon.png")
    set(AUDIOLAB_ICON "${CMAKE_CURRENT_SOURCE_DIR}/audioPLAYicon.png")
endif()

juce_add_plugin(LyricVST
    COMPANY_NAME "Hainstorm"
    BUNDLE_ID "com.hainstorm.LyricVideoMaker"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD ${LYRICVST_COPY_PLUGIN_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE "HAIN"
    PLUGIN_CODE "LYV2"
    FORMATS ${LYRICVST_FORMATS}
    # The codes are the plug-in's identity in saved DAW projects: they stay,
    # whatever the product is called.
    PLUGIN_NAME "Lyric Video Maker"
    DESCRIPTION "Lyric Video Maker"
    PRODUCT_NAME "Lyric Video Maker"
    # The app's project files open in it (Finder / Explorer double-click).
    DOCUMENT_EXTENSIONS lyricvideo
    ICON_BIG "${LYRICVST_ICON}"
)

set(LYRICVST_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Core/LyricManager.cpp
    Core/LyricManager.h
    Core/AudioAnalyzer.cpp
    Core/AudioAnalyzer.h
    Core/FontBrowser.cpp
    Core/FontBrowser.h
    Core/FontLibrary.h
    Source/FrameRenderer.cpp
    Core/Transitions.cpp
    Core/LookRenderer.cpp
    Source/LyricPreview.cpp
    Core/LyricText.cpp
    Core/LookParams.h
    Core/RenderKit.h
    Source/FrameRenderer.h
    Core/Transitions.h
    Core/LookRenderer.h
    Source/LyricPreview.h
    Core/LyricText.h
    Source/TimelineComponent.cpp
    Source/TimelineComponent.h
    Core/DesignPanel.cpp
    Core/DesignPanel.h
    Core/VideoExporter.cpp
    Core/VideoExporter.h
    Core/EncoderProcess.cpp
    Core/EncoderProcess.h
    Core/ExportPanel.cpp
    Core/ExportPanel.h
    Core/PresetManager.cpp
    Core/PresetManager.h
    Core/LyricLineEditor.cpp
    Core/LyricLineEditor.h
    Core/LyricLookAndFeel.h
    Core/LyricTextEditor.h
    Core/QuickMacros.h
    Core/CreativeEffects.h
    Core/LyricRenderContext.h
    Core/Watercolor.cpp
    Core/Watercolor.h
    Core/CutPaperStage.cpp
    Core/CutPaperStage.h
    Core/PosedLayout.cpp
    Core/PosedLayout.h
    Core/LetterStyle.cpp
    Core/LetterStyle.h
    Core/AudioVisual.cpp
    Core/AudioVisual.h
    Source/LookLibrary.cpp
    Source/LookLibrary.h
    Source/NewcomerTour.h
    Core/LookModifiers.h
    Core/MaterialPalette.h
    Core/MaterialMath.h
    Core/MaterialGlyphField.h
    Core/PresetBlend.h
    Source/PresetBlendBar.h
    Core/LookControls.h
    Core/LookAdvice.h
    Core/RenderCost.h
    Core/Transparency.h
    Core/ColourPicker.cpp
    Core/ColourPicker.h
    Core/ColourLut.h
    Core/AudioRoutes.h
    Core/HoverHelp.h
    Core/AppMode.h
    Core/AppHost.h
    Source/AppEngine.cpp
    Source/AppEngine.h
    Core/SongTransport.cpp
    Core/SongTransport.h
    Core/SongDecoder.cpp
    Core/SongDecoder.h
    Core/TempoDetection.cpp
    Core/TempoDetection.h
    Core/TempoFinder.h
    Core/BeatGrid.h
    Core/MonitorVolume.h
    Source/AppUndo.h
    Source/AppProject.cpp
    Source/AppProject.h
    Source/StandaloneApp.cpp
)

# Factory looks: every look file in FactoryLooks/ (see its README).
include(cmake/FactoryLooks.cmake)
lyricvst_generate_factory_looks("${CMAKE_CURRENT_BINARY_DIR}/FactoryLooksData.cpp")
list(APPEND LYRICVST_SOURCES "${CMAKE_CURRENT_BINARY_DIR}/FactoryLooksData.cpp")

# FFmpeg is a separate program (built under the LGPL) and is never linked in:
# the products run the `ffmpeg` beside them and send it the frames
# (Core/EncoderProcess.h). LYRICVST_FFMPEG_EXE is the one to ship:
# build-mac.sh and build-windows.ps1 build it and pass it here. Without it, a
# development build runs the ffmpeg installed on this machine.
set(LYRICVST_FFMPEG_EXE "" CACHE FILEPATH "The ffmpeg program to ship inside the products")

# The third-party notices (with FFmpeg's licence, the LGPL, in full) and the
# licence agreement, compiled into every product for the About box
# (Source/AboutNotices.h).
juce_add_binary_data(LyricLegalData
    HEADER_NAME LegalNoticesData.h
    NAMESPACE LegalNotices
    SOURCES THIRD_PARTY_NOTICES.md installer/EULA.txt licenses/FFmpeg_LGPL.txt
            licenses/OFL-1.1.txt licenses/Apache-2.0.txt licenses/JUCE_components.txt)
set_target_properties(LyricLegalData PROPERTIES POSITION_INDEPENDENT_CODE ON)

# The fonts bundled in every product (Resources/Fonts, each under the SIL Open
# Font License or Apache-2.0, listed in THIRD_PARTY_NOTICES.md), offered in the
# Typeface menu and cycled by Font spam (Core/FontLibrary.h).
file(GLOB LYRICVST_FONT_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Fonts/*.ttf")
juce_add_binary_data(LyricFontData
    HEADER_NAME LyricFontsData.h
    NAMESPACE LyricFonts
    SOURCES ${LYRICVST_FONT_FILES})
set_target_properties(LyricFontData PROPERTIES POSITION_INDEPENDENT_CODE ON)

# One plug-in's shared code: sources, JUCE modules, and the ffmpeg program that
# encodes its exports, shipped with each binary (LYRICVST_FFMPEG_EXE).
function(lyricvst_setup_plugin target)
    target_sources(${target} PRIVATE ${LYRICVST_SOURCES})
    # Core/: the engine every product shares (Timing Lab too). Source/: this product's own.
    target_include_directories(${target} PUBLIC "${CMAKE_SOURCE_DIR}/Core" "${CMAKE_SOURCE_DIR}/Source")
    # The ffmpeg program travels with each binary: ffmpeg.exe beside the plug-in
    # and the app on Windows; on the Mac in each bundle's Contents/Helpers.
    foreach(format_target ${target}_VST3 ${target}_Standalone ${target}_AU)
        if(LYRICVST_FFMPEG_EXE AND TARGET ${format_target})
            if(WIN32)
                add_custom_command(TARGET ${format_target} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy "${LYRICVST_FFMPEG_EXE}" "$<TARGET_FILE_DIR:${format_target}>/ffmpeg.exe")
            elseif(APPLE)
                add_custom_command(TARGET ${format_target} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:${format_target}>/Helpers"
                    COMMAND ${CMAKE_COMMAND} -E copy "${LYRICVST_FFMPEG_EXE}" "$<TARGET_BUNDLE_CONTENT_DIR:${format_target}>/Helpers/ffmpeg")
            endif()
        endif()
    endforeach()
    # A product that ships its ffmpeg runs that one only (VideoExporter::ffmpegPath).
    if(LYRICVST_FFMPEG_EXE)
        target_compile_definitions(${target} PUBLIC LYRICVST_SHIPS_FFMPEG=1)
    endif()
    target_compile_definitions(${target} PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        # The app's own window, menus and transport (Source/StandaloneApp.cpp).
        JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
        # Songs in MP3 everywhere, and WMA through Windows Media on Windows.
        # M4A / AAC: Core Audio reads them on the Mac; on Windows the app
        # decodes them with Media Foundation (Core/SongDecoder.cpp).
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_USE_WINDOWS_MEDIA_FORMAT=1
    )
    if(WIN32)
        # Media Foundation's GUIDs (a static library); its DLLs load when a
        # song needs them, so the app starts without them (Windows N).
        target_link_libraries(${target} PRIVATE mfuuid ole32)
    endif()
    target_link_libraries(${target} PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_dsp
    )
    # PUBLIC: the test programs include AboutNotices.h too.
    target_link_libraries(${target} PUBLIC LyricLegalData LyricFontData)
    juce_generate_juce_header(${target})
endfunction()

lyricvst_setup_plugin(LyricVST)

# Audio Playground: the audio visualizer edition, built from the same code without the
# lyric features (Source/Edition.h). A separate product with its own identity.
if(LYRICVST_BUILD_AUDIOLAB)
    juce_add_plugin(AudioLab
        COMPANY_NAME "Hainstorm"
        BUNDLE_ID "com.hainstorm.AudioPlayground"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        COPY_PLUGIN_AFTER_BUILD ${LYRICVST_COPY_PLUGIN_AFTER_BUILD}
        PLUGIN_MANUFACTURER_CODE "HAIN"
        PLUGIN_CODE "AUDL"
        FORMATS ${LYRICVST_FORMATS}
        PLUGIN_NAME "Audio Playground"
        DESCRIPTION "Audio Playground"
        PRODUCT_NAME "Audio Playground"
        DOCUMENT_EXTENSIONS audioplayground
        ICON_BIG "${AUDIOLAB_ICON}"
    )
    lyricvst_setup_plugin(AudioLab)
    target_compile_definitions(AudioLab PUBLIC LYRICVST_AUDIOLAB=1)
endif()

if(LYRICVST_BUILD_TESTS)
    add_executable(FileSafetyChecks Tests/FileSafetyChecks.cpp)
    target_link_libraries(FileSafetyChecks PRIVATE juce::juce_core)
    target_compile_definitions(FileSafetyChecks PRIVATE JUCE_USE_CURL=0)
    add_test(NAME FileSafetyChecks COMMAND FileSafetyChecks)
    add_executable(EncoderProcessChecks Tests/EncoderProcessChecks.cpp Core/EncoderProcess.cpp)
    target_compile_features(EncoderProcessChecks PRIVATE cxx_std_20)
    add_test(NAME EncoderProcessChecks COMMAND EncoderProcessChecks)
    set_tests_properties(EncoderProcessChecks PROPERTIES TIMEOUT 15)

    add_executable(LyricVSTAudioAnalyzerChecks
        Tests/AudioAnalyzerChecks.cpp Core/AudioAnalyzer.cpp)
    target_link_libraries(LyricVSTAudioAnalyzerChecks PRIVATE juce::juce_dsp)
    target_compile_definitions(LyricVSTAudioAnalyzerChecks PRIVATE
        JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_compile_features(LyricVSTAudioAnalyzerChecks PRIVATE cxx_std_20)

    add_executable(LyricVSTExporterSmoke Tests/ExporterSmoke.cpp)
    target_link_libraries(LyricVSTExporterSmoke PRIVATE
        LyricVST
        juce::juce_audio_processors
        juce::juce_audio_utils
    )
    target_compile_features(LyricVSTExporterSmoke PRIVATE cxx_std_20)

    add_executable(LyricVSTEditorSnapshot Tests/EditorSnapshot.cpp)
    target_link_libraries(LyricVSTEditorSnapshot PRIVATE
        LyricVST
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_gui_extra
    )
    target_compile_features(LyricVSTEditorSnapshot PRIVATE cxx_std_20)

    add_executable(LyricVSTEditorInteractions Tests/EditorInteractions.cpp)
    target_link_libraries(LyricVSTEditorInteractions PRIVATE
        LyricVST
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_gui_extra
    )
    target_compile_features(LyricVSTEditorInteractions PRIVATE cxx_std_20)
    if(WIN32)
        # A console program like the other tests: START_JUCE_APPLICATION makes
        # a WinMain on Windows otherwise, and the test does not link.
        target_compile_definitions(LyricVSTEditorInteractions PRIVATE _CONSOLE)
    endif()

    add_executable(LyricVSTCreativeEffectsChecks Tests/CreativeEffectsChecks.cpp)
    target_link_libraries(LyricVSTCreativeEffectsChecks PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra)
    target_compile_features(LyricVSTCreativeEffectsChecks PRIVATE cxx_std_20)

    # Visual review tool (not a test): contact sheets of every effect pair.
    add_executable(LyricVSTEffectGallery Tests/EffectGallery.cpp)
    target_link_libraries(LyricVSTEffectGallery PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra)
    target_compile_features(LyricVSTEffectGallery PRIVATE cxx_std_20)

    # Review tool (not a test): a look's cue arrival, frame by frame.
    add_executable(LyricVSTLookFilm Tests/LookFilm.cpp)
    target_link_libraries(LyricVSTLookFilm PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra)
    target_compile_features(LyricVSTLookFilm PRIVATE cxx_std_20)

    # Review tool (not a test): a host that loads a built VST3 from its file
    # and works it hard (its own JUCE, as a DAW is).
    add_executable(LyricVSTPluginStress Tests/PluginStress.cpp)
    target_link_libraries(LyricVSTPluginStress PRIVATE
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra)
    target_compile_definitions(LyricVSTPluginStress PRIVATE
        JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JUCE_STANDALONE_APPLICATION=1)
    target_compile_features(LyricVSTPluginStress PRIVATE cxx_std_20)

    # Review tool (not a test): a saved project exported as the app does it.
    add_executable(LyricVSTProjectExport Tests/ProjectExport.cpp)
    target_link_libraries(LyricVSTProjectExport PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra)
    target_compile_features(LyricVSTProjectExport PRIVATE cxx_std_20)

    # Review tool (not a test): pairwise parameter compatibility report.
    add_executable(LyricVSTCompatMatrix Tests/CompatMatrix.cpp)
    target_link_libraries(LyricVSTCompatMatrix PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra)
    target_compile_features(LyricVSTCompatMatrix PRIVATE cxx_std_20)

    # Random looks, sizes and scripts through the renderer (a short run is a
    # test; a long one under the sanitizers is a review tool).
    add_executable(LyricVSTRenderFuzz Tests/RenderFuzz.cpp)
    target_link_libraries(LyricVSTRenderFuzz PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra)
    target_compile_features(LyricVSTRenderFuzz PRIVATE cxx_std_20)

    # The app (Standalone): audio track, playback, export, projects, undo;
    # and damaged projects (a short run is a test; a long one under the
    # sanitizers is a review tool).
    set(LYRICVST_APP_CHECKS LyricVST)
    if(LYRICVST_BUILD_AUDIOLAB)
        list(APPEND LYRICVST_APP_CHECKS AudioLab)
    endif()
    foreach(edition ${LYRICVST_APP_CHECKS})
        foreach(tool AppChecks ProjectFuzz)
            add_executable(${edition}${tool} Tests/${tool}.cpp)
            target_link_libraries(${edition}${tool} PRIVATE ${edition}
                juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra)
            target_compile_features(${edition}${tool} PRIVATE cxx_std_20)
        endforeach()
    endforeach()

    if(LYRICVST_BUILD_AUDIOLAB)
        # Audio Playground: its own checks, screenshot tool and render fuzz, linked to its shared code.
        foreach(tool AudioLabChecks AudioLabEditorSnapshot AudioLabRenderFuzz)
            if(tool STREQUAL "AudioLabChecks")
                add_executable(${tool} Tests/AudioLabChecks.cpp)
            elseif(tool STREQUAL "AudioLabRenderFuzz")
                add_executable(${tool} Tests/RenderFuzz.cpp)
            else()
                add_executable(${tool} Tests/EditorSnapshot.cpp)
            endif()
            target_link_libraries(${tool} PRIVATE AudioLab
                juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra)
            target_compile_features(${tool} PRIVATE cxx_std_20)
        endforeach()
    endif()

    # The tests export with the ffmpeg that ships, when one is given: it is
    # looked for beside the test programs first.
    if(LYRICVST_FFMPEG_EXE)
        configure_file("${LYRICVST_FFMPEG_EXE}" "${CMAKE_CURRENT_BINARY_DIR}/ffmpeg${CMAKE_EXECUTABLE_SUFFIX}" COPYONLY)
        # Visual Studio builds the test programs into a folder for each
        # configuration (Release, Debug): the ffmpeg goes beside them there.
        get_property(lyricvst_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
        if(WIN32 AND lyricvst_multi_config)
            add_custom_target(LyricVSTTestFfmpeg ALL
                COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${LYRICVST_FFMPEG_EXE}"
                        "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/ffmpeg.exe")
        endif()
    endif()

    enable_testing()

    add_executable(LyricVSTPresetBlendChecks Tests/PresetBlendChecks.cpp)
    target_link_libraries(LyricVSTPresetBlendChecks PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra)
    target_compile_features(LyricVSTPresetBlendChecks PRIVATE cxx_std_20)
    add_test(NAME LyricVSTPresetBlendChecks COMMAND LyricVSTPresetBlendChecks)
    foreach(edition ${LYRICVST_APP_CHECKS})
        add_test(NAME ${edition}AppChecks COMMAND ${edition}AppChecks)
        add_test(NAME ${edition}ShareCopy COMMAND ${edition}AppChecks --share-copy)
        add_test(NAME ${edition}PendingEdits COMMAND ${edition}AppChecks --pending-edits)
        add_test(NAME ${edition}BackgroundSave COMMAND ${edition}AppChecks --background-save)
        add_test(NAME ${edition}DeviceExport COMMAND ${edition}AppChecks --device-export)
        add_test(NAME ${edition}OfflineSong COMMAND ${edition}AppChecks --offline-song)
        set_tests_properties(${edition}AppChecks PROPERTIES TIMEOUT 120)
        add_test(NAME ${edition}ProjectFuzz COMMAND ${edition}ProjectFuzz 30 1)
        set_tests_properties(${edition}ProjectFuzz PROPERTIES TIMEOUT 120)
    endforeach()
    if(LYRICVST_BUILD_AUDIOLAB)
        add_test(NAME AudioLabChecks COMMAND AudioLabChecks)
        set_tests_properties(AudioLabChecks PROPERTIES TIMEOUT 60)
    endif()
    set_tests_properties(LyricVSTPresetBlendChecks PROPERTIES TIMEOUT 40)

    add_executable(LyricVSTLibraryChecks Tests/LibraryChecks.cpp)
    target_link_libraries(LyricVSTLibraryChecks PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra)
    target_compile_features(LyricVSTLibraryChecks PRIVATE cxx_std_20)
    add_test(NAME LyricVSTLibraryChecks COMMAND LyricVSTLibraryChecks)
    set_tests_properties(LyricVSTLibraryChecks PROPERTIES TIMEOUT 40)
    add_executable(LyricVSTHostUndoChecks Tests/HostUndoChecks.cpp)
    target_link_libraries(LyricVSTHostUndoChecks PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra)
    target_compile_features(LyricVSTHostUndoChecks PRIVATE cxx_std_20)
    add_test(NAME LyricVSTHostUndoChecks COMMAND LyricVSTHostUndoChecks)
    set_tests_properties(LyricVSTHostUndoChecks PROPERTIES TIMEOUT 40)
    add_test(NAME LyricVSTAudioAnalyzerChecks COMMAND LyricVSTAudioAnalyzerChecks)
    if(TARGET LyricVSTAppChecks)
        add_test(NAME LyricVSTPasteLines COMMAND LyricVSTAppChecks --paste-lines)
    endif()
    add_test(NAME LyricVSTExporterSmoke COMMAND LyricVSTExporterSmoke)
    add_test(NAME LyricVSTAppPause COMMAND LyricVSTExporterSmoke --app-pause)
    add_test(NAME LyricVSTAppShort COMMAND LyricVSTExporterSmoke --app-short)
    add_test(NAME LyricVSTHostTimeout COMMAND LyricVSTExporterSmoke --host-timeout)
    set_tests_properties(LyricVSTAppPause LyricVSTAppShort LyricVSTHostTimeout PROPERTIES TIMEOUT 45)
    add_test(NAME LyricVSTInkExportSmoke COMMAND LyricVSTExporterSmoke --ink)
    add_test(NAME LyricVSTPaperExportSmoke COMMAND LyricVSTExporterSmoke --paper)
    add_test(NAME LyricVSTDarkPaperExportSmoke COMMAND LyricVSTExporterSmoke --paper-dark)
    add_test(NAME LyricVSTBlendExportSmoke COMMAND LyricVSTExporterSmoke --blend)
    add_test(NAME LyricVSTSwipeExportSmoke COMMAND LyricVSTExporterSmoke --blend-swipe)
    add_test(NAME LyricVSTChannelExportSmoke COMMAND LyricVSTExporterSmoke --blend-crt)
    add_test(NAME LyricVSTAlphaExportSmoke COMMAND LyricVSTExporterSmoke --alpha)
    add_test(NAME LyricVSTRateExportSmoke COMMAND LyricVSTExporterSmoke --rate)
    add_test(NAME LyricVSTNtscExportSmoke COMMAND LyricVSTExporterSmoke --ntsc)
    add_test(NAME LyricVSTRenderFuzz COMMAND LyricVSTRenderFuzz 120 1)
    if(LYRICVST_BUILD_AUDIOLAB)
        add_test(NAME AudioLabRenderFuzz COMMAND AudioLabRenderFuzz 120 1)
        set_tests_properties(AudioLabRenderFuzz PROPERTIES TIMEOUT 60)
    endif()
    set_tests_properties(LyricVSTRateExportSmoke LyricVSTRenderFuzz PROPERTIES TIMEOUT 60)
    set_tests_properties(LyricVSTAlphaExportSmoke PROPERTIES TIMEOUT 40)
    set_tests_properties(LyricVSTBlendExportSmoke LyricVSTSwipeExportSmoke LyricVSTChannelExportSmoke PROPERTIES TIMEOUT 40)
    set_tests_properties(LyricVSTPaperExportSmoke LyricVSTDarkPaperExportSmoke PROPERTIES TIMEOUT 40)
    set_tests_properties(LyricVSTInkExportSmoke PROPERTIES TIMEOUT 40)
    add_test(NAME LyricVSTEditorInteractions COMMAND LyricVSTEditorInteractions)
    add_test(NAME LyricVSTCreativeEffectsChecks COMMAND LyricVSTCreativeEffectsChecks)
    set_tests_properties(LyricVSTCreativeEffectsChecks PROPERTIES TIMEOUT 40)
    set_tests_properties(LyricVSTAudioAnalyzerChecks LyricVSTExporterSmoke PROPERTIES TIMEOUT 40)
    set_tests_properties(LyricVSTEditorInteractions PROPERTIES TIMEOUT 20)
endif()

# Timing Lab: the suite's video app, an app only, built from its own sources
# (TimingLab/, see TIMING_LAB.md). Off by default: Lyric Video Maker and Audio
# Playground build exactly as before either way.
option(LYRICVST_BUILD_TIMINGLAB "Also build Timing Lab, the video app (TimingLab/)" OFF)
if(LYRICVST_BUILD_TIMINGLAB)
    add_subdirectory(TimingLab)
endif()
