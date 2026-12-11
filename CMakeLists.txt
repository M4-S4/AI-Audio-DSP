cmake_minimum_required(VERSION 3.22)

project(AI-Audio-DSP VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS deployment version")
endif()

include(FetchContent)

FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(JUCE)

set(PLUGIN_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND PLUGIN_FORMATS AU)
endif()

juce_add_plugin(AI-Audio-DSP
    COMPANY_NAME                "AI-Audio-DSP"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    PLUGIN_MANUFACTURER_CODE    Aadp
    PLUGIN_CODE                 Aads
    FORMATS                     ${PLUGIN_FORMATS}
    PRODUCT_NAME                "AI-Audio-DSP"
    VST3_CATEGORIES             "Fx" "Mastering" "Restoration"
    AU_MAIN_TYPE                kAudioUnitType_Effect
)

juce_generate_juce_header(AI-Audio-DSP)

target_sources(AI-Audio-DSP
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/DSP/DSPConstants.h
        Source/DSP/InfrasonicHPF.h
        Source/DSP/SpectralDeHarsh.h
        Source/DSP/MidContour.h
        Source/DSP/NonlinearAndPhaseStage.h
        Source/DSP/LoudnessMeter.h
        Source/DSP/AutoCalibrator.h
        Source/UI/CustomLookAndFeel.h
        Source/UI/SpectrumDisplay.h
)

target_include_directories(AI-Audio-DSP
    PRIVATE
        Source
)

target_compile_definitions(AI-Audio-DSP
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(AI-Audio-DSP
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
