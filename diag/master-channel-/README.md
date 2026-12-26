# M4NU MASTER CHANNEL

Eigenständiges JUCE-Projekt für den M4NU Master Channel als VST3- und Standalone-Plugin.

## Struktur
- `Source/` — JUCE-/C++-Implementierung
- `tests/` — DSP-, Engine- und Realtime-Regressionsprüfungen
- `docs/` — Audits, Messungen, Änderungsberichte und Release-Status
- `tools/` — lokale Windows-Build- und Testskripte
- `Assets/` — Plugin-Branding (Icon, Logo)
- `CMakeLists.txt` — nativer JUCE-Build

## Voraussetzungen
Windows x64, Visual Studio 2022 (Desktop development with C++), CMake 3.22+ und JUCE.

Der Standardpfad ist `C:\safe\juce\juce`. Alternativ kannst du `M4NU_JUCE_DIR` oder `JUCE_DIR` setzen. Für den normalen Release-Build genügt `build.cmd`; für die Regressionstests `tools\run_checks.cmd`. Danach liegt das fertige Plugin im Ordner `Fertig`. Bricht der Build ab, stehen die Fehlerzeilen im Fenster und in `build-log.txt`.
```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DM4NU_JUCE_DIR="%JUCE_DIR%"
cmake --build build --config Release --target M4NUMasterChannel_VST3 M4NUMasterChannel_Standalone
```

Tests:
```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DM4NU_JUCE_DIR="%JUCE_DIR%" -DBUILD_TESTING=ON -DM4NU_BUILD_DSP_TESTS=ON
cmake --build build --config Release --target master_engine_check master_dsp_check master_dsp_regression_check master_clipper_check master_realtime_alloc_check master_pdc_impulse_check master_image_lr4_check master_release_fixes_check master_meter_hold_check master_eq_response_check master_factory_preset_check
ctest --test-dir build -C Release --output-on-failure
```

`master_engine_check` misst auch die CPU-Last. Auf geteilten CI-Runnern `M4NU_HOSTED_CI=1` setzen, dann ist die Zeitmessung nicht blockierend.

## Presets
Zehn Werks-Presets in der Kategorie MASTERING, abgestimmt auf Mixe mit Spitzen um -6 dBFS: Reference Neutral, Low-End Authority, Transient Precision, Dynamic Integrity, Spectral Balance, Harmonic Density, Presence Definition, Controlled Impact, High-Frequency Refinement, Maximum Density.

Sie ersetzen die früheren zehn Presets. Alte Projekte behalten ihre gespeicherten Reglerwerte, zeigen aber keinen Preset-Namen mehr an. Bei lauteren Mixen den Input Gain senken. `master_factory_preset_check` prüft Lautheitsgewinn, True Peak, Stereobalance, klangliche Unterschiede bei gleicher Lautstärke und dass kein Preset vom vorherigen abhängt.

## Validierungsstatus
Stand 23.12.2026, Version 1.0.0:

- Der Windows-Release-Build (VST3 und Standalone) läuft fehlerfrei durch, auch mit der CPU-Verbesserung und den neuen Presets.
- Alle elf CTest-Prüfungen bestehen unter Windows (Visual Studio 2022, Release).
- CPU-Last im `master_engine_check` auf einem Core Ultra 5 225H, starke Bearbeitung mit ausgeschaltetem Clipper: etwa 18 % bei 48 kHz und 35 % bei 96 kHz. Vorher waren es etwa 27 % und 52 %.
- Die Sättigungstypen Tape und Transistor verwenden bekannte Zwischenergebnisse wieder. Die Ausgabe ist in 96 Vergleichsfällen bitgenau gleich geblieben.
- Ein vollständiger Test in verschiedenen DAWs ist nicht dokumentiert, siehe `docs/RELEASE-STATUS.md`.

Letzte Änderungen: `docs/PRESETS-DSP-2026-12-24.md`, `docs/KLANGFIX-2026-12-23.md`, `docs/DSP-FIXES-2026-12-23.md`, `docs/EQ-2026-12-23.md`, `docs/OBERFLAECHE-2026-12-23.md`.

Website und Download: https://m4nu-engine-six.vercel.app/master-channel.html
