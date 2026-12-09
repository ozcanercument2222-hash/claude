cmake_minimum_required(VERSION 3.22)

# macOS: Apple Silicon + Intel. Must be set before project().
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
endif()

project(SNASER VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Windows: the C++ runtime is linked statically (no Visual C++ Redistributable needed).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Single-config generators (Makefiles, Ninja) ignore "--config Release": without a build type the
# plug-in would be built without optimisation.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(SNS_BUILD_AU "Also build the Audio Unit (macOS)" ON)
option(SNS_BUILD_STANDALONE "Also build the standalone app" ON)
option(SNS_BUILD_TESTS "Also build the test program (tests/)" OFF)
set(SNS_JUCE_PATH "" CACHE PATH "Local JUCE folder (empty: ./JUCE if present, otherwise download)")
set(SNS_JUCE_TAG "8.0.6" CACHE STRING "JUCE release to download (git tag)")

# ------------------------------------------------------------------------------
#  JUCE: SNS_JUCE_PATH, then ./JUCE (e.g. a git submodule), otherwise the pinned release is downloaded
# ------------------------------------------------------------------------------
if(SNS_JUCE_PATH)
    add_subdirectory(${SNS_JUCE_PATH} JUCE)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG ${SNS_JUCE_TAG}
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ------------------------------------------------------------------------------
#  Plug-in
#  The manufacturer / plug-in codes and the bundle id are the plug-in's identity in every host
#  (sessions, automation, presets): never change them after the first release.
# ------------------------------------------------------------------------------
set(SNS_FORMATS VST3)
if(SNS_BUILD_STANDALONE)
    list(APPEND SNS_FORMATS Standalone)
endif()
if(APPLE AND SNS_BUILD_AU)
    list(APPEND SNS_FORMATS AU)
endif()

juce_add_plugin(SNASER
    COMPANY_NAME "Dript Audio"
    PLUGIN_MANUFACTURER_CODE Drpt
    PLUGIN_CODE Snsr
    FORMATS ${SNS_FORMATS}
    PRODUCT_NAME "SNASER"
    BUNDLE_ID com.driptaudio.snaser
    DESCRIPTION "One-knob de-esser"
    VST3_CATEGORIES Fx Dynamics
    AU_MAIN_TYPE kAudioUnitType_Effect
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "SNASER Standalone uses the audio input.")

set(SNS_PLUGIN_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/DSP/DeEsser.h)

# Interface art (from the Dript Audio mockup) and the Michroma font (SIL Open Font License 1.1,
# Resources/fonts/OFL-Michroma.txt)
juce_add_binary_data(SnaserAssets
    HEADER_NAME BinaryData.h
    NAMESPACE BinaryData
    SOURCES
        Resources/art/plate.jpg
        Resources/art/arc_lit.png
        Resources/art/emblem_lit.png
        Resources/art/wave_dim.jpg
        Resources/art/power_off.jpg
        Resources/fonts/Michroma-Regular.ttf)
set_target_properties(SnaserAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

target_sources(SNASER PRIVATE ${SNS_PLUGIN_SOURCES})
target_include_directories(SNASER PRIVATE Source)

set(SNS_DEFINITIONS
    SNS_VERSION_STRING="${PROJECT_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_compile_definitions(SNASER PUBLIC ${SNS_DEFINITIONS})
target_compile_options(SNASER PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")

target_link_libraries(SNASER
    PRIVATE
        SnaserAssets
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# ------------------------------------------------------------------------------
#  Tests (not part of the plug-in): engine measurements, parameters, state, editor screenshots;
#  with --vst3 the built VST3 is loaded the way a host loads it.
# ------------------------------------------------------------------------------
if(SNS_BUILD_TESTS)
    juce_add_console_app(SNASER_Tests PRODUCT_NAME "SNASER_Tests")
    target_sources(SNASER_Tests PRIVATE tests/tests.cpp ${SNS_PLUGIN_SOURCES})
    target_include_directories(SNASER_Tests PRIVATE Source)
    target_compile_definitions(SNASER_Tests PRIVATE
        ${SNS_DEFINITIONS}
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_PLUGINHOST_VST3=1
        JUCE_STANDALONE_APPLICATION=1)
    target_compile_options(SNASER_Tests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
    target_link_libraries(SNASER_Tests
        PRIVATE
            SnaserAssets
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
endif()
