cmake_minimum_required(VERSION 3.25)

# Static MSVC runtime for every target, dependencies included. Must be set before any target exists.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(TAKE VERSION 0.1.0 LANGUAGES C CXX)

if(NOT MSVC)
    message(FATAL_ERROR "TAKE builds with MSVC (Visual Studio 2022) on Windows. Use tools/build.cmd.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(TAKE_BUILD_TESTS "Build take_tests.exe" ON)

include(cmake/Deps.cmake)

# Executables land in the top of the build folder: <build>/Take.exe, <build>/take_tests.exe.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# --------------------------------------------------------------------------------------------------
# take_juce: the JUCE modules, compiled exactly once. Their include folders and definitions are
# passed on to everything that links take_juce.
add_library(take_juce STATIC)
target_link_libraries(take_juce
    PRIVATE
        juce::juce_core
        juce::juce_data_structures
        juce::juce_events
        juce::juce_audio_basics
        juce::juce_audio_formats
        juce::juce_audio_devices
        juce::juce_dsp
        juce::juce_graphics
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags)
target_compile_definitions(take_juce
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_ASIO=0
        JUCE_WASAPI=1
        JUCE_DIRECTSOUND=1
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_STANDALONE_APPLICATION=1)
target_compile_options(take_juce PUBLIC /utf-8 /permissive- /Zc:__cplusplus /bigobj)
target_include_directories(take_juce INTERFACE $<TARGET_PROPERTY:take_juce,INCLUDE_DIRECTORIES>)
target_compile_definitions(take_juce INTERFACE $<TARGET_PROPERTY:take_juce,COMPILE_DEFINITIONS>)

# --------------------------------------------------------------------------------------------------
# Files built into the app.
juce_add_binary_data(take_resources
    HEADER_NAME TakeResources.h
    NAMESPACE TakeRes
    SOURCES resources/demo/low_water.json)

# --------------------------------------------------------------------------------------------------
# take_lib = core + engine + assets + ai. No UI, no audio device in core.
file(GLOB_RECURSE TAKE_LIB_SOURCES CONFIGURE_DEPENDS
    src/core/*.cpp src/core/*.h
    src/engine/*.cpp src/engine/*.h
    src/assets/*.cpp src/assets/*.h
    src/ai/*.cpp src/ai/*.h)
add_library(take_lib STATIC ${TAKE_LIB_SOURCES})
target_include_directories(take_lib PUBLIC src)
target_compile_definitions(take_lib PUBLIC TAKE_VERSION_STRING="${PROJECT_VERSION}")
target_link_libraries(take_lib
    PUBLIC take_juce
    PRIVATE take_resources juce::juce_recommended_warning_flags)

# --------------------------------------------------------------------------------------------------
if(TAKE_BUILD_TESTS)
    file(GLOB_RECURSE TAKE_TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp tests/*.h)
    add_executable(take_tests ${TAKE_TEST_SOURCES})
    target_link_libraries(take_tests PRIVATE take_lib Catch2::Catch2 juce::juce_recommended_warning_flags)
    enable_testing()
    add_test(NAME take_tests COMMAND take_tests)
endif()
