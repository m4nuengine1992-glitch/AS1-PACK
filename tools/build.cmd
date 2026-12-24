@echo off
setlocal
cd /d "%~dp0.."

call :build x64 64 || exit /b 1
call :build Win32 32 || exit /b 1

echo.
echo Fertig. Die Programme liegen in "%CD%\out".
exit /b 0

:build
echo === %2 Bit ===
cmake -S . -B build-%2 -G "Visual Studio 17 2022" -A %1 || exit /b 1
cmake --build build-%2 --config Release --parallel || exit /b 1
ctest --test-dir build-%2 -C Release --output-on-failure || exit /b 1
if not exist out mkdir out
copy /y Lizenzen.txt out\ >nul || exit /b 1
copy /y "build-%2\M4NUDAW_artefacts\Release\M4NU DAW.exe" "out\M4NU DAW %2 Bit.exe" >nul 2>nul && exit /b 0
echo Die alte DAW laeuft noch. Die neue heisst deshalb "M4NU DAW %2 Bit neu.exe".
copy /y "build-%2\M4NUDAW_artefacts\Release\M4NU DAW.exe" "out\M4NU DAW %2 Bit neu.exe" >nul || exit /b 1
exit /b 0
