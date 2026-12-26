# VOK4LZ DSP

Signalkette: Input Gain, Gate, 6-Band-EQ, Kompressor, De-Esser, Delay und Reverb, Saturation, Stereo Image, Clipper, True-Peak-Limiter, Output Gain, Chain Mix.

Delay und Reverb liegen vor Saturation, Clipper und Limiter. Sind beide aus oder steht der Mix auf 0, bleibt das Signal unverändert.

Bestehende Parameter-IDs bleiben. Neue IDs: `gateScFreq`, `gateLookahead`, `gateKnee`, `gateAdaptive`, `compTransient`, `deEssWide`, `deEssAdaptive`, `deEssHigh`, `delayOn`, `delayTime`, `delayFeedback`, `delayMix`, `delaySync`, `delayTone`, `delayDuck`, `reverbOn`, `reverbDecay`, `reverbMix`, `reverbDamp`, `reverbPredelay`, `reverbWidth`, `reverbDiff`.

## Gate

Peak/RMS-Detektor, Hysterese, Hold, Range, Stereo-Link. Sidechain-Hochpass ab 20 Hz, Standard 20 Hz lässt den Detektor vollbandig. Soft Knee 0 dB bleibt das bisherige harte Öffnen. Lookahead 0 ms ändert die Latenz nicht. Ein Lookahead über 0 ms verzögert das Audio und geht in die gemeldete Latenz ein. Eine Transiente über der Schließschwelle öffnet das Gate schneller. Adaptive öffnet höchstens am gesetzten Threshold und kann den Öffnungspunkt an den gemessenen Boden anlehnen.

## Kompressor

Lookahead 1,5 ms. Peak, RMS oder Blend. Der Peak-Detektor nimmt den Momentanwert, den Mittelwert zum vorherigen Sample und einen kurzen Peak-Hold. `compTransient` 0 lässt die Attack unverändert. Höhere Werte verlangsamen die Attack, wenn der Crest-Faktor hoch ist.

## De-Esser

Bewegliches High-Shelf, ohne Absenkung bitgenau neutral. Nur die Erkennung läuft über einen Hochpass vierter Ordnung, standardmäßig mit absolutem Pegel. `deEssWide` senkt das ganze Band. `deEssAdaptive` verlangt zusätzlich einen hohen Hochbandanteil gegenüber dem Gesamtpegel. `deEssHigh` unter 11,9 kHz begrenzt die Erkennung nach oben.

## Equalizer

Kurve und DSP nutzen `EqResponse.h`. Shelf-Q folgt dem Band-Q. Bei Q 0,707 entspricht die Shelf-Formel der bisherigen festen Steigung. Ein Typwechsel gleitet die Koeffizienten, statt sie hart zu setzen. Die gezeichnete Kurve ist die Summe derselben Bandantworten, die der Audio-Pfad anwendet.

## Analyzer

Eingang und Ausgang liegen in einem Ring von 8192 Samples. Die FFT hat 16384 Punkte. Das Fenster ist 2048, 4096 oder 8192 Samples, Standard 4096. Die Anzeige ist logarithmisch von 20 Hz bis 20 kHz und folgt nur echtem Audio, wenn der Editor offen ist.

## Saturation

4-fach Oversampling. Indizes 0 bis 4 bleiben Tube, Tape, Transistor, Soft Clip und Harmonics. Index 5 Console, 6 Hard Clip, 7 Exciter. Exciter lässt das Tiefband weitgehend stehen und sättigt das Hochband.

## Limiter

Lookahead, Oversampling, True-Peak-Stufe. Die True-Peak-Stufe hält das Minimum über den Lookahead und mittelt es, die Absenkung ist eine Rampe. Ein harter Schnitt am Ende bleibt nur als Notbremse.

## Space

Delay: Zeit, Feedback, Mix, Tone, Ducking, optionale Host-Synchronisation auf eine halbe Note, leichte Stereo-Modulation.
Reverb: Predelay, Decay, Damping, Diffusion, Width. Algorithmus aus Comb- und Allpass-Stufen.
Standard: Delay aus, Reverb aus, beide Mixe 0.

## Echtzeit

Delay- und Hallpuffer entstehen in `prepareToPlay`. Der Audio-Callback allokiert nicht. Gate-Lookahead meldet die Latenz über denselben Message-Thread wie die Limiter-Attack.
