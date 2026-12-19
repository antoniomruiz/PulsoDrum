cmake_minimum_required(VERSION 3.22)
project(PulsoDrum VERSION 0.3.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(PULSO_BUILD_PLUGIN "Build the JUCE plugin" ON)
option(PULSO_TESTS "Build DSP tests" ON)

if(PULSO_BUILD_PLUGIN)
    if(APPLE)
        # Universal build: can override CMAKE_OSX_ARCHITECTURES when configuring.
        set(PULSO_FORMATS AU VST3)
    else()
        set(PULSO_FORMATS VST3)
    endif()

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
        add_subdirectory(JUCE)
    else()
        include(FetchContent)
        FetchContent_Declare(JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 8.0.8
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(JUCE)
    endif()

    juce_add_plugin(PulsoDrum
        COMPANY_NAME "AMR-Sound"
        # Preserve bundle ID and AU type/subtype/manufacturer IDs for existing sessions.
        BUNDLE_ID "audio.pulso.drum"
        PLUGIN_MANUFACTURER_CODE Plso
        PLUGIN_CODE Pldr
        FORMATS ${PULSO_FORMATS}
        PRODUCT_NAME "Pulso Drum"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        AU_MAIN_TYPE kAudioUnitType_Effect
        VST3_CATEGORIES Fx Dynamics
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE)

    target_sources(PulsoDrum PRIVATE
        Source/DrumEngine.h Source/PulsoBank.h Source/AudioCapture.h
        Source/PluginProcessor.h Source/PluginProcessor.cpp
        Source/PluginEditor.h Source/PluginEditor.cpp)
    target_compile_definitions(PulsoDrum PUBLIC
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_FLAC=1 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(PulsoDrum PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_audio_formats
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
endif()

if(PULSO_TESTS)
    enable_testing()
    add_executable(PulsoDSPTests tests/dsp_tests.cpp)
    target_include_directories(PulsoDSPTests PRIVATE Source)
    find_package(Threads REQUIRED)
    target_link_libraries(PulsoDSPTests PRIVATE Threads::Threads)
    add_test(NAME PulsoDSPTests COMMAND PulsoDSPTests "${CMAKE_CURRENT_SOURCE_DIR}/Examples/Pulso-Demo.pulso")
endif()
