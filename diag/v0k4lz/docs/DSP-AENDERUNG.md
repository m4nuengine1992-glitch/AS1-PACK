# DSP-Änderungsbericht 2026-12-20

EQ-Oberfläche und Analyzer. Die Signalkette und alle Parameter-IDs bleiben.

## Unverändert

Input Gain, Gate, 6-Band-EQ, Kompressor, De-Esser, Delay, Reverb, Saturation, Stereo Image, Clipper, True-Peak-Limiter, Output Gain, Chain Mix.

Die Filterkoeffizienten kommen weiter aus `EqResponse.h`. Kurve und DSP benutzen dieselben Formeln. High Pass, Low Shelf, Bell, High Shelf, High Cut, Shelf-Q und das Koeffizienten-Gleiten waren bereits vorhanden und wurden in diesem Schritt nicht neu geschrieben.

## Analyzer

- Ringpuffer 8192 Samples für Eingang und Ausgang.
- FFT weiter Ordnung 14, also 16384 Punkte, mit Nullauffüllung.
- Fenster 2048, 4096 oder 8192. Standard 4096. Hop ist ein Viertel des Fensters.
- Hann-Fenster wird für die aktuelle Fensterlänge berechnet.
- Zeitliche Glättung folgt `analyzerSmooth`. 2K steigt schneller, 8K ruhiger.
- Die Anzeige glättet zusätzlich über drei benachbarte Log-Bänder und hält Peaks.
- Analyse nur bei geöffnetem Editor und im Echtzeitbetrieb.
- Die Spektren kommen aus dem echten Eingang und dem echten Ausgang. Es gibt keine simulierte Kurve.

## Oberfläche, die an DSP hängt

- Die gezeichnete Kurve liest dieselben Bandparameter wie die Filter.
- Ziehen ändert Frequenz und Gain, Alt oder ein Cut-Band ändert Q, das Rad ändert Q.
- Doppelklick setzt Frequenz, Gain und Q auf den beim Laden gesicherten Ausgangswert.
- Rechtsklick schaltet das Band.
- Die Kopfzeile schaltet das EQ-Modul, den Kanalmodus des gewählten Bandes und die FFT-Länge.

## Geprüft, nicht umgebaut

Gate, Kompressor, De-Esser, Saturation, Delay, Reverb, Limiter und die Pegelmessung liefen in den Sonden mit denselben Kennwerten wie nach dem vorherigen DSP-Upgrade. Ein weiterer Eingriff in diese Module war nach den Messungen nicht nötig.
