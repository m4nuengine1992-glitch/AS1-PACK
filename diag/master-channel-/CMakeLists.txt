cmake_minimum_required(VERSION 3.22)

project(M4NUMasterChannel VERSION 1.1.0 LANGUAGES C CXX)

# Runtime fest ins Plugin linken: läuft ohne Visual C++ Redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(M4NU_JUCE_DIR "" CACHE PATH "Path to the JUCE source tree")
if(M4NU_JUCE_DIR STREQUAL "")
    if(DEFINED ENV{JUCE_DIR} AND NOT "$ENV{JUCE_DIR}" STREQUAL "")
        set(M4NU_JUCE_DIR "$ENV{JUCE_DIR}")
    else()
        set(M4NU_JUCE_DIR "C:/safe/juce/juce")
    endif()
endif()

if(NOT EXISTS "${M4NU_JUCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "JUCE was not found at ${M4NU_JUCE_DIR}. Set M4NU_JUCE_DIR or JUCE_DIR.")
endif()

add_subdirectory("${M4NU_JUCE_DIR}" "${CMAKE_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)

juce_add_plugin(M4NUMasterChannel
    COMPANY_NAME "M4NN4M"
    PLUGIN_MANUFACTURER_CODE M4nu
    PLUGIN_CODE Mc01
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS VST3 Standalone
    PRODUCT_NAME "M4NN4M Master Channel"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/m4nu-engine-icon.png"
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

juce_generate_juce_header(M4NUMasterChannel)

juce_add_binary_data(M4NUMasterChannelData
    HEADER_NAME BinaryData.h
    NAMESPACE BinaryData
    SOURCES
        Assets/m4nu-engine-watermark.png
        Assets/fonts/Inter-Light.ttf
        Assets/fonts/Inter-Regular.ttf
        Assets/fonts/Inter-Medium.ttf)

target_sources(M4NUMasterChannel
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditorFactory.cpp
        Source/PluginEditor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.h
        Source/EqGraph.h
        Source/EditorLookAndFeel.h
        Source/EqResponse.h
        Source/UiSupport.h)

target_compile_definitions(M4NUMasterChannel
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(M4NUMasterChannel
    PRIVATE
        M4NUMasterChannelData
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

include(CTest)
if(BUILD_TESTING)
    add_executable(master_image_lr4_check tests/image_lr4_check.cpp)
    add_test(NAME master_image_lr4_check COMMAND master_image_lr4_check)
endif()
option(M4NU_BUILD_DSP_TESTS "Build M4NU Master Channel DSP regression probes" ON)
if(BUILD_TESTING AND M4NU_BUILD_DSP_TESTS)
    function(m4nu_add_master_probe target source_file)
        juce_add_console_app(${target} PRODUCT_NAME "${target}")
        juce_generate_juce_header(${target})
        target_sources(${target} PRIVATE
            ${source_file}
            Source/PluginProcessor.cpp
            Source/PluginEditor.cpp
            Source/PluginEditorFactory.cpp
            Source/PluginProcessor.h
            Source/PluginEditor.h
            Source/UiSupport.h
            Source/EqGraph.h
            Source/EqResponse.h
            Source/EditorLookAndFeel.h)
        target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
        target_compile_definitions(${target} PRIVATE
            JucePlugin_Name="M4NN4M Master Channel"
            JucePlugin_VersionString="1.1.0"
            JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
        target_link_libraries(${target} PRIVATE
            M4NUMasterChannelData juce::juce_audio_utils juce::juce_dsp
            juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    endfunction()
    m4nu_add_master_probe(master_engine_check tests/engine_check.cpp)
    m4nu_add_master_probe(master_dsp_check tests/dsp_check.cpp)
    m4nu_add_master_probe(master_clipper_check tests/clipper_check.cpp)
    m4nu_add_master_probe(master_realtime_alloc_check tests/realtime_alloc_check.cpp)
    m4nu_add_master_probe(master_pdc_impulse_check tests/pdc_impulse_check.cpp)
    m4nu_add_master_probe(master_dsp_regression_check tests/dsp_regression_check.cpp)
    m4nu_add_master_probe(master_release_fixes_check tests/release_fixes_check.cpp)
    m4nu_add_master_probe(master_meter_hold_check tests/meter_hold_check.cpp)
    m4nu_add_master_probe(master_eq_response_check tests/eq_response_check.cpp)
    m4nu_add_master_probe(size_check tests/size_check.cpp)
    m4nu_add_master_probe(eq_drag_check tests/eq_drag_check.cpp)
    m4nu_add_master_probe(master_engine_bench tests/engine_bench.cpp)
    add_test(NAME master_engine_check COMMAND master_engine_check)
    add_test(NAME master_dsp_check COMMAND master_dsp_check)
    add_test(NAME master_dsp_regression_check COMMAND master_dsp_regression_check)
    add_test(NAME master_release_fixes_check COMMAND master_release_fixes_check)
    add_test(NAME master_eq_response_check COMMAND master_eq_response_check)
    add_test(NAME master_meter_hold_check COMMAND master_meter_hold_check)
    add_test(NAME master_clipper_check COMMAND master_clipper_check)
    add_test(NAME master_realtime_alloc_check COMMAND master_realtime_alloc_check)
    add_test(NAME master_pdc_impulse_check COMMAND master_pdc_impulse_check)
endif()

