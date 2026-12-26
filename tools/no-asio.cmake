# Fails when a program contains ASIO. Programs that go to other people must not, as long as there is no
# signed agreement with Steinberg.   cmake -DEXE="AS1 PACK.exe" -P tools/no-asio.cmake
if(NOT EXISTS "${EXE}")
    message(FATAL_ERROR "Nicht gefunden: ${EXE}")
endif()
file(STRINGS "${EXE}" found REGEX "[Ss][Oo][Ff][Tt][Ww][Aa][Rr][Ee]\\\\[Aa][Ss][Ii][Oo]|ASIOAudioIODevice")
if(found)
    message(FATAL_ERROR "ASIO ist enthalten, nicht weitergeben: ${EXE}")
endif()
message(STATUS "Ohne ASIO: ${EXE}")
