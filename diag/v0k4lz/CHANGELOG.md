# Changelog

## 2026-12-24 Zehn neue Factory-Presets

- Die neun bisherigen Presets sind durch zehn Klangprofile ersetzt: Reference Neutral, Precision Focus, Low-Mid Density, Presence Enhanced, Dynamic Control, Harmonic Texture, Transient Definition, Smooth Contour, Forward Density, Maximum Intelligibility.
- Jedes Profil hat einen eigenen EQ, eine eigene Kompression und eine eigene Sättigung. An drei trockenen Takes auf rund -14 LUFS gepegelt.
- Keins der zehn nutzt Delay, Reverb oder Stereo-Verbreiterung.
- Neue Preset-Nummern F11 bis F20. Sessions auf F1 bis F10 behalten ihren Klang und zeigen kein Preset an, alte Favoriten fallen weg.

## 2026-12-24 Sauberer Signalweg

- Oversampling linearphasig (FIR statt IIR). Im Leerlauf kommt die Stimme so heraus, wie sie hineingeht, MIX löscht keine Höhen mehr aus. Latenz bei 48 kHz 320 statt 265 Samples.
- De-Esser als bewegliches High-Shelf statt Frequenzweiche. Ohne Absenkung bleibt das Signal unverändert.
- Clipper ohne umschaltenden DC-Filter und ohne ADAA. Beides hat beim Ein- und Ausstieg Sprünge erzeugt.
- Limiter: Das harte Abschneiden vor der True-Peak-Stufe ist raus, die True-Peak-Stufe fährt ihre Absenkung als Rampe statt als Sprung. Eine Haltezeit von 6 ms verhindert, dass die Absenkung bei tiefen Stimmen jeder einzelnen Schwingung folgt und verzerrt.
- Saturation: Tube, Tape, Soft Clip und Hard Clip verlieren oben keine Höhen mehr. Tape dämpft die Höhen nicht mehr zusätzlich.
- Neuer Test `purity_check`.
- Werte der Presets neu abgestimmt, Reihenfolge unverändert. Ziel ist die Tonbalance eines Großmembranmikrofons: Loch zwischen 800 Hz und 2,5 kHz gefüllt, Spitze bei 4 bis 5 kHz breit abgesenkt, Höhenanhebung kleiner und weiter oben.
- Presets umbenannt: Dicke Eier heißt Warm, Stahlbeton Tight, Frontal Upfront, Bunker Dark, Breitseite Wide, Flutlicht Bright, Nachbrenner Delay Throw, Abriss Aggressive, Starkstrom Distorted. Die Überschriften Lead und Brutal heißen Verse und Distortion. Megafon ist gestrichen, es bleiben neun Presets. Sessions auf Megafon behalten ihren Klang und zeigen kein Preset an. Gespeicherte Sessions und Favoriten hängen an der Nummer und bleiben gültig.
- Weniger Raum: Gate schließt früher, Grundkompression 3:1 statt 4:1 mit längerem Release, weniger Hall in Wide und Bright.

## 2026-12-24 Wave und Spektrum
- Kompressor- und De-Esser-Kurve aus der Stimmanzeige entfernt, Wellenform größer.
- Nur die Spitzen der Zischlaute sind dunkelrot getönt (Anteil über 5 kHz).
- Gunmetal statt Stahl, Bedienelemente und Skalen orange, Displayschrift weiß, Kasten um Input/Mix/Output entfernt.
- EQ-Spektrum mit 1536 Bändern ohne Glättung, Analysefenster 8192.

## 2026-12-24 Neue Anzeigen

- Stimme: Wellenform aus echten höchsten und tiefsten Samples mit hellem Durchschnittspegel. Kompressor und De-Esser laufen als eigene Kurven mit dB-Skala darüber und darunter.
- EQ: Spektrum mit 384 statt 128 Bändern, Eingang als dunkle Fläche statt Linie, dünne Kurve, kleine Ringe mit Zahl daneben. Die Höhen sind nur in der Anzeige um 3 dB pro Oktave angehoben.
- Ausgangspegel als durchgehender Balken. Die schräge Glasspiegelung ist raus.

## 2026-12-23 Neue Factory-Presets

- Alle zehn Factory-Presets sind ersetzt. Lead: Dicke Eier, Stahlbeton, Frontal, Bunker. Hook: Breitseite, Flutlicht, Nachbrenner. Brutal: Abriss, Starkstrom, Megafon.
- Die Werte sind an einer echten Rap-Vocal-Spur gemessen: weniger Mulm um 270 Hz, mehr Mitten um 1 bis 3 kHz, Kompression, Sättigung und Gate auf den Pegel der Spur gesetzt, Ausgang um -14 LUFS.
- Delay und Reverb sind in Breitseite, Flutlicht, Nachbrenner und Bunker aktiv. Delay folgt dem Host-Tempo.
- Die Tests EqDrag und OutputPreset stürzen unter Windows nicht mehr mit einem Stack-Überlauf ab.
- Namen und Werte stehen in `Source/FactoryPresets.h`. Die IDs F1 bis F10 bleiben: Alte Projekte behalten ihre Reglerwerte, zeigen aber den neuen Namen.

## Steel interface

- New steel faceplate. The input level meter is gone, every main control sits on one page, fine controls are behind Details.
- Voice display, EQ and output meter show measured data from the running chain.
- Values can be typed in. Double-click returns to the loaded preset. Tooltips work.
- EQ band 1 can be a low cut and band 6 a high cut.
- EQ points stay under the mouse, do not move each other and no longer jump on a click. Shift moves finely, Alt-drag sets Q. Points sit firmly, run straight and catch at 0 dB. Bands 2 to 5 start narrower (Q 1.4). A cut only moves sideways and starts flat. Every band shows its own shadow, over a fixed 0 dB line.
- The voice display is measured before the de-esser, which only shows as a narrow red core.
- Factory presets are remembered when the project is reopened.
- tools/build.cmd builds from the project folder.

## 2026-12-20 Kopfzeile und Stereo-Feld

- Die Kopfzeile ist dreiteilig: links das unveränderte M4NU-Logo mit VOK4LZ und der Unterzeile VOCAL PROCESSING SYSTEM, in der Mitte die Preset-Sektion, rechts UNDO, REDO, DEL, BYP und SET.
- Die Preset-Sektion zeigt den Namen groß, Vor/Zurück, die Dropdown-Auswahl, FAV, SAVE und AS. Ungespeicherte Änderungen erscheinen als EDITED.
- Die globalen Tasten haben dieselbe Größe 48×26 und denselben Abstand.
- Das Stereo-Image-Modul zeigt ein perspektivisches Messfeld mit Achsen L/R und +M/−M, konzentrischen Orientierungslinien und den Anzeigen CORR, M/S, WIDTH und PHASE.
- Die Spur und die Anzeigen kommen aus dem echten Stereo-Ausgang. Width und Bass ändern das gemessene Feld. Es gibt keine simulierte Stereo-Bewegung.
- Parameter-IDs, Presets, Undo/Redo, Save/Delete, Global Bypass und die Stereo-DSP bleiben.

## 2026-12-20 EQ, Analyzer und Metering

- Der EQ-Graph reicht weiter nach links. Der linke Plot-Abstand ist 20 Pixel, die Frequenzbeschriftungen bleiben innerhalb des Graphen.
- Der Analyzer nutzt 128 logarithmische Bänder aus der echten FFT. Eingang und Ausgang sind getrennt gezeichnet, Peak-Hold fällt kontrolliert ab.
- Die FFT-Größe bleibt 2K, 4K oder 8K. Die Glättung ist frequenzabhängig und lässt hohe Frequenzen detaillierter.
- Input- und Output-Meter zeigen L/R, Peak, RMS, Peak-Hold und Clipping. Die Farben folgen dem Pegel: Grün, Amber ab -18 dB, Rot ab -6 dB.
- Peak-Hold ist über die Taste unter dem Input-Meter auf 1 s, 2 s oder unendlich stellbar.
- Gate, Kompressor und De-Esser zeigen die gemessene Gain Reduction mit einer Skala bis 18 dB.
- Parameter-IDs, Presets und die Signalkette bleiben.

## 2026-12-20 Premium-Oberfläche V4

- Die Kopfzeile zeigt das unveränderte M4NU-ENGINE-Logo und daneben V0K4L über CH4IN.
- Die Preset-Sektion sitzt als eigene Metallfläche in der oberen Navigation. Sichtbar sind der Preset-Name, Vor/Zurück, Favorit, Save, Save As und Delete.
- Die vorhandene Preset-Logik bleibt: Factory-IDs 1 bis 10, User-Presets ab 100, Dateien `*.mnupreset` unter `%APPDATA%\M4NU\VOK4LZ\Presets`.
- Save überschreibt ein gewähltes User-Preset. Save As fragt immer nach einem Namen. Factory-Presets öffnen bei Save den Save-As-Dialog.
- Vor und Zurück laufen durch Factory- und User-Presets. Kategorien sind Init, Clean, Character, Forward und User.
- Favoriten stehen in `favorites.txt` neben den Presets und ändern das `.mnupreset`-Format nicht.
- Geänderte Parameter gegenüber dem geladenen Preset zeigt die Sektion als EDITED.
- Der EQ-Graph ist 587 Design-Pixel hoch. Kurve, FFT, Bandpunkte und die Bedienelemente darunter bleiben an die bestehende DSP gebunden.
- DYNAMICS, TONE, SPACE und CHARACTER sind neu proportioniert. Die untere Leiste hat größere Metallregler für INPUT, GATE, COMP, DE-ESS, WET und OUTPUT.
- Parameter-IDs, Signalkette und VST3-Kennungen bleiben.

## 2026-12-20 Oberfläche

- Die Signalflussleiste unter der Kopfzeile ist entfernt. Die vier Hauptmodule sitzen höher, der EQ-Graph ist höher.
- Gate und De-Esser haben dieselbe Schalterzeile und dieselbe Aufteilung mit drei Reglern oben und zwei darunter.

## 2026-12-20 EQ-Oberfläche

- Das TONE-Modul zeigt einen großen EQ-Graphen mit logarithmischer Achse von 20 Hz bis 20 kHz und -18 dB bis +18 dB.
- Regionen SUB, LOW, LOW MID, MID, HIGH MID, HIGH und AIR sind beschriftet.
- Die Kurve folgt weiter `EqResponse.h`. Bänder lassen sich im Graphen ziehen, per Rad im Q ändern, per Doppelklick zurücksetzen und per Rechtsklick schalten.
- Die Bandleiste zeigt Frequenz, Gain, Q, Typ und ON.
- Der Analyzer nutzt echte Eingangs- und Ausgangsdaten, Peak-Hold, Frequenzglättung und die Fenster 2K, 4K und 8K.
- Parameter-IDs, Presets und die Signalkette bleiben.

## 2026-12-20 DSP-Upgrade

- Gate: Sidechain-Hochpass, Soft Knee, Lookahead, Transientenöffnung und optionale adaptive Schwelle. Standard-Lookahead 0 ms, Standard-Knee 0 dB, Sidechain 20 Hz.
- Kompressor: interpolierter Peak und Peak-Hold. `compTransient` verlangsamt die Attack bei hohem Crest-Faktor. Standard 0.
- De-Esser: Wide-Band, relative Erkennung und obere Erkennungsgrenze. Standard bleibt Split-Band.
- EQ: Shelf-Q folgt dem Band-Q. Typwechsel gleitet die Koeffizienten.
- Saturation: Console, Hard Clip und Exciter hinter den bisherigen Indizes 0 bis 4.
- Limiter: Überschreitungen werden auf das Ceiling skaliert.
- Space: echtes Delay und echter Hall, standardmäßig aus. Image-Parameter bleiben.
- Settings öffnet die neuen Gate-, De-Esser-, Delay- und Reverb-Regler.

## 2026-12-20

- Gate: Peak/RMS-Detektor, Hysterese, Hold, Range und rücklauffreie Abschaltung.
- De-Esser: Linkwitz-Riley-Weiche, Attack und Release. Ausschalten blendet die Absenkung zurück.
- Kompressor: einstellbares Knee, Makeup Gain und Detektion Peak, RMS oder Blend.
- EQ: Low Shelf und High Shelf sind an den vorgesehenen Bändern wählbar. Frequenz, Gain und Q gleiten, das Modul blendet beim Schalten.
- Saturation: Soft Clip und Harmonics ergänzt. Tube, Tape und Transistor behalten ihre bisherigen Indizes. Ein- und Ausschalten blendet den Mix.
- Chain Mix, Ausgangs-Clipping-Anzeige, Gate Link und Hysterese in der Oberfläche.
- Host-Blöcke größer als der vorbereitete Puffer werden ohne Allokation im Audio-Callback in vorbereiteten Stücken verarbeitet.
- Fehlende Parameter in älteren Sessions und User-Presets werden auf den Standardwert gesetzt.
- Speichern eines vorhandenen User-Preset-Namens überschreibt die Datei. Der Speicherdialog nennt das Überschreiben. Löschen bleibt erhalten.
- Integrated Loudness schreibt in einen festen Ring. True-Peak-Messung und Compare-Puffer vergrößern sich im Audio-Callback nicht mehr.
- Eine geänderte Limiter-Attack meldet die Latenz nicht mehr aus dem Audio-Callback.
- Oberfläche: kalte Stahlflächen, harte Kanten, eigene Regler und sichtbare Vocal-Kette.
