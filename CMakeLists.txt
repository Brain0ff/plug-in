cmake_minimum_required(VERSION 3.22)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(Mazok VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(JUCE_DIR_LOCAL)
    add_subdirectory(${JUCE_DIR_LOCAL} juce)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

if(MSVC)
    add_compile_options(/utf-8)
endif()

juce_add_plugin(Mazok
    PRODUCT_NAME "Mazok" COMPANY_NAME "Brain0ff"
    PLUGIN_MANUFACTURER_CODE Brn0 PLUGIN_CODE Mzk1
    FORMATS VST3 VST3_CATEGORIES Fx
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE)

add_library(mazok_common INTERFACE)
target_compile_definitions(mazok_common INTERFACE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(mazok_common INTERFACE
    juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)

target_sources(Mazok PRIVATE src/Engine.cpp src/Processor.cpp src/Editor.cpp)
target_link_libraries(Mazok PRIVATE mazok_common juce::juce_recommended_warning_flags)

juce_add_console_app(MazokTests)
target_sources(MazokTests PRIVATE tests/Tests.cpp src/Engine.cpp src/Processor.cpp src/Editor.cpp)
target_include_directories(MazokTests PRIVATE src)
target_compile_definitions(MazokTests PRIVATE JucePlugin_Name="Mazok" JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(MazokTests PRIVATE mazok_common)

add_subdirectory(kuznya)
