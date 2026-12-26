# M4NU Master Channel — DSP-Audit

Stand: 22.12.2026, nach dem Code-Review (siehe `CODE-REVIEW-2026-12-22.md`). Messwerte stehen in `MEASUREMENTS.md`; sie stammen vom 20.12.2026 und sind für die geänderten Stellen neu zu messen.

## Signalfluss

Input Gain → 6-Band-EQ → Kompressor mit 1,5 ms Lookahead → 8× Oversampling (3 Halbband-Stufen) → Saturation → Stereo Image → Clipper intern auf 16× → Sample-Limiter auf 8× → Downsampling → 16× True-Peak-Stufe mit 128 Samples Lookahead → Sample-Ceiling → Dither → Monitor → Meter.

Bypass lässt die Kette weiterlaufen und ersetzt den Ausgang durch das latenzrichtig verzögerte Original. Match und Delta nutzen denselben Vergleichspfad. Während Bypass melden die Reduktionsanzeigen 0 dB. Monitor-Modi verändern den Plugin-Ausgang; „Mono“ und „Mid“ sind identisch (L+R)/2 und bleiben aus Automationsgründen beide in der Liste.

Gemeldete Latenz, unabhängig von der Limiter-Attack (aus `master_engine_check`): 1175 Samples bei 44,1 kHz, 1267 bei 48 kHz, 2395 bei 96 kHz.

## Filter

Der EQ ist ein Double-Precision-Biquad. Bell, Low Shelf, High Shelf, Low Cut und High Cut teilen dieselben Koeffizienten mit der Kurvenanzeige (`EqResponse.h`). Shelves nutzen Gain und ignorieren Q. Cuts nutzen FREQ und Q und sind Filter zweiter Ordnung. Linearphasige Verarbeitung fehlt.

Die Zielkoeffizienten werden einmal pro Block aus den Parametern berechnet; die Koeffizienten nähern sich ihnen über etwa 8 ms. Eine lineare Interpolation zwischen zwei stabilen Biquads bleibt stabil, weil das Stabilitätsdreieck in (a1, a2) konvex ist.

Die Stereo-Image-Bänder werden mit LR4-Weichen bei `imageLowXover` und `imageHighXover` getrennt (Standard 180 Hz / 2,5 kHz, einstellbar).

## Dynamik

Der Kompressor ist stereo-gekoppelt, mischt Peak und RMS (RMS Blend), hat einstellbares Knee, Parallel-Mix, manuelles und automatisches Makeup sowie einen Sidechain-Hochpass. Multiband-Dynamik fehlt.

Der Clipper ist ein ADAA-Softclip mit Drive, Mix, Knee, Transient/Sustain-Gewichtung und maximaler Absenkung (Standard 0,5 dB).

Der 8×-Limiter erkennt Sample-Peaks im oversampelten Strom. Die 16×-Stufe begrenzt danach True Peak und nutzt dieselbe Release-Zeit wie der Limiter (Auto oder manuell). Die True-Peak-Erkennung nutzt JUCE-Polyphase-IIR, nicht den FIR-Interpolator aus ITU-R BS.1770 Anhang 2.

## Loudness

K-Weighting, Momentary 400 ms, Short-Term 3 s, Integrated über ein 0,01-LU-Histogramm mit absolutem Gate −70 und relativem Gate −10 (konstante Kosten bei beliebiger Laufzeit), LRA nach EBU Tech 3342.

## Echtzeit

`prepareToPlay` legt alle Puffer an; größere Host-Blöcke werden in vorbereiteten Stücken verarbeitet. Die Spektrum-FFTs laufen über eine lock-freie Queue im Timer des Prozessors, nicht im Audio-Callback. Latenzänderungen meldet der Audio-Thread nur über ein Atomic; `setLatencySamples` ruft der Timer auf. Die Referenzanalyse läuft auf einem eigenen Hintergrund-Thread.

## Offen

1. Ceiling- und True-Peak-Werte nach den Oversampling-Korrekturen neu messen.
2. Multiband, zusätzliche Sättigungsmodelle und linearphasiger EQ nur als echte Verarbeitung und mit unveränderten bestehenden Parameter-IDs.
