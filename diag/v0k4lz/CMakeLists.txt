cmake_minimum_required(VERSION 3.22)

project(M4NUVOK4LZ VERSION 1.1.0 LANGUAGES C CXX)

# Runtime fest ins Plugin linken: läuft ohne Visual C++ Redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(M4NU_JUCE_DIR "" CACHE PATH "Path to the JUCE source tree")
if(M4NU_JUCE_DIR STREQUAL "")
    if(DEFINED ENV{JUCE_DIR} AND NOT "$ENV{JUCE_DIR}" STREQUAL "")
        set(M4NU_JUCE_DIR "$ENV{JUCE_DIR}")
    else()
        set(M4NU_JUCE_DIR "C:/safe/Juce/JUCE")
    endif()
endif()

if(NOT EXISTS "${M4NU_JUCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "JUCE was not found at ${M4NU_JUCE_DIR}. Set M4NU_JUCE_DIR or JUCE_DIR.")
endif()

add_subdirectory("${M4NU_JUCE_DIR}" "${CMAKE_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)

juce_add_plugin(M4NUVOK4LZ
    COMPANY_NAME "M4NN4M"
    PLUGIN_MANUFACTURER_CODE M4nu
    PLUGIN_CODE VkLz
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS VST3 Standalone
    PRODUCT_NAME "M4NN4M VOK4LZ"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/m4nu-engine-icon.png"
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

juce_generate_juce_header(M4NUVOK4LZ)

juce_add_binary_data(M4NUVOK4LZData
    HEADER_NAME BinaryData.h
    NAMESPACE BinaryData
    SOURCES
        Assets/m4nu-engine-logo-steel.png
        Assets/fonts/SairaSemiCondensed-Medium.ttf
        Assets/fonts/SairaSemiCondensed-SemiBold.ttf
        Assets/fonts/SairaSemiCondensed-Bold.ttf)

target_sources(M4NUVOK4LZ
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/PluginEditorFactory.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.h
        Source/EqGraph.h
        Source/ui/SteelLook.h
        Source/ui/SteelControls.h
        Source/ui/SteelScreens.h
        Source/EqResponse.h
        Source/UiSupport.h
        Source/dsp/Gate.h
        Source/dsp/DeEsser.h
        Source/dsp/Space.h)

target_compile_definitions(M4NUVOK4LZ
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(M4NUVOK4LZ
    PRIVATE
        M4NUVOK4LZData
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_opengl
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)


include(CTest)
if(BUILD_TESTING)
    function(add_m4nu_regression target source_file)
        juce_add_console_app(${target} PRODUCT_NAME "${target}")
        juce_generate_juce_header(${target})
        target_sources(${target} PRIVATE
            ${source_file}
            Source/PluginProcessor.cpp
            Source/PluginEditor.cpp
            Source/PluginEditorFactory.cpp)
        target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
        target_compile_definitions(${target} PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="M4NN4M VOK4LZ")
        target_link_libraries(${target} PRIVATE M4NUVOK4LZData juce::juce_audio_utils juce::juce_dsp juce::juce_opengl
            juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
        # Tests keep whole processors on the stack, which overflows the 1 MB Windows default.
        if(MSVC)
            target_link_options(${target} PRIVATE /STACK:16777216)
        endif()
    endfunction()
    add_m4nu_regression(vok4lz_engine_check tests/engine_check.cpp)
    add_m4nu_regression(vok4lz_chain_probe tests/chain_probe.cpp)
    add_m4nu_regression(vok4lz_dsp_probe tests/dsp_probe.cpp)
    add_m4nu_regression(vok4lz_clipper_check tests/clipper_check.cpp)
    add_m4nu_regression(vok4lz_realtime_alloc_check tests/realtime_alloc_check.cpp)
    add_m4nu_regression(vok4lz_output_preset_check tests/output_preset_check.cpp)
    add_m4nu_regression(vok4lz_eq_drag_check tests/eq_drag_check.cpp)
    add_m4nu_regression(vok4lz_purity_check tests/purity_check.cpp)
    add_test(NAME V0K4LZ.Purity COMMAND vok4lz_purity_check)
    add_test(NAME V0K4LZ.EqDrag COMMAND vok4lz_eq_drag_check)
    add_test(NAME V0K4LZ.OutputPreset COMMAND vok4lz_output_preset_check)
    add_test(NAME V0K4LZ.Engine COMMAND vok4lz_engine_check)
    add_test(NAME V0K4LZ.Chain COMMAND vok4lz_chain_probe)
    add_test(NAME V0K4LZ.DSP COMMAND vok4lz_dsp_probe)
    add_test(NAME V0K4LZ.Clipper COMMAND vok4lz_clipper_check)
    add_test(NAME V0K4LZ.RealtimeAllocations COMMAND vok4lz_realtime_alloc_check)
    set_tests_properties(V0K4LZ.Engine V0K4LZ.Chain V0K4LZ.DSP V0K4LZ.Clipper V0K4LZ.RealtimeAllocations V0K4LZ.OutputPreset V0K4LZ.EqDrag V0K4LZ.Purity PROPERTIES TIMEOUT 180)
endif()
