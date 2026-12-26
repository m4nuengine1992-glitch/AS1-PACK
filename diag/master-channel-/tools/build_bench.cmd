@echo off
setlocal
set "ROOT=%~dp0.."
for %%I in ("%ROOT%") do set "ROOT=%%~fI"
set "BUILD_DIR=%ROOT%\build-master-channel"

if "%JUCE_DIR%"=="" (
  if exist "C:\safe\juce\juce\CMakeLists.txt" set "JUCE_DIR=C:\safe\juce\juce"
)
if "%JUCE_DIR%"=="" (
  echo ERROR: JUCE_DIR is not set.
  echo Set JUCE_DIR to the JUCE source directory.
  exit /b 2
)
if not exist "%JUCE_DIR%\CMakeLists.txt" (
  echo ERROR: JUCE CMakeLists.txt not found at "%JUCE_DIR%".
  exit /b 2
)

cmake -S "%ROOT%" -B "%BUILD_DIR%" -G "Visual Studio 17 2022" -A x64 -DM4NU_JUCE_DIR="%JUCE_DIR%" -DBUILD_TESTING=ON -DM4NU_BUILD_DSP_TESTS=ON
if errorlevel 1 exit /b %errorlevel%

cmake --build "%BUILD_DIR%" --config Release --target master_engine_bench
if errorlevel 1 exit /b %errorlevel%

if exist "%BUILD_DIR%\Release\master_engine_bench.exe" (
  "%BUILD_DIR%\Release\master_engine_bench.exe"
  exit /b %errorlevel%
)
if exist "%BUILD_DIR%\master_engine_bench.exe" (
  "%BUILD_DIR%\master_engine_bench.exe"
  exit /b %errorlevel%
)
echo ERROR: master_engine_bench.exe was not found after a successful build.
exit /b 3
