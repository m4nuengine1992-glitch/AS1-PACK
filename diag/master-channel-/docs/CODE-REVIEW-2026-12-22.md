# Code-Review 22.12.2026 — umgesetzte Korrekturen

Ausgangsstand gesichert unter `.m4nu-recovery/before-code-review-2026-12-22/`.
Validierung: MSVC 2022 Release-Build (VST3, Standalone) und `ctest` 5/5 bestanden. Der unveränderte Ausgangsstand bestand 2/5 (zwei Tests kompilierten nicht, einer schlug fehl).

## Kritisch

- `clipTransient` und `clipSustain` waren doppelt im Parameter-Layout registriert (JUCE-Assertion im Debug-Build, doppelte VST3-IDs). Die zweite Registrierung ist entfernt.
- Die Kette läuft mit 8× Oversampling, mehrere Stellen rechneten noch mit 4×: Host-Rate-Smoother liefen doppelt so schnell, die Ceiling-Spur war falsch indiziert. Faktoren kommen jetzt aus `chainOversamplingFactor` / `clipOversamplingFactor`.

## DSP

- EQ: Zielkoeffizienten einmal pro Block statt pro Sample; die drei Parameter-Smoother-Sätze und der Vergleich pro Sample sind entfernt.
- True-Peak-Stufe nutzt die tatsächliche Limiter-Release-Zeit (Auto-Release wurde vorher ignoriert).
- Dither-Noise-Shaping speist nur Quantisierungsfehler zurück, nicht den Clamp am Ceiling.
- Bypass: Reduktionsanzeigen werden nicht mehr am Blockende überschrieben; der doppelte Bypass-Zweig ist entfernt.
- Korrelationsschutz: `exp`-Koeffizienten und Parameterabfrage aus der Sample-Schleife gezogen.
- Toter Zustand entfernt (`compressorEnvelope`, `bypassDelay`, `imageBassLow*`, `bypassLatched`, doppelte Resets in `prepareToPlay`).

## Zustand und Threads

- A/B-Bänke sind mit `compareLock` geschützt; `getStateInformation` verändert keinen Zustand mehr.
- Referenzdateien werden auf einem Hintergrund-Thread analysiert (UI und Session-Restore blockieren nicht). Ein fehlender Referenzpfad bleibt in der Session erhalten.
- Factory-Presets liegen im Prozessor (`applyFactoryPreset`), setzen alle Parameter außer dem Loudness-Ziel deterministisch und sind ein Undo-Schritt. User-Presets setzen `activePreset`; Löschen lädt kein anderes Preset mehr.

## UI

- Analyzer bei 128 Bändern zeigte nur die unteren zwei Drittel des Spektrums; Bandgruppierung jetzt anteilig.
- EQ-Skala symmetrisch ±18 dB (passend zum Gain-Bereich).
- EQ-Kurven werden nur bei Parameter-, Sample-Rate- oder Größenänderung neu berechnet (gemeinsame cos/sin-Tabelle), Editor repaintet einmal pro Tick.
- Beschriftungen für Sidechain-HPF und die erweiterten Image-Regler; Tooltips der Image-Crossover korrigiert.
- Toter Code entfernt (`drawHistory`, `drawCaption`, ungenutzter Clip-Button, ungenutzte Layout-Variante).

## Tests

- `realtime_alloc_check` und `pdc_impulse_check` inkludierten `../src/` statt `../Source/`.
- `engine_check`: `flatten()` setzt jetzt auch `clipDelta` zurück; vorher blieb der Delta-Monitor aus dem State-Test aktiv und der Rate-Wechsel-Test las Stille.

## Nicht übernommen

`archive/m4nu-ui-ux-fix.patch` und `archive/spectrum-resolution.patch` sind nicht im Code enthalten (siehe `UI-UX-CHANGES.md`, `SPECTRUM-LOW-FREQUENCY-RESOLUTION.md`).
