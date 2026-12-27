cmake_minimum_required(VERSION 3.22)

project(VocalChord VERSION 3.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE subfolder (GitHub Actions automatically clones it here)
add_subdirectory(JUCE)

juce_add_plugin(VocalChord
    COMPANY_NAME "BabiAudio"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE BbAu
    PLUGIN_CODE VcCh
    FORMATS VST3
    PRODUCT_NAME "VocalChord 1-3-5"
)

target_sources(VocalChord
    PRIVATE
        Source/VocalChordDSP.h
        Source/BasicPianoSynth.h
        Source/MidiExporter.h
        Source/PluginProcessor.h
        Source/PluginProcessor.cpp
        Source/PluginEditor.h
        Source/PluginEditor.cpp
)

if(MSVC)
    target_compile_options(VocalChord PRIVATE /utf-8)
endif()

target_compile_definitions(VocalChord
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(VocalChord
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
