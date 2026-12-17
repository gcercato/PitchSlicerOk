cmake_minimum_required(VERSION 3.24)
project(PitchSlicer VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Dependencies are downloaded automatically. To use local copies, pass
# -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE (same for the other two).
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_Declare(signalsmith-linear
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/linear.git
    GIT_TAG 0.6.4
    GIT_SHALLOW TRUE)
FetchContent_Declare(signalsmith-stretch
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git
    GIT_TAG 1.4.0
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE signalsmith-linear signalsmith-stretch)

if(APPLE)
    set(PS_FORMATS AU VST3 Standalone)
else()
    set(PS_FORMATS VST3 Standalone)
endif()

juce_add_plugin(PitchSlicer
    COMPANY_NAME "PitchSlicer"
    PLUGIN_MANUFACTURER_CODE Pslr
    PLUGIN_CODE Psl1
    FORMATS ${PS_FORMATS}
    PRODUCT_NAME "PitchSlicer"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    VST3_CATEGORIES Instrument Sampler)

set(PS_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/LookAndFeel.cpp
    Source/WaveformView.cpp
    Source/PatternGrid.cpp
    Source/Slicer.cpp
    Source/Generator.cpp
    Source/WarpRenderer.cpp)

target_sources(PitchSlicer PRIVATE ${PS_SOURCES})

target_compile_definitions(PitchSlicer PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(PitchSlicer
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
        signalsmith-stretch
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

option(PS_BUILD_TESTS "Build the offline test program" OFF)
if(PS_BUILD_TESTS)
    juce_add_console_app(PitchSlicerTests PRODUCT_NAME "PitchSlicerTests")
    target_sources(PitchSlicerTests PRIVATE Tests/Tests.cpp ${PS_SOURCES})
    target_compile_definitions(PitchSlicerTests PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 PS_TEST_BUILD=1 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(PitchSlicerTests PRIVATE
        juce::juce_audio_utils juce::juce_audio_formats signalsmith-stretch
        juce::juce_recommended_config_flags)
endif()

option(PS_BUILD_HOSTCHECK "Build a tiny host that loads the VST3" OFF)
if(PS_BUILD_HOSTCHECK)
    juce_add_console_app(HostCheck PRODUCT_NAME "HostCheck")
    target_sources(HostCheck PRIVATE Tests/HostCheck.cpp)
    target_compile_definitions(HostCheck PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(HostCheck PRIVATE juce::juce_audio_processors juce::juce_audio_formats juce::juce_recommended_config_flags)
endif()
