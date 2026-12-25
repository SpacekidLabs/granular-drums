cmake_minimum_required(VERSION 3.22)

set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

project(GranularDrums VERSION 0.9.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GRANULARDRUMS_BUILD_TESTS "Build the offline tests" OFF)
# Dev builds find the factory sounds in this repository; installers turn it off (scripts/make-pkg.sh, the Windows workflow)
option(GRANULARDRUMS_DEV_SOUNDS "Look for the factory sounds in this repository's Sounds folder too" ON)

# Pinned: JUCE by archive hash, clap-juce-extensions by commit
include(FetchContent)
FetchContent_Declare(
    juce
    URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.17-security.tar.gz
    URL_HASH SHA256=d37bab9f2330c50f42ba979575f6b55d5d3b23fa94221c2e57cac3abb69ac6d9
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    # AU crash fix: a host asking for a parameter's current value as text (cmake/patch-juce-au.cmake)
    PATCH_COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/patch-juce-au.cmake
    # Dragging files out with Cmd held (cmake/patch-juce-drag.cmake)
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/patch-juce-drag.cmake
    # Renaming the outputs while the plugin runs
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/patch-juce-names.cmake
)
FetchContent_Declare(
    clap-juce-extensions
    GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
    GIT_TAG        3837f4a6ed2ab0ba46aba69ae5b7041c7c64ce74
    PATCH_COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/patch-clap-names.cmake
)
FetchContent_MakeAvailable(juce clap-juce-extensions)

# Add our plugin
# A build to try beside the released one, as a plugin of its own: -DGRANULARDRUMS_TEST_NAME=" 0.9 Test"
set(GRANULARDRUMS_TEST_NAME "" CACHE STRING "Added to the plugin's name, with its own IDs")
if(GRANULARDRUMS_TEST_NAME)
    set(GRANULARDRUMS_CODE GrDt)
    set(GRANULARDRUMS_ID "com.spacekidlabs.granulardrumstest")
else()
    set(GRANULARDRUMS_CODE GrDr)
    set(GRANULARDRUMS_ID "com.spacekidlabs.granulardrums")
endif()

juce_add_plugin(GranularDrums
    COMPANY_NAME "SpaceKidLabs"
    PRODUCT_NAME "Granular Drums${GRANULARDRUMS_TEST_NAME}"
    BUNDLE_ID "${GRANULARDRUMS_ID}"
    PLUGIN_MANUFACTURER_CODE SpKL
    PLUGIN_CODE ${GRANULARDRUMS_CODE}
    FORMATS VST3 AU
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    # The update check is https: on Linux JUCE needs curl for that (Mac and Windows use the OS)
    NEEDS_CURL TRUE
)

juce_generate_juce_header(GranularDrums)

# Add source files
target_sources(GranularDrums
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/DSP/AnalysisEngine.cpp
        Source/DSP/AnalysisEngine.h
        Source/DSP/SampleCodec.cpp
        Source/DSP/SampleCodec.h
        Source/DSP/SampleData.h
        Source/DSP/PadDrive.h
        Source/DSP/Modulation.cpp
        Source/DSP/Modulation.h
        Source/DSP/FxRack.cpp
        Source/DSP/FxRack.h
        Source/DSP/Sends.cpp
        Source/DSP/Sends.h
        Source/DSP/PadRole.h
        Source/DSP/PadEngine.cpp
        Source/DSP/PadEngine.h
        Source/DSP/PadSettings.cpp
        Source/DSP/PadSettings.h
        Source/DSP/PadSound.cpp
        Source/DSP/PadSound.h
        Source/DSP/PadVoice.cpp
        Source/DSP/PadVoice.h
        Source/DSP/PatternTools.cpp
        Source/DSP/PatternTools.h
        Source/DSP/SourceCharacter.cpp
        Source/DSP/SourceCharacter.h
        Source/DSP/StepSequencer.cpp
        Source/DSP/StepSequencer.h
        Source/DSP/RegionAnalysisEngine.cpp
        Source/DSP/RegionAnalysisEngine.h
        Source/UI/GranularDrumsLookAndFeel.cpp
        Source/UI/GranularDrumsLookAndFeel.h
        Source/UI/DragOverlay.cpp
        Source/UI/DragOverlay.h
        Source/UI/PadGridComponent.cpp
        Source/UI/PadGridComponent.h
        Source/UI/MainWaveformDisplay.cpp
        Source/UI/MainWaveformDisplay.h
        Source/UI/SequencerGridComponent.cpp
        Source/UI/SequencerGridComponent.h
        Source/UI/PadPanel.cpp
        Source/UI/EffectsPage.cpp
        Source/UI/EffectsPage.h
        Source/UI/FxSlot.cpp
        Source/UI/FxSlot.h
        Source/UI/MixerPage.cpp
        Source/UI/MixerPage.h
        Source/UI/PadPanel.h
        Source/UI/ModKnobs.cpp
        Source/UI/ModKnobs.h
        Source/UI/ModPage.cpp
        Source/UI/ModPage.h
        Source/UI/ModStrip.cpp
        Source/UI/ModStrip.h
        Source/UI/SampleBrowser.cpp
        Source/UI/SampleBrowser.h
        Source/UI/Theme.h
        Source/UI/ValueSlider.h
        Source/UI/WavePeaks.h
        Source/UI/FileDragButton.h
        Source/UI/UpdateBanner.cpp
        Source/UI/UpdateBanner.h
)

# The factory sounds (Sounds/) are not in the plug-in: the installer puts them in one shared
# folder for every format (see GranularDrumsProcessor::getFactorySoundFolder)
if(GRANULARDRUMS_DEV_SOUNDS)
    target_compile_definitions(GranularDrums PRIVATE GRANULARDRUMS_DEV_SOUNDS="${CMAKE_CURRENT_SOURCE_DIR}/Sounds")
endif()

# The factory kits, made by GranularDrumsTests --make-factory-kits; each names a factory sound instead of carrying it
file(GLOB FACTORY_KITS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Kits/*")
juce_add_binary_data(GranularDrumsKits HEADER_NAME FactoryKits.h NAMESPACE FactoryKits SOURCES ${FACTORY_KITS})

# The title's font, built in so it looks the same on every OS (SIL OFL 1.1, see THIRD_PARTY.md)
juce_add_binary_data(GranularDrumsFonts HEADER_NAME Fonts.h NAMESPACE Fonts SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/Fonts/space-grotesk-latin-700-normal.ttf")

# Compile options
target_compile_definitions(GranularDrums
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_DISPLAY_SPLASH_SCREEN=0
)

# Dropped MP3s: the Mac reads them through Core Audio, Windows and Linux need JUCE's own decoder
if(NOT APPLE)
    target_compile_definitions(GranularDrums PUBLIC JUCE_USE_MP3AUDIOFORMAT=1)
endif()

# MSVC's <cmath> only has M_PI (the ODD DIODE engine in DSP/sig uses it) when asked for
if(MSVC)
    target_compile_definitions(GranularDrums PUBLIC _USE_MATH_DEFINES)
endif()

# Link to JUCE modules
target_link_libraries(GranularDrums
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_audio_formats
        juce::juce_audio_devices
        juce::juce_core
        juce::juce_data_structures
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
        juce::juce_dsp
        GranularDrumsKits
        GranularDrumsFonts
    PUBLIC
        juce::juce_recommended_config_flags
        $<$<NOT:$<BOOL:${GRANULARDRUMS_BUILD_TESTS}>>:juce::juce_recommended_lto_flags>
        juce::juce_recommended_warning_flags
)

clap_juce_extensions_plugin(TARGET GranularDrums
    CLAP_ID "${GRANULARDRUMS_ID}"
    CLAP_FEATURES instrument sampler drum-machine stereo
)

if(GRANULARDRUMS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(Tests)
endif()
