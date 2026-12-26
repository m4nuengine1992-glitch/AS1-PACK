# DSP-Audit M4NU VOK4LZ

Stand vor dem Engine-Upgrade. Grundlage: Quellcode in `Source/` und die Messsonden vom 2026-12-20 vor jeder DSP-Änderung.

Baseline `dsp_probe.exe`: Gate quiet 0.01, loud 1, hold 1, bypass 1, max step 0.00719946. De-Esser Sibilant 0.506169, Body 1, Reconstruct 1, Bypass-Schritt 0.147021. EQ Bell 6 dB, Low Cut 40 Hz -19.1579 dB, Low Shelf 40 Hz 3.99338 dB. Alle drei Sonden bestanden.

Baseline `chain_probe.exe` bei 48 kHz: Latenz 265 Samples, neutrale THD 0.000259652, Pegelverhältnis 0.999845, Soft-Clip-Alias 4.26302e-05, Kompressor-Reduktion 9.23848 dB, Stille RMS 0, Impuls bei Sample 329, CPU 5.34775 Prozent, Raten 44100/96000/192000 mit Latenz 255/385/625. Alle Kettensonden bestanden.

## Signalfluss

Input Gain, Gate, 6-Band-EQ, Kompressor mit 1,5 ms Lookahead, De-Esser, Saturation mit 4-fach Oversampling, Stereo Image, Clipper, Limiter mit Lookahead, True-Peak-Stufe, Output Gain, Chain Mix.

Jedes Modul ist einzeln schaltbar. Global Bypass und Chain Mix nutzen die gemeldete Latenz.

## Befund

### Gate
Vorhanden: Peak/RMS-Detektor, Hysterese, Hold, Range, Stereo-Link, rücklauffreie Abschaltung.
Fehlt: Sidechain-Filter, Soft Knee, Lookahead, Transientenöffnung, adaptive Schwelle. Ein leiser Silbenanfang unter dem Threshold kann abgeschnitten werden, weil der Detektor dem Betrag folgt und das Gate erst am Threshold hart öffnet.

### Kompressor
Vorhanden: Peak, RMS und Blend, Knee, Makeup, Sidechain-Hochpass, programmabhängiges Release, 1,5 ms Lookahead.
Schwach: Der Peak-Detektor nimmt den Momentanwert. Kurze Spitzen zwischen den Samples der Basisrate können die Gain Reduction zu spät auslösen. Es gibt keine getrennte Transientenhaltung. Der Detektor läuft nicht überabgetastet.

### De-Esser
Vorhanden: Linkwitz-Riley vierter Ordnung, Hochband-Absenkung, Listen, Attack, Release.
Schwach: Die Erkennung nutzt den absoluten Hochbandpegel. Ein lauter Vokal mit viel Höhenanteil kann dieselbe Absenkung auslösen wie ein Zischlaut. Es gibt keinen Wide-Band-Modus und keine relative Sibilanz-Erkennung.

### Equalizer
Vorhanden: gemeinsame Koeffizienten für DSP und Kurve, Bell, Shelves, Cuts, Koeffizientengleiten.
Schwach: Shelf-Q ist fest auf 1/sqrt(2). Der vorhandene Q-Parameter wirkt bei Shelves nicht. Ein Typwechsel setzt die Koeffizienten direkt und kann einen Sprung erzeugen. Cuts sind 12 dB/Oktave.

### Saturation
Vorhanden: Tube, Tape, Transistor, Soft Clip, Harmonics. ADAA für Tube, Tape und Soft Clip. 4-fach Oversampling.
Fehlt gegenüber dem Auftrag: Console, Hard Clip und ein eigener Harmonic Exciter. Die Indizes 0 bis 4 müssen bleiben.

### Limiter
Vorhanden: Oversampling, Lookahead-Fenster, Stereo-Link, Auto-Release, True-Peak-Stufe mit 128 Samples.
Schwach: Nach dem Limiter und erneut nach der True-Peak-Stufe wird hart auf das Ceiling begrenzt. Das schützt den Ausgang, erzeugt aber zusätzliche Verzerrung, wenn die Gain-Stufe den Peak nicht vollständig fängt.

### Space
Stereo Width, Bass Mono und Balance sind echte Verarbeitung.
Reverb und Delay fehlen. Eine Attrappe darf nicht ergänzt werden.

### Gain Staging und Echtzeit
Puffer und Oversampling werden in `prepareToPlay` angelegt. Übergroße Host-Blöcke werden ohne Sample-Allokation geteilt. Parameter werden über atomare Rohwerte gelesen und geglättet. Denormal-Schutz ist gesetzt.
Die gemeldete Latenz enthält Oversampling, Clipper, Limiter-Lookahead, Kompressor-Lookahead und True-Peak-Verzögerung.

## Priorität

1. Gate: Sidechain, Soft Knee, Lookahead, Transientenöffnung. Standardwerte so wählen, dass die bisherige Latenz und das bisherige Gate-Verhalten erhalten bleiben, bis der Nutzer die neuen Werte setzt.
2. Kompressor: Peak-Hold und Transientenhaltung, ohne die bestehenden Parameter zu ändern.
3. De-Esser: relative Erkennung und Wide-Band, Standard bleibt die bisherige Split-Band-Absenkung.
4. EQ: Shelf-Q an den vorhandenen Q-Parameter koppeln und Typwechsel gleiten lassen. Kurve und DSP weiter aus derselben Funktion.
5. Saturation: Console, Hard Clip und Exciter nur hinter Index 4 anhängen.
6. Limiter: harte Nachbegrenzung durch eine Gain-Korrektur ersetzen, soweit die Messung das Ceiling hält.
7. Space: echtes Delay und echter Hall, standardmäßig aus. Bestehende Image-IDs bleiben.

Neue Parameter-IDs werden angehängt. Bestehende IDs werden nicht umbenannt und nicht gelöscht.
