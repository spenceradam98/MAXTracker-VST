cmake_minimum_required(VERSION 3.22)  # JUCE 8 needs 3.22

# MAX Tracker VST: the MAX Tracker pattern sequencer and its 36 synth engines as one plugin (VST3, AU on macOS, and a
# standalone app). Two jobs in one plugin, picked with its MODE switch:
#   SYNTHS        an instrument: the tracker plays its own MAX synths and samples (audio out, MIDI in plays live)
#   MIDI OUT      a MIDI generator: the patterns leave as MIDI (put it in a track's input FX to record them in Reaper)
#   SYNTHS + MIDI both at once
#
#   cmake -B build -DCMAKE_BUILD_TYPE=Release            # fetches JUCE 8 on first configure (or -DJUCE_DIR=...)
#   cmake --build build --config Release -j
# Options: -DMAX_UNIVERSAL=ON (macOS Intel + Apple Silicon), -DMAX_COPY_PLUGINS=ON (install after building),
#          -DMAX_BUILD_PLUGIN=OFF (only the tracker core and its tests).

if(APPLE OR CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
  # macOS 11 Big Sur and newer (a 2014 MacBook Pro runs up to macOS 11; Intel is always in the universal build)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
  option(MAX_UNIVERSAL "Build a universal (x86_64 + arm64) binary" OFF)
  if(MAX_UNIVERSAL AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "x86_64;arm64" CACHE STRING "" FORCE)
  endif()
endif()

project(MaxTrackerVST VERSION 1.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(MSVC)
  add_compile_options(/bigobj /utf-8)
  # one static runtime for everything, so the plugin needs no Visual C++ redistributable
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(MAX_COPY_PLUGINS "Copy the plugin into the system plugin folders after building" OFF)
option(MAX_BUILD_PLUGIN "Build the plugin (OFF = only the tracker core and its tests)" ON)

# ---- the synth engines: MaxSample 0.8.1's C++ core (the line-for-line port of MAX Tracker's engines), as in MAX Engines
set(MAX_CORE_SOURCES  # only what the engines need
  core/src/audio_buffer.cpp core/src/dsp.cpp core/src/fft.cpp core/src/fx_dsp.cpp core/src/fx_spec.cpp core/src/fx_pedal.cpp
  core/src/synth_spec.cpp core/src/synth_dsp.cpp core/src/synth_va.cpp core/src/synth_analog.cpp core/src/synth_proteus.cpp
  core/src/synth_dx7.cpp core/src/synth_xsynth.cpp core/src/synth_nova.cpp core/src/synth_xcore.cpp core/src/synth_vocoder.cpp
  core/src/synth_ps2.cpp core/src/synth_rd9.cpp core/src/synth_mc303.cpp core/src/synth_808.cpp core/src/synth_data.cpp)
add_library(max_core STATIC ${MAX_CORE_SOURCES})
target_include_directories(max_core PUBLIC core/include third_party)
if(MSVC)
  target_compile_definitions(max_core PUBLIC _USE_MATH_DEFINES NOMINMAX)
else()
  target_compile_options(max_core PRIVATE -Wno-sign-compare)
endif()
find_package(Threads REQUIRED)
target_link_libraries(max_core PUBLIC Threads::Threads)

# ---- the tracker: song model, MAX Tracker project files, sequencer, instruments (no JUCE) ----
add_library(max_tracker STATIC
  tracker/song.cpp tracker/curves.cpp tracker/lanetools.cpp tracker/midimap.cpp tracker/bridge.cpp tracker/sequencer.cpp tracker/instruments.cpp tracker/rack.cpp tracker/presets.cpp)
target_include_directories(max_tracker PUBLIC tracker PRIVATE presets)
target_link_libraries(max_tracker PUBLIC max_core)

add_executable(max_tracker_tests tests/tracker_tests.cpp)
target_link_libraries(max_tracker_tests PRIVATE max_tracker)
enable_testing()
add_test(NAME tracker COMMAND max_tracker_tests)
add_executable(max_upstream_tests tests/upstream_tests.cpp)
target_link_libraries(max_upstream_tests PRIVATE max_tracker)
add_test(NAME upstream COMMAND max_upstream_tests)
add_executable(max_patch_stress tests/patch_stress.cpp)
target_link_libraries(max_patch_stress PRIVATE max_tracker)
add_test(NAME patch_stress COMMAND max_patch_stress)

if(NOT MAX_BUILD_PLUGIN)
  return()
endif()

# ---- JUCE ----
if(JUCE_DIR)
  add_subdirectory(${JUCE_DIR} juce)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

set(MAX_FORMATS VST3 Standalone)
if(APPLE)
  list(APPEND MAX_FORMATS AU)
endif()

juce_add_plugin(MAXTracker
  PRODUCT_NAME "MAX Tracker"
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "MAX Audio"
  COMPANY_WEBSITE ""
  BUNDLE_ID "com.maxaudio.maxtracker"
  PLUGIN_MANUFACTURER_CODE MaxA
  PLUGIN_CODE MxTk
  FORMATS ${MAX_FORMATS}
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT TRUE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  VST3_CATEGORIES Instrument Synth Generator
  AU_MAIN_TYPE kAudioUnitType_MusicDevice
  MICROPHONE_PERMISSION_ENABLED FALSE
  COPY_PLUGIN_AFTER_BUILD ${MAX_COPY_PLUGINS})

target_sources(MAXTracker PRIVATE
  plugin/PluginProcessor.cpp plugin/PluginEditor.cpp plugin/PatternGrid.cpp plugin/SoundPanel.cpp plugin/ExtPanel.cpp plugin/AutomationBox.cpp plugin/ControllerMatrix.cpp plugin/Theme.cpp)
target_include_directories(MAXTracker PRIVATE plugin themes)
target_compile_definitions(MAXTracker PRIVATE
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0
  JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1 JUCE_USE_MP3AUDIOFORMAT=0)
target_link_libraries(MAXTracker PRIVATE max_tracker juce::juce_audio_utils juce::juce_audio_formats
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# test host: loads the built VST3 like a DAW and checks MIDI out, audio, tempo sync and state (tests/host_check.cpp)
option(MAX_BUILD_HOST_CHECK "Build the VST3 test host" ON)
if(MAX_BUILD_HOST_CHECK)
  juce_add_console_app(max_host_check PRODUCT_NAME "max_host_check")
  target_sources(max_host_check PRIVATE tests/host_check.cpp)
  target_compile_definitions(max_host_check PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(max_host_check PRIVATE juce::juce_audio_processors juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags)
endif()
if(MAX_BUILD_HOST_CHECK)
  # renders the plugin window to a PNG without a host (docs screenshots)
  juce_add_console_app(max_editor_shot PRODUCT_NAME "max_editor_shot")
  target_sources(max_editor_shot PRIVATE tests/editor_shot.cpp
    plugin/PluginProcessor.cpp plugin/PluginEditor.cpp plugin/PatternGrid.cpp plugin/SoundPanel.cpp plugin/ExtPanel.cpp plugin/AutomationBox.cpp plugin/ControllerMatrix.cpp plugin/Theme.cpp)
  target_include_directories(max_editor_shot PRIVATE plugin themes)
  target_compile_definitions(max_editor_shot PRIVATE JucePlugin_Name="MAX Tracker" JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1)
  target_link_libraries(max_editor_shot PRIVATE max_tracker juce::juce_audio_utils juce::juce_audio_formats
    PUBLIC juce::juce_recommended_config_flags)
endif()
