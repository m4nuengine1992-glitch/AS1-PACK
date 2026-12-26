# Messprotokoll

Alle Werte stammen aus `build/analysis_probe.exe` und `build/engine_bench.exe` am 20.12.2026. 48 kHz, sofern nicht anders angegeben. Keine Werte sind geschätzt.

## Vor der Änderung

CPU-Bench, Editor zu, 512 Samples, 8,533 s Audio:

- 7,13151 %
- 6,97042 %
- 6,7981 %

Latenz 265 Samples.

Zweiton 997 Hz + 6500 Hz, Ceiling −1 dB, Output +8 dB, Clip aus, eingeschwungen:

- Sample-Peak −1,19135 dB
- Sinc-True-Peak, Radius 64: −1,18365 dB
- Meter −1,18297 dBTP

Derselbe Zweiton im Bypass: Sinc −0,445257 dB, Meter −0,444711 dBTP.

## Nach der Änderung

Latenz 265 Samples. Nulltest Latenz 265, Fehler 0, −100 dB.

Kalibrierung −12 dB bei 1000 Hz: −12,0016 dB.

LUFS-Schritt 0,2 auf 0,1: −13,9727 auf −19,9933, Delta 6,0206 LU.

LRA bei stehendem 1-kHz-Ton: 0. Nach dem 6,02-LU-Schritt: 6.

Ceiling heiß, Sample-Peak −1,00983 dB bei Ceiling −1 dB.

Zweiton, Clip aus, eingeschwungen: Sample −1,19135 dB, Sinc Radius 64 −1,18365 dB, Meter −1,18297 dBTP.

Zweiton, Clip an, eingeschwungen: Sample −1,27204 dB, Sinc Radius 64 −1,24068 dB, Meter −1,18685 dBTP.

Bypass-True-Peak 12 kHz: Sinc −6,01062 dB, Meter −6,01677 dBTP.

Aliasing 15 kHz, Version 3: Tube −93,0438 dB, Tape −84,7623 dB, Transistor −82,0588 dB.

EQ: Low Shelf 40 Hz 0,27353, Low Cut 200 Hz 0,00564141, High Shelf 16 kHz 0,263357, High Cut 18 kHz 0,0239501.

Block mit 9000 Samples nach Prepare auf 512: Ausgangspeak 0,1 bei Bypass, Latenz 265.

CPU nach der Änderung, gleicher Bench:

- 8,2972 %
- 7,5695 %
- 7,41622 %
- 7,42183 %
- 7,90544 %
- 7,73117 %

## Presets und Build

Zehn Factory-Presets laden. User-Preset speichern, listen, laden und löschen: jeweils 1. Session-Version gespeichert 3, geladen 3.

VST3: `build/M4NUMasterChannel_artefacts/Release/VST3/M4NU Master Channel.vst3`, 11699200 Bytes. Standalone: 11746816 Bytes. Die installierte Kopie unter Common Files wurde nicht ersetzt, weil FL Studio mit PID 628 noch lief.

## Nicht gemessen

THD, THD+N, Intermodulation, CPU mit offenem Editor, Mono-LUFS am Mono-Bus, True-Peak des heißen Sinus, und ein Host-Lauf in FL Studio nach diesem Build.
