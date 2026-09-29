cmake_minimum_required(VERSION 3.22)
cmake_policy(SET CMP0177 NEW)

project(LyricVST VERSION 2.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(LYRICVST_COPY_PLUGIN_AFTER_BUILD "Copy the built plugin into the user's plug-in folders" ON)
option(LYRICVST_BUILD_TESTS "Build LyricVST integration smoke tests" OFF)
option(LYRICVST_BUILD_AUDIOLAB "Also build audioLAB, the audio visualizer edition" ON)
set(LYRICVST_ACTIVATION AUTO CACHE STRING
    "Ask for an activation code: AUTO (when activation/config.json has a public key, except in test builds), ON or OFF")
set_property(CACHE LYRICVST_ACTIVATION PROPERTY STRINGS AUTO ON OFF)

# JUCE Setup
include(FetchContent)
FetchContent_Declare(
    juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.6
)
FetchContent_MakeAvailable(juce)

# Monocypher: checks the Ed25519 signature of activation licences (Source/Licence.cpp).
FetchContent_Declare(
    monocypher
    GIT_REPOSITORY https://github.com/LoupVaillant/Monocypher.git
    GIT_TAG ab2b16dd619ad5f6979a4fbe69cfa324a6fcc35f # 4.0.3
)
FetchContent_MakeAvailable(monocypher)
add_library(lyricvst_monocypher STATIC
    ${monocypher_SOURCE_DIR}/src/monocypher.c
    ${monocypher_SOURCE_DIR}/src/optional/monocypher-ed25519.c)
target_include_directories(lyricvst_monocypher PUBLIC ${monocypher_SOURCE_DIR}/src ${monocypher_SOURCE_DIR}/src/optional)
set_target_properties(lyricvst_monocypher PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Activation (ACTIVATION.md): activation/config.json holds the activation
# server's address, the public keys that sign licences and where to buy each
# product. Once it has a key, every build asks for activation (AUTO), except
# test builds.
set(activation_config_file "${CMAKE_CURRENT_SOURCE_DIR}/activation/config.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${activation_config_file}")
file(READ "${activation_config_file}" activation_config)
string(JSON LYRICVST_ACTIVATION_URL GET "${activation_config}" activationUrl)
string(JSON LYRICVST_PURCHASE_URL_LYRICVST ERROR_VARIABLE no_purchase_url GET "${activation_config}" purchaseUrls lyricVST)
string(JSON LYRICVST_PURCHASE_URL_AUDIOLAB ERROR_VARIABLE no_purchase_url GET "${activation_config}" purchaseUrls audioLAB)
string(JSON licence_key_count LENGTH "${activation_config}" publicKeys)
set(licence_keys "")
if(licence_key_count GREATER 0)
    math(EXPR last_licence_key "${licence_key_count} - 1")
    foreach(index RANGE ${last_licence_key})
        string(JSON licence_key GET "${activation_config}" publicKeys ${index})
        string(LENGTH "${licence_key}" licence_key_length)
        if(NOT licence_key_length EQUAL 64 OR NOT licence_key MATCHES "^[0-9a-fA-F]+$")
            message(FATAL_ERROR "activation/config.json: \"${licence_key}\" is not a public key (64 hex digits)")
        endif()
        list(APPEND licence_keys ${licence_key})
    endforeach()
endif()
list(JOIN licence_keys "," LYRICVST_LICENCE_KEYS)
if(LYRICVST_ACTIVATION STREQUAL "ON"
   OR (LYRICVST_ACTIVATION STREQUAL "AUTO" AND licence_key_count GREATER 0 AND NOT LYRICVST_BUILD_TESTS))
    if(licence_key_count EQUAL 0)
        message(FATAL_ERROR "LYRICVST_ACTIVATION is ON, but activation/config.json has no public key yet: "
                            "run `node activation/server/admin.mjs keygen` (ACTIVATION.md)")
    endif()
    if(NOT LYRICVST_ACTIVATION_URL MATCHES "^https://")
        message(FATAL_ERROR "activation/config.json: activationUrl must be the activation server's https:// address (ACTIVATION.md)")
    endif()
    set(LYRICVST_ACTIVATION_REQUIRED 1)
    message(STATUS "lyricVST: activation required (${LYRICVST_ACTIVATION_URL})")
else()
    set(LYRICVST_ACTIVATION_REQUIRED 0)
    message(STATUS "lyricVST: activation off: anyone can use this build (ACTIVATION.md)")
endif()
# The build scripts read this to say whether their build asks for activation.
set(LYRICVST_ACTIVATION_ACTIVE ${LYRICVST_ACTIVATION_REQUIRED} CACHE INTERNAL "")
configure_file(Source/ActivationConfig.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/ActivationConfig.h" @ONLY)

# AU is Mac only. Standalone is the app: the plug-in running on its own,
# playing the project's song and exporting without a DAW (Source/StandaloneApp.cpp).
set(LYRICVST_FORMATS VST3 Standalone)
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
    # The app's project files open in it (Finder / Explorer double-click).
    DOCUMENT_EXTENSIONS lyricvst
)

set(LYRICVST_SOURCES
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
    Source/AppMode.h
    Source/AppHost.h
    Source/AppEngine.cpp
    Source/AppEngine.h
    Source/AppUndo.h
    Source/AppProject.cpp
    Source/AppProject.h
    Source/Licence.cpp
    Source/Licence.h
    Source/DemoExport.h
    Source/ActivationPanel.cpp
    Source/ActivationPanel.h
    Source/StandaloneApp.cpp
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
    set(FFMPEG_ALL_INCLUDE_DIRS ${FFMPEG_INCLUDE_DIRS})
    set(FFMPEG_ALL_LIBRARY_DIRS ${FFMPEG_LIBRARY_DIRS})
elseif(LYRICVST_FFMPEG_PREFIX)
    # A static FFmpeg built by build-mac.sh (universal, no Homebrew): linked
    # into every binary, with its own pkg-config files giving the exact
    # libraries and frameworks it needs.
    find_program(PKG_CONFIG_EXECUTABLE pkg-config REQUIRED)
    set(ffmpeg_modules libavformat libavcodec libswscale libswresample libavutil)
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E env "PKG_CONFIG_LIBDIR=${LYRICVST_FFMPEG_PREFIX}/lib/pkgconfig"
                "PKG_CONFIG_PATH=${LYRICVST_FFMPEG_PREFIX}/lib/pkgconfig"
                ${PKG_CONFIG_EXECUTABLE} --static --libs ${ffmpeg_modules}
        OUTPUT_VARIABLE ffmpeg_link_flags OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
    separate_arguments(ffmpeg_link_items UNIX_COMMAND "${ffmpeg_link_flags}")
    set(FFMPEG_LIBS "")
    set(expect_framework FALSE)
    foreach(item ${ffmpeg_link_items})
        if(expect_framework)
            list(APPEND FFMPEG_LIBS "-framework ${item}") # One item, so CMake keeps the pair together.
            set(expect_framework FALSE)
        elseif(item STREQUAL "-framework")
            set(expect_framework TRUE)
        elseif(item MATCHES "^-l(.+)$")
            set(library_name ${CMAKE_MATCH_1})
            if(EXISTS "${LYRICVST_FFMPEG_PREFIX}/lib/lib${library_name}.a")
                list(APPEND FFMPEG_LIBS "${LYRICVST_FFMPEG_PREFIX}/lib/lib${library_name}.a")
            else()
                list(APPEND FFMPEG_LIBS "${item}") # A system library (-lm, -lz...).
            endif()
        elseif(NOT item MATCHES "^-L")
            list(APPEND FFMPEG_LIBS "${item}")
        endif()
    endforeach()
    set(AVCODEC_INCLUDE_DIRS "${LYRICVST_FFMPEG_PREFIX}/include")
    set(AVFORMAT_INCLUDE_DIRS "${LYRICVST_FFMPEG_PREFIX}/include")
    set(SWSCALE_INCLUDE_DIRS "${LYRICVST_FFMPEG_PREFIX}/include")
    set(AVUTIL_INCLUDE_DIRS "${LYRICVST_FFMPEG_PREFIX}/include")
    set(FFMPEG_ALL_INCLUDE_DIRS "${LYRICVST_FFMPEG_PREFIX}/include")
    set(FFMPEG_ALL_LIBRARY_DIRS "")
    if(NOT LYRICVST_FFMPEG_EXE)
        set(LYRICVST_FFMPEG_EXE "${LYRICVST_FFMPEG_PREFIX}/bin/ffmpeg")
    endif()
    message(STATUS "lyricVST: static FFmpeg from ${LYRICVST_FFMPEG_PREFIX}")
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(AVCODEC REQUIRED libavcodec)
    pkg_check_modules(AVFORMAT REQUIRED libavformat)
    pkg_check_modules(SWSCALE REQUIRED libswscale)
    pkg_check_modules(AVUTIL REQUIRED libavutil)

    set(FFMPEG_ALL_INCLUDE_DIRS ${AVCODEC_INCLUDE_DIRS} ${AVFORMAT_INCLUDE_DIRS} ${SWSCALE_INCLUDE_DIRS} ${AVUTIL_INCLUDE_DIRS})
    set(FFMPEG_ALL_LIBRARY_DIRS ${AVCODEC_LIBRARY_DIRS} ${AVFORMAT_LIBRARY_DIRS} ${SWSCALE_LIBRARY_DIRS} ${AVUTIL_LIBRARY_DIRS})

    # Resolve full library paths for reliable linking
    find_library(AVCODEC_LIB avcodec HINTS ${AVCODEC_LIBRARY_DIRS})
    find_library(AVFORMAT_LIB avformat HINTS ${AVFORMAT_LIBRARY_DIRS})
    find_library(SWSCALE_LIB swscale HINTS ${SWSCALE_LIBRARY_DIRS})
    find_library(AVUTIL_LIB avutil HINTS ${AVUTIL_LIBRARY_DIRS})

    set(FFMPEG_LIBS ${AVFORMAT_LIB} ${AVCODEC_LIB} ${SWSCALE_LIB} ${AVUTIL_LIB})
endif()

# One plug-in's shared code: sources, FFmpeg, JUCE modules, and on Windows
# the ffmpeg.exe that attaches the bounced audio, shipped inside the bundle
# next to the plug-in binary (LYRICVST_FFMPEG_EXE).
function(lyricvst_setup_plugin target)
    target_sources(${target} PRIVATE ${LYRICVST_SOURCES})
    target_include_directories(${target} PRIVATE ${FFMPEG_ALL_INCLUDE_DIRS} "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_link_directories(${target} PRIVATE ${FFMPEG_ALL_LIBRARY_DIRS})
    target_link_libraries(${target} PRIVATE ${FFMPEG_LIBS} lyricvst_monocypher)
    foreach(format_target ${target}_AU ${target}_VST3 ${target}_Standalone)
        if(TARGET ${format_target})
            target_include_directories(${format_target} PRIVATE ${FFMPEG_ALL_INCLUDE_DIRS})
            target_link_libraries(${format_target} PRIVATE ${FFMPEG_LIBS})
        endif()
    endforeach()
    # The ffmpeg tool travels with each binary: ffmpeg.exe beside the plug-in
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
    target_compile_definitions(${target} PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        # The app's own window, menus and transport (Source/StandaloneApp.cpp).
        JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
        # Songs in MP3 everywhere, and M4A / AAC / WMA through Windows Media
        # Foundation (the Mac reads those through Core Audio).
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_USE_WINDOWS_MEDIA_FORMAT=1
    )
    target_link_libraries(${target} PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_dsp
        juce::juce_opengl
    )
    juce_generate_juce_header(${target})
endfunction()

lyricvst_setup_plugin(LyricVST)

# audioLAB: the audio visualizer edition, built from the same code without the
# lyric features (Source/Edition.h). A separate product with its own identity.
if(LYRICVST_BUILD_AUDIOLAB)
    juce_add_plugin(AudioLab
        COMPANY_NAME "Hainstorm"
        BUNDLE_ID "com.hainstorm.audioLAB"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        COPY_PLUGIN_AFTER_BUILD ${LYRICVST_COPY_PLUGIN_AFTER_BUILD}
        PLUGIN_MANUFACTURER_CODE "HAIN"
        PLUGIN_CODE "AUDL"
        FORMATS ${LYRICVST_FORMATS}
        PLUGIN_NAME "audioLAB"
        DESCRIPTION "audioLAB"
        PRODUCT_NAME "audioLAB"
        DOCUMENT_EXTENSIONS audiolab
    )
    lyricvst_setup_plugin(AudioLab)
    target_compile_definitions(AudioLab PUBLIC LYRICVST_AUDIOLAB=1)
endif()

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

    # The app (Standalone): audio track, playback, export, projects, undo.
    set(LYRICVST_APP_CHECKS LyricVST)
    if(LYRICVST_BUILD_AUDIOLAB)
        list(APPEND LYRICVST_APP_CHECKS AudioLab)
    endif()
    foreach(edition ${LYRICVST_APP_CHECKS})
        add_executable(${edition}AppChecks Tests/AppChecks.cpp)
        target_include_directories(${edition}AppChecks PRIVATE ${FFMPEG_ALL_INCLUDE_DIRS})
        target_link_libraries(${edition}AppChecks PRIVATE ${edition}
            juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra ${FFMPEG_LIBS})
        target_compile_features(${edition}AppChecks PRIVATE cxx_std_20)
    endforeach()

    if(LYRICVST_BUILD_AUDIOLAB)
        # audioLAB: its own checks and screenshot tool, linked to its shared code.
        foreach(tool AudioLabChecks AudioLabEditorSnapshot)
            if(tool STREQUAL "AudioLabChecks")
                add_executable(${tool} Tests/AudioLabChecks.cpp)
            else()
                add_executable(${tool} Tests/EditorSnapshot.cpp)
            endif()
            target_include_directories(${tool} PRIVATE ${FFMPEG_ALL_INCLUDE_DIRS})
            target_link_libraries(${tool} PRIVATE AudioLab
                juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra ${FFMPEG_LIBS})
            target_compile_features(${tool} PRIVATE cxx_std_20)
        endforeach()
    endif()

    enable_testing()

    # Activation: licence files, the activation panel, and (with Node.js) the
    # activation server on its own and against the plug-in's own client.
    add_executable(LyricVSTLicenceChecks Tests/LicenceChecks.cpp)
    target_include_directories(LyricVSTLicenceChecks PRIVATE ${FFMPEG_ALL_INCLUDE_DIRS})
    target_link_libraries(LyricVSTLicenceChecks PRIVATE LyricVST lyricvst_monocypher
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra ${FFMPEG_LIBS})
    target_compile_features(LyricVSTLicenceChecks PRIVATE cxx_std_20)
    add_test(NAME LyricVSTLicenceChecks COMMAND LyricVSTLicenceChecks)
    set_tests_properties(LyricVSTLicenceChecks PROPERTIES TIMEOUT 60)
    find_program(NODE_EXECUTABLE node)
    if(NODE_EXECUTABLE)
        add_test(NAME ActivationServerChecks COMMAND ${NODE_EXECUTABLE} --test test.mjs
                 WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/activation/server)
        add_test(NAME LyricVSTActivationEndToEnd
                 COMMAND ${NODE_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/activation/server/e2e.mjs $<TARGET_FILE:LyricVSTLicenceChecks>)
        set_tests_properties(ActivationServerChecks LyricVSTActivationEndToEnd PROPERTIES TIMEOUT 120)
    endif()

    add_executable(LyricVSTPresetBlendChecks Tests/PresetBlendChecks.cpp)
    target_include_directories(LyricVSTPresetBlendChecks PRIVATE
        ${AVCODEC_INCLUDE_DIRS} ${AVFORMAT_INCLUDE_DIRS} ${SWSCALE_INCLUDE_DIRS} ${AVUTIL_INCLUDE_DIRS})
    target_link_libraries(LyricVSTPresetBlendChecks PRIVATE LyricVST
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_gui_extra ${FFMPEG_LIBS})
    target_compile_features(LyricVSTPresetBlendChecks PRIVATE cxx_std_20)
    add_test(NAME LyricVSTPresetBlendChecks COMMAND LyricVSTPresetBlendChecks)
    foreach(edition ${LYRICVST_APP_CHECKS})
        add_test(NAME ${edition}AppChecks COMMAND ${edition}AppChecks)
        set_tests_properties(${edition}AppChecks PROPERTIES TIMEOUT 120)
    endforeach()
    if(LYRICVST_BUILD_AUDIOLAB)
        add_test(NAME AudioLabChecks COMMAND AudioLabChecks)
        set_tests_properties(AudioLabChecks PROPERTIES TIMEOUT 60)
    endif()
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
