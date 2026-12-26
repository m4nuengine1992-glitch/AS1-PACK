@echo off
setlocal
if "%M4NU_JUCE_DIR%"=="" if exist "C:\safe\Juce\JUCE\CMakeLists.txt" set "M4NU_JUCE_DIR=C:\safe\Juce\JUCE"
if "%M4NU_JUCE_DIR%"=="" set "M4NU_JUCE_DIR=C:\safe\M4NU-DAW\build-64\_deps\juce-src"
cmake -S "%~dp0.." -B "%~dp0..\build" -G "Visual Studio 17 2022" -A x64 -DM4NU_JUCE_DIR="%M4NU_JUCE_DIR%"
if errorlevel 1 exit /b 1
cmake --build "%~dp0..\build" --config Release --target M4NUVOK4LZ_VST3 M4NUVOK4LZ_Standalone -- /m /v:m
exit /b %errorlevel%
