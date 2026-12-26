# EQ- und DSP-Testprotokoll

Alle Werte stammen aus `build/analysis_probe.exe`, `build/engine_bench.exe` und dem Laden der Release-VST3 am 20.12.2026. 48 kHz, sofern nicht anders angegeben. Keine Werte sind geschätzt.

## Build

Release-Build vorhanden:

- VST3: `build/M4NUMasterChannel_artefacts/Release/VST3/M4NU Master Channel.vst3`, 11702784 Bytes, 20.12.2026 20:41:28
- Standalone: `build/M4NUMasterChannel_artefacts/Release/Standalone/M4NU Master Channel.exe`, 11750912 Bytes, 20.12.2026 20:41:31

Die VST3 ist eine x64-DLL und exportiert `InitDll`, `GetPluginFactory` und `ExitDll`. `LoadLibrary` gelang, `InitDll` lieferte True, `GetPluginFactory` lieferte einen von Null verschiedenen Zeiger, `ExitDll` lieferte True.

`moduleinfo.json`: Name M4NU Master Channel, Version 1.0.0, Vendor M4NU, SDK VST 3.8.0, Kategorie Fx. Component-CID `ABCDEF019182FAEB4D346E754D633031`, Controller-CID `ABCDEF011234ABCD4D346E754D633031`.

Die installierte Kopie unter Common Files blieb unverändert: 11699200 Bytes, 20.12.2026 20:25:30. FL Studio lief mit PID 628. Ein erneutes Laden in FL Studio wurde deshalb nicht ausgeführt.

## EQ-Frequenzgang und Kurve

Band 3, Bell, 1 kHz, +6 dB, Q 0,7:

- Kurve 6 dB
- Audio 5,99999 dB
- Delta −9,53674e−06 dB

Weitere gemessene Bandpegel, unverändert gegenüber der bestehenden Engine:

- Low Shelf 40 Hz 0,27353, 4 kHz 0,141898
- Low Cut 200 Hz 0,00564141, 4 kHz 0,141492
- Band 3 erzwungen Bell 0,143851
- High Shelf 16 kHz 0,263357
- High Cut 2 kHz 0,141833, 18 kHz 0,0239501

Stereo/Mid/Side: stereo 0,528531, side-on-mono 0,280165, flat-mono 0,281976, side-on-side 0,562935, flat-side 0,282136.

## EQ-Bedienung

Graph 712×231.

- Low Cut, Zug nach oben: Q 1,42. Zug nach rechts: 122 Hz.
- Bell, Zug nach oben: Gain 6,45 dB. Zug nach rechts: 380 Hz.
- High Cut, Zug nach oben: Q 1,42. Zug nach rechts: 20000 Hz.
- Mausrad auf Band 2, Q vorher 0,70: Q 1,1.
- Doppelklick auf Band 2 nach Gain 3 dB: Gain 0, Frequenz 250 Hz, Q 0,7.

## Analyzer und Monitoring

Spektrum aus dem laufenden Signal: 31 Eingangsbänder und 31 Ausgangsbänder über der Auswertungsschwelle, Peak IN −12,0438 dBFS, Peak OUT −12,0457 dBFS.

- Stereo-Korrelation Eingang 0,806689, Ausgang 0,806316
- Invertierte Korrelation −0,913363 / −0,911026
- RMS Ausgang −14,4212 / −16,2891 dB
- Monitor Stereo: S −23,0016 LUFS, I −6,57861 LUFS, Korrelation 0,998385
- True Peak ISP: Sample −3,04142 dB, Meter −1,00869 dBTP, Short-Term −1,65038 LUFS
- LUFS-Schritt −13,9727 auf −19,9933, Delta 6,0206 LU
- LRA stehend 0, nach dem Schritt 6
- Kalibrierung −6 dB bei 1000 Hz: −6,00165 dB, Fehler −0,00164509 dB

Die Editor-Fußzeile liest M, S, I, LRA und TP aus denselben Prozessorwerten.

## Presets, Latenz, Nulltest

Zehn Factory-Presets, Integrated LUFS:

1. −9,56926
2. −10,1398
3. −9,96854
4. −9,28187
5. −9,6186
6. −10,1234
7. −9,41307
8. −8,94216
9. −9,65594
10. −9,42416

User-Preset speichern, listen, laden, löschen: jeweils 1. Session-Version gespeichert 3, geladen 3.

Latenz 265 Samples. Nulltest Latenz 265, Fehler 0, −100 dB. Block mit 9000 Samples: Ausgangspeak 0,1, Latenz 265.

## Fenstergrößen

Snapshots: 1100×671, 880×536, 1320×804. Der Graph bleibt die große Fläche des EQ-Moduls. Frequenzzahlen, Bereichsnamen, ±18-Skala und die Bandwerte bleiben lesbar.

## CPU

`engine_bench.exe`, Editor zu, 48 kHz, 512 Samples, 8,53333 s Audio:

- 8,18759 %
- 7,5296 %
- 6,68245 %

Ausgangspeak jeweils −8,74754 dB, Limiter-GR 0.
