cmake_minimum_required(VERSION 3.22)

# macOS: Apple Silicon + Intel. Must be set before project().
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
endif()

project(VocalPrep VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Windows: the C++ runtime is linked statically (no Visual C++ Redistributable needed).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Single-config generators (Makefiles, Ninja) ignore "--config Release": without a build type the
# plug-in would be built without optimisation.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(VP_BUILD_AU "Also build the Audio Unit (macOS)" OFF)
option(VP_BUILD_TESTS "Also build the test programs (tests/)" OFF)
set(VP_JUCE_PATH "" CACHE PATH "Local JUCE folder (empty: ./JUCE if present, otherwise download)")
set(VP_JUCE_TAG "8.0.6" CACHE STRING "JUCE release to download (git tag)")

# ------------------------------------------------------------------------------
#  JUCE: VP_JUCE_PATH, then ./JUCE (e.g. a git submodule), otherwise the pinned release is downloaded
# ------------------------------------------------------------------------------
if(VP_JUCE_PATH)
    add_subdirectory(${VP_JUCE_PATH} JUCE)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG ${VP_JUCE_TAG}
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ------------------------------------------------------------------------------
#  Plug-in
#  The manufacturer / plug-in codes and the bundle id are part of the plug-in's identity in every
#  host: never change them after a release. Same manufacturer as VSTM Tune (VSTM Audio, Vstm).
# ------------------------------------------------------------------------------
set(VP_FORMATS VST3 Standalone)
if(APPLE AND VP_BUILD_AU)
    list(APPEND VP_FORMATS AU)
endif()

juce_add_plugin(VocalPrep
    COMPANY_NAME "VSTM Audio"
    PLUGIN_MANUFACTURER_CODE Vstm
    PLUGIN_CODE Vprp
    FORMATS ${VP_FORMATS}
    PRODUCT_NAME "Vocal Prep"
    BUNDLE_ID com.vstmaudio.vocalprep
    VST3_CATEGORIES Fx Restoration
    AU_MAIN_TYPE kAudioUnitType_Effect
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Vocal Prep Standalone uses the audio input.")

set(VP_PLUGIN_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/Parameters/ParameterIDs.h
    Source/Parameters/ParameterLayout.cpp
    Source/Parameters/ParameterLayout.h
    Source/DSP/Fft.h
    Source/DSP/VocalPrepEngine.h
    Source/UI/Theme.h
    Source/UI/Theme.cpp
    Source/UI/Controls.h
    Source/UI/Controls.cpp)

# Embedded interface font: Inter (SIL Open Font License 1.1, Resources/fonts/OFL-Inter.txt)
juce_add_binary_data(VocalPrepAssets
    HEADER_NAME BinaryData.h
    NAMESPACE BinaryData
    SOURCES
        Resources/fonts/Inter-Regular.ttf
        Resources/fonts/Inter-Medium.ttf
        Resources/fonts/Inter-SemiBold.ttf)
set_target_properties(VocalPrepAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

target_sources(VocalPrep PRIVATE ${VP_PLUGIN_SOURCES})
target_include_directories(VocalPrep PRIVATE Source)

set(VP_DEFINITIONS
    VP_VERSION_STRING="${PROJECT_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_compile_definitions(VocalPrep PUBLIC ${VP_DEFINITIONS})
target_compile_options(VocalPrep PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")

target_link_libraries(VocalPrep
    PRIVATE
        VocalPrepAssets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# ------------------------------------------------------------------------------
#  Tests (not part of the plug-in)
#    VocalPrep_EngineTests : the JUCE-free DSP engine on synthetic material with known parts
#    VocalPrep_Tests       : parameters, buses, latency, state, pass-through, editor screenshots;
#                            with --vst3 the built VST3 is loaded like a host loads it
# ------------------------------------------------------------------------------
if(VP_BUILD_TESTS)
    add_executable(VocalPrep_EngineTests tests/engine_tests.cpp)
    target_include_directories(VocalPrep_EngineTests PRIVATE Source)
    target_compile_features(VocalPrep_EngineTests PRIVATE cxx_std_17)

    juce_add_console_app(VocalPrep_Tests PRODUCT_NAME "VocalPrep_Tests")
    target_sources(VocalPrep_Tests PRIVATE tests/plugin_tests.cpp ${VP_PLUGIN_SOURCES})
    target_include_directories(VocalPrep_Tests PRIVATE Source)
    target_compile_definitions(VocalPrep_Tests PRIVATE
        ${VP_DEFINITIONS}
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_PLUGINHOST_VST3=1
        JUCE_STANDALONE_APPLICATION=1)
    target_compile_options(VocalPrep_Tests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
    target_link_libraries(VocalPrep_Tests
        PRIVATE
            VocalPrepAssets
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
endif()
