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
    # What the Mac says when it asks for access to a folder a project's files are in.
    PLIST_TO_MERGE "<plist><dict>
        <key>NSDownloadsFolderUsageDescription</key><string>Timing Lab opens the videos, pictures and songs your projects use from your Downloads folder.</string>
        <key>NSDocumentsFolderUsageDescription</key><string>Timing Lab opens the videos, pictures and songs your projects use from your Documents folder.</string>
        <key>NSDesktopFolderUsageDescription</key><string>Timing Lab opens the videos, pictures and songs your projects use from your Desktop.</string>
        <key>NSRemovableVolumesUsageDescription</key><string>Timing Lab opens the videos, pictures and songs your projects use from removable disks.</string>
        <key>NSNetworkVolumesUsageDescription</key><string>Timing Lab opens the videos, pictures and songs your projects use from network volumes.</string>
    </dict></plist>"
)

file(GLOB TIMINGLAB_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.h"
    # The engine every product shares (Core/, at the root).
    "${CMAKE_SOURCE_DIR}/Core/*.cpp"
    "${CMAKE_SOURCE_DIR}/Core/*.h")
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
target_include_directories(TimingLab PUBLIC "${CMAKE_SOURCE_DIR}/Core" "${CMAKE_CURRENT_SOURCE_DIR}/Source")

# The masking brush's model: SAM 2.1 base plus (Meta, Apache-2.0), exported to
# ONNX in Models/SubjectModel (Models/README.md), run by ONNX Runtime
# (Microsoft, MIT). The runtime is fetched as Microsoft releases it (its
# headers to build with; its library ships with the app and is loaded when
# masking first needs it, so the app runs without it, masking as before).
# 1.23.2: the last release with a universal (Apple silicon and Intel) Mac library.
option(TIMINGLAB_SUBJECT_MODEL "Timing Lab: masking with SAM 2 (fetches ONNX Runtime)" ON)
set(TIMINGLAB_MODEL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Models/SubjectModel")
# The encoder (139 MB) is kept in parts (GitHub takes no file over 100 MB):
# joined again here, into the build, and shipped whole from there.
set(TIMINGLAB_ENCODER "${CMAKE_CURRENT_BINARY_DIR}/SubjectModel/encoder.onnx")
file(GLOB timinglab_encoder_parts "${TIMINGLAB_MODEL_DIR}/encoder.onnx.part*")
list(SORT timinglab_encoder_parts)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${timinglab_encoder_parts})
if(timinglab_encoder_parts)
    set(timinglab_encoder_stale TRUE)
    if(EXISTS "${TIMINGLAB_ENCODER}")
        set(timinglab_encoder_stale FALSE)
        foreach(part ${timinglab_encoder_parts})
            if("${part}" IS_NEWER_THAN "${TIMINGLAB_ENCODER}")
                set(timinglab_encoder_stale TRUE)
            endif()
        endforeach()
    endif()
    if(timinglab_encoder_stale)
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/SubjectModel")
        execute_process(COMMAND ${CMAKE_COMMAND} -E cat ${timinglab_encoder_parts}
                        OUTPUT_FILE "${TIMINGLAB_ENCODER}" RESULT_VARIABLE joined)
        if(NOT joined EQUAL 0)
            file(REMOVE "${TIMINGLAB_ENCODER}")
        endif()
    endif()
endif()
set(TIMINGLAB_ORT_LIBRARY "")
if(TIMINGLAB_SUBJECT_MODEL)
    set(ort_version 1.23.2)
    if(APPLE)
        set(ort_package onnxruntime-osx-universal2-${ort_version})
        set(ort_archive ${ort_package}.tgz)
        set(ort_sha256 49ae8e3a66ccb18d98ad3fe7f5906b6d7887df8a5edd40f49eb2b14e20885809)
        set(ort_library lib/libonnxruntime.${ort_version}.dylib)
        set(ort_shipped libonnxruntime.dylib)
    elseif(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(ort_package onnxruntime-win-x64-${ort_version})
        set(ort_archive ${ort_package}.zip)
        set(ort_sha256 0b38df9af21834e41e73d602d90db5cb06dbd1ca618948b8f1d66d607ac9f3cd)
        set(ort_library lib/onnxruntime.dll)
        set(ort_shipped onnxruntime.dll)
    endif()
    if(ort_package)
        set(ort_root "${CMAKE_BINARY_DIR}/_deps/${ort_package}")
        if(NOT EXISTS "${ort_root}/${ort_library}")
            message(STATUS "Timing Lab: fetching ONNX Runtime ${ort_version}")
            file(DOWNLOAD "https://github.com/microsoft/onnxruntime/releases/download/v${ort_version}/${ort_archive}"
                 "${CMAKE_BINARY_DIR}/_deps/${ort_archive}" EXPECTED_HASH SHA256=${ort_sha256} STATUS ort_status)
            list(GET ort_status 0 ort_code)
            if(ort_code EQUAL 0)
                file(ARCHIVE_EXTRACT INPUT "${CMAKE_BINARY_DIR}/_deps/${ort_archive}" DESTINATION "${CMAKE_BINARY_DIR}/_deps")
            else()
                message(WARNING "Timing Lab: ONNX Runtime could not be fetched (${ort_status}): masking is built without its model")
            endif()
        endif()
        if(EXISTS "${ort_root}/${ort_library}" AND EXISTS "${TIMINGLAB_ENCODER}")
            target_include_directories(TimingLab PRIVATE "${ort_root}/include")
            target_compile_definitions(TimingLab PRIVATE TIMINGLAB_HAS_ONNXRUNTIME=1)
            set(TIMINGLAB_ORT_LIBRARY "${ort_root}/${ort_library}")
        endif()
    endif()
endif()
set(TIMINGLAB_MODEL_FILES decoder.onnx memory_attention.onnx memory_attention_fixed.onnx memory_encoder.onnx)

# Automatic subtitles (Source/Subtitles.h): whisper.cpp (the ggml authors,
# MIT) with OpenAI's Whisper "base" model (MIT), on the computer, on the Mac
# and Windows alike. Fetched as released and checked by hash; built in
# (static); the model ships beside the app (Resources/Whisper, or Whisper/
# beside the program) and is loaded when subtitles are first made.
option(TIMINGLAB_SUBTITLES "Timing Lab: automatic subtitles with whisper.cpp (fetches it and its model)" ON)
set(TIMINGLAB_WHISPER_MODEL "")
if(TIMINGLAB_SUBTITLES)
    include(FetchContent)
    set(whisper_version 1.9.5)
    FetchContent_Declare(whisper
        URL "https://github.com/ggml-org/whisper.cpp/archive/refs/tags/v${whisper_version}.tar.gz"
        URL_HASH SHA256=ff1a9053feb509ff9d7729703355541ae9690073a6b1c40eb692c962e0dc1720
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    # Static, with nothing of its own but the library; the GPU on the Mac
    # (Metal, its shaders built in), the CPU's common instructions elsewhere
    # (the app runs on any x64 PC, not only the one it was built on).
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
    set(WHISPER_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
    set(GGML_NATIVE OFF CACHE BOOL "" FORCE)
    set(GGML_OPENMP OFF CACHE BOOL "" FORCE)
    set(GGML_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GGML_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    if(APPLE)
        set(GGML_METAL ON CACHE BOOL "" FORCE)
        set(GGML_METAL_EMBED_LIBRARY ON CACHE BOOL "" FORCE)
    endif()
    FetchContent_MakeAvailable(whisper)
    target_link_libraries(TimingLab PRIVATE whisper)
    target_compile_definitions(TimingLab PRIVATE TIMINGLAB_HAS_WHISPER=1)

    set(whisper_model "${CMAKE_BINARY_DIR}/_deps/whisper-model/ggml-base.bin")
    if(NOT EXISTS "${whisper_model}")
        message(STATUS "Timing Lab: fetching Whisper's base model (148 MB)")
        file(DOWNLOAD "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base.bin" "${whisper_model}"
             EXPECTED_HASH SHA256=60ed5bc3dd14eea856493d334349b405782ddcaf0028d4b5df4088345fba2efe STATUS model_status)
        list(GET model_status 0 model_code)
        if(NOT model_code EQUAL 0)
            file(REMOVE "${whisper_model}")
            message(WARNING "Timing Lab: Whisper's model could not be fetched (${model_status}): subtitles will say it is missing")
        endif()
    endif()
    if(EXISTS "${whisper_model}")
        set(TIMINGLAB_WHISPER_MODEL "${whisper_model}")
    endif()
endif()

# Timing Lab's own third-party notices (the model and its runtime), shown
# after the suite's in its About box (Source/AboutNotices.h): its notices
# file, SAM 2's licence, and ONNX Runtime's licence and notices, as fetched.
set(timinglab_notices "${CMAKE_CURRENT_BINARY_DIR}/Notices")
file(MAKE_DIRECTORY "${timinglab_notices}")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md" "${timinglab_notices}/TimingLabNotices.md" COPYONLY)
configure_file("${TIMINGLAB_MODEL_DIR}/LICENSE" "${timinglab_notices}/SAM2_LICENSE.txt" COPYONLY)
if(TIMINGLAB_SUBTITLES AND EXISTS "${whisper_SOURCE_DIR}/LICENSE")
    configure_file("${whisper_SOURCE_DIR}/LICENSE" "${timinglab_notices}/Whisper_LICENSE.txt" COPYONLY)
else()
    file(WRITE "${timinglab_notices}/Whisper_LICENSE.txt" "(Not in this build: whisper.cpp was not fetched.)\n")
endif()
if(TIMINGLAB_ORT_LIBRARY)
    configure_file("${ort_root}/LICENSE" "${timinglab_notices}/ONNXRuntime_LICENSE.txt" COPYONLY)
    configure_file("${ort_root}/ThirdPartyNotices.txt" "${timinglab_notices}/ONNXRuntime_ThirdPartyNotices.txt" COPYONLY)
else()
    file(WRITE "${timinglab_notices}/ONNXRuntime_LICENSE.txt" "(Not in this build: ONNX Runtime was not fetched.)\n")
    file(WRITE "${timinglab_notices}/ONNXRuntime_ThirdPartyNotices.txt" "(Not in this build.)\n")
endif()
juce_add_binary_data(TimingLabLegalData
    HEADER_NAME TimingLabNoticesData.h
    NAMESPACE TimingLabNotices
    SOURCES "${timinglab_notices}/TimingLabNotices.md" "${timinglab_notices}/SAM2_LICENSE.txt"
            "${timinglab_notices}/ONNXRuntime_LICENSE.txt" "${timinglab_notices}/ONNXRuntime_ThirdPartyNotices.txt"
            "${timinglab_notices}/Whisper_LICENSE.txt")
set_target_properties(TimingLabLegalData PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(TimingLab PUBLIC TimingLabLegalData)

# Copies the runtime and the model beside a program (`folder`: where the
# program looks: the app's Contents on the Mac, its own folder elsewhere).
function(timinglab_ship_model target)
    # Whisper's model, for subtitles.
    if(TIMINGLAB_WHISPER_MODEL)
        if(APPLE AND ARGC GREATER 1 AND ARGV1 STREQUAL "bundle")
            set(whisper_folder "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/Whisper")
        else()
            set(whisper_folder "$<TARGET_FILE_DIR:${target}>/Whisper")
        endif()
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${whisper_folder}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${TIMINGLAB_WHISPER_MODEL}" "${whisper_folder}/ggml-base.bin")
    endif()
    if(NOT TIMINGLAB_ORT_LIBRARY)
        return()
    endif()
    if(APPLE AND ARGC GREATER 1 AND ARGV1 STREQUAL "bundle")
        set(library_folder "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Frameworks")
        set(model_folder "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/SubjectModel")
    else()
        set(library_folder "$<TARGET_FILE_DIR:${target}>")
        set(model_folder "$<TARGET_FILE_DIR:${target}>/SubjectModel")
    endif()
    set(copies COMMAND ${CMAKE_COMMAND} -E copy_if_different "${TIMINGLAB_ENCODER}" "${model_folder}/encoder.onnx")
    foreach(model ${TIMINGLAB_MODEL_FILES})
        list(APPEND copies COMMAND ${CMAKE_COMMAND} -E copy_if_different "${TIMINGLAB_MODEL_DIR}/${model}" "${model_folder}/${model}")
    endforeach()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${library_folder}" "${model_folder}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${TIMINGLAB_ORT_LIBRARY}" "${library_folder}/${ort_shipped}"
        ${copies})
endfunction()
if(TARGET TimingLab_Standalone)
    timinglab_ship_model(TimingLab_Standalone bundle)
endif()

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
    # The Windows Imaging Component: pictures (PictureDecoderWindows.cpp).
    target_link_libraries(TimingLab PRIVATE mfuuid ole32 windowscodecs)
endif()
if(APPLE)
    # ImageIO: pictures, HEIC and HEIF among them (PictureDecoderMac.mm).
    target_link_libraries(TimingLab PUBLIC "-framework AVFoundation" "-framework CoreMedia" "-framework CoreVideo"
                                           "-framework ImageIO" "-framework CoreGraphics")
endif()
target_link_libraries(TimingLab PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_dsp
)
target_link_libraries(TimingLab PUBLIC LyricLegalData LyricFontData)
juce_generate_juce_header(TimingLab)

if(LYRICVST_BUILD_TESTS)
    # The editor's screenshot tool (not a test).
    add_executable(TimingLabEditorSnapshot Tests/EditorSnapshot.cpp)
    # Checks of the app: identity, projects, and (as they come) media,
    # layers, rendering and the window.
    add_executable(TimingLabChecks Tests/TimingLabChecks.cpp)
    if(TIMINGLAB_SUBTITLES AND EXISTS "${whisper_SOURCE_DIR}/samples/jfk.wav")
        target_compile_definitions(TimingLabChecks PRIVATE TIMINGLAB_SPEECH_SAMPLE="${whisper_SOURCE_DIR}/samples/jfk.wav")
    endif()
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
        # (Masking with its model, as the app does.)
        timinglab_ship_model(${tool})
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
    set_tests_properties(TimingLabChecks PROPERTIES TIMEOUT 600)
endif()
