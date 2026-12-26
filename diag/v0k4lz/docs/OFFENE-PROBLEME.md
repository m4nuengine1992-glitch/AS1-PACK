# Offene Probleme

- Der Build mit neuer Kopfzeile und Stereo-Feld wurde als Modul geladen, aber nicht in FL Studio. FL Studio 2026 läuft seit 22:59. Die installierte VST3-Datei ist gesperrt: Stand 21:43:10, 11771392 Bytes. Der neue Build hat 11777024 Bytes, Zeit 23:24:44.
- Peak-Hold der Meter wurde in der Oberfläche gebaut. Ein zeitlicher Hold-Abfall wurde nicht mit einer eigenen Sonde gemessen.
- Analyzer-Stabilität mit Rap- und Sprachmaterial wurde nicht gehört. Die FFT-Proben nutzen Sinustöne.
- Host-Scan in Cubase, Studio One und Reaper steht aus.
- pluginval ist nicht installiert und wurde nicht ausgeführt.
- Hörtest mit echtem Gesang steht aus.
- Intermodulation, Stereo-Korrelation und THD bei 44,1 / 96 / 192 kHz wurden nicht gemessen.
- Delay-Sync wurde nicht gegen ein Host-Tempo gemessen.
- Die adaptive Gate-Schwelle wurde nicht gegen ein Rauschsignal gemessen.
- Das Settings-Overlay mit den neuen Reglern wurde gebaut, aber nicht visuell geprüft.
- Der Kompressor-Detektor läuft weiter auf der Basisrate. Peak-Hold und Interpolation ersetzen kein volles Detektor-Oversampling.
- Exciter bei 1 kHz erzeugt wenig THD, weil das Tiefband weitgehend stehen bleibt. Das ist gemessen, kein Hörurteil.
- Der Hall ist ein Comb/Allpass-Algorithmus. Ein Vergleich mit einem Referenzhall wurde nicht gemacht.
- Dither, Monitor und Loudness Target bleiben in der DSP und sind in der Vocal-Oberfläche ausgeblendet. Das Stereo-Image-Modul ist sichtbar und zeigt das gemessene Ausgangsfeld.
- Die Factory-Presets sind an einer einzigen Rap-Vocal-Aufnahme gemessen (-20,7 LUFS, Spitze 0 dBFS). Andere Stimmen und Pegel sind nicht gemessen, ein Hörtest steht aus.
