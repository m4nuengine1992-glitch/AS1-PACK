@echo off
setlocal
cd /d "%~dp0.."

call :build x64 64 || goto failed
call :build Win32 32 || goto failed

echo.
echo Fertig. Die Programme liegen in "%CD%\out".
exit /b 0

:failed
echo.
echo ABGEBROCHEN. Der Grund steht in den Zeilen darueber.
exit /b 1

:build
echo.
echo === %2 Bit: Bau ===
cmake -S . -B build-%2 -G "Visual Studio 17 2022" -A %1 || exit /b 1
cmake --build build-%2 --config Release --parallel || exit /b 1
echo === %2 Bit: Pruefung, dauert einige Minuten ===
ctest --test-dir build-%2 -C Release --parallel 4 --progress --output-on-failure || exit /b 1
if not exist out mkdir out
copy /y Lizenzen.txt out\ >nul || exit /b 1
copy /y "build-%2\M4NUDAW_artefacts\Release\AS1 PACK.exe" "out\AS1 PACK %2 Bit.exe" >nul 2>nul && echo === %2 Bit: fertig, "out\AS1 PACK %2 Bit.exe" === && exit /b 0
echo Die alte DAW laeuft noch. Die neue heisst deshalb "AS1 PACK %2 Bit neu.exe".
copy /y "build-%2\M4NUDAW_artefacts\Release\AS1 PACK.exe" "out\AS1 PACK %2 Bit neu.exe" >nul || exit /b 1
exit /b 0
