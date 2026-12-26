# Presets und DSP 24.12.2026

Alle Werte stammen aus synthetischen Testsignalen unter Linux, nicht aus echten Mixen.

## Presets
- Sachliche Namen, die den Klang beschreiben. Die alten Namen sind weg; alte Projekte behalten ihre Reglerwerte, zeigen aber keinen Preset-Namen.
- Band 1 arbeitet in den Presets als Low Shelf bei 80 Hz, Band 6 als High Shelf bei 10 kHz. Jedes Preset hat eine eigene EQ-Kurve, Sättigung, Breite und Dichte.
- Klangabstand zweier Presets bei gleicher Lautstärke (Terzbänder, Effektivwert): vorher 0,2 bis 1,7 dB, jetzt 0,7 bis 5 dB.

## Zusammenspiel der Module
- Sättigung: Mix stand ab Werk auf 0 %, dadurch waren Drive, Typ und Höhen wirkungslos. Jetzt ist das Modul ab Werk aus und Mix steht auf 100 %. Einschalten wirkt sofort.
- Clipper Drive: tat unter der Ceiling nichts und machte darüber leiser (-9,7 auf -10,5 LUFS bei 12 dB). Jetzt ist es echter Gain in den Clipper. Der Clipper darf mit mehr Drive mehr von jeder Spitze nehmen (1,5 dB plus 0,4 dB je dB Drive, höchstens 6 dB), der Limiter bekommt nur den Rest. 3 dB Drive: -9,7 auf -8,0 LUFS.
- Limiter: Auto Release 35 bis 65 ms statt 45 bis 200 ms und nicht mehr langsamer bei tiefer Absenkung. Mehr Pegel macht dadurch kaum noch leiser: von +12 auf +20 dB 0,1 bis 0,2 LU Verlust.
- Limiter: Kick- und Bassspitzen werden zu 40 % vorab mit einem dynamischen Low Shelf (200 Hz, erste Ordnung) abgefangen, fest eingestellt, ohne Regler und ohne zusätzliche Latenz. Leise Höhen fallen unter harten Kicks weniger ab. Dafür verliert der Bass bei starkem Limiting etwa 2 dB gegenüber den Mitten. Attack ist dabei auf 16 ms begrenzt.
- Delta rechnet den Clipper Drive heraus.
- Keine neuen Parameter, keine neuen Regler.

## Alte Projekte
Engine-Version 4. Projekte mit älterer Version behalten das alte Verhalten von Clipper Drive und Limiter; drei Vergleichsfälle waren bitgleich.

## Anschlag gegen den rohen Mix (24.12.2026)
Manus Urteil im gleich lauten Vergleich: Der rohe Mix knallt besser als der Master. Gemessen an einem echten Rap-Mix, auf gleiche LUFS gebracht, Median der Einsätze: Energie der ersten 30 ms und Spitze, je Band, gegen den rohen Mix. Die Zahlen sind Rechenläufe unter Linux.

Ursachen:
- **Limiter:** "Neutral laut" lief bei -8,0 LUFS. Der Limiter nahm dort allein 0,9 dB Anschlagenergie und 1,4 dB Spitze.
- **EQ in "Kick betont":** Tiefen-Shelf plus Absenkung bei 250 Hz hoben den Nachklang des Basses (+1,8 dB) und senkten die Mitten (-2,8 dB). Der Anschlag sank um 1,1 dB.
- **Image:** Mono-Bass oder eine Bandbreite ungleich 100 drehte die Phase des ganzen Mittensignals. In "Dynamisch offen" kostete das 0,8 dB, in "Kick betont" bis 1,0 dB.

Änderungen:
- **Image (Engine 4):** Das Mittensignal bleibt unberührt. Die Breitenbänder ergeben zusammen exakt das Seitensignal (6 dB/Okt.), Mono-Bass ist ein Hochpass zweiter Ordnung auf der Seite. Alte Projekte rechnen wie bisher.
- **Presets:** Kompressor meist mit Attack 60 ms und Release 30 ms, mildere EQ-Kurven, niedrigerer Output.

| Preset | LUFS vorher | LUFS jetzt | Anschlag vorher | Anschlag jetzt |
|---|---|---|---|---|
| Neutral laut | -8,0 | -9,6 | -0,4 dB | +0,6 dB |
| Kick betont | -10,9 | -10,9 | -0,7 dB | +1,0 dB |
| Dicht und laut | -7,5 | -7,9 | -0,4 dB | +0,2 dB |
| Dynamisch offen | -10,7 | -10,7 | -0,9 dB | 0,0 dB |

Knapp unter dem rohen Mix bleiben Stimme präsent (-0,1 dB) und Breit und luftig (-0,3 dB), weil beide den Bass absenken.

Grenze mit "Neutral laut": bis etwa -9 LUFS liegt der Anschlag über dem rohen Mix, die Spitzen verlieren dort 0,9 dB. Bei -8,3 LUFS ist der Vorsprung weg, bei -8,0 LUFS fehlen 0,4 dB Anschlag und 1,7 dB Spitze.

## Presets mit Charakter (24.12.2026, 12:20 Uhr)
Ersetzt die Preset-Werte aus dem Abschnitt darüber. Manus Hörurteil zu der vorigen Fassung: "garkeine dynamik mehr und viel zu soft". Die Messung der ersten 30 ms hatte übersehen, dass der Kompressor mit offenem Sidechain auf jeden Basston reagierte und die Bewegung im Sub um 2,8 dB senkte.

- Sidechain-Hochpass jetzt bei 250 Hz, Ausnahmen: "Kick betont" (20 Hz, 40 % parallel) und "Warm und weich" (150 Hz, 60 % parallel).
- Stärkere EQ-Kurven und Breite je Preset, Sättigung mit Drive 7 bis 10 in "Dicht und laut", "Rau verzerrt" und "Warm und weich".
- Lautheit am Testmix zwischen -8,9 und -12,5 LUFS, damit der Limiter nicht den Charakter glattzieht.
- Klangabstand zum jeweils ähnlichsten Preset am Testmix: 0,6 bis 1,8 dB (Effektivwert über sechs Bänder und Breite). Am nächsten liegen "Neutral laut" und "Dicht und laut", die sich vor allem durch Sättigung und Dichte unterscheiden.

## Preset-Bank MASTERING (24.12.2026, 12:50 Uhr)
Vorgabe von Manu, ersetzt alle vorigen Preset-Namen und -Werte. Im Menü steht die Bank unter MASTERING.

| Preset | EQ | Kompressor | Sättigung | Clip Drive | LUFS am Testmix |
|---|---|---|---|---|---|
| Reference Neutral | linear | 1,5:1, sehr sanft | aus | 0 dB | -10,8 |
| Low-End Authority | Bassfokus | 2,5:1, 70 % parallel | Tape, leicht | 1,5 dB | -10,8 |
| Transient Precision | konturiert | 4:1, Attack 90 ms, 45 % parallel | minimal | 0,5 dB | -10,8 |
| Dynamic Integrity | fast neutral | 1,3:1 | minimal | 0 dB | -10,8 |
| Spectral Balance | ausgewogen | 1,8:1 | aus | 0 dB | -10,7 |
| Harmonic Density | warme Mitten | 2,5:1, 70 % parallel | Röhre, deutlich | 2 dB | -10,8 |
| Presence Definition | Präsenz | 1,8:1, 80 % parallel | minimal | 0,5 dB | -10,8 |
| Controlled Impact | straff | 3:1, 60 % parallel | Transistor, moderat | 3,5 dB | -10,8 |
| High-Frequency Refinement | Höhen | 1,5:1 | Tape, leicht | 0 dB | -10,8 |
| Maximum Density | kontrolliert | 4:1, 60 % parallel | Transistor, moderat | 4 dB | -8,7 |

Gain Matching: Neun Presets liegen am Testmix innerhalb von 0,1 LU. Maximum Density bleibt absichtlich rund 2 LU lauter, weil Lautheit sein Zweck ist. Mit anderem Material verschieben sich die Werte.
