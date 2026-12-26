# EQ-Änderungsbericht

Stand 20.12.2026. Weiterentwicklung des bestehenden M4NU Master Channel. Die Signalkette, die Parameter-IDs und die Plugin-Kennung sind unverändert.

## Geänderte Dateien

- `Source/EqGraph.h`
- `Source/PluginEditor.cpp`
- `Source/PluginEditor.h`

`Source/EqResponse.h`, `Source/PluginProcessor.h` und `Source/PluginProcessor.cpp` wurden in diesem Durchgang nicht geändert. Kurve und DSP verwenden weiter dieselben Koeffizienten aus `EqResponse::makeBand`.

## EQ-Darstellung

Der Graph füllt die Modulfläche zwischen Kopfzeile und Bandsteuerung. Gemessene Graphgröße im Designfenster 1100×670: 712×231. Die Achsenbeschriftung bleibt in schmalen Rändern: 28 px links, 26 px rechts, 14 px oben, 16 px unten.

- Frequenzachse logarithmisch von 20 Hz bis 20 kHz, Raster über die Plotfläche.
- Dezibelachse fest von −18 dB bis +18 dB. Ein aktiver Low Cut oder High Cut senkt nur die untere Grenze auf −36 dB.
- Bereiche: SUB, BASS, LOW MID, MID, HIGH MID, HIGH, AIR.
- Summenkurve cyan `0xff5ec8d8`, 512 Stützstellen aus der tatsächlichen Filterantwort.
- Einzelbänder bleiben als schwächere Kurven sichtbar, wenn sie eingeschaltet sind und Gain tragen.

## Bedienung

- Ziehen: waagerecht Frequenz, senkrecht Gain. Bei Cut-Bändern ändert die senkrechte Bewegung Q.
- Mausrad über einem Band ändert Q.
- Doppelklick setzt Frequenz, Gain und Q auf den Preset-Ursprung zurück.
- Rechtsklick schaltet das Band.
- Aktive Bänder sind kräftiger gezeichnet, ausgeschaltete Bänder bleiben blasser.
- Die Bandregler unter dem Graphen zeigen Frequenz, Gain und Q dauerhaft. Im Graphen erscheint der Wert des gezogenen oder überfahrenen Bandes. Die Kopfzeile zeigt beim Überfahren Frequenz sowie IN und OUT in dBFS.

## Analyzer

Der Analyzer liest die vorhandenen FFT-Bänder des Prozessors: 4096-Sample-Fenster, Hann, 16384-Punkt-FFT, 192 Bänder, getrennt für Eingang und bearbeitetes Signal.

- Ausgang als cyanfarbene Fläche und Linie.
- Eingang als silberne Linie.
- Peak-Hold auf dem Ausgangsspektrum.
- Auflösung 192, 64 oder 128, jeweils aus den live gemessenen 192 Bändern.
- FLAT zeigt dBFS. TILT addiert 3 dB pro Oktave oberhalb von 1 kHz nur auf die Anzeige.
- Die Glättung folgt der Bildzeit, nicht einem festen Simulationswert.

## Layout

Oben: Titel EQ, Auflösung, Gewichtung, Referenz und ON für `eqModuleOn`.
Mitte: Graph mit Analyzer.
Unten: sechs Bandspalten mit Typ, Kanal, Ein/Aus, Frequenz, Gain und Q.

Das Fenster bleibt zwischen 880×536 und 1650×1005. Die Zeichenfläche 1100×670 wird proportional skaliert, der Graph wächst mit.

## DSP

In diesem Durchgang wurde kein DSP-Defekt gefunden, der eine Änderung der Filter, der Stereoverarbeitung, der Dynamik, der Saturation, des Clippers, des Limiters oder der Loudness-Messung begründet. Die gezeichnete 1-kHz-Anhebung von 6 dB und die gemessene Audioanhebung unterscheiden sich um −9,53674e−06 dB.

Erhalten bleiben Parameter-IDs, Presets, Automation, Routing, Latenz und die Kennung M4nu / Mc01.
