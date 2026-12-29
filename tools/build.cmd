@echo off
rem   tools\build.cmd        die Fassung fuer alle, ohne ASIO, nach out
rem   tools\build.cmd asio   nur fuer den eigenen PC, mit ASIO, nach out\asio
setlocal
cd /d "%~dp0.."
set "ASIO=OFF"
set "ENDE=-frei"
set "ZIEL=out"
if /i "%~1"=="asio" (
    set "ASIO=ON"
    set "ENDE="
    set "ZIEL=out\asio"
)

call :build x64 64 || goto failed
call :build Win32 32 || goto failed

echo.
echo Fertig. Die Programme liegen in "%CD%\%ZIEL%".
if "%ASIO%"=="ON" echo Sie enthalten ASIO und sind nur fuer diesen PC. Zum Weitergeben: tools\build.cmd
exit /b 0

:failed
echo.
echo ABGEBROCHEN. Der Grund steht in den Zeilen darueber.
exit /b 1

:build
set "BAU=build-%2%ENDE%"
echo.
echo === %2 Bit: Bau ===
cmake -S . -B %BAU% -G "Visual Studio 18 2026" -A %1 -DM4NU_ENABLE_ASIO=%ASIO% || exit /b 1
cmake --build %BAU% --config Release --parallel || exit /b 1
echo === %2 Bit: Pruefung, dauert einige Minuten ===
ctest --test-dir %BAU% -C Release --parallel 4 --progress --output-on-failure || exit /b 1
if not exist %ZIEL% mkdir %ZIEL%
copy /y Lizenzen.txt %ZIEL%\ >nul || exit /b 1
copy /y "%BAU%\M4NUDAW_artefacts\Release\AS1 PAC.exe" "%ZIEL%\AS1 PAC %2 Bit.exe" >nul 2>nul && echo === %2 Bit: fertig, "%ZIEL%\AS1 PAC %2 Bit.exe" === && exit /b 0
echo Die alte DAW laeuft noch. Die neue heisst deshalb "AS1 PAC %2 Bit neu.exe".
copy /y "%BAU%\M4NUDAW_artefacts\Release\AS1 PAC.exe" "%ZIEL%\AS1 PAC %2 Bit neu.exe" >nul || exit /b 1
exit /b 0
