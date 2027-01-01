cmake_minimum_required(VERSION 3.22)

project(M4NUDAW VERSION 0.76.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# One self-contained .exe: no separate Visual C++ runtime needed on the target PC.
if(MSVC)
    # A crash inside a plugin arrives as an exception, see PluginGuard.
    string(REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/EHa>)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8)
endif()

option(M4NU_BUILD_APP "Build the DAW application" ON)
# Off, because handing out a program with ASIO needs a signed agreement with Steinberg. ON is for a build
# that stays on the own PC. A build folder keeps its value, so always name it with -D there.
option(M4NU_ENABLE_ASIO "Use the ASIO headers bundled with JUCE (Windows only, not for distribution)" OFF)

# JUCE: a local checkout wins, otherwise the pinned release is downloaded.
set(M4NU_JUCE_DIR "" CACHE PATH "Path to a JUCE source tree")
if(M4NU_JUCE_DIR STREQUAL "" AND DEFINED ENV{JUCE_DIR})
    set(M4NU_JUCE_DIR "$ENV{JUCE_DIR}")
endif()
if(M4NU_JUCE_DIR STREQUAL "" AND EXISTS "C:/safe/Juce/JUCE/CMakeLists.txt")
    set(M4NU_JUCE_DIR "C:/safe/Juce/JUCE")
endif()

if(NOT M4NU_JUCE_DIR STREQUAL "")
    message(STATUS "Using JUCE from ${M4NU_JUCE_DIR}")
    add_subdirectory("${M4NU_JUCE_DIR}" "${CMAKE_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(juce
        URL https://codeload.github.com/juce-framework/JUCE/tar.gz/ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a # 9.0.7
        URL_HASH SHA256=3c9aff1431b167a504db8d1723a535eb6a8179058505eaa619f6043a715a3235)
    FetchContent_MakeAvailable(juce)
endif()

# JUCE's recommended flags bring their own /EHsc along, which would win over the /EHa above.
if(MSVC)
    get_target_property(M4NU_JUCE_FLAGS juce_recommended_config_flags INTERFACE_COMPILE_OPTIONS)
    string(REPLACE "/EHsc" "/EHa" M4NU_JUCE_FLAGS "${M4NU_JUCE_FLAGS}")
    set_property(TARGET juce_recommended_config_flags PROPERTY INTERFACE_COMPILE_OPTIONS "${M4NU_JUCE_FLAGS}")
endif()

set(M4NU_ENGINE_SOURCES
    Source/Session.cpp
    Source/Session.h
    Source/ProjectPackage.cpp
    Source/SessionFiles.cpp
    Source/engine/Controllers.cpp
    Source/engine/Controllers.h
    Source/ControlSurface.cpp
    Source/ControlSurface.h
    Source/engine/Exporter.cpp
    Source/engine/Loudness.cpp
    Source/engine/Loudness.h
    Source/engine/TruePeak.h
    Source/engine/Mp3Writer.h
    Source/engine/Mp3Writer.cpp
    Source/engine/Exporter.h
    Source/engine/Mixer.cpp
    Source/engine/Mixer.h
    Source/engine/Notes.h
    Source/engine/NoteTools.cpp
    Source/engine/NoteTools.h
    Source/engine/PlaybackEngine.cpp
    Source/engine/PlaybackEngine.h
    Source/engine/PluginHost.cpp
    Source/engine/PluginHost.h
    Source/engine/InputHistory.cpp
    Source/engine/InputHistory.h
    Source/engine/InputFilter.cpp
    Source/engine/InputFilter.h
    Source/engine/InputTest.cpp
    Source/engine/InputTest.h
    Source/engine/VocalParts.cpp
    Source/engine/VocalParts.h
    Source/engine/Recording.cpp
    Source/engine/Recording.h
    Source/engine/Resampler.cpp
    Source/engine/Resampler.h
    Source/engine/Song.cpp
    Source/engine/InstrumentRack.cpp
    Source/engine/InstrumentRack.h
    Source/engine/AudioAnalysis.cpp
    Source/engine/BeatMap.cpp
    Source/engine/BeatMap.h
    Source/engine/FactoryDrums.cpp
    Source/engine/FactoryDrums.h
    Source/engine/FactoryMidi.cpp
    Source/engine/FactoryMidi.h
    Source/engine/LoopInfo.cpp
    Source/engine/LoopInfo.h
    Source/engine/FlowGrid.cpp
    Source/engine/FlowGrid.h
    Source/engine/AudioRepair.cpp
    Source/engine/AudioRepair.h
    Source/engine/EditRenderer.cpp
    Source/engine/EditRenderer.h
    Source/engine/SongClips.cpp
    Source/engine/SongAudioEdit.cpp
    Source/engine/SongParts.cpp
    Source/engine/SongChanges.cpp
    Source/engine/KeptSong.cpp
    Source/engine/KeptSong.h
    Source/engine/ParallelLoop.h
    Source/engine/SongMixes.cpp
    Source/engine/SongVariants.cpp
    Source/engine/SongTracks.cpp
    Source/engine/Song.h
    Source/engine/SongStream.cpp
    Source/engine/SongStream.h
    Source/engine/Sounds.cpp
    Source/engine/SoundLibrary.cpp
    Source/engine/SoundLibrary.h
    Source/engine/OneShots.cpp
    Source/engine/OneShots.h
    Source/engine/RecordedInstruments.cpp
    Source/engine/RecordedInstruments.h
    Source/engine/StudioLibrary.cpp
    Source/engine/StudioLibrary.h
    Source/engine/Sounds.h
    Source/engine/Stretcher.cpp
    Source/engine/Stretcher.h
    Source/engine/VocalWords.cpp
    Source/engine/VocalWords.h)

# The one-shots, as they are
file(GLOB M4NU_ONE_SHOTS CONFIGURE_DEPENDS assets/one-shots/*.wav)
juce_add_binary_data(M4NUOneShots HEADER_NAME OneShotData.h NAMESPACE OneShotData SOURCES ${M4NU_ONE_SHOTS})

# The recorded instruments, lossless
file(GLOB M4NU_INSTRUMENTS CONFIGURE_DEPENDS assets/instruments/*.flac)
juce_add_binary_data(M4NUInstruments HEADER_NAME InstrumentData.h NAMESPACE InstrumentData SOURCES ${M4NU_INSTRUMENTS})

if(M4NU_BUILD_APP)
    # V0K4LZ and Master Channel
    juce_add_binary_data(M4NUVok4lzData HEADER_NAME Vok4lzData.h NAMESPACE Vok4lzData SOURCES
        plugins/vok4lz/Assets/finsta-audioworks-logo.png
        plugins/vok4lz/Assets/m4nu-engine-logo-steel.png
        plugins/vok4lz/Assets/fonts/SairaSemiCondensed-Medium.ttf
        plugins/vok4lz/Assets/fonts/SairaSemiCondensed-SemiBold.ttf
        plugins/vok4lz/Assets/fonts/SairaSemiCondensed-Bold.ttf)
    juce_add_binary_data(M4NUMasterData HEADER_NAME MasterData.h NAMESPACE MasterData SOURCES
        plugins/master/Assets/finsta-audioworks-logo.png
        plugins/master/Assets/m4nu-engine-watermark.png
        plugins/master/Assets/fonts/Inter-Light.ttf
        plugins/master/Assets/fonts/Inter-Regular.ttf
        plugins/master/Assets/fonts/Inter-Medium.ttf)

    juce_add_binary_data(M4NUBummbleData HEADER_NAME BummbleData.h NAMESPACE BummbleData SOURCES
        plugins/bummble/Assets/m4nn4m-logo.png)
    juce_add_binary_data(M4NUIrigData HEADER_NAME IrigData.h NAMESPACE IrigData SOURCES
        plugins/irighd2shine/Assets/finsta-audioworks-logo.png)
    # Their source is the same as in the plugin projects, so our warnings do not apply to it.
    set_source_files_properties(plugins/Vok4lz.cpp plugins/MasterChannel.cpp plugins/Bummble.cpp plugins/IrigHd2Shine.cpp PROPERTIES COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>")

    # Free effects by Airwindows. Built apart, so our warnings do not apply to them.
    file(GLOB M4NU_AIRWINDOWS_SOURCES CONFIGURE_DEPENDS plugins/airwindows/*.cpp plugins/airwindows/effects/*.cpp)
    add_library(M4NUAirwindows STATIC ${M4NU_AIRWINDOWS_SOURCES})
    target_compile_options(M4NUAirwindows PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>)
    target_compile_definitions(M4NUAirwindows PRIVATE _USE_MATH_DEFINES)

    set(M4NU_PLUGIN_SOURCES
        plugins/Airwindows.cpp
        plugins/Demon.cpp
        plugins/Compressor.cpp
        plugins/BuiltInBase.h
        plugins/BuiltInPlugins.h
        plugins/Equaliser.cpp
        plugins/As1Eq.cpp
        plugins/as1eq/Source/EqAdvice.cpp
        plugins/as1eq/Source/EqAdvice.h
        plugins/Limiter.cpp
        plugins/IrigHd2Shine.cpp
        plugins/MasterChannel.cpp
        plugins/Vok4lz.cpp
        plugins/Bummble.cpp
        plugins/Abyss.cpp
        plugins/DrumpadPlugin.cpp
        plugins/Mda.cpp
        plugins/AmpFace.cpp
        plugins/GalaxyFace.cpp
        plugins/MeasuredDisplay.cpp
        plugins/MeasuredDisplay.h
        plugins/PluginFace.cpp
        plugins/CompressorFace.cpp
        plugins/SamplerFace.cpp
        plugins/PluginFace.h
        plugins/PluginMeasurement.cpp
        plugins/PluginMeasurement.h
        plugins/SpaceEffects.cpp)

    juce_add_binary_data(M4NUTexts HEADER_NAME TextData.h NAMESPACE TextData SOURCES README.md Lizenzen.txt)
    juce_add_binary_data(M4NUObsidianData HEADER_NAME ObsidianData.h NAMESPACE ObsidianData SOURCES
        design/obsidian-studio/fonts/InterVariable.ttf)

    juce_add_gui_app(M4NUDAW
        COMPANY_NAME "FINSTA AUDIOWORKS"
        BUNDLE_ID "com.M4NU.M4NUDAW"
        COMPANY_COPYRIGHT "(c) 2026 Manuel Steinke (FINSTA AUDIOWORKS)"
        PRODUCT_NAME "AS1 PAC"
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png"
        NEEDS_WEB_BROWSER FALSE
        NEEDS_CURL FALSE)

    target_sources(M4NUDAW PRIVATE
        ${M4NU_ENGINE_SOURCES}
        ${M4NU_PLUGIN_SOURCES}
        Source/BackupKeeper.cpp
        Source/BackupKeeper.h
        Source/Main.cpp
        Source/CrashNote.cpp
        Source/CrashNote.h
        Source/Manual.cpp
        Source/Manual.h
        Source/PluginCheck.cpp
        Source/PluginCheck.h
        Source/PluginLibrary.cpp
        Source/PluginLibrary.h
        Source/UpdateCheck.cpp
        Source/UpdateCheck.h
        Source/engine/DeviceIO.cpp
        Source/engine/DeviceIO.h
        Source/engine/DeviceKeeper.cpp
        Source/engine/DeviceKeeper.h
        Source/engine/LatencyTuner.cpp
        Source/engine/LatencyTuner.h
        Source/engine/InputCheck.h
        Source/ui/Automation.cpp
        Source/ui/Browser.cpp
        Source/ui/Browser.h
        Source/ui/Automation.h
        Source/ui/MainComponent.cpp
        Source/ui/InspectorPanel.cpp
        Source/ui/InspectorPanel.h
        Source/ui/Docking.cpp
        Source/ui/Docking.h
        Source/ui/ProjectMenus.cpp
        Source/ui/Elements.cpp
        Source/ui/SteadyWindow.cpp
        Source/ui/SteadyWindow.h
        Source/ui/WindowLook.cpp
        Source/ui/MainComponent.h
        Source/ui/ArrangeView.cpp
        Source/ui/ClipGain.cpp
        Source/ui/ClipTiming.cpp
        Source/ui/SongStrip.cpp
        Source/ui/ArrangeView.h
        Source/ui/TrackHeader.cpp
        Source/ui/TrackHeader.h
        Source/ui/ClipToolbar.cpp
        Source/ui/ClipToolbar.h
        Source/ui/ControlPanel.cpp
        Source/ui/ControlPanel.h
        Source/ui/InstrumentPanel.cpp
        Source/ui/InstrumentPanel.h
        Source/ui/InstrumentRackPanel.cpp
        Source/ui/InstrumentRackPanel.h
        Source/ui/PatternEditor.cpp
        Source/ui/MixerView.cpp
        Source/ui/MixerView.h
        Source/ui/AudioEditor.cpp
    Source/ui/TempoLane.cpp
    Source/ui/FlowPanel.cpp
    Source/ui/FlowPanel.h
    Source/ui/ExportPanel.cpp
    Source/ui/LyricsPanel.cpp
    Source/ui/LyricsPanel.h
    Source/ui/PocketPanel.cpp
    Source/ui/RecordPanel.cpp
    Source/ui/RecordPanel.h
    Source/ui/VocalMenus.h
    Source/ui/PocketPanel.h
    Source/ui/ExportPanel.h
    Source/ui/Shortcuts.cpp
    Source/ui/Shortcuts.h
        Source/ui/AudioEditor.h
        Source/ui/MixStage.cpp
    Source/ui/HistoryPanel.cpp
    Source/ui/ReferencePanel.cpp
        Source/ui/MixStage.h
        Source/ui/Stage.cpp
        Source/ui/Stage.h
        Source/ui/PatternEditor.h
        Source/ui/PluginEditors.h
        Source/ui/PluginRack.cpp
        Source/ui/PluginRack.h)
    target_include_directories(M4NUDAW PRIVATE Source plugins plugins/shims plugins/signalsmith)

    target_compile_definitions(M4NUDAW PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_PLUGINHOST_VST3=1
        $<$<AND:$<PLATFORM_ID:Windows>,$<BOOL:${M4NU_ENABLE_ASIO}>>:JUCE_ASIO=1>
        JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:M4NUDAW,JUCE_PRODUCT_NAME>"
        JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:M4NUDAW,JUCE_VERSION>")

    target_link_libraries(M4NUDAW PRIVATE
        M4NUOneShots
        M4NUInstruments
        M4NUAirwindows
        M4NUVok4lzData
        M4NUMasterData
        M4NUBummbleData
        M4NUIrigData
        M4NUTexts
        M4NUObsidianData
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
endif()

include(CTest)
if(BUILD_TESTING)
    juce_add_console_app(daw_engine_check PRODUCT_NAME "daw_engine_check")
    target_sources(daw_engine_check PRIVATE ${M4NU_ENGINE_SOURCES} Source/engine/DeviceIO.cpp Source/engine/DeviceIO.h Source/engine/DeviceKeeper.cpp Source/engine/DeviceKeeper.h Source/engine/LatencyTuner.cpp Source/engine/LatencyTuner.h Source/BackupKeeper.cpp Source/BackupKeeper.h tests/engine_check.cpp)
    target_include_directories(daw_engine_check PRIVATE Source plugins plugins/signalsmith)
    target_compile_definitions(daw_engine_check PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
    target_link_libraries(daw_engine_check PRIVATE
        M4NUOneShots
        M4NUInstruments
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_processors_headless
        juce::juce_dsp
        juce::juce_events
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    # In parts that run side by side with ctest --parallel
    foreach(part 1 2 3 4)
        add_test(NAME DAW.Engine.${part} COMMAND daw_engine_check ${part}/4)
        set_tests_properties(DAW.Engine.${part} PROPERTIES TIMEOUT 1200)
    endforeach()

    juce_add_console_app(daw_update_check PRODUCT_NAME "daw_update_check")
    target_sources(daw_update_check PRIVATE Source/UpdateCheck.cpp Source/UpdateCheck.h tests/update_check.cpp)
    target_include_directories(daw_update_check PRIVATE Source)
    target_compile_definitions(daw_update_check PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
    target_link_libraries(daw_update_check PRIVATE
        juce::juce_events
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    add_test(NAME DAW.Update COMMAND daw_update_check)
    set_tests_properties(DAW.Update PROPERTIES TIMEOUT 120)

    if(M4NU_BUILD_APP)
        juce_add_console_app(daw_plugin_check PRODUCT_NAME "daw_plugin_check")
        target_sources(daw_plugin_check PRIVATE ${M4NU_PLUGIN_SOURCES} Source/ui/Shortcuts.cpp Source/ui/Shortcuts.h tests/plugin_check.cpp)
        target_include_directories(daw_plugin_check PRIVATE Source plugins plugins/shims plugins/signalsmith)
        target_compile_definitions(daw_plugin_check PRIVATE
            JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1 JUCE_MODAL_LOOPS_PERMITTED=1)
        target_link_libraries(daw_plugin_check PRIVATE
            M4NUOneShots
            M4NUAirwindows
            M4NUVok4lzData
            M4NUMasterData
            M4NUBummbleData
            M4NUIrigData
            juce::juce_audio_utils
            juce::juce_dsp
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
        # Not a test: says how long things take in a huge project.
        juce_add_console_app(daw_load_check PRODUCT_NAME "daw_load_check")
        set_target_properties(daw_load_check PROPERTIES EXCLUDE_FROM_ALL TRUE)
        target_sources(daw_load_check PRIVATE ${M4NU_ENGINE_SOURCES} ${M4NU_PLUGIN_SOURCES} tests/load_check.cpp)
        target_include_directories(daw_load_check PRIVATE Source plugins plugins/shims plugins/signalsmith)
        target_compile_definitions(daw_load_check PRIVATE
            JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
        target_link_libraries(daw_load_check PRIVATE
            M4NUOneShots
            M4NUInstruments
            M4NUAirwindows
            M4NUVok4lzData
            M4NUMasterData
            M4NUBummbleData
            M4NUIrigData
            juce::juce_audio_utils
            juce::juce_dsp
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
        # Not a test: writes every built-in sound as a wave file.
        juce_add_console_app(daw_sound_render PRODUCT_NAME "daw_sound_render")
        set_target_properties(daw_sound_render PROPERTIES EXCLUDE_FROM_ALL TRUE)
        target_sources(daw_sound_render PRIVATE ${M4NU_ENGINE_SOURCES} ${M4NU_PLUGIN_SOURCES} tests/sound_render.cpp)
        target_include_directories(daw_sound_render PRIVATE Source plugins plugins/shims plugins/signalsmith)
        target_compile_definitions(daw_sound_render PRIVATE
            JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
        target_link_libraries(daw_sound_render PRIVATE
            M4NUOneShots
            M4NUInstruments
            M4NUAirwindows
            M4NUVok4lzData
            M4NUMasterData
            M4NUBummbleData
            M4NUIrigData
            juce::juce_audio_utils
            juce::juce_dsp
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
        # Not a test: films how plugin windows open and close.
        if(WIN32)
            juce_add_console_app(daw_window_check PRODUCT_NAME "daw_window_check")
            set_target_properties(daw_window_check PROPERTIES EXCLUDE_FROM_ALL TRUE)
            target_sources(daw_window_check PRIVATE ${M4NU_PLUGIN_SOURCES} Source/ui/SteadyWindow.cpp Source/ui/SteadyWindow.h tests/window_check.cpp)
            target_include_directories(daw_window_check PRIVATE Source plugins plugins/shims plugins/signalsmith)
            target_compile_definitions(daw_window_check PRIVATE
                JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1 JUCE_MODAL_LOOPS_PERMITTED=1)
            target_link_libraries(daw_window_check PRIVATE
                M4NUOneShots
                M4NUAirwindows
                M4NUVok4lzData
                M4NUMasterData
                M4NUBummbleData
                M4NUIrigData
                juce::juce_audio_utils
                juce::juce_dsp
                juce::juce_recommended_config_flags
                juce::juce_recommended_warning_flags)
        endif()
        add_test(NAME DAW.Plugins COMMAND daw_plugin_check)
        set_tests_properties(DAW.Plugins PROPERTIES TIMEOUT 1200)
        if(NOT M4NU_ENABLE_ASIO)
            add_test(NAME DAW.NoAsio COMMAND ${CMAKE_COMMAND} "-DEXE=$<TARGET_FILE:M4NUDAW>" -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/no-asio.cmake")
        endif()
    endif()

    # Tool to convert verified CC0 WAV multi-samples into embedded 16-bit FLAC packs.
    juce_add_console_app(daw_flac_builder PRODUCT_NAME "daw_flac_builder")
    set_target_properties(daw_flac_builder PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_sources(daw_flac_builder PRIVATE
        tools/flac_pack_builder.cpp
        Source/engine/Resampler.cpp
        Source/engine/Resampler.h)
    target_include_directories(daw_flac_builder PRIVATE Source)
    target_compile_definitions(daw_flac_builder PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
    target_link_libraries(daw_flac_builder PRIVATE
        juce::juce_audio_formats
        juce::juce_core
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
endif()
