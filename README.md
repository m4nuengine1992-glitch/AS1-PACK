# AS1

Digital Audio Workstation für Windows 10 (ab Version 1607), 64 und 32 Bit. Aufnahme, Schnitt, Beat-Produktion, Mix und Export in einem Programm.

## Bauen

Nötig: Visual Studio 2022 (Desktopentwicklung mit C++) und CMake 3.22 oder neuer. JUCE wird unter `C:\safe\Juce\JUCE` gesucht (oder über `JUCE_DIR`), sonst in Version 9.0.7 geladen.

`tools\build.cmd` baut beide Versionen, lässt die Prüfungen laufen und legt die Programme in `out\` ab.

Den Installer für 64 und 32 Bit macht NSIS aus `tools/installer.nsi` (Aufruf steht oben in der Datei). Er braucht keine Admin-Rechte und lässt Projekte und Einstellungen unverändert.

## Bedienung

| Taste | Funktion |
| --- | --- |
| Leertaste | Play / Stopp |
| R | Aufnahme auf allen aufnahmebereiten Spuren |
| P | Retake |
| Strg+L | Loop |
| Pos1 | Zum Anfang |
| S | Clip am Abspielkopf teilen (auf Audiospuren, sonst über das Kontextmenü) |
| Entf | Clips löschen |
| Strg+C / Strg+X / Strg+V | Kopieren / Ausschneiden / am Abspielkopf einfügen |
| Strg+M / Strg+J | Clips stummschalten / konsolidieren |
| Strg+A | Alles auswählen |
| Strg+D | Auswahl duplizieren |
| Strg+Z / Strg+Y | Rückgängig / Wiederholen |
| Strg+Alt+Z | Verlauf: alle Bearbeitungsschritte als Liste |
| Strg+S / Strg+O / Strg+I / Strg+E | Speichern / Öffnen / Importieren / Exportieren |
| F1 | Tastenkürzel anzeigen und ändern |
| F2 / F3 / F4 / F5 | Arbeitsschritt Song / Beat / Vocals / Mix |
| F7 / F8 / F9 | Lyrics / Browser / Mixer |
| F | Gesamten Song anzeigen (auf Audiospuren) |
| Strg+Mausrad / Umschalt+Mausrad | Zoom / horizontal scrollen |

### Aufbau

Die Oberfläche ist in vier Arbeitsschritte geteilt, umschaltbar oben in der Mitte oder mit F2 bis F5. Unter Beat und Vocals liegt der gesamte Song als Streifen am unteren Rand: Ein Klick auf einen Songteil setzt den Abspielkopf, ein Klick auf eine Spur öffnet sie im passenden Schritt.

- **Song:** Arrangement mit allen Spuren und der Audiobearbeitung. Die Höhe einer Spur ändert Ziehen an der Unterkante ihres Spurkopfs, mit Umschalt für alle Spuren dieser Art, ein Doppelklick dort setzt sie zurück. Alt+Mausrad ändert alle Audiospuren zusammen. Ein Doppelklick auf einen Clip öffnet ihn unter Beat oder Vocals.
- **Beat:** Links das Step-Raster der Drums, eine Zeile je Sound. Klicken setzt oder löscht einen Step, horizontales Ziehen setzt mehrere, vertikales Ziehen auf einem Step ändert die Velocity, Rechtsklick öffnet Velocity, Roll und Wahrscheinlichkeit. Ein Klick auf den Namen wählt den Sound aus und spielt ihn ab, `M` und `S` daneben schalten ihn stumm oder solo. `Pegel` und `Tonhöhe` unter dem Raster gelten für den ausgewählten Sound. `A` bis `D` über dem Raster wählen die Pattern-Variante des Clips. Alle Clips einer Spur mit derselben Variante teilen ihren Inhalt, eine unbenutzte Variante beginnt als Kopie. Rechtsklick kopiert, leert oder löst eine Variante, unter Song steht die Auswahl im Kontextmenü der Clips. Rechts das Raster des ausgewählten Instruments mit den Tönen der Tonart. Ein weiterer Klick auf den gewählten Spurnamen wechselt Instrument oder Kit. `+` neben den Taktnummern hängt einen leeren Takt an, mit Strg den wiederholten Inhalt. Der Trenner zwischen Drums und Instrument lässt sich ziehen. `Editor` öffnet Step-Sequencer, Piano Roll und Klangeditor.
- **Vocals:** Eine Zeile je Takt mit Wellenform, Lyrics und Takes. Strg+Mausrad ändert die Höhe der Zeilen. Ein Klick auf ein Wort wählt es aus, `Timing` und `Pegel` gelten nur für dieses Wort. Ein Doppelklick bearbeitet die Zeile, die Nummern rechts wählen den Take. `Retake ab hier` nimmt ab der aktuellen Zeile neu auf. Die Zuordnung der Wörter beruht auf den erkannten Transienten und kann abweichen.
- **Mix:** Oben die Spuren, darunter links die Mixerkanäle: der Master und ein schmaler Kanal je Spur mit Pan, Fader, Pegelanzeige, Stumm und Solo. Die Spurköpfe zeigen neben den Kanälen nur Name, Takes, Eingang und Aufnahmebereitschaft. Rechts stehen Plugins, Sends, Ausgang und Automation des ausgewählten Kanals, dazwischen die Piano Roll mit dem Pattern der ausgewählten Instrumentenspur. `Piano Roll` und `Drumpad` in der Leiste darüber blenden beide ein und aus. `A` bis `D` in derselben Leiste sind vier Mixe desselben Songs: Ein Klick schaltet Pegel, Pan, Stumm, Sends und Plugin-Einstellungen um, auch während der Wiedergabe. Ein unbenutzter Mix beginnt als Kopie, Rechtsklick kopiert den aktuellen Mix oder löscht. Automation, Solo und die Reihenfolge der Plugins gelten für alle Mixe. Ein Plugin, das in einem Mix neu dazukommt, steht in den anderen auf Bypass. `Referenztrack laden` daneben legt einen fertigen Song zum Vergleich ins Projekt: `Referenz` schaltet bei laufender Wiedergabe zwischen Mix und Referenztrack um, ein Klick in die Wellenform setzt die Startstelle, `Pegelausgleich` stellt ihn auf die Lautheit des Mix ein. Gelesen werden höchstens die ersten 8 Minuten. Der Referenztrack wird nicht exportiert und nicht in den Projektordner kopiert.

`Datei`, `Aufbau`, `Klassisch` schaltet auf die Ansicht mit Arrangement, Editor und Mixer in einem Fenster um. Neue Projekte beginnen in C-Moll, die Tonart steht über dem Raster und in der Piano Roll.

### Ansicht anpassen

Jeder Arbeitsschritt hat eine eigene Anordnung, die beim nächsten Start wieder da ist. `Ansicht` in der unteren Leiste zeigt alle Elemente: Spuren, Mixerkanäle, Plugins und Sends, Piano Roll, Drumpad, Beat-Raster, Vocals, Songübersicht und Browser. Jedes lässt sich in jedem Schritt ein- und ausblenden.

- **Verschieben:** Titelleiste ziehen. Am Rand eines anderen Elements dockt es dort an, in dessen Mitte tauschen beide den Platz, ganz am Rand der Arbeitsfläche nimmt es die ganze Seite ein. Die markierte Fläche zeigt das Ziel.
- **Größe:** Trenner zwischen den Elementen ziehen, Doppelklick teilt gleichmäßig.
- **Ausblenden:** `×` in der Titelleiste oder unter `Ansicht`. Die Titelleisten selbst lassen sich dort abschalten.
- **Vorlagen:** `Als Vorlage speichern` sichert die Anordnung des aktuellen Schritts unter einem Namen, `Vorlagen` lädt sie in jedem Schritt und jedem Projekt. Die Dateien liegen in `Musik\M4NU DAW\Ansichten`.
- **Zurücksetzen:** `Anordnung zurücksetzen` stellt die Standardansicht des Schritts her.

Im klassischen Aufbau stehen die Elemente fest.

### Projektstart

Das Startfenster bietet vier Einstiege: Vocals auf einen vorhandenen Beat aufnehmen, Vocals ohne Beat aufnehmen, einen Beat erstellen oder ein Projekt öffnen. Der Pegeltest daneben prüft Eingang und Aussteuerung des Mikrofons. Das Fenster lässt sich deaktivieren und ist über `Datei` jederzeit erreichbar. Beim ersten Beat in einem leeren Projekt erkennt AS1 das Tempo und richtet den Beat am Raster aus. Rückgängig verwirft nur diese Anpassung.

### Aufnahme

- **Takes:** Jede Aufnahme bleibt erhalten. Im Loop entsteht je Durchgang ein Take. Die Schaltfläche T im Spurkopf öffnet die Takes: Ziehen über einen Bereich übernimmt ihn in den Comp, ein Doppelklick den ganzen Take, ein Rechtsklick öffnet das Menü.
- **Retake (P):** Beendet die laufende Aufnahme als Take, springt zum betroffenen Takt zurück und nimmt nach einem Pre-Roll neu auf. Der Einstieg wird in die nächste Sprechpause gelegt. Erneutes Auslösen im Pre-Roll springt einen Takt weiter zurück. Bei gestoppter Wiedergabe beginnt Retake am Abspielkopf. Rechtsklick auf die Schaltfläche: Pre-Roll von 1, 2 oder 4 Takten.
- **Punch:** Aufnahme nur im markierten Bereich. Der Bereich wird mit der rechten Maustaste im Lineal festgelegt und gilt auch für den Loop.
- **Lyrics (F7):** Eine Zeile je Takt. Mehrzeiliger Text wird beim Einfügen auf die Takte verteilt. Bei Wiedergabe und Aufnahme werden die aktuelle und die folgende Zeile angezeigt. Die Zeilen sind an ihren Songteil gebunden.
- **Überwachung:** Fehlendes Eingangssignal, Übersteuerung und fehlender Speicherplatz werden in der Statuszeile gemeldet. Bei vollem Datenträger stoppt die Aufnahme, bereits aufgenommenes Material bleibt erhalten.

### Arrangement

- **Songteile:** Ziehen im Streifen über dem Lineal legt einen Songteil an. Verschieben bewegt den Inhalt aller Spuren, mit Strg entsteht eine Kopie. Ziehen an den Rändern ändert nur die Markierung.
- **Verknüpfte Kopien:** Über das Kontextmenü oder Strg+Umschalt+Ziehen. Änderungen an Clips, Noten und Takes gelten für alle verknüpften Teile. Automation bleibt je Teil unabhängig. Eine abweichende Länge oder `Verknüpfung lösen` hebt die Verknüpfung auf.
- **Spuren:** Das Kontextmenü im Spurkopf enthält Duplizieren, Farbe, Gruppe und Einfrieren. Gruppen sind zugleich Ordner und Mischbus. Spuren lassen sich durch Ziehen umsortieren.
- **Einfrieren:** Rendert die Spur und entlädt ihre Plugins. Lautstärke, Pan und Sends bleiben regelbar. Bearbeitung oder Aufnahme hebt das Einfrieren auf.
- **Tempospur (T):** Klicken und Ziehen setzt Tempowechsel, Doppelklick öffnet die Werteingabe, Rechtsklick Taktart und Löschen. Strg+Ziehen an einer Taktlinie im Lineal richtet das Raster an der Aufnahme aus, mit Umschalt einschließlich aller folgenden Takte. Aufnahmen bleiben unverändert.
- **Tempo aus Vocals (G):** Erzeugt eine Tempospur aus Vocals, die ohne Metronom aufgenommen wurden, automatisch über `Tempo erkennen` oder manuell über `Tap-Tempo`. `Takt −1`, `Takt +1`, `½ Tempo` und `2x Tempo` korrigieren das Ergebnis. Der Regler von `Fest` bis `Variabel` bestimmt, wie genau das Raster der Aufnahme folgt.
- **Groove (K):** Zeitversatz bis ±50 ms je Spur, bei Drum-Spuren zusätzlich je Gruppe. Clips und Noten bleiben im Raster.

### Audiobearbeitung

- **Clips:** Ziehen verschiebt, Ziehen am Rand kürzt, die Punkte in den oberen Ecken setzen Fades. Alt deaktiviert das Raster vorübergehend. Mehrere Clips werden mit einem Auswahlrahmen oder mit Strg+Klick markiert.
- **Clip-Funktionen:** Stummschalten, Lautstärke, Normalisieren auf −1 dB, Umkehren und Konsolidieren. Originaldateien bleiben unverändert.
- **Crossfades:** Überlappende Audio-Clips werden automatisch überblendet. `Automatische Crossfades` im Kontextmenü schaltet dies projektweit ab.
- **Präzision:** Der Zoom reicht bis auf einzelne Samples. Umschalt+Ziehen im Clip verschiebt nur den Inhalt (Slip). Alt+Pfeiltaste verschiebt um 1 ms, mit Umschalt um 10 ms, Strg+Pfeiltaste um ein Sample.
- **Clip-Automation (V):** Lautstärkeverlauf im Clip. Klicken setzt Punkte, Rechtsklick löscht sie. Umschalt+Klick wählt eine ganze Silbe oder einen Schlag.
- **Timing (B):** Zeigt erkannte Transienten. Ziehen verschiebt einzelne Silben oder Schläge. Das Kontextmenü enthält Audio quantisieren, Timing angleichen, Phase prüfen und Polarität umkehren.
- **Time-Stretch:** Loops an das Projekttempo anpassen, Clips dem Tempo folgen lassen, Tonhöhe ändern. Umschalt+Ziehen am rechten Rand dehnt frei.
- **Spektrogramm und Reparatur (N):** De-Click, Mouth De-Click und De-Hum sowie Reparieren, Absenken und Löschen einer rechteckigen Auswahl. Jede Bearbeitung erzeugt eine neue Datei.

### Beats

1. `+ Spur` und Drums, Synth oder Sampler wählen.
2. Step-Sequencer: Klicken oder Ziehen setzt Steps, Rechtsklick öffnet Velocity, Roll und Wahrscheinlichkeit.
3. Piano Roll: Klicken setzt Noten, Ziehen bestimmt die Länge, Rechtsklick löscht, Strg+Ziehen markiert. Pfeiltasten verschieben, mit Umschalt um eine Oktave.
4. Werkzeuge: Skala, Akkorde, Quantisieren, Swing, Roll, Wahrscheinlichkeit, Arpeggio, Humanize, MIDI-Import und -Export.
5. `Tastatur als MIDI`: Auf Synth- und Sampler-Spuren sind A bis L die weißen und W E T Z U O P die schwarzen Tasten, Komma und Punkt wechseln die Oktave. Drums liegen auf 1234, QWER, ASDF und YXCV. Aufnahme dort mit Strg+R. MIDI-Keyboards werden beim Anschließen erkannt.
6. Loop-Aufnahmen ergänzen das Pattern bei jedem Durchgang. `Eingabequantisierung` richtet eingespielte Noten am Raster aus.
7. Patterns werden durch Ziehen am rechten Rand wiederholt. Audio-Clips lassen sich in einen Sampler laden oder auf 16 Pads aufteilen.
8. Der Browser (F8) durchsucht Samples, Kits und Sounds, mit Vorhören und Favoriten.

Piano Roll im Einzelnen:

- **Instrument in der Piano Roll:** Die Schaltfläche links oben wechselt den Sound der Spur, die Noten bleiben. Zur Wahl stehen Synth-Presets, einzelne Drum-Sounds, Samples, eigene Sounds und Plugins. Samples und Sounds lassen sich auch in die Piano Roll ziehen. Auf Drum-Spuren legt `Sound als eigene Spur in die Piano Roll` für einen einzelnen Sound eine Spur an.
- **Länge in der Piano Roll:** Den Griff am Pattern-Ende im Lineal ziehen, bis 64 Takte. Mit Strg wird der Inhalt wiederholt, mit Alt rastet er auf Zählzeiten. Ein Klick hinter dem Ende verlängert das Pattern bis dorthin.
- **Ansicht der Piano Roll:** Strg+Mausrad zoomt, Umschalt+Mausrad scrollt, Doppelklick auf das Lineal zeigt das ganze Pattern. In der klassischen Ansicht lässt sich die Höhe des Editors am Trenner ziehen.

### Mix

- **Plugins:** Das Menü zeigt eine kurze Auswahl: EQ, Kompressor, Limiter, Hall, Delay, Pitch & Formant, Sättigung, De-Esser und die integrierten Instrumente. Alles Weitere liegt unter `Datei`, `Plugins`: `Alle integrierten Plugins anzeigen` blendet rund 30 weitere Effekte ein, `Installierte VST3-Plugins anzeigen` die Plugins des Rechners.
- **Plugin-Ordner:** VST3-Dateien in `Musik\M4NU DAW\Plugins\64 Bit` oder `32 Bit` erscheinen direkt in der kurzen Auswahl. Der Ordner wird bei jedem Start und über `Plugin-Ordner neu einlesen` geprüft. Projekte mit ausgeblendeten Plugins laden unverändert.
- **Bitbreite:** Die 64-Bit-Version lädt 64-Bit-Plugins, die 32-Bit-Version 32-Bit-Plugins.
- **EQ:** Punkte ziehen ändert Frequenz und Pegel, das Mausrad die Güte, ein Doppelklick setzt zurück.
- **Limiter:** True-Peak-Limiter mit Gain, Ceiling und Release, vorgesehen als letztes Plugin auf dem Master.
- **Routing:** `+ Send` sendet an eine Effektspur, wahlweise Pre-Fader (Rechtsklick auf den Send), der Ausgang wählt Master oder Gruppe. `Einzelausgänge für Pads` legt Mixerkanäle für einzelne Pads oder Drum-Gruppen an.
- **Sidechain:** Rechtsklick auf das Plugin, `Sidechain-Quelle`. Das Signal wird vor dem Fader abgegriffen. `SC-Tiefpass` im Kompressor begrenzt die Auswertung auf tiefe Frequenzen.
- **Automation (A):** Lautstärke, Pan, Sends und alle Plugin-Parameter. Klicken setzt Punkte, Rechtsklick löscht sie. Der zuletzt bewegte Parameter steht oben in der Liste.
- Plugin-Latenzen werden zwischen den Spuren ausgeglichen. Parameteränderungen in Plugin-Fenstern sind nicht Teil der Undo-Historie, werden aber gespeichert.

### Export

Strg+E. Unter `Ziel` stehen Voreinstellungen für Streaming, Video, Demo, Mastering und Stems. Exportiert werden der Stereo-Mix, Stems mit Effekten oder Stems ohne Effekte, für den ganzen Song, den markierten Bereich oder einen Songteil, als WAV, FLAC oder MP3. MP3 nutzt den Encoder von Windows und entfällt, wenn dieser fehlt.

Die Pegeloption `Streaming` passt nur die Lautstärke an und bearbeitet die Dynamik nicht: bis −14 LUFS bei höchstens −1 dBTP, bei lauteren Mixen höchstens −2 dBTP, entsprechend den Empfehlungen von Spotify. `Lautheit messen` zeigt LUFS und True Peak ohne Export.

### Projekte

- **Eine Datei:** `Datei`, `Als eine Datei speichern` packt das Projekt mit allen Audiodateien in eine `.as1`-Datei, zum Archivieren oder Weitergeben. Beim Öffnen wird sie in einen neuen Ordner entpackt, vorhandene Ordner bleiben unberührt. Nicht enthalten sind Projektstände, der Referenztrack und Plugins. Obergrenze: 2 GB. Die Datei ist ein normales ZIP-Archiv und lässt sich auch ohne AS1 entpacken.
- **Verlauf:** `Datei`, `Verlauf` oder ein Rechtsklick auf `Undo` öffnet die Liste der letzten 500 Bearbeitungsschritte. Ein Klick stellt den Stand nach diesem Schritt her. Spätere Schritte bleiben erhalten, bis eine neue Änderung folgt. Der Verlauf gilt bis zum Schließen des Projekts.
- **Projektstände:** Strg+Umschalt+S speichert den aktuellen Stand unter einem Namen. Vor dem Wiederherstellen wird der geöffnete Stand automatisch gesichert.
- **Vorlagen:** Jedes Projekt lässt sich als Vorlage speichern, mit oder ohne Clips, und als Standardvorlage festlegen.
- **Spur-Presets:** Speichern Instrument und Plugin-Kette einer Spur. Lautstärke, Pan, Sends und Automation sind nicht enthalten.
- **Automatische Sicherung:** Einmal pro Minute. Nach einem Absturz bietet AS1 die Wiederherstellung an.
- **Plugin-Abstürze:** Ein Plugin, das beim Laden, Abspielen oder Speichern abstürzt, wird abgeschaltet und gemeldet. Die Spur läuft ohne das Plugin weiter, seine letzten bekannten Einstellungen bleiben im Projekt. Reißt ein Plugin AS1 mit, nennt der nächste Start das Plugin, und das Projekt lässt sich ohne dieses Plugin wiederherstellen. Ein Klick auf den Plugin-Eintrag lädt es wieder. Nicht jeder Absturz lässt sich abfangen.
- **Fehlende Dateien:** Beim Öffnen oder über `Datei` kann ein Ordner einschließlich Unterordnern durchsucht werden.
- **Ansichtsgröße:** `Datei`, `Ansichtsgröße` skaliert die gesamte Oberfläche von 70 % bis 125 %, Standard sind 80 %.
- **Tastenkürzel:** F1 zeigt alle Belegungen. Bereits vergebene Tasten werden der neuen Funktion zugewiesen, die bisherige Funktion wird angezeigt.

## Dateien

`Name.m4nu` ist die Projektdatei, `Name Audio` enthält die verwendeten Audiodateien, `Name Stände` die Projektstände. Zum Sichern oder Weitergeben alles gemeinsam kopieren. Aufnahmen aus nicht gespeicherten Projekten liegen in `Musik\M4NU DAW\Aufnahmen`, Vorlagen und Spur-Presets in `Vorlagen` und `Spur-Presets` im selben Ordner.

## Aufbau

- `Source/engine/`: der Kern. Kennt weder Fenster noch Audiogerät (Ausnahme: `DeviceIO`).
  - `Song`: das Projekt als reine Daten. Undo ist eine Kopie davon.
  - `Notes`: Noten, Pattern und Instrumente als Daten. `Sounds`: Werksounds, Samples und die Stimmen, die daraus Ton machen.
  - `SongVariants`: Pattern-Varianten einer Spur.
  - `SongMixes`: Mix A bis D.
  - `SongChanges`: benennt den Unterschied zwischen zwei Ständen für den Verlauf.
  - `SongStream`: ein Durchlauf durch den Song ab einer Stelle, alle Spuren vorausberechnet.
  - `VocalWords`: ordnet die Wörter einer Zeile der Aufnahme zu.
  - `PluginHost`: besitzt die laufenden Plugins. `Mixer`: Plugins, Sends, Gruppen, Automation und Latenzausgleich.
  - `PlaybackEngine`: tauscht Streams, Metronom, Mithören. `Recording`: schreibt Aufnahmen. `Exporter`: Mix, Stems und eingefrorene Spuren. `Mp3Writer`: MP3 über Windows.
- `Source/ui/`: die Oberfläche. `Steps`: die Arbeitsschritte. `BeatStage`, `VocalStage`, `MixStage`, `ReferencePanel`, `SongOverview`: ihre Flächen und der Songstreifen. `HistoryPanel`: der Verlauf.
- `Source/Session`: das offene Projekt mit Undo, Import, Aufnahme, Speichern. `SessionFiles`: Projektstände, Vorlagen und Presets. `ProjectPackage`: Projekt samt Audio in einer Datei.
- `Source/Manual`: Anleitung und Lizenzen unter `Datei`, `Hilfe`. Die Anleitung entsteht aus den Abschnitten Bedienung und Dateien dieser README.
- `Source/PluginLibrary`: sucht VST3-Plugins, jedes in einem eigenen Prozess, damit fehlerhafte Plugins AS1 nicht beenden. `Source/BackupKeeper`: automatische Sicherung. `Source/CrashNote`: hält fest, in welchem Plugin AS1 abgestürzt ist.
- `Source/ui/`: Oberfläche. `Shortcuts`: Tastenbelegung.
- `plugins/`: Hall und Delay. V0K4LZ und Master Channel sind bewusst nicht dabei, sie bleiben Einzel-Plugins. Dazu freie Plugins anderer, alle unter MIT-Lizenz, die Lizenztexte stehen in `Lizenzen.txt` und müssen beim Weitergeben dabei sein: `airwindows/` (Chris Johnson, Paul Walker), `mda/` (Paul Kellett, M.I. Hollemans), `signalsmith/` (Geraint Luff, verwendet in Pitch & Formant).
- `tests/engine_check.cpp`: prüft Kern und Projektverwaltung ohne Audiogerät. `tests/plugin_check.cpp`: prüft die eingebauten Plugins. `tests/load_check.cpp`: misst Ladezeiten, Speicher und Auslastung mit einem Projekt aus 58 Spuren (Ziel `daw_load_check`, wird nur auf Anforderung gebaut). `tools/check-plugins.ps1` lädt alle installierten VST3 einzeln und protokolliert Fehler.

Regeln im Kern: Der Audio-Thread nimmt keine Locks und belegt keinen Speicher. Dateien liest und schreibt nur der Disk-Thread. Ein Sprung oder Schnitt baut immer einen neuen Stream. Die Zeitachse läuft auch bei Aussetzern weiter, damit Aufnahmen im Takt bleiben. Ein Schnitt ändert nie `fileStart`, deshalb bleiben beide Hälften samplegenau.
