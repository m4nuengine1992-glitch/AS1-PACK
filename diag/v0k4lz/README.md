# M4NU V0K4LZ

Eigenständiges JUCE-Projekt für das V0K4LZ VST3-/Standalone-Plugin.

## Struktur
- `Source/` — Plugin-Editor, Processor und DSP-Module
- `tests/` — Regressionen und Diagnose-Probes
- `docs/` — DSP-Audits, Realtime-Hardening und Testprotokolle
- `Assets/` — M4NU Plugin-Branding
- `CMakeLists.txt` — nativer JUCE-Build

## Build
Voraussetzungen: Windows x64, Visual Studio 2022 (Desktop development with C++), CMake 3.22+ und JUCE.

JUCE-Pfad setzen:
```bat
set JUCE_DIR=C:\path\to\JUCE
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DM4NU_JUCE_DIR="%JUCE_DIR%"
cmake --build build --config Release
```

Der importierte Quellstand wurde aus dem bisherigen M4NU-Mischrepository übernommen. Build, CTest, VST3-Hostvalidierung und CPU-Profiling sind separat auszuführen; der Import allein ist kein bestandener Buildnachweis.

Website und Produktdarstellung: https://gitlab.com/steinke.manuel1992-group/m4nu
