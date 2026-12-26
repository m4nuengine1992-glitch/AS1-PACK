# Neue Oberfläche und Pegel, 23.12.2026

Der Klang ist unverändert gegenüber `KLANGFIX-2026-12-23.md`. Geändert sind nur Anzeige, Bedienung und Analyse.

## Pegel

- Bisher überschrieb der Prozessor Peak, True Peak und Gain Reduction mit jedem Audioblock, die Oberfläche las nur 30-mal pro Sekunde. Kurze Spitzen gingen so verloren.
- Jetzt sammelt `HeldPeak` den höchsten Wert, bis die Oberfläche ihn abholt. Test: `master_meter_hold_check`.
- Anzeige: L und R getrennt, Haltestrich 1,5 s, Rückfall 20 dB/s, LUFS-S als Marke und Zahl, Max Peak und True Peak bis zum Klick gehalten. Ein Klick auf Pegel oder Werte setzt die Maxima zurück.

## Spektrum

- 480 statt 192 Punkte. Bass aus einem Fenster von 16384 Samples, ab 500 Hz aus 8192, dazwischen übergeblendet.
- Beide Kanäle teilen sich eine FFT. Gezeigt wird der lautere Kanal: Ausgang gefüllt, Eingang als dünne Linie.

## Logo

- Das Logo liegt als blasses Wasserzeichen im EQ, hinter Spektrum und Kurve (`Assets/m4nu-engine-watermark.png`). Der Kopf ist dadurch flacher und der EQ höher.

## Bedienung

- EQ-Bänder sind nummeriert, im Graph und in den Kästen darunter. Werte im Kasten durch Ziehen ändern. Rechtsklick auf einen Punkt schaltet das Band aus, das Mausrad ändert Q.
- Die drei Punkte im Modulkopf öffnen die zweite Seite von Kompressor, Stereo und Limiter (dort auch der Clipper).
- Schrift: Inter, SIL Open Font License, siehe `Assets/fonts/Inter-LICENSE.txt`. Die Lizenzdatei muss dem Release beiliegen.
