cmake_minimum_required(VERSION 3.22)
project(LedayTape VERSION 0.5.0)

add_subdirectory(libs/JUCE)

juce_add_plugin(LedayTape
    COMPANY_NAME "Werner Robitza"
    BUNDLE_ID "info.slhck.LedayTape"
    PLUGIN_MANUFACTURER_CODE Slhk
    PLUGIN_CODE Ldtp
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "LedayTape"
    PLUGIN_NAME "Leday Tape"
    COMPANY_WEBSITE "https://github.com/slhck"
    COMPANY_EMAIL "werner.robitza@gmail.com"
    DESCRIPTION "Delay that replays each repetition at a different tape speed"
    NEEDS_MIDI_INPUT FALSE
    IS_SYNTH FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    # Without "Delay" hosts file this under the generic Fx bucket.
    VST3_CATEGORIES "Fx" "Delay"
    # ValueFields are click-to-type; without focus some hosts swallow the keystrokes.
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    # Default FALSE makes the AU declare all-files read-write plus network client access.
    # Nothing here needs either: host programs read only embedded presets, and the user
    # preset directory is surfaced only by authoring builds.
    AU_SANDBOX_SAFE TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Leday Tape needs audio input to process live signal."
)

set(LEDAY_ENGINE_SOURCES
    src/DelayEngine.cpp
    src/GraphicEQ.cpp
)

target_sources(LedayTape PRIVATE
    ${LEDAY_ENGINE_SOURCES}
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/TapeTransport.cpp
    src/LookAndFeel.cpp
    src/Presets.cpp
)

juce_add_binary_data(LedayTapeAssets
    HEADER_NAME VintageAssets.h
    NAMESPACE VintageAssets
    SOURCES assets/faceplate.png
)
target_link_libraries(LedayTape PRIVATE LedayTapeAssets)

# Debug builds always show the preset authoring row; this opts a release build in too.
option(LEDAY_PRESET_AUTHORING "Show the preset authoring row in release plugin builds" OFF)
if(LEDAY_PRESET_AUTHORING)
    target_compile_definitions(LedayTape PRIVATE LEDAY_PRESET_AUTHORING=1)
endif()

target_compile_definitions(LedayTape PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

# Factory presets are authored in the standalone; CMake globs at configure time, so a new
# preset file needs a `cmake ..` before it is embedded.
file(GLOB LEDAY_PRESET_FILES "${CMAKE_CURRENT_SOURCE_DIR}/presets/*.xml")
if(LEDAY_PRESET_FILES)
    juce_add_binary_data(LedayTapePresets SOURCES ${LEDAY_PRESET_FILES})
    target_link_libraries(LedayTape PRIVATE LedayTapePresets)
    target_compile_definitions(LedayTape PRIVATE LEDAY_HAS_PRESETS=1)
endif()

add_custom_target(LedayTape_BuildDate ALL
    COMMAND ${CMAKE_COMMAND}
        -DINPUT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/cmake/BuildDate.h.in
        -DOUTPUT_FILE=${CMAKE_CURRENT_BINARY_DIR}/BuildDate.h
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/BuildDate.cmake
    COMMENT "Updating build date"
)
add_dependencies(LedayTape LedayTape_BuildDate)
target_include_directories(LedayTape PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

target_compile_features(LedayTape PUBLIC cxx_std_20)

target_link_libraries(LedayTape
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_audio_processors
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# ---- engine unit tests (must not depend on AudioProcessor) -------------------
juce_add_console_app(LedayTapeTests PRODUCT_NAME "LedayTapeTests")

target_sources(LedayTapeTests PRIVATE
    ${LEDAY_ENGINE_SOURCES}
    tests/EngineTests.cpp
)

target_include_directories(LedayTapeTests PRIVATE src)
target_compile_features(LedayTapeTests PRIVATE cxx_std_20)

target_compile_definitions(LedayTapeTests PRIVATE
    JUCE_STANDALONE_APPLICATION=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
)

target_link_libraries(LedayTapeTests
    PRIVATE
        juce::juce_audio_basics
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

# ---- preset / parameter tests (need the APVTS, so they link the shared code) -
add_executable(LedayTapePresetTests tests/PresetTests.cpp)
add_dependencies(LedayTapePresetTests LedayTape_BuildDate)

target_include_directories(LedayTapePresetTests PRIVATE src ${CMAKE_CURRENT_BINARY_DIR})
target_compile_features(LedayTapePresetTests PRIVATE cxx_std_20)

target_link_libraries(LedayTapePresetTests
    PRIVATE
        LedayTape
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_audio_processors
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

# ---- offscreen screenshot tool (renders the editor without a window) --------
# Out of ALL: docs tooling, and CI has no reason to pay for another JUCE compile.
add_executable(LedayTapeShot EXCLUDE_FROM_ALL tools/Screenshot.cpp)
add_dependencies(LedayTapeShot LedayTape_BuildDate)

target_include_directories(LedayTapeShot PRIVATE src ${CMAKE_CURRENT_BINARY_DIR})
target_compile_features(LedayTapeShot PRIVATE cxx_std_20)

target_link_libraries(LedayTapeShot
    PRIVATE
        LedayTape
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_audio_processors
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

enable_testing()
add_test(NAME engine COMMAND LedayTapeTests)
add_test(NAME presets COMMAND LedayTapePresetTests)
