cmake_minimum_required(VERSION 3.22)

# macOS: Apple Silicon + Intel. Must be set before project().
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
endif()

project(SUBMARIN VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Windows: the C++ runtime is linked statically (no Visual C++ Redistributable needed).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Single-config generators (Makefiles, Ninja) ignore "--config Release": without a build type the
# plug-in would be built without optimisation.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(SBM_BUILD_AU "Also build the Audio Unit (macOS)" ON)
option(SBM_BUILD_TESTS "Also build the test program (tests/)" OFF)
set(SBM_JUCE_PATH "" CACHE PATH "Local JUCE folder (empty: ./JUCE if present, otherwise download)")
set(SBM_JUCE_TAG "8.0.6" CACHE STRING "JUCE release to download (git tag)")

# ------------------------------------------------------------------------------
#  JUCE: SBM_JUCE_PATH, then ./JUCE (e.g. a git submodule), otherwise the pinned release is downloaded
# ------------------------------------------------------------------------------
if(SBM_JUCE_PATH)
    add_subdirectory(${SBM_JUCE_PATH} JUCE)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG ${SBM_JUCE_TAG}
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ------------------------------------------------------------------------------
#  Plug-in
#  The manufacturer / plug-in codes and the bundle id are the plug-in's identity in every host
#  (sessions, automation, presets): never change them after the first release.
# ------------------------------------------------------------------------------
set(SBM_FORMATS VST3 Standalone)
if(APPLE AND SBM_BUILD_AU)
    list(APPEND SBM_FORMATS AU)
endif()

juce_add_plugin(SUBMARIN
    COMPANY_NAME "Dript Audio"
    PLUGIN_MANUFACTURER_CODE Drpt
    PLUGIN_CODE Sbmr
    FORMATS ${SBM_FORMATS}
    PRODUCT_NAME "SUBMARIN"
    BUNDLE_ID com.driptaudio.submarin
    DESCRIPTION "Saturation and distortion"
    VST3_CATEGORIES Fx Distortion
    AU_MAIN_TYPE kAudioUnitType_Effect
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "SUBMARIN Standalone uses the audio input.")

set(SBM_PLUGIN_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/Parameters.cpp
    Source/Parameters.h
    Source/Presets.cpp
    Source/Presets.h
    Source/DSP/Shapers.h
    Source/DSP/Eq.h
    Source/DSP/Engine.cpp
    Source/DSP/Engine.h
    Source/UI/Theme.cpp
    Source/UI/Theme.h
    Source/UI/Widgets.cpp
    Source/UI/Widgets.h
    Source/UI/EqDisplay.cpp
    Source/UI/EqDisplay.h)

# Embedded interface font: Inter (SIL Open Font License 1.1, Resources/fonts/OFL-Inter.txt)
juce_add_binary_data(SubmarinAssets
    HEADER_NAME BinaryData.h
    NAMESPACE BinaryData
    SOURCES
        Resources/fonts/Inter-Regular.ttf
        Resources/fonts/Inter-Medium.ttf
        Resources/fonts/Inter-SemiBold.ttf)
set_target_properties(SubmarinAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

target_sources(SUBMARIN PRIVATE ${SBM_PLUGIN_SOURCES})
target_include_directories(SUBMARIN PRIVATE Source)

set(SBM_DEFINITIONS
    SBM_VERSION_STRING="${PROJECT_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_compile_definitions(SUBMARIN PUBLIC ${SBM_DEFINITIONS})
target_compile_options(SUBMARIN PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")

target_link_libraries(SUBMARIN
    PRIVATE
        SubmarinAssets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# ------------------------------------------------------------------------------
#  Tests (not part of the plug-in): engine measurements, parameters, state, presets, A/B, undo,
#  editor screenshots; with --vst3 the built VST3 is loaded the way a host loads it.
# ------------------------------------------------------------------------------
if(SBM_BUILD_TESTS)
    juce_add_console_app(SUBMARIN_Tests PRODUCT_NAME "SUBMARIN_Tests")
    target_sources(SUBMARIN_Tests PRIVATE tests/tests.cpp ${SBM_PLUGIN_SOURCES})
    target_include_directories(SUBMARIN_Tests PRIVATE Source)
    target_compile_definitions(SUBMARIN_Tests PRIVATE
        ${SBM_DEFINITIONS}
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_PLUGINHOST_VST3=1
        JUCE_STANDALONE_APPLICATION=1)
    target_compile_options(SUBMARIN_Tests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
    target_link_libraries(SUBMARIN_Tests
        PRIVATE
            SubmarinAssets
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
endif()
