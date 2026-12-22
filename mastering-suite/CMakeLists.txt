cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")

project(KwadMaster VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # no Visual C++ runtime to install

enable_testing()

# The audio engine has no dependencies, so its tests build and run on their own:
#   cmake -B build -DKWAD_DSP_TESTS_ONLY=ON
option(KWAD_DSP_TESTS_ONLY "Build only the audio engine tests, without JUCE" OFF)
add_executable(dsp_tests Tests/DspTests.cpp)
target_include_directories(dsp_tests PRIVATE Source)
if(MSVC)
    target_compile_definitions(dsp_tests PRIVATE _USE_MATH_DEFINES NOMINMAX)
endif()
add_test(NAME dsp COMMAND dsp_tests)
if(KWAD_DSP_TESTS_ONLY)
    return()
endif()

# JUCE is downloaded on first configure. To use a local copy instead:
#   -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 9.0.7
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(KwadMaster
    PRODUCT_NAME "Kwad Master"
    COMPANY_NAME "Soundboy Kwad"
    BUNDLE_ID com.soundboykwad.kwadmaster
    PLUGIN_MANUFACTURER_CODE Kwad
    PLUGIN_CODE Kwmr
    DESCRIPTION "Mastering suite for the master track"
    FORMATS VST3 AU
    VST3_CATEGORIES Fx Mastering
    AU_MAIN_TYPE kAudioUnitType_Effect
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(KwadMasterFonts SOURCES
    Resources/Inter-Medium.otf
    Resources/Inter-SemiBold.otf)

target_sources(KwadMaster PRIVATE
    Source/Parameters.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)
target_include_directories(KwadMaster PUBLIC Source)
target_compile_definitions(KwadMaster PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(KwadMaster
    PRIVATE KwadMasterFonts juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if(NOT MSVC)
    # Faders and smoothers compare against values they were set to exactly.
    # A separate library, so that the flag lands after the recommended warnings.
    add_library(kwad_warnings INTERFACE)
    target_compile_options(kwad_warnings INTERFACE -Wno-float-equal)
    target_link_libraries(KwadMaster PUBLIC kwad_warnings)
endif()
# LTO shrinks the download, but GCC's is slow and Linux is only used for testing.
if(MSVC OR APPLE)
    target_link_libraries(KwadMaster PUBLIC juce::juce_recommended_lto_flags)
endif()

# Loads the real plug-in class, plays through it like a host and renders the editor to PNG.
add_executable(plugin_tests Tests/PluginTests.cpp)
target_link_libraries(plugin_tests PRIVATE KwadMaster KwadMasterFonts juce::juce_audio_utils juce::juce_dsp)
add_test(NAME plugin COMMAND plugin_tests)
