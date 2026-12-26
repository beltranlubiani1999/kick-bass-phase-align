cmake_minimum_required(VERSION 3.22)

project(KickBassPhaseAlign VERSION 1.3.0)

# Runtime incluso nel plugin: su Windows non serve installare altro.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# --- Scarica JUCE automaticamente (non serve installarlo a mano) ---
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 7.0.12
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(KickBassPhaseAlign
    COMPANY_NAME "TuoNome"
    PLUGIN_MANUFACTURER_CODE Tnmc
    PLUGIN_CODE Kbpa
    FORMATS VST3 Standalone
    PRODUCT_NAME "Kick-Bass Phase Align"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES "Fx"
)

target_sources(KickBassPhaseAlign
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/Analysis.cpp
        Source/Displays.cpp
        Source/Follower.cpp
        Source/HardwareLook.cpp
)

if(MSVC)
    target_compile_options(KickBassPhaseAlign PRIVATE /utf-8)
endif()

target_compile_definitions(KickBassPhaseAlign
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(KickBassPhaseAlign
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Prove automatiche e screenshot dell'interfaccia (non servono per il plugin):
#   cmake -B build -DKBPA_BUILD_TESTS=ON
option(KBPA_BUILD_TESTS "Compila il programma di prova" OFF)
if(KBPA_BUILD_TESTS)
    juce_add_console_app(KbpaTests PRODUCT_NAME "KbpaTests")
    target_sources(KbpaTests PRIVATE Tests/Main.cpp)
    target_include_directories(KbpaTests PRIVATE Source "${JUCE_SOURCE_DIR}/modules")
    target_compile_definitions(KbpaTests PRIVATE $<TARGET_PROPERTY:KickBassPhaseAlign,INTERFACE_COMPILE_DEFINITIONS>)
    target_link_libraries(KbpaTests PRIVATE KickBassPhaseAlign)
endif()
