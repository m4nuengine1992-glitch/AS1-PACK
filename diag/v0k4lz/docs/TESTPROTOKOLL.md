# Testprotokoll 2026-12-20

Release-Build von VST3 und Standalone nach der Kopfzeilen- und Stereo-Feld-Überarbeitung. Messungen mit `build/header_stereo_probe.exe`, `build/dsp_probe.exe`, `build/chain_probe.exe`, `build/ui_eq_probe.exe` und the historical VST3 load probe (source not present in this import; host validation is not part of CTest). 48 kHz, Block 512, Analyse bei geöffnetem Editor.

## Kopfzeile und Stereo-Feld

- Designfenster 1536×983: `build/ui-header-stereo.png`. Kopfzeile: `build/ui-header-crop.png`. Kleines Fenster 1024×655: `build/ui-header-stereo-small.png`.
- Preset-Feld 528 48 524 30, Name Init Vocal. UNDO 1248 45 48 26, REDO 1302 45 48 26, DEL 1356 45 48 26, BYP 1410 45 48 26.
- Preset-Schritt über die Oberflächentasten: Init Vocal → Clean Lead → Init Vocal, ID 1.
- Undo/Redo über den WIDTH-Regler: 100 → 140 → 100 → 140.
- Global Bypass: ein 1, aus 0.
- User-Preset speichern, listen, laden, löschen: jeweils 1.
- Mono vor dem Editor: Korrelation 1, Mid 0.199158, Side 0, Scope 384 Samples. Anzeige nach dem Einschwingen: CORR 0.95, M/S 0.00, WIDTH 0%, IN PHASE, senkrechte Spur. `build/ui-stereo-mono.png`.
- Breites Stereo, Width 100: Korrelation −0.108717, Mid 0.126637, Side 0.167753. Nach 96 Blöcken im Editor: Korrelation −0.313459, Mid 0.123812, Side 0.163664, Scope-Side 0.386581. Anzeige: CORR −0.31, M/S 1.32, WIDTH 114%, OUT OF PHASE, gespreizte Spur.
- Width 180: Korrelation −0.661977, Mid 0.127661, Side 0.301313. Side steigt gegenüber Width 100.
- Bass 100 bei 180 Hz: Korrelation −0.289779, Mid 0.125934, Side 0.148734. Side fällt gegenüber dem breiten Fall.
- Phasenumkehr: Korrelation −0.883442, Mid 1.79868e-10, Side 0.227664. Nach dem Einschwingen: Korrelation −0.947671, Mid 2.96672e-19, Side 0.221653. Anzeige: CORR −0.94, M/S SIDE, WIDTH 200%, OUT OF PHASE, waagerechte Spur. `build/ui-stereo-invert.png`.
- CPU der Stereo-Probe: 6.47877 Prozent bei geschlossenem Editor, 15.4424 Prozent bei geöffnetem Editor.
- Kettenprobe CPU 5.06867 Prozent. Gate, De-Esser, EQ, Limiter, Delay, Reverb und Saturation bestehen. EQ-Kurve gegen DSP bei 1 kHz: Abweichung 0.00165129 dB.
- EQ-Oberfläche: Ziehen 1000 Hz / +6 dB nach 1899 Hz / +7.53 dB, Reset, Q 1 nach 1.22, Band aus, Analyzer-Peak Band 72, −13.5192 dB. Graphhöhe 593. Kleines Fenster Graph 454×593.
- VST3 lädt. Vendor M4NU, zwei Klassen `M4NU VOK4LZ`.
- Die installierte VST3 blieb gesperrt. FL Studio 2026, Prozess FL64, läuft seit 22:59. Installiert: 21:43:10, 11771392 Bytes. Neuer Build: 23:24:44, 11777024 Bytes. Die Session wurde nicht beendet.

## EQ, Analyzer und Metering

Release-Build von VST3 und Standalone nach dem EQ-, Analyzer- und Metering-Upgrade. Messungen mit `build/dsp_probe.exe`, `build/chain_probe.exe`, `build/ui_eq_probe.exe` und the historical VST3 load probe (source not present in this import; host validation is not part of CTest).

- Standalone-Fenster 1631x1115: `build/ui-v4-after.png`. Input-Meter mit Skala, L/R und Hold-Taste 2s: `build/ui-meter-in.png`.
- EQ mit Kurve und echtem Mehrton: `build/ui-eq-curve.png`. Kleines Fenster 1024x655: `build/ui-layout-small.png`, Graph 454×593.
- Graphhöhe im Designfenster 1536x983: 593.
- Ziehen von Band 3: 1000 Hz / +6 dB nach 1899 Hz / +7.53 dB.
- Doppelklick: zurück auf 1000 Hz / +6 dB. Mausrad: Q 1 nach 1.22. Rechtsklick: Band 3 von ein nach aus.
- FFT 4096, Sinus 1 kHz, Amplitude 0.4: Peak-Band 72, 1000.57 Hz, -7.96044 dB.
- FFT 8192, derselbe Sinus: Peak-Band 72, 1000.57 Hz, -7.9836 dB.
- Editor mit vier Sinustönen: Ausgangsspektrum Peak-Band 72, -13.5192 dB.
- EQ-Kurve gegen DSP unverändert: 1000 Hz DSP 5.99835 dB, Kurve 6 dB, Abweichung 0.00165129 dB. Pegelverhältnis 1.99526.
- CPU 6.11689 Prozent mit geschlossenem Editor. Gate, De-Esser, Limiter, Delay, Reverb und Saturation liefern dieselben Messwerte wie zuvor.
- VST3 lädt. Vendor M4NU, zwei Klassen `M4NU VOK4LZ`.
- Die installierte VST3 blieb gesperrt. FL Studio 2026, Prozess FL64, läuft seit 16:48. Installiert: 21:17:05, 11757568 Bytes. Neuer Build: 21:43:10, 11771392 Bytes. Die Session wurde nicht beendet.

## Oberfläche V4

- Standalone-Fenster 1631x1115, Screenshot `build/ui-v4-after.png`. Sichtbar sind Logo, V0K4L, CH4IN und die Preset-Sektion mit Init Vocal.
- EQ-Kurve mit echtem Mehrton: `build/ui-eq-curve.png`. Die Sektion zeigt EDITED, weil die Probe Bandparameter nach dem Factory-Preset ändert.
- Kleines Fenster 1024×655: `build/ui-layout-small.png`. Graph 400×587.
- Graphhöhe im Designfenster 1536×983: 587.
- Ziehen von Band 3: 1000 Hz / +6 dB nach 2119 Hz / +7.55 dB.
- Doppelklick: zurück auf 1000 Hz / +6 dB.
- Mausrad: Q 1 nach 1.22.
- Rechtsklick: Band 3 von ein nach aus.
- Analyzer-Peak Band 54, -13.5192 dB.
- Gate LINK 334 148 36 18, De-Ess LIS 334 582 36 18.
- User-Preset speichern, laden, löschen: Ausgang 0, Probe bestanden.
- VST3 lädt. Vendor M4NU, zwei Klassen `M4NU VOK4LZ`.
- Die installierte Datei blieb gesperrt. FL Studio 2026 lief; die laufende Session wurde nicht beendet.

## Messwerte V4

Die DSP- und Kettenproben liefern dieselben Gate-, De-Esser-, EQ-, Limiter-, Delay-, Reverb- und Saturation-Werte wie im vorherigen Protokoll. Neu gemessen: CPU 4.90051 Prozent mit geschlossenem Editor. EQ-Kurve gegen DSP unverändert, Abweichung bei 1 kHz 0.00165129 dB, Pegelverhältnis 1.99526.

## Früheres EQ-Protokoll

- Bell 1 kHz, Q 1, +6 dB: Kurvenwert am Zentrum 6 dB, bei 80 Hz 0.041608 dB.
- Low Cut 120 Hz, Q 0.7: 40 Hz -19.1579 dB, 1 kHz -0.00343954 dB.
- Low Shelf 200 Hz, +4 dB: 40 Hz 3.99338 dB, 4 kHz 2.36018e-05 dB.
- Shelf-Q 0.4 bei 500 Hz: 0.858605 dB. Q 1.6: -0.541603 dB.
- Gemessener Kettenpegel gegen die Kurvenformel, Band 3 auf 1 kHz, Q 1, +6 dB, übrige Bänder 0 dB:
  - 500 Hz: DSP 1.87846 dB, Kurve 1.87938 dB, Abweichung 0.000918865 dB.
  - 1000 Hz: DSP 5.99835 dB, Kurve 6 dB, Abweichung 0.00165129 dB.
  - 2000 Hz: DSP 1.86539 dB, Kurve 1.86599 dB, Abweichung 0.000599027 dB.
  - Pegelverhältnis bei 1 kHz: 1.99526, erwartet 1.99526.
- FFT 4096, Sinus 1 kHz, Amplitude 0.4: Peak-Band 54, 1009.61 Hz, -7.96044 dB.
- FFT 8192, derselbe Sinus: Peak-Band 54, 1009.61 Hz, -7.98359 dB.
- Editor mit vier Sinustönen 220, 1000, 3500 und 8000 Hz: Ausgangsspektrum Peak-Band 54, -13.5192 dB.
- Ziehen von Band 3: 1000 Hz / +6 dB nach 2411 Hz / +7.7 dB.
- Doppelklick: zurück auf 1000 Hz / +6 dB. Mausrad: Q 1 nach 1.22. Rechtsklick: Band 3 von ein nach aus.

## Kette

- Gate quiet 0.01, loud 1, hold 1, bypass 1, max step 0.00719946.
- Gate-Lookahead 5 ms: Impuls bei Sample 304, erwartet 304, Latenz 240 Samples.
- Gate-Knee 8 dB: Verhältnis 0.0857962. Sidechain 180 Hz, 40-Hz-Rumble: Verhältnis 0.01.
- De-Esser Sibilant 0.506169, Body 1, Reconstruct 1, Bypass-Schritt 0.147021.
- Wide Body 1, Wide Sibilant 0.251189. Adaptive Vokal 1, Adaptive Sibilant 0.65698.
- Latenz 265 Samples bei 48 kHz. Neutrale THD 0.000259652. Pegelverhältnis 0.999845.
- Soft-Clip-Alias 4.26302e-05.
- Kompressor Ratio 4, Threshold -18 dB, Knee 6 dB: Ausgangsverhältnis 0.266146, gemeldete Reduktion 9.23848 dB.
- Stille RMS 0. Impuls nach der Latenz bei Sample 329, erwartet 329.
- Input Gain +6 dB: Verhältnis 1.99472.
- Limiter Ceiling -6 dB: Peak 0.499301, Ceiling linear 0.501187.
- Delay 20 ms, Mix 100: Echo-Peak 0.393176 bei Sample 1289.
- Reverb-Tail RMS 0.00353213.
- Saturation THD bei 1 kHz, Drive +8 dB, Mix 100: Tube 0.0889797, Tape 0.0585546, Transistor 0.147332, Soft Clip 0.0633528, Harmonics 0.0465858, Console 0.0526696, Hard Clip 0.0136019, Exciter 0.00948858.
- CPU 5.1135 Prozent. Der Lauf enthält die Analyzer-FFT nicht, weil die Kettenprobe den Editor geschlossen lässt.
- Großer Block endlich. User-Preset speichern, laden, löschen.
- Raten 44100/96000/192000, Latenz 255/385/625, Samples endlich.
- Limiter-Attack 1 ms auf 8 ms: Latenz 265 auf 355.
- Zustand nach Threshold-Änderung wiederhergestellt, Threshold 0.

Alle ausgeführten Sonden sind bestanden.

## VST3

- Die neue Datei `build/M4NUVOK4LZ_artefacts/Release/VST3/M4NU VOK4LZ.vst3` lädt. Factory-Vendor M4NU, zwei Klassen, beide `M4NU VOK4LZ`.
- `moduleinfo.json` nennt Version 1.0.0, SDK VST 3.8.0, Subkategorie Fx, CID `ABCDEF019182FAEB4D346E75566B4C7A`.

## Nicht ausgeführt

- Laden des neuen Builds in FL Studio: Die installierte Datei war von einem anderen Prozess belegt; die laufende Session wurde nicht beendet.
- pluginval. Auf diesem Rechner nicht installiert.
- Hörtest mit echtem Gesang.
- Der Standalone-Screenshot ohne Signal zeigt den Analyzer leer, weil der Audioeingang der Standalone stumm ist. Der Analyzer mit Signal steht in `build/ui-eq-curve.png`.


## Import bugfix follow-up — 2026-12-21

Source-level corrections committed:
- Editor factory translation unit added to the plugin link target.
- CTest targets registered for engine, chain, DSP, clipper and realtime C++ allocation probes.
- User-preset APVTS normalized values restored without a second normalization; chain regression expanded to skewed frequency and choice parameters.
- Global Bypass short-circuits the processing chain after latency-aligned comparison and basic metering/spectrum handling.
- True-peak limiter oversampling/delay is bypassed when the limiter is off, and the 128-sample latency contribution is conditional on limiter enable.
- Gate lookahead tap now slews smoothly over approximately 5 ms.
- The historical VST3 load probe source is absent; VST3 host loading remains a manual validation item.

Post-fix build and CTest have not yet been executed. These changes are source-level only until validated on the configured Windows/JUCE toolchain.
