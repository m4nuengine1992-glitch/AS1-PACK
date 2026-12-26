@echo off
setlocal
set "ROOT=%~dp0"
set "LOG=%ROOT%build-log.txt"
set "OUT=%ROOT%build\M4NUMasterChannel_artefacts\Release"
set "DONE=%ROOT%Fertig"
if "%M4NU_JUCE_DIR%"=="" set "M4NU_JUCE_DIR=C:\safe\juce\juce"

echo Baue M4NN4M Master Channel. Das dauert ein paar Minuten, das Fenster bleibt offen.
cmake -S "%ROOT%." -B "%ROOT%build" -G "Visual Studio 17 2022" -A x64 -DM4NU_JUCE_DIR="%M4NU_JUCE_DIR%" > "%LOG%" 2>&1
if errorlevel 1 goto failed
cmake --build "%ROOT%build" --config Release --target M4NUMasterChannel_VST3 M4NUMasterChannel_Standalone -- /m /v:m >> "%LOG%" 2>&1
if errorlevel 1 goto failed
if not exist "%OUT%\VST3\M4NN4M Master Channel.vst3\Contents\x86_64-win\M4NN4M Master Channel.vst3" goto failed

xcopy "%OUT%\VST3\M4NN4M Master Channel.vst3" "%DONE%\M4NN4M Master Channel.vst3" /E /I /H /K /R /Y >nul
copy /y "%OUT%\Standalone\M4NN4M Master Channel.exe" "%DONE%" >nul
echo.
echo FERTIG. Der ganze Ordner "M4NN4M Master Channel.vst3" gehoert nach
echo C:\Program Files\Common Files\VST3
start "" "%DONE%"
pause
exit /b 0

:failed
echo.
echo BUILD FEHLGESCHLAGEN. Die Fehlerzeilen:
findstr /i /c:"error" "%LOG%"
echo.
echo Bitte diese Datei schicken: "%LOG%"
pause
exit /b 1
