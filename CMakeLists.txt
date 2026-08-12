cmake_minimum_required(VERSION 3.22)
cmake_policy(SET CMP0177 NEW)

project(LyricVST VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE Setup
include(FetchContent)
FetchContent_Declare(
    juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.6
)
FetchContent_MakeAvailable(juce)

juce_add_plugin(LyricVST
    COMPANY_NAME "Hainstorm"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD TRUE
    PLUGIN_MANUFACTURER_CODE "HAIN"
    PLUGIN_CODE "LYRC"
    FORMATS VST3 AU
    PRODUCT_NAME "LyricVST"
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
    Source/CrtRenderer.cpp
    Source/CrtRenderer.h
    Source/TimelineComponent.cpp
    Source/TimelineComponent.h
    Source/PropertyInspector.cpp
    Source/PropertyInspector.h
    Source/VideoExporter.cpp
    Source/VideoExporter.h
    Source/AppNapDisabler.mm
    Source/AppNapDisabler.h
    Source/ExportPanel.cpp
    Source/ExportPanel.h
    Source/PresetManager.cpp
    Source/PresetManager.h
    Source/LyricLineEditor.cpp
    Source/LyricLineEditor.h
    Source/ResonanceEngine.cpp
    Source/ResonanceEngine.h
)

# FFmpeg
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
