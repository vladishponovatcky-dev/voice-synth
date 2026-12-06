cmake_minimum_required(VERSION 3.22)
project(VoiceSynth VERSION 0.3.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE: либо локальная папка (-DJUCE_DIR=...), либо скачивается автоматически
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} juce)
else()
    include(FetchContent)
    FetchContent_Declare(juce
        URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.10.zip)
    FetchContent_MakeAvailable(juce)
endif()

juce_add_plugin(VoiceSynth
    COMPANY_NAME "Vladislav"
    PLUGIN_MANUFACTURER_CODE Vlad
    PLUGIN_CODE VcSy
    PRODUCT_NAME "Voice Synth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Instrument Synth
    FORMATS VST3)

file(GLOB VS_FONTS ${CMAKE_CURRENT_SOURCE_DIR}/Fonts/*.ttf)
juce_add_binary_data(VoiceSynthData SOURCES ${VS_FONTS})
target_link_libraries(VoiceSynth PRIVATE VoiceSynthData)

target_sources(VoiceSynth PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Core/Analyzer.cpp
    Source/Core/Engine.cpp
    Source/Core/Match.cpp
    Source/SynthHost.cpp
    Source/SoundMatch.cpp)
target_include_directories(VoiceSynth PRIVATE Source)

target_compile_definitions(VoiceSynth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=1
    JUCE_PLUGINHOST_VST3=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

if(MSVC)
    target_compile_options(VoiceSynth PRIVATE /utf-8)
endif()

target_link_libraries(VoiceSynth
    PRIVATE juce::juce_audio_utils juce::juce_audio_formats
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# Voice Mic: эффект на канал микшера с микрофоном (FL не подаёт звук в инструменты)
juce_add_plugin(VoiceSynthMic
    COMPANY_NAME "Vladislav"
    PLUGIN_MANUFACTURER_CODE Vlad
    PLUGIN_CODE VcMc
    PRODUCT_NAME "Voice Mic"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    VST3_CATEGORIES Fx Tools
    FORMATS VST3)
target_sources(VoiceSynthMic PRIVATE Source/Mic/MicPlugin.cpp)
target_include_directories(VoiceSynthMic PRIVATE Source)
target_compile_definitions(VoiceSynthMic PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
if(MSVC)
    target_compile_options(VoiceSynthMic PRIVATE /utf-8)
endif()
target_link_libraries(VoiceSynthMic
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
