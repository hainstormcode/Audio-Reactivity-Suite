cmake_minimum_required(VERSION 3.22)
cmake_policy(SET CMP0177 NEW)

project(LyricVST VERSION 2.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(LYRICVST_COPY_PLUGIN_AFTER_BUILD "Copy the built plugin into the user's plug-in folders" ON)
option(LYRICVST_BUILD_TESTS "Build LyricVST integration smoke tests" OFF)

# JUCE Setup
include(FetchContent)
FetchContent_Declare(
    juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.6
)
FetchContent_MakeAvailable(juce)

# AU is Mac only.
set(LYRICVST_FORMATS VST3)
if(APPLE)
    list(APPEND LYRICVST_FORMATS AU)
endif()

juce_add_plugin(LyricVST
    COMPANY_NAME "Hainstorm"
    BUNDLE_ID "com.hainstorm.LyricVSTv2"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD ${LYRICVST_COPY_PLUGIN_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE "HAIN"
    PLUGIN_CODE "LYV2"
    FORMATS ${LYRICVST_FORMATS}
    # Keep the existing V2 identity for saved DAW projects; the shipping name
    # no longer needs a suffix now that the original plugin has been retired.
    PLUGIN_NAME "lyricVST"
    DESCRIPTION "lyricVST"
    PRODUCT_NAME "lyricVST"
)

target_sources(LyricVST PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/LyricManager.cpp
    Source/LyricManager.h
    Source/AudioAnalyzer.cpp
    Source/AudioAnalyzer.h
    Source/FrameRenderer.cpp
    Source/Transitions.cpp
    Source/LookRenderer.cpp
    Source/LyricPreview.cpp
    Source/LyricText.cpp
    Source/LookParams.h
    Source/RenderKit.h
    Source/FrameRenderer.h
    Source/Transitions.h
    Source/LookRenderer.h
    Source/LyricPreview.h
    Source/LyricText.h
    Source/TimelineComponent.cpp
    Source/TimelineComponent.h
    Source/DesignPanel.cpp
    Source/DesignPanel.h
    Source/VideoExporter.cpp
    Source/VideoExporter.h
    Source/ExportPanel.cpp
    Source/ExportPanel.h
    Source/PresetManager.cpp
    Source/PresetManager.h
    Source/LyricLineEditor.cpp
    Source/LyricLineEditor.h
    Source/LyricLookAndFeel.h
    Source/LyricTextEditor.h
    Source/PreviewWelcome.h
    Source/CreativeEffects.h
    Source/LyricRenderContext.h
    Source/Watercolor.cpp
    Source/Watercolor.h
    Source/CutPaperStage.cpp
    Source/CutPaperStage.h
    Source/PosedLayout.cpp
    Source/PosedLayout.h
    Source/LetterStyle.cpp
    Source/LetterStyle.h
    Source/AudioVisual.cpp
    Source/AudioVisual.h
    Source/TemplateManager.cpp
    Source/TemplateManager.h
    Source/NewcomerTour.h
    Source/LookModifiers.h
    Source/MaterialPalette.h
    Source/MaterialMath.h
    Source/MaterialGlyphField.h
    Source/PresetBlend.h
    Source/PresetBlendBar.h
    Source/LookControls.h
    Source/LookAdvice.h
    Source/RenderCost.h
    Source/ColourPicker.cpp
    Source/ColourPicker.h
    Source/ColourLut.h
    Source/AudioRoutes.h
    Source/HoverHelp.h
)

# FFmpeg
if(MSVC)
    # Windows: vcpkg's static FFmpeg (with x264), see build-windows.ps1.
    find_package(FFMPEG REQUIRED)
    set(AVCODEC_INCLUDE_DIRS ${FFMPEG_INCLUDE_DIRS})
    set(FFMPEG_LIBS ${FFMPEG_LIBRARIES})
    # A static FFmpeg also needs x264 and these Windows libraries.
    find_library(X264_LIB NAMES libx264 x264)
    if(X264_LIB)
        list(APPEND FFMPEG_LIBS ${X264_LIB})
    endif()
    list(APPEND FFMPEG_LIBS bcrypt ws2_32 secur32 ole32 user32 strmiids mfplat mfuuid)
    target_include_directories(LyricVST PRIVATE ${FFMPEG_INCLUDE_DIRS})
    target_link_directories(LyricVST PRIVATE ${FFMPEG_LIBRARY_DIRS})
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(AVCODEC REQUIRED libavcodec)
    pkg_check_modules(AVFORMAT REQUIRED libavformat)
    pkg_check_modules(SWSCALE REQUIRED libswscale)
    pkg_check_modules(AVUTIL REQUIRED libavutil)

    target_include_directories(LyricVST PRIVATE
        ${AVCODEC_INCLUDE_DIRS}
        ${AVFORMAT_INCLUDE_DIRS}
        ${SWSCALE_INCLUDE_DIRS}
        ${AVUTIL_INCLUDE_DIRS}
    )

    target_link_directories(LyricVST PRIVATE
        ${AVCODEC_LIBRARY_DIRS}
        ${AVFORMAT_LIBRARY_DIRS}
        ${SWSCALE_LIBRARY_DIRS}
        ${AVUTIL_LIBRARY_DIRS}
    )

    # Resolve full library paths for reliable linking
    find_library(AVCODEC_LIB avcodec HINTS ${AVCODEC_LIBRARY_DIRS})
    find_library(AVFORMAT_LIB avformat HINTS ${AVFORMAT_LIBRARY_DIRS})
    find_library(SWSCALE_LIB swscale HINTS ${SWSCALE_LIBRARY_DIRS})
    find_library(AVUTIL_LIB avutil HINTS ${AVUTIL_LIBRARY_DIRS})

    set(FFMPEG_LIBS ${AVFORMAT_LIB} ${AVCODEC_LIB} ${SWSCALE_LIB} ${AVUTIL_LIB})
endif()

target_link_libraries(LyricVST PRIVATE ${FFMPEG_LIBS})

# Ensure FFmpeg is available in all plugin format targets
foreach(format_target LyricVST_AU LyricVST_VST3 LyricVST_Standalone)
    if(TARGET ${format_target})
        target_include_directories(${format_target} PRIVATE
            ${AVCODEC_INCLUDE_DIRS}
            ${AVFORMAT_INCLUDE_DIRS}
            ${SWSCALE_INCLUDE_DIRS}
            ${AVUTIL_INCLUDE_DIRS}
        )
        target_link_libraries(${format_target} PRIVATE ${FFMPEG_LIBS})
    endif()
endforeach()

# Windows: the bounced audio is attached by ffmpeg.exe, shipped inside the
# plug-in bundle next to the plug-in binary (LYRICVST_FFMPEG_EXE).
if(WIN32 AND LYRICVST_FFMPEG_EXE AND TARGET LyricVST_VST3)
    add_custom_command(TARGET LyricVST_VST3 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy "${LYRICVST_FFMPEG_EXE}" "$<TARGET_FILE_DIR:LyricVST_VST3>/ffmpeg.exe")
endif()

target_compile_definitions(LyricVST PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(LyricVST PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_dsp
    juce::juce_opengl
)

juce_generate_juce_header(LyricVST)

if(LYRICVST_BUILD_TESTS)
    add_executable(LyricVSTAudioAnalyzerChecks
        Tests/AudioAnalyzerChecks.cpp Source/AudioAnalyzer.cpp)
    target_link_libraries(LyricVSTAudioAnalyzerChecks PRIVATE juce::juce_dsp)
    target_compile_definitions(LyricVSTAudioAnalyzerChecks PRIVATE
        JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_compile_features(LyricVSTAudioAnalyzerChecks PRIVATE cxx_std_20)

    add_executable(LyricVSTExporterSmoke Tests/ExporterSmoke.cpp)
    target_include_directories(LyricVSTExporterSmoke PRIVATE
        ${AVCODEC_INCLUDE_DIRS}
        ${AVFORMAT_INCLUDE_DIRS}
        ${SWSCALE_INCLUDE_DIRS}
        ${AVUTIL_INCLUDE_DIRS}
    )
    target_link_libraries(LyricVSTExporterSmoke PRIVATE
        LyricVST
        juce::juce_audio_processors
        juce::juce_audio_utils
        ${FFMPEG_LIBS}
    )
    target_compile_features(LyricVSTExporterSmoke PRIVATE cxx_std_20)

    add_executable(LyricVSTEditorSnapshot Tests/EditorSnapshot.cpp)
    target_include_directories(LyricVSTEditorSnapshot PRIVATE
        ${AVCODEC_INCLUDE_DIRS}
        ${AVFORMAT_INCLUDE_DIRS}
        ${SWSCALE_INCLUDE_DIRS}
        ${AVUTIL_INCLUDE_DIRS}
    )
    target_link_libraries(LyricVSTEditorSnapshot PRIVATE
        LyricVST
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_gui_extra
        ${FFMPEG_LIBS}
    )
    target_compile_features(LyricVSTEditorSnapshot PRIVATE cxx_std_20)

    add_executable(LyricVSTEditorInteractions Tests/EditorInteractions.cpp)
    target_include_directories(LyricVSTEditorInteractions PRIVATE
        ${AVCODEC_INCLUDE_DIRS}
        ${AVFORMAT_INCLUDE_DIRS}
        ${SWSCALE_INCLUDE_DIRS}
        ${AVUTIL_INCLUDE_DIRS}
    )
    target_link_libraries(LyricVSTEditorInteractions PRIVATE
        LyricVST
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_gui_extra
        ${FFMPEG_LIBS}
    )
    target_compile_features(LyricVSTEditorInteractions PRIVATE cxx_std_20)

    add_executable(LyricVSTCreativeEffectsChecks Tests/CreativeEffectsChecks.cpp)
    target_include_directories(LyricVSTCreativeEffectsChecks PRIVATE
        ${AVCODEC_INCLUDE_DIRS} ${AVFORMAT_INCLUDE_DIRS}
        ${SWSCALE_INCLUDE_DIRS} ${AVUTIL_INCLUDE_DIRS})
    target_link_libraries(LyricVSTCreativeEffectsChecks PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra ${FFMPEG_LIBS})
    target_compile_features(LyricVSTCreativeEffectsChecks PRIVATE cxx_std_20)

    # Visual review tool (not a test): contact sheets of every effect pair.
    add_executable(LyricVSTEffectGallery Tests/EffectGallery.cpp)
    target_include_directories(LyricVSTEffectGallery PRIVATE
        ${AVCODEC_INCLUDE_DIRS} ${AVFORMAT_INCLUDE_DIRS}
        ${SWSCALE_INCLUDE_DIRS} ${AVUTIL_INCLUDE_DIRS})
    target_link_libraries(LyricVSTEffectGallery PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra ${FFMPEG_LIBS})
    target_compile_features(LyricVSTEffectGallery PRIVATE cxx_std_20)

    # Review tool (not a test): pairwise parameter compatibility report.
    add_executable(LyricVSTCompatMatrix Tests/CompatMatrix.cpp)
    target_include_directories(LyricVSTCompatMatrix PRIVATE
        ${AVCODEC_INCLUDE_DIRS} ${AVFORMAT_INCLUDE_DIRS}
        ${SWSCALE_INCLUDE_DIRS} ${AVUTIL_INCLUDE_DIRS})
    target_link_libraries(LyricVSTCompatMatrix PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra ${FFMPEG_LIBS})
    target_compile_features(LyricVSTCompatMatrix PRIVATE cxx_std_20)

    enable_testing()
    add_executable(LyricVSTPresetBlendChecks Tests/PresetBlendChecks.cpp)
    target_include_directories(LyricVSTPresetBlendChecks PRIVATE
        ${AVCODEC_INCLUDE_DIRS} ${AVFORMAT_INCLUDE_DIRS} ${SWSCALE_INCLUDE_DIRS} ${AVUTIL_INCLUDE_DIRS})
    target_link_libraries(LyricVSTPresetBlendChecks PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra ${FFMPEG_LIBS})
    target_compile_features(LyricVSTPresetBlendChecks PRIVATE cxx_std_20)
    add_test(NAME LyricVSTPresetBlendChecks COMMAND LyricVSTPresetBlendChecks)
    set_tests_properties(LyricVSTPresetBlendChecks PROPERTIES TIMEOUT 40)

    add_executable(LyricVSTTemplateChecks Tests/TemplateChecks.cpp)
    target_include_directories(LyricVSTTemplateChecks PRIVATE
        ${AVCODEC_INCLUDE_DIRS} ${AVFORMAT_INCLUDE_DIRS}
        ${SWSCALE_INCLUDE_DIRS} ${AVUTIL_INCLUDE_DIRS})
    target_link_libraries(LyricVSTTemplateChecks PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra ${FFMPEG_LIBS})
    target_compile_features(LyricVSTTemplateChecks PRIVATE cxx_std_20)
    add_test(NAME LyricVSTTemplateChecks COMMAND LyricVSTTemplateChecks)
    set_tests_properties(LyricVSTTemplateChecks PROPERTIES TIMEOUT 40)
    add_executable(LyricVSTHostUndoChecks Tests/HostUndoChecks.cpp)
    target_include_directories(LyricVSTHostUndoChecks PRIVATE
        ${AVCODEC_INCLUDE_DIRS} ${AVFORMAT_INCLUDE_DIRS}
        ${SWSCALE_INCLUDE_DIRS} ${AVUTIL_INCLUDE_DIRS})
    target_link_libraries(LyricVSTHostUndoChecks PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra ${FFMPEG_LIBS})
    target_compile_features(LyricVSTHostUndoChecks PRIVATE cxx_std_20)
    add_test(NAME LyricVSTHostUndoChecks COMMAND LyricVSTHostUndoChecks)
    set_tests_properties(LyricVSTHostUndoChecks PROPERTIES TIMEOUT 40)
    add_test(NAME LyricVSTAudioAnalyzerChecks COMMAND LyricVSTAudioAnalyzerChecks)
    add_test(NAME LyricVSTExporterSmoke COMMAND LyricVSTExporterSmoke)
    add_test(NAME LyricVSTInkExportSmoke COMMAND LyricVSTExporterSmoke --ink)
    add_test(NAME LyricVSTPaperExportSmoke COMMAND LyricVSTExporterSmoke --paper)
    add_test(NAME LyricVSTDarkPaperExportSmoke COMMAND LyricVSTExporterSmoke --paper-dark)
    add_test(NAME LyricVSTBlendExportSmoke COMMAND LyricVSTExporterSmoke --blend)
    add_test(NAME LyricVSTSwipeExportSmoke COMMAND LyricVSTExporterSmoke --blend-swipe)
    add_test(NAME LyricVSTChannelExportSmoke COMMAND LyricVSTExporterSmoke --blend-crt)
    set_tests_properties(LyricVSTBlendExportSmoke LyricVSTSwipeExportSmoke LyricVSTChannelExportSmoke PROPERTIES TIMEOUT 40)
    set_tests_properties(LyricVSTPaperExportSmoke LyricVSTDarkPaperExportSmoke PROPERTIES TIMEOUT 40)
    set_tests_properties(LyricVSTInkExportSmoke PROPERTIES TIMEOUT 40)
    add_test(NAME LyricVSTEditorInteractions COMMAND LyricVSTEditorInteractions)
    add_test(NAME LyricVSTCreativeEffectsChecks COMMAND LyricVSTCreativeEffectsChecks)
    set_tests_properties(LyricVSTCreativeEffectsChecks PROPERTIES TIMEOUT 40)
    set_tests_properties(LyricVSTAudioAnalyzerChecks LyricVSTExporterSmoke PROPERTIES TIMEOUT 40)
    set_tests_properties(LyricVSTEditorInteractions PROPERTIES TIMEOUT 20)
endif()
