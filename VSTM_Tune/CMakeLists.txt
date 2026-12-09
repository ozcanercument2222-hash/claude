cmake_minimum_required(VERSION 3.22)

# macOS: Apple Silicon + Intel (universal). project()'ten ONCE ayarlanmali.
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
endif()

project(VSTMTune VERSION 1.8.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Windows: C++ calisma zamani plugin'in icine gomulur (Visual C++ Redistributable gerekmez).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# ------------------------------------------------------------------------------
#  JUCE: yoksa ilk derlemede otomatik indirilir (internet gerekir)
#        Elinde varsa:  cmake -B build -DVSTM_JUCE_PATH=/yol/JUCE
# ------------------------------------------------------------------------------
set(VSTM_JUCE_PATH "" CACHE PATH "Yerel JUCE klasoru (bos = otomatik indir)")
set(VSTM_JUCE_TAG "8.0.6" CACHE STRING "Indirilecek JUCE surumu (git tag)")

if(VSTM_JUCE_PATH)
    add_subdirectory(${VSTM_JUCE_PATH} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG ${VSTM_JUCE_TAG}
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ------------------------------------------------------------------------------
#  Gomulu yazi tipleri (Inter, SIL OFL 1.1 -> Resources/fonts/OFL-Inter.txt)
# ------------------------------------------------------------------------------
juce_add_binary_data(VSTMTuneAssets
    NAMESPACE VSTMBinary
    HEADER_NAME VSTMBinary.h
    SOURCES
        Resources/fonts/Inter-Regular.ttf
        Resources/fonts/Inter-Medium.ttf
        Resources/fonts/Inter-SemiBold.ttf)

if(NOT MSVC)
    set_target_properties(VSTMTuneAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

# ------------------------------------------------------------------------------
#  Plugin
# ------------------------------------------------------------------------------
set(VSTM_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND VSTM_FORMATS AU)
endif()

if(WIN32)
    option(VSTM_COPY_AFTER_BUILD "Derlemeden sonra eklentiyi plugin klasorune kopyala" OFF)
else()
    option(VSTM_COPY_AFTER_BUILD "Derlemeden sonra eklentiyi plugin klasorune kopyala" ON)
endif()

# Urun adi VOXERA, uretici Dript Audio (1.8.0 ve oncesi: "VSTM Tune" / "VSTM Audio"). Yalnizca gorunen ad degisti:
# PLUGIN_MANUFACTURER_CODE, PLUGIN_CODE ve BUNDLE_ID 1.0'dan beri ayni kalmali, yoksa DAW projeleri, otomasyon
# ve presetler eklentiyi bulamaz. Hedef / klasor adlari (VSTMTune, VSTM_Tune) ic adlardir.
juce_add_plugin(VSTMTune
    COMPANY_NAME "Dript Audio"
    PLUGIN_MANUFACTURER_CODE Vstm
    PLUGIN_CODE Vtn1
    FORMATS ${VSTM_FORMATS}
    PRODUCT_NAME "VOXERA"
    BUNDLE_ID com.vstmaudio.vstmtune
    VST3_CATEGORIES Fx Pitch Shift
    AU_MAIN_TYPE kAudioUnitType_Effect      # stays an effect ('aufx'): the AU identity of 1.0 - 1.4 is kept
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE                   # 1.5: MIDI target notes (VST3 / Standalone; AU effects get no MIDI)
    NEEDS_MIDI_OUTPUT TRUE                  # 1.5: detected notes as MIDI (VST3 / Standalone)
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD ${VSTM_COPY_AFTER_BUILD}
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "VOXERA Standalone ses girisi icin mikrofona erisim ister.")

set(VSTM_PLUGIN_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/Parameters.h
    Source/Lang.cpp
    Source/Lang.h
    Source/PresetManager.cpp
    Source/PresetManager.h
    Source/Drp.cpp
    Source/Drp.h
    Source/DrpText.cpp
    Source/DrpText.h
    Source/PresetDocs.cpp
    Source/PresetDocs.h
    Source/Authorization.cpp
    Source/Authorization.h
    Source/ui/DeveloperPanel.h
    Source/ui/Theme.h
    Source/ui/Icons.h
    Source/ui/Controls.h
    Source/ui/RobotKnob.h
    Source/ui/PitchDisplay.h
    Source/ui/ScaleEditor.h)

set(VSTM_DSP_HEADERS
    Source/dsp/DspCommon.h
    Source/dsp/Scales.h
    Source/dsp/PitchDetector.h
    Source/dsp/KeyDetector.h
    Source/dsp/PitchCorrector.h
    Source/dsp/TuneEngine.h)

# Ed25519 signature verification for authorization files (Monocypher 4.0.2, vendored, unmodified;
# Source/third_party/monocypher/README.md). A plain C library: kept out of the JUCE warning flags.
add_library(vstm_monocypher STATIC
    Source/third_party/monocypher/monocypher.c
    Source/third_party/monocypher/monocypher-ed25519.c)
target_include_directories(vstm_monocypher PUBLIC Source/third_party/monocypher)
set_target_properties(vstm_monocypher PROPERTIES POSITION_INDEPENDENT_CODE ON C_STANDARD 99)

target_sources(VSTMTune PRIVATE ${VSTM_PLUGIN_SOURCES} ${VSTM_DSP_HEADERS})
target_include_directories(VSTMTune PRIVATE Source)

set(VSTM_DEFINITIONS
    VSTM_TUNE_VERSION="${PROJECT_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_compile_definitions(VSTMTune PUBLIC ${VSTM_DEFINITIONS})
target_compile_options(VSTMTune PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")

target_link_libraries(VSTMTune
    PRIVATE
        VSTMTuneAssets
        vstm_monocypher
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# ------------------------------------------------------------------------------
#  Istege bagli testler (plugin'e dahil degildir)
#    cmake -B build -DVSTM_BUILD_TESTS=ON
#
#    VSTMTune_EngineTest : ses motoru testi (JUCE gerektirmez)
#    VSTMTune_PluginTest : parametreler, state, presetler, arayuz ekran goruntuleri
#    VSTMTune_WavProbe   : gercek WAV render + analiz kaydi (tests/vocal_metrics.py ile)
#    VSTMTune_AuditProbe : denetim olcumleri S1-S17 (JUCE gerektirmez)
#    VSTMTune_RtSwitchProbe : REALTIME <-> HQ gecis butunlugu (tests/rt_switch_eval.py ile)
#    VSTMTune_BenchProbe : CPU / gecikme / bellek ayirma olcumu (CSV)
# ------------------------------------------------------------------------------
option(VSTM_BUILD_TESTS "Test programlarini da olustur" OFF)
if(VSTM_BUILD_TESTS)
    add_executable(VSTMTune_EngineTest tests/engine_test.cpp)
    target_compile_definitions(VSTMTune_EngineTest PRIVATE VSTM_TEST_HOOKS=1)   # test-only hooks (TuneEngine::testInjectNonFinite)

    # gercek kayitlar icin cevrimdisi render + analiz kaydi (tests/vocal_metrics.py ile)
    add_executable(VSTMTune_WavProbe tests/wav_probe.cpp)
    target_include_directories(VSTMTune_WavProbe PRIVATE Source)
    target_compile_features(VSTMTune_WavProbe PRIVATE cxx_std_17)
    target_include_directories(VSTMTune_EngineTest PRIVATE Source)
    target_compile_features(VSTMTune_EngineTest PRIVATE cxx_std_17)
    target_compile_options(VSTMTune_EngineTest PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
    target_link_options(VSTMTune_EngineTest PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:16777216>")

    # denetim olcumleri S1-S15 (VSTM_TUNE_AUDIT.md): sentetik senaryolar -> JSONL + WAV, karar vermez
    # REALTIME <-> HQ switch integrity (1.2): renders + cases.jsonl for tests/rt_switch_eval.py
    add_executable(VSTMTune_RtSwitchProbe tests/rt_switch_probe.cpp)
    target_include_directories(VSTMTune_RtSwitchProbe PRIVATE Source)
    target_compile_features(VSTMTune_RtSwitchProbe PRIVATE cxx_std_17)
    target_compile_options(VSTMTune_RtSwitchProbe PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")

    # CPU / latency / allocation benchmark (1.2): CSV, decides nothing
    find_package(Threads REQUIRED)
    add_executable(VSTMTune_BenchProbe tests/bench_probe.cpp)
    target_include_directories(VSTMTune_BenchProbe PRIVATE Source)
    target_compile_features(VSTMTune_BenchProbe PRIVATE cxx_std_17)
    target_compile_options(VSTMTune_BenchProbe PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
    target_link_libraries(VSTMTune_BenchProbe PRIVATE Threads::Threads)

    add_executable(VSTMTune_AuditProbe tests/audit_probe.cpp)
    target_include_directories(VSTMTune_AuditProbe PRIVATE Source)
    target_compile_features(VSTMTune_AuditProbe PRIVATE cxx_std_17)
    target_compile_options(VSTMTune_AuditProbe PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")

    juce_add_console_app(VSTMTune_PluginTest PRODUCT_NAME "VSTMTune_PluginTest")
    target_sources(VSTMTune_PluginTest PRIVATE tests/plugin_test.cpp ${VSTM_PLUGIN_SOURCES})
    target_include_directories(VSTMTune_PluginTest PRIVATE Source)
    target_compile_definitions(VSTMTune_PluginTest PRIVATE
        ${VSTM_DEFINITIONS}
        VSTM_PLUGIN_TEST=1
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_PLUGINHOST_VST3=1
        JUCE_STANDALONE_APPLICATION=1)
    target_compile_options(VSTMTune_PluginTest PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
    target_link_libraries(VSTMTune_PluginTest
        PRIVATE
            vstm_monocypher
            VSTMTuneAssets
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    target_link_options(VSTMTune_PluginTest PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:16777216>")
endif()
