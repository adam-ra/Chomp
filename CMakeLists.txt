cmake_minimum_required(VERSION 3.25)

# Must be set before project() to take effect on macOS.
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

project(Chomp VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON) # for clangd

option(CHOMP_WITH_PLUGINVAL "Build pluginval from source alongside the plugin (needs a JUCE version pluginval supports)" OFF)
option(CHOMP_COPY_PLUGIN "Copy the built plugin into the user plugin folders after each build" ON)

# ---------------------------------------------------------------------------
# JUCE
# Fetched at a pinned tag so a fresh clone builds anywhere. To use an existing
# local checkout instead (no second download), configure with:
#   -DFETCHCONTENT_SOURCE_DIR_JUCE=$HOME/workspace/JUCE
# (the CMake presets do this for you). Keep that checkout on the same tag.
# ---------------------------------------------------------------------------
include(FetchContent)

FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        9.0.7
    GIT_SHALLOW    TRUE
    GIT_PROGRESS   TRUE)
FetchContent_MakeAvailable(JUCE)

# ---------------------------------------------------------------------------
# Plugin
# ---------------------------------------------------------------------------
set(CHOMP_FORMATS VST3 Standalone)
if(APPLE)
    list(PREPEND CHOMP_FORMATS AU)
endif()

juce_add_plugin(Chomp
    PRODUCT_NAME              "Chomp"
    COMPANY_NAME              "Adam Ra"
    BUNDLE_ID                 com.adamra.chomp
    PLUGIN_MANUFACTURER_CODE  AdRa
    PLUGIN_CODE               Chmp   # never change: hosts identify saved instances by it
    FORMATS                   ${CHOMP_FORMATS}
    IS_SYNTH                  TRUE
    NEEDS_MIDI_INPUT          TRUE
    NEEDS_MIDI_OUTPUT         FALSE
    IS_MIDI_EFFECT            FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD   ${CHOMP_COPY_PLUGIN}
    VST3_CATEGORIES           Instrument Sampler
    AU_MAIN_TYPE              kAudioUnitType_MusicDevice)

target_sources(Chomp PRIVATE
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/BiteTabs.cpp
    src/ChompLookAndFeel.cpp
    src/DecayStrip.cpp
    src/SamplerEngine.cpp
    src/SampleData.cpp
    src/ValueField.cpp
    src/WaveformView.cpp)

target_include_directories(Chomp PRIVATE src)

target_compile_definitions(Chomp PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Chomp
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Offline engine tests (no host, no GUI)
# ---------------------------------------------------------------------------
option(CHOMP_BUILD_TESTS "Build the offline engine tests" ON)

if(CHOMP_BUILD_TESTS)
    enable_testing()
    juce_add_console_app(ChompTests PRODUCT_NAME "ChompTests")
    target_sources(ChompTests PRIVATE
        tests/EngineTests.cpp
        src/SamplerEngine.cpp
        src/SampleData.cpp)
    target_include_directories(ChompTests PRIVATE src)
    target_compile_definitions(ChompTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(ChompTests PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_formats
        juce::juce_audio_processors # Parameters.h only; no GUI is created
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    add_test(NAME engine COMMAND ChompTests)
endif()

# ---------------------------------------------------------------------------
# pluginval
#
# Default: use an installed pluginval app (download from
# https://github.com/Tracktion/pluginval/releases and put it in /Applications or
# ~/Applications). Run with:  cmake --build <build-dir> --target Chomp_validate
#
# Building pluginval from source (CHOMP_WITH_PLUGINVAL=ON) only works when its
# develop branch supports our JUCE version; as of Dec 2026 it does not compile
# against JUCE 9.0.7 (AlertWindow API change).
# ---------------------------------------------------------------------------
if(CHOMP_WITH_PLUGINVAL)
    FetchContent_Declare(pluginval
        GIT_REPOSITORY https://github.com/Tracktion/pluginval.git
        GIT_TAG        286684f72062250fd2494681b7ebdcb721f09e0d # develop, Dec 2026
        GIT_PROGRESS   TRUE)
    FetchContent_MakeAvailable(pluginval)
else()
    find_program(PLUGINVAL_EXECUTABLE pluginval
        PATHS
            /Applications/pluginval.app/Contents/MacOS
            $ENV{HOME}/Applications/pluginval.app/Contents/MacOS
        DOC "Path to an installed pluginval binary")

    if(PLUGINVAL_EXECUTABLE)
        get_target_property(CHOMP_VST3_ARTEFACT Chomp_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
        add_custom_target(Chomp_validate
            COMMAND ${PLUGINVAL_EXECUTABLE} --strictness-level 10 --validate-in-process --validate ${CHOMP_VST3_ARTEFACT}
            DEPENDS Chomp_VST3
            COMMENT "Validating Chomp.vst3 with pluginval (strictness 10)"
            USES_TERMINAL)
        message(STATUS "pluginval found: ${PLUGINVAL_EXECUTABLE} (target: Chomp_validate)")
    else()
        message(STATUS "pluginval not found; install it to get the Chomp_validate target")
    endif()
endif()
