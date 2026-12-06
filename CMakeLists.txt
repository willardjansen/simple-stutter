cmake_minimum_required(VERSION 3.22)

# Both of these have to be set before project(), or the first compiler check bakes in
# the host architecture and the universal build silently becomes single-architecture.
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Build a universal binary")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

project(SimpleStutter VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

#==============================================================================
# JUCE, pinned. A local checkout in JUCE/ is used when present (it is gitignored);
# otherwise the tag is fetched. No JUCE patch is needed.
set(STUTTER_JUCE_TAG "9.0.1" CACHE STRING "JUCE version to fetch when none is present")

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    message(STATUS "Using the JUCE checkout in ${CMAKE_CURRENT_SOURCE_DIR}/JUCE")
    add_subdirectory(JUCE)
else()
    message(STATUS "No local JUCE; fetching ${STUTTER_JUCE_TAG}")
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ${STUTTER_JUCE_TAG}
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

#==============================================================================
# CLAP, through the unofficial clap-juce-extensions: JUCE 9 has no CLAP wrapper.
#
# The VST3 works in Bitwig; the CLAP is Bitwig's (and Reaper's, Studio One's) native
# format, shipped alongside so every plugin comes in both.
# Pinned to a commit; the library has no release tags.
set(STUTTER_CLAP_JUCE_COMMIT "7adee3a1bd4684d4caa5601100e364abccff4b4d" CACHE STRING
    "clap-juce-extensions commit to fetch")

include(FetchContent)
FetchContent_Declare(clap-juce-extensions
    GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
    GIT_TAG        ${STUTTER_CLAP_JUCE_COMMIT}
    GIT_SUBMODULES_RECURSE TRUE
    SOURCE_SUBDIR  do-not-add)
FetchContent_MakeAvailable(clap-juce-extensions)

# Patched: the wrapper resizes a fixed-size editor to whatever the host makes the window
# and reports that back as the plugin's size. Moving the window between monitors with
# different scaling in Bitwig on Windows turned that into a loop that shrank the editor
# to 2 px or grew it to 18000 px. The patch keeps a fixed-size editor at its own size.
# Idempotent: a reverse-check that succeeds means the patch is already in.
find_package(Git REQUIRED)
set(STUTTER_CLAP_JUCE_PATCH "${CMAKE_CURRENT_SOURCE_DIR}/patches/clap-juce-fixed-size-editor.patch")
execute_process(
    COMMAND "${GIT_EXECUTABLE}" apply --check --reverse --ignore-whitespace "${STUTTER_CLAP_JUCE_PATCH}"
    WORKING_DIRECTORY "${clap-juce-extensions_SOURCE_DIR}"
    RESULT_VARIABLE clap_juce_patch_present
    OUTPUT_QUIET ERROR_QUIET)
if(NOT clap_juce_patch_present EQUAL 0)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace "${STUTTER_CLAP_JUCE_PATCH}"
        WORKING_DIRECTORY "${clap-juce-extensions_SOURCE_DIR}"
        RESULT_VARIABLE clap_juce_patch_result
        ERROR_VARIABLE clap_juce_patch_error)
    if(NOT clap_juce_patch_result EQUAL 0)
        message(FATAL_ERROR "Could not apply ${STUTTER_CLAP_JUCE_PATCH}. "
            "Is clap-juce-extensions at ${STUTTER_CLAP_JUCE_COMMIT}?\n${clap_juce_patch_error}")
    endif()
    message(STATUS "Applied clap-juce-extensions fixed-size editor patch")
endif()
add_subdirectory("${clap-juce-extensions_SOURCE_DIR}" "${clap-juce-extensions_BINARY_DIR}" EXCLUDE_FROM_ALL)

#==============================================================================
juce_add_plugin(SimpleStutter
    COMPANY_NAME            "Willard Jansen"
    BUNDLE_ID               "com.willardjansen.simplestutter"
    PLUGIN_MANUFACTURER_CODE Wljn
    PLUGIN_CODE              Sstu
    FORMATS                  VST3 Standalone
    IS_SYNTH                 FALSE
    IS_MIDI_EFFECT           FALSE
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        FALSE
    VST3_CATEGORIES          "Fx"
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD  FALSE
    PRODUCT_NAME             "Simple Stutter")

# Builds SimpleStutter_CLAP next to the VST3. The ID is stored in users' projects: never
# change it.
clap_juce_extensions_plugin(TARGET SimpleStutter
    CLAP_ID "com.willardjansen.simplestutter"
    CLAP_FEATURES audio-effect glitch)

set(STUTTER_SOURCES
    Source/BrakeEngine.cpp
    Source/WobbleEngine.cpp
    Source/StutterEngine.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_sources(SimpleStutter PRIVATE ${STUTTER_SOURCES})

target_compile_definitions(SimpleStutter PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(SimpleStutter
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

#==============================================================================
# Headless test harness.
juce_add_console_app(StutterTest PRODUCT_NAME "StutterTest")

target_sources(StutterTest PRIVATE
    Tests/StutterTest.cpp
    ${STUTTER_SOURCES})

target_compile_definitions(StutterTest PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JucePlugin_Name="Simple Stutter")

target_link_libraries(StutterTest
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
