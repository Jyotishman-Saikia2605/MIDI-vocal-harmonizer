cmake_minimum_required(VERSION 3.22)

project(MidiVocalHarmonizer VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(JUCE_PATH "D:/Development/JUCE" CACHE PATH "Path to the JUCE framework source directory")
set(RUBBERBAND_PATH "D:/Development/rubberband-4.0.0" CACHE PATH "Path to the Rubber Band 4.0+ source directory")

if(NOT EXISTS "${JUCE_PATH}/CMakeLists.txt")
    message(FATAL_ERROR "JUCE was not found at '${JUCE_PATH}'. Set -DJUCE_PATH=... to your JUCE directory.")
endif()

if(NOT EXISTS "${RUBBERBAND_PATH}/rubberband/RubberBandLiveShifter.h")
    message(FATAL_ERROR "Rubber Band 4.0+ was not found at '${RUBBERBAND_PATH}'. Set -DRUBBERBAND_PATH=... to your Rubber Band directory.")
endif()

add_subdirectory("${JUCE_PATH}" "${CMAKE_BINARY_DIR}/JUCE")

add_library(rubberband_single STATIC
    "${RUBBERBAND_PATH}/single/RubberBandSingle.cpp")

target_compile_features(rubberband_single PRIVATE cxx_std_20)
target_include_directories(rubberband_single PUBLIC "${RUBBERBAND_PATH}")
target_compile_definitions(rubberband_single
    PRIVATE
        NOMINMAX=1
        _USE_MATH_DEFINES=1
        _CRT_SECURE_NO_WARNINGS=1)

if(MSVC)
    target_compile_options(rubberband_single PRIVATE /W0 /EHsc)
endif()

juce_add_gui_app(MidiVocalHarmonizer
    PRODUCT_NAME "MIDI Vocal Harmonizer"
    COMPANY_NAME "MidiVocalHarmonizer"
    VERSION 0.1.0
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

target_compile_features(MidiVocalHarmonizer PRIVATE cxx_std_20)

target_sources(MidiVocalHarmonizer
    PRIVATE
        Source/Main.cpp
        Source/Audio/AudioEngine.h
        Source/Audio/AudioEngine.cpp
        Source/MIDI/MidiNoteState.h
        Source/MIDI/MidiEngine.h
        Source/MIDI/MidiEngine.cpp
        Source/DSP/AudioSafety.h
        Source/DSP/HarmonyEngine.h
        Source/DSP/HarmonyEngine.cpp
        Source/DSP/HarmonyTypes.h
        Source/DSP/IPitchDetector.h
        Source/DSP/IPitchShifter.h
        Source/DSP/RubberBandPitchShifter.h
        Source/DSP/RubberBandPitchShifter.cpp
        Source/DSP/YinPitchDetector.h
        Source/DSP/YinPitchDetector.cpp
        Source/UI/Theme.h
        Source/UI/SectionCard.h
        Source/UI/HarmonizerLookAndFeel.h
        Source/UI/HarmonizerLookAndFeel.cpp
        Source/UI/AudioSettingsPanel.h
        Source/UI/AudioSettingsPanel.cpp
        Source/UI/HarmonyPanel.h
        Source/UI/HarmonyPanel.cpp
        Source/UI/MidiSettingsPanel.h
        Source/UI/MidiSettingsPanel.cpp
        Source/UI/MonitoringControlsPanel.h
        Source/UI/MonitoringControlsPanel.cpp
        Source/UI/PitchShifterPanel.h
        Source/UI/PitchShifterPanel.cpp
        Source/UI/LevelMeterComponent.h
        Source/UI/LevelMeterComponent.cpp
        Source/UI/MidiActivityComponent.h
        Source/UI/MidiActivityComponent.cpp
        Source/UI/StatusBarComponent.h
        Source/UI/StatusBarComponent.cpp
        Source/UI/VocalPitchComponent.h
        Source/UI/VocalPitchComponent.cpp
        Source/UI/MainComponent.h
        Source/UI/MainComponent.cpp)

target_include_directories(MidiVocalHarmonizer
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/Source")

target_compile_definitions(MidiVocalHarmonizer
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_ASIO=1
        JUCE_WASAPI=1
        JUCE_DIRECTSOUND=1
        JUCE_USE_WINRT_MIDI=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:MidiVocalHarmonizer,JUCE_PRODUCT_NAME>"
        JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:MidiVocalHarmonizer,JUCE_VERSION>")

target_link_libraries(MidiVocalHarmonizer
    PRIVATE
        rubberband_single
        juce::juce_audio_utils
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

enable_testing()

juce_add_console_app(MidiVocalHarmonizerTests
    PRODUCT_NAME "MidiVocalHarmonizerTests")

target_compile_features(MidiVocalHarmonizerTests PRIVATE cxx_std_20)

target_sources(MidiVocalHarmonizerTests
    PRIVATE
        Tests/HarmonizerTests.cpp
        Source/Audio/AudioEngine.h
        Source/Audio/AudioEngine.cpp
        Source/MIDI/MidiNoteState.h
        Source/MIDI/MidiEngine.h
        Source/MIDI/MidiEngine.cpp
        Source/DSP/AudioSafety.h
        Source/DSP/HarmonyEngine.h
        Source/DSP/HarmonyEngine.cpp
        Source/DSP/HarmonyTypes.h
        Source/DSP/IPitchDetector.h
        Source/DSP/IPitchShifter.h
        Source/DSP/RubberBandPitchShifter.h
        Source/DSP/RubberBandPitchShifter.cpp
        Source/DSP/YinPitchDetector.h
        Source/DSP/YinPitchDetector.cpp)

target_include_directories(MidiVocalHarmonizerTests
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/Source")

target_compile_definitions(MidiVocalHarmonizerTests
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_ASIO=1
        JUCE_WASAPI=1
        JUCE_DIRECTSOUND=1
        JUCE_USE_WINRT_MIDI=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1)

target_link_libraries(MidiVocalHarmonizerTests
    PRIVATE
        rubberband_single
        juce::juce_gui_extra
        juce::juce_audio_devices
        juce::juce_audio_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

add_test(NAME HarmonizerUnitTests COMMAND MidiVocalHarmonizerTests)
