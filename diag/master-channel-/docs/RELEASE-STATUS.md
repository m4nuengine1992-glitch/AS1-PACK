# Release-Status – M4NU Master Channel

## Inhalt dieses Quellpakets

Dieses Paket enthält den C++/JUCE-Quellcode, Marken-Assets, Build-Anweisungen sowie vorhandene DSP- und EQ-Dokumentation. Temporäre CMake-/Visual-Studio-Buildverzeichnisse, Objektdateien, Test-EXEs, Screenshots und Audio-Probe-Binaries wurden entfernt.

## Build

Windows x64, Visual Studio 2022, CMake und JUCE 9. JUCE-Pfad über `M4NU_JUCE_DIR` oder `JUCE_DIR` konfigurieren. Siehe `README.md`.

## Validierungsgrenzen

Die mitgelieferten Messprotokolle dokumentieren die darin genannten Tests. Sie belegen ausdrücklich keinen vollständigen Host-Kompatibilitätstest. Im vorhandenen Protokoll sind unter anderem THD/THD+N, Intermodulation, CPU mit offenem Editor, Mono-LUFS am Mono-Bus und ein abschließender FL-Studio-Hostlauf als nicht gemessen aufgeführt.

Vor einer öffentlichen Download-Freigabe sind ein sauberer Release-Build aus diesem Quellstand, Installationstest in einem frischen VST3-Host sowie Prüfung von Standalone-Start, Presets, Parameterzustand und Audio-I/O erforderlich.
