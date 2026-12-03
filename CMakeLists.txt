cmake_minimum_required(VERSION 3.22)
project(AcidForge VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

set(ACIDFORGE_FORMATS Standalone VST3)
if(APPLE)
    list(APPEND ACIDFORGE_FORMATS AU)
endif()

juce_add_plugin(AcidForge
    COMPANY_NAME "YourName"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    PLUGIN_MANUFACTURER_CODE Ynam
    PLUGIN_CODE Acfg
    FORMATS ${ACIDFORGE_FORMATS}
    PRODUCT_NAME "AcidForge"
    VST3_CATEGORIES Instrument Synth)

target_sources(AcidForge PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(AcidForge PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(AcidForge
    PRIVATE juce::juce_audio_utils
    PUBLIC  juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)

# Offline DSP/sequencer tests (no JUCE needed):  cmake --build build --target dsp_tests && ./build/dsp_tests
add_executable(dsp_tests EXCLUDE_FROM_ALL tests/render_test.cpp)
target_include_directories(dsp_tests PRIVATE Source)

add_executable(click_tests EXCLUDE_FROM_ALL tests/click_test.cpp)
target_include_directories(click_tests PRIVATE Source)
