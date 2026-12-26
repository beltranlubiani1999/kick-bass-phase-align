cmake_minimum_required(VERSION 3.22)

project(AltraVoce VERSION 1.1.0)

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

juce_add_plugin(AltraVoce
    COMPANY_NAME "TuoNome"
    BUNDLE_ID com.tuonome.altravoce
    PLUGIN_MANUFACTURER_CODE Tnmc
    PLUGIN_CODE Altv
    FORMATS VST3
    PRODUCT_NAME "Altra Voce"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Fx Pitch\ Shift
)

juce_add_binary_data(AltraVoceFonts SOURCES
    Fonts/ChakraPetch-Medium.ttf
    Fonts/ChakraPetch-SemiBold.ttf)
set_target_properties(AltraVoceFonts PROPERTIES POSITION_INDEPENDENT_CODE ON)

target_sources(AltraVoce
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/SciFiLook.cpp
        Source/VoiceEngine.cpp
        Source/RadioFx.cpp
)

if(MSVC)
    target_compile_options(AltraVoce PRIVATE /utf-8)
endif()

target_compile_definitions(AltraVoce
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(AltraVoce
    PRIVATE
        AltraVoceFonts
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Prove automatiche, conversione di file e screenshot (non servono per il plugin):
#   cmake -B build -DALTRAVOCE_BUILD_TESTS=ON
option(ALTRAVOCE_BUILD_TESTS "Compila il programma di prova" OFF)
if(ALTRAVOCE_BUILD_TESTS)
    juce_add_console_app(AltraVoceTests PRODUCT_NAME "AltraVoceTests")
    target_sources(AltraVoceTests PRIVATE Tests/Main.cpp)
    target_include_directories(AltraVoceTests PRIVATE Source "${JUCE_SOURCE_DIR}/modules")
    target_compile_definitions(AltraVoceTests PRIVATE $<TARGET_PROPERTY:AltraVoce,INTERFACE_COMPILE_DEFINITIONS>)
    target_link_libraries(AltraVoceTests PRIVATE AltraVoce)
endif()
