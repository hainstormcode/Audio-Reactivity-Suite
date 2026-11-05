# Timing Lab: the suite's video app (TIMING_LAB.md). An app only: no VST3 or
# AU. Built from its own sources (TimingLab/Source, begun as a copy of
# Source/), so nothing here is part of Lyric Video Maker or Audio Playground.
# The root CMakeLists.txt adds this directory with -DLYRICVST_BUILD_TIMINGLAB=ON.

if(APPLE)
    set(TIMINGLAB_ICON "${CMAKE_CURRENT_SOURCE_DIR}/Resources/timingLABicon-mac.png")
else()
    set(TIMINGLAB_ICON "${CMAKE_CURRENT_SOURCE_DIR}/Resources/timingLABicon.png")
endif()

juce_add_plugin(TimingLab
    COMPANY_NAME "Hainstorm"
    BUNDLE_ID "com.hainstorm.TimingLab"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE "HAIN"
    PLUGIN_CODE "TMLB"
    # The app alone (Source/StandaloneApp.cpp is its window, menus and transport).
    FORMATS Standalone
    PLUGIN_NAME "Timing Lab"
    DESCRIPTION "Timing Lab"
    PRODUCT_NAME "Timing Lab"
    # Its project files open in it (Finder / Explorer double-click).
    DOCUMENT_EXTENSIONS timinglab
    ICON_BIG "${TIMINGLAB_ICON}"
)

file(GLOB TIMINGLAB_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.h")
if(APPLE)
    # The Mac's video reader (AVFoundation) is Objective-C++.
    file(GLOB TIMINGLAB_MAC_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.mm")
    set_source_files_properties(${TIMINGLAB_MAC_SOURCES} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    list(APPEND TIMINGLAB_SOURCES ${TIMINGLAB_MAC_SOURCES})
endif()

# Factory looks: every look file in TimingLab/FactoryLooks/ (the root's
# generator, reading this directory's FactoryLooks/).
lyricvst_generate_factory_looks("${CMAKE_CURRENT_BINARY_DIR}/FactoryLooksData.cpp")
list(APPEND TIMINGLAB_SOURCES "${CMAKE_CURRENT_BINARY_DIR}/FactoryLooksData.cpp")

target_sources(TimingLab PRIVATE ${TIMINGLAB_SOURCES})

# The ffmpeg program that encodes the exports travels with the app, as with
# the other products: ffmpeg.exe beside it on Windows, Contents/Helpers on the Mac.
if(LYRICVST_FFMPEG_EXE AND TARGET TimingLab_Standalone)
    if(WIN32)
        add_custom_command(TARGET TimingLab_Standalone POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy "${LYRICVST_FFMPEG_EXE}" "$<TARGET_FILE_DIR:TimingLab_Standalone>/ffmpeg.exe")
    elseif(APPLE)
        add_custom_command(TARGET TimingLab_Standalone POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:TimingLab_Standalone>/Helpers"
            COMMAND ${CMAKE_COMMAND} -E copy "${LYRICVST_FFMPEG_EXE}" "$<TARGET_BUNDLE_CONTENT_DIR:TimingLab_Standalone>/Helpers/ffmpeg")
    endif()
endif()
if(LYRICVST_FFMPEG_EXE)
    target_compile_definitions(TimingLab PUBLIC LYRICVST_SHIPS_FFMPEG=1)
endif()

target_compile_definitions(TimingLab PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    # The checks and the screenshot tool run the message loop themselves
    # (MessageManager::runDispatchLoopUntil); the app never runs a modal loop.
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=1
)
if(WIN32)
    # Media Foundation: songs (SongDecoder) and video files (VideoReader).
    # Its DLLs load when a file needs them, so the app starts without them.
    target_link_libraries(TimingLab PRIVATE mfuuid ole32)
endif()
if(APPLE)
    target_link_libraries(TimingLab PUBLIC "-framework AVFoundation" "-framework CoreMedia" "-framework CoreVideo")
endif()
target_link_libraries(TimingLab PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_dsp
)
target_link_libraries(TimingLab PUBLIC LyricLegalData)
juce_generate_juce_header(TimingLab)

if(LYRICVST_BUILD_TESTS)
    # The editor's screenshot tool (not a test).
    add_executable(TimingLabEditorSnapshot Tests/EditorSnapshot.cpp)
    # Checks of the app: identity, projects, and (as they come) media,
    # layers, rendering and the window.
    add_executable(TimingLabChecks Tests/TimingLabChecks.cpp)
    # Tempo detection on audio files, for tuning it (not a test).
    add_executable(TimingLabTempoProbe Tests/TempoProbe.cpp)
    # Masking brush tracking on a video file, for tuning it (not a test).
    add_executable(TimingLabRotoProbe Tests/RotoProbe.cpp)
    # Export speed on a real project, for tuning the renderer (not a test).
    add_executable(TimingLabExportProbe Tests/ExportProbe.cpp)
    foreach(tool TimingLabEditorSnapshot TimingLabChecks TimingLabTempoProbe TimingLabRotoProbe TimingLabExportProbe)
        target_link_libraries(${tool} PRIVATE TimingLab
            juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra)
        target_compile_features(${tool} PRIVATE cxx_std_20)
    endforeach()
    # The checks make their test videos with the ffmpeg the build ships, when there is one.
    if(LYRICVST_FFMPEG_EXE)
        file(TO_CMAKE_PATH "${LYRICVST_FFMPEG_EXE}" TIMINGLAB_TEST_FFMPEG) # (No backslashes in a C string.)
        target_compile_definitions(TimingLabChecks PRIVATE TIMINGLAB_TEST_FFMPEG="${TIMINGLAB_TEST_FFMPEG}")
        # Its exports look for ffmpeg.exe beside the program, as the app's do.
        if(WIN32)
            foreach(tool TimingLabChecks TimingLabExportProbe)
                add_custom_command(TARGET ${tool} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy "${LYRICVST_FFMPEG_EXE}" "$<TARGET_FILE_DIR:${tool}>/ffmpeg.exe")
            endforeach()
        endif()
    endif()
    add_test(NAME TimingLabChecks COMMAND TimingLabChecks)
    set_tests_properties(TimingLabChecks PROPERTIES TIMEOUT 120)
endif()
