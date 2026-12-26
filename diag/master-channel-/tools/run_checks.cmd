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
  echo Set JUCE_DIR to the JUCE 9 source directory before running this script.
  exit /b 2
)
if not exist "%JUCE_DIR%\CMakeLists.txt" (
  echo ERROR: JUCE CMakeLists.txt not found at "%JUCE_DIR%".
  exit /b 2
)

cmake -S "%ROOT%" -B "%BUILD_DIR%" -G "Visual Studio 17 2022" -A x64 -DM4NU_JUCE_DIR="%JUCE_DIR%" -DBUILD_TESTING=ON -DM4NU_BUILD_DSP_TESTS=ON
if errorlevel 1 exit /b %errorlevel%

cmake --build "%BUILD_DIR%" --config Release --target master_engine_check master_dsp_check master_dsp_regression_check master_clipper_check master_realtime_alloc_check master_pdc_impulse_check master_image_lr4_check master_release_fixes_check master_meter_hold_check master_eq_response_check
if errorlevel 1 exit /b %errorlevel%

ctest --test-dir "%BUILD_DIR%" -C Release --output-on-failure
exit /b %errorlevel%
