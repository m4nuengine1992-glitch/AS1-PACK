# Analyzer und Limiter

Messung am 20.12.2026 mit `build/analysis_probe.exe` und `build/engine_bench.exe`, 48 kHz, Block 512. Alle Werte stammen aus diesem Lauf. Keine Werte sind geschätzt.

## Datenquellen

Die Seitenanzeigen unter den Pegelmetern waren zuvor Phasen- und Loudness-Werte. Input und Output lagen in diesem Lauf oft nah beieinander.

Die FFT-Quellen waren bereits getrennt:

- Links: `spectrumDb`, FFT nach Input-Gain und vor dem EQ.
- Rechts: `outputSpectrumDb`, FFT nach der Mastering-Kette.
- Beide Anzeigen lesen die vorhandenen 192 Bänder. Es wird keine dritte FFT gerechnet.
- Frequenzachse 20 Hz bis 20 kHz, logarithmisch.
- Pegelachse −72 dBFS bis 0 dBFS.
- Dieselbe Bandzuordnung und dieselbe Anzeige-Glättung, Faktor 0,42 pro Editor-Takt.

Die goldene Ceiling-Linie ist nicht Teil der EQ-Kurve. Die EQ-Kurve bleibt die Filterantwort.

## Analyzer-Trennung

1 kHz, 0,2 Amplitude, EQ-Band 3 Bell +12 dB bei 1000 Hz, Bypass aus:

- Input-Peak −13,981 dB bei 991,614 Hz
- Output-Peak −1,9825 dB bei 991,614 Hz
- Maximale Banddifferenz 12,0019 dB
- Mittlere Banddifferenz 0,376149 dB
- `eq3Gain` 12
- `globalBypass` 0
- `sameSource` 0

Im Snapshot `build/ui-analyzer-split.png` liegt der Input-Peak bei −14,0 dB und der Output-Peak bei −2,0 dB. Die Output-Analyse zeigt den angehobenen 1-kHz-Peak höher als die Input-Analyse.

## Limiter

Ceiling −1 dB, heißes Signal:

- Peak −1,01007 dB
- True Peak −1,00869 dBTP
- Gain Reduction −5,21555 dB

Ceiling −3 dB, Output +8 dB, 220 Hz:

- Parameter `limiterCeiling` −3
- Peak −3,00864 dB
- True Peak −3,00869 dBTP
- Gain Reduction −10,0831 dB

Danach wurde der Parameter auf −1 gesetzt. Der gelesene Wert war −1.

Im Snapshot `build/ui-analyzer-limiter.png` steht `CEILING: -1.0 dBTP`. Peak −1,0 dB, True Peak −1,0 dBTP, Gain Reduction −8,1 dB. Der Hold-Wert im Limiter-Modul war H −10,0.

Im Snapshot `build/ui-scale-probe.png` steht `CEILING: -3.0 dBTP`, und der Ceiling-Regler zeigt −3,0 dBTP.

## Stille

Nach 160 stillen Blöcken, Editor-Analyse an:

- Input-Spektrum −72 dB
- Output-Spektrum −72 dB
- Output-Peak −100 dB
- True Peak −100 dBTP
- Gain Reduction 0 dB

Der Snapshot `build/ui-analyzer-silence.png` entstand nach 24 stillen Blöcken. Die Analyzerflächen sind leer. Peak und True Peak stehen auf −100,0. Die Peak-Hold-Meter sind zu diesem Zeitpunkt noch nicht auf −100 abgefallen.

## Unveränderte Engine-Werte aus demselben Lauf

- Latenz 265 Samples
- Nulltest Latenz 265, Fehler 0, −100 dB
- EQ-Kurve 1 kHz bei +6 dB: Kurve 6 dB, Audio 5,99999 dB
- Preset 1 LUFS −9,56926
- Preset 10 LUFS −9,42416
- Fenster 1100×670, 1320×804 und 880×536
- CPU bei geschlossenem Editor: 8,6659 % für 8,53333 s Audio

## VST3

Die gebaute Datei `build/M4NUMasterChannel_artefacts/Release/VST3/M4NU Master Channel.vst3/Contents/x86_64-win/M4NU Master Channel.vst3` hat 11711488 Bytes, Zeit 20.12.2026 23:12:49.

`LoadLibrary` gelang. `InitDll` lieferte True. `GetPluginFactory` lieferte einen von Null verschiedenen Zeiger. `ExitDll` lieferte True.

Die installierte Kopie unter `C:\Program Files\Common Files\VST3` wurde nicht ersetzt. FL Studio 2026 (`FL64`, PID 15576) lief, und das Schreiben nach Program Files wurde nicht ausgeführt.

## Snapshots

- `build/ui-analyzer-split.png`
- `build/ui-analyzer-limiter.png`
- `build/ui-analyzer-silence.png`
- `build/ui-scale-probe.png`
- `build/ui-small-probe.png`


## UI-/Analyzer-Update 22.12.2026

- Live-Spektrumanalyse: Hann-Fenster von 4096 auf 8192 Samples vergrößert.
- FFT von 16384 auf 32768 Punkte erhöht; die Referenzanalyse verwendet dieselbe Fenster- und FFT-Größe.
- Aktualisierung alle 2048 Samples nach vollständigem Fenster. Die Analyse bleibt im bestehenden Timer-/Queue-Pfad und blockiert den Audio-Thread nicht.
- Limiter-Gain-Reduction-Anzeige aus dem separaten vertikalen Bereich in die obere Statuszeile neben Ceiling, Peak und True Peak verschoben. Darstellung horizontal mit GR-Wert und Balken.
- Keine Parameter-IDs oder DSP-Signalfluss-Parameter geändert.

Diese UI-/Analyzer-Änderungen sind Quellcodeänderungen. Ein frischer Windows-Release-Build und die Sichtprüfung in FL Studio stehen noch aus.
