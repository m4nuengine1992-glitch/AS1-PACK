# AS1 PAC

Digital Audio Workstation für Windows 10 (ab Version 1607), 64 und 32 Bit. Aufnahme, Schnitt, Beat-Produktion, Mix und Export in einem Programm.

## Bauen

Nötig: Visual Studio 2022 (Desktopentwicklung mit C++) und CMake 3.22 oder neuer. JUCE wird unter `C:\safe\Juce\JUCE` gesucht (oder über `JUCE_DIR`), sonst in Version 9.0.7 geladen.

- `tools\build.cmd` baut beide Versionen **ohne ASIO** und legt sie in `out\` ab. Das ist die Fassung für den eigenen PC und zum Weitergeben.
- `tools\build.cmd asio` baut beide Versionen mit ASIO und legt sie in `out\asio\` ab. Sie sind nur für den eigenen PC.

Beide Aufrufe lassen die Prüfungen laufen. Programme mit ASIO dürfen erst weitergegeben werden, wenn die von Steinberg gegengezeichnete ASIO-Vereinbarung vorliegt. Deshalb ist ASIO in CMake ausgeschaltet (`M4NU_ENABLE_ASIO`), die Prüfung `DAW.NoAsio` sucht danach, und der Installer bricht ab, wenn ein Programm ASIO enthält.

Den Installer für 64 und 32 Bit macht NSIS aus `tools/installer.nsi` (Aufruf steht oben in der Datei). Er braucht keine Admin-Rechte und lässt Projekte und Einstellungen unverändert.

Die Pakete für den Microsoft Store (MSIX, 64 und 32 Bit) macht `tools/store/package.py` aus denselben Programmen, Aufruf oben in der Datei. Name, Herausgeber und Anzeigename zeigt das Partner Center unter Product identity. Im Store heißt das Programm „AS1-PAC by M4NN4M“, dieser reservierte Name muss auch im Paket stehen. Der Store verlangt als erste Zahl der Version mindestens 1, deshalb wird aus 0.72.0 dort 1.72.0.0.

## Bedienung

| Taste | Funktion |
| --- | --- |
| Leertaste | Play / Stopp |
| R | Aufnahme auf allen aufnahmebereiten Spuren |
| P | Retake |
| Strg+L | Loop |
| Pos1 | Zum Anfang |
| S | Clip am Abspielkopf teilen (auf Audiospuren, sonst über das Kontextmenü) |
| Entf | Clips löschen, oder die Spur, wenn zuletzt ihr Spurkopf angeklickt wurde |
| M | Marker in der Aufnahme setzen |
| Umschalt+Entf | Auswahl im Audio-Editor entfernen und Lücke schließen |
| N | Audio-Editor |
| Strg+C / Strg+X / Strg+V | Kopieren / Ausschneiden / am Abspielkopf einfügen |
| Strg+M / Strg+J | Clips stummschalten / konsolidieren |
| Strg+A | Alles auswählen |
| Strg+D | Auswahl duplizieren |
| Strg+Z / Strg+Y | Rückgängig / Wiederholen |
| Strg+Alt+Z | Verlauf: alle Bearbeitungsschritte als Liste |
| Strg+S / Strg+O / Strg+I / Strg+E | Speichern / Öffnen / Importieren / Exportieren |
| Alt+Pfeil hoch / runter | Ausgewählte Spur verschieben |
| F1 | Tastenkürzel anzeigen und ändern |
| F3 / F4 | Editor / Instrument |
| F5 / F8 | Mixer / Browser |
| F7 | Lyrics |
| F | Gesamten Song anzeigen (auf Audiospuren) |
| Strg+Mausrad / Umschalt+Mausrad | Zoom / horizontal scrollen |

### Projektstart

AS1 PAC öffnet ein leeres Projekt. Die Spuren stehen oben, darunter der Editor oder der Mixer. Schnellster Weg zu einem Beat:

1. `+ Spur`, `Drumpad`. Der Step-Sequencer öffnet sich, die Spur ist aufnahmebereit. `Drumpad` im Spurkopf blendet die Pads dazu ein.
2. `Aufnahme` oder `R`, dann die Pads mit der Maus oder der Computertastatur spielen.
3. Der Editor unter den Spuren zeigt die eingespielten Noten, F3 blendet ihn ein und aus.

Für Vocals: `+ Spur`, `Audio`, dann `Aufnahme`. Beim ersten Beat, der in ein Projekt ohne Spuren importiert wird, erkennt AS1 PAC das Tempo und richtet ihn am Raster aus. Rückgängig verwirft nur diese Anpassung.

### Spuren

- **Anlegen:** `+ Spur` unten links: Audio, Instrument oder Drumpad. Audio und Instrument beginnen leer. Der Sound kommt aus dem Browser. Der Drumpad öffnet den Step-Sequencer. Sounds, Samples und MIDI kommen aus dem Browser: auf die Spur, auf eine freie Stelle für eine neue Spur oder in die Piano Roll ziehen. Ein Doppelklick auf eine leere Audiospur öffnet die Piano Roll dazu. Eine leere Audiospur nimmt auch nachträglich ein Instrument auf, über ihren Eingang im Spurkopf oder durch Ablegen aus dem Browser. Eine Gruppe entsteht im Spurkopf unter `In Gruppe` oder im Mixer unter dem Ausgang, eine Effektspur unter `+ Send`.
- **Instrumente:** Zehn echte Instrumente als Aufnahme, ohne Effekte: Upright Piano, Harp, Harpsichord, Tubular Bells, Cello Section, Cello Short, Viola Section, Violin Tremolo, Double Bass Pizz und Pipe Organ. Sie stehen im Browser unter `Sounds` im Ordner `Instrumente`. Cello Section, Viola Section, Violin Tremolo und Pipe Organ klingen so lange, wie die Taste gehalten wird, die übrigen aus.
- **One-Shots:** 30 eigene Sounds, unkomprimiert in 24 Bit: Kicks, Snares, Claps, Hi-Hats, 808 und Dusty Synths. Sie stehen im Browser unter `Sounds` in denselben Ordnern wie die einzelnen Sounds der Kits, ebenso im Pad-Menü des Drumpads. Tonale Sounds liegen auf C und folgen der Tastatur.
- **Drums einzeln:** Ein Sound aus dem Browser, auf die Spuren gezogen, bekommt eine eigene Spur, zum Beispiel nur die Kick. Jeder der 16 Sounds steht dort aus jedem Kit zur Wahl. Projekte aus Versionen vor 0.56 behalten ihre bisherigen Sounds. Die Kits heißen dort `Punch (alt)`, `Lo-Fi (alt)` und `808 (alt)`, den neuen Klang bringt eine erneute Auswahl des Kits.
- **Verschieben:** Den Spurkopf am Griff links, am Namen oder an einer freien Stelle nach oben oder unten ziehen. Eine Linie zeigt die neue Position, am Rand scrollt die Liste mit. Auf eine Gruppe gezogen kommt die Spur in die Gruppe, eine Gruppe nimmt ihre Spuren mit. Die Kanäle im Mixer folgen derselben Reihenfolge. Mit der Tastatur: Alt+Pfeil hoch / runter.
- **Löschen:** `×` im Spurkopf, oder den Spurkopf anklicken und Entf drücken. Rückgängig stellt die Spur wieder her.
- **Höhe:** An der Unterkante des Spurkopfs ziehen, mit Umschalt für alle Spuren dieser Art, ein Doppelklick dort setzt sie zurück. Alt+Mausrad ändert alle Audiospuren zusammen.
- **Instrument einblenden:** Drumpad, Synth und Sampler sind zunächst ausgeblendet. Die Schaltfläche mit dem Namen des Instruments im Spurkopf blendet es neben der Piano Roll ein und wieder aus, ebenso F4 und das Kontextmenü der Spur. Die Einstellung gilt je Spur, bis ein anderes Projekt geöffnet wird. Ein Doppelklick auf ein Pattern öffnet die Piano Roll, auf einer freien Stelle legt er ein neues an. Ein Doppelklick auf einen Audioclip öffnet den Audio-Editor.

Neue Projekte beginnen in C-Moll, die Tonart steht in der Piano Roll.

### Aufnahme

- **Aufnahme-Menü:** Der Pfeil neben `Aufnahme` oder ein Rechtsklick auf die Schaltfläche öffnet Vorzähler, Punch, Monitoring, Retake, Pre-Roll, Letzte 30 s sichern, Pegel, Latenz und Raum und das Audiogerät. Der Pfeil ist rot, solange Punch oder Monitoring eingeschaltet ist.
- **Takes:** Jede Aufnahme bleibt erhalten. Im Loop entsteht je Durchgang ein Take. `T` im Spurkopf öffnet die Takes: Ziehen über einen Bereich übernimmt ihn in den Comp, ein Doppelklick den ganzen Take, ein Rechtsklick öffnet das Menü.
- **Retake (P):** Beendet die laufende Aufnahme als Take, springt zum betroffenen Takt zurück und nimmt nach einem Pre-Roll neu auf. Der Einstieg wird in die nächste Sprechpause gelegt. Erneutes Auslösen im Pre-Roll springt einen Takt weiter zurück. Bei gestoppter Wiedergabe beginnt Retake am Abspielkopf. Das Aufnahme-Menü stellt den Pre-Roll auf 1, 2 oder 4 Takte.
- **Letzte 30 s sichern (Strg+Umschalt+R):** Solange eine Audiospur aufnahmebereit ist, bleiben die letzten 30 Sekunden des Eingangs im Arbeitsspeicher, auch ohne laufende Aufnahme. Die Funktion legt sie als Take auf die Spur. War die Wiedergabe aktiv, liegt der Take genau an der gesungenen Stelle, im Loop mit einem Take je Durchgang, sonst am Abspielkopf. Die Datei enthält immer das gesamte Material, der Clip lässt sich an den Rändern aufziehen. Eine normale Aufnahme leert den Puffer.
- **Aufnahme-Fenster (Umschalt+R):** Auch über das Aufnahme-Menü, `Pegel, Latenz und Raum`.
  - Pegel: Der helle Bereich der Anzeige von −18 bis −6 dB ist der Zielbereich. Darunter steht, ob die Eingangsverstärkung angepasst werden muss. Übersteuerung lässt sich nachträglich nicht beheben.
  - `Low Cut` (60 bis 120 Hz) entfernt Trittschall und Rumpeln, `Netzbrummen filtern` 50 Hz samt Obertönen. Beide wirken am Eingang, also auf Pegel, Monitoring und Aufnahme, und lassen sich aus einem fertigen Take nicht wieder herausnehmen. Bei tiefen Stimmen den Low Cut auf 60 oder 80 Hz lassen. Für vorhandene Aufnahmen gibt es `De-Hum` im Audio-Editor.
  - `Latenz messen`: Kopfhörer direkt an das Mikrofon halten. Drei kurze Testsignale bestimmen die Verzögerung, ab dann liegen Aufnahmen samplegenau. Weichen die Messungen um mehr als 1 ms voneinander ab, wird nichts gespeichert. Der Wert gilt je Audiogerät, Samplerate und Puffergröße und lässt sich von Hand ändern. Manche Treiber ändern ihre Latenz bei jedem Start, dann ist eine neue Messung nötig.
  - `Mithören` zeigt die Verzögerung zwischen Mikrofon und Kopfhörer, dazu den Anteil der Plugins. Ohne Messung zählt die Angabe des Treibers, dann steht `nicht gemessen` dabei.
  - `Latenz verringern`: Sucht den kleinsten Puffer, der ohne Aussetzer läuft, mit demselben Mikrofon und Kopfhörer. Unter Windows stehen dafür die Betriebsarten von WASAPI zur Wahl, geteilt mit niedriger Latenz oder exklusiv. Exklusiv ist meist schneller, andere Programme haben dann auf diesem Gerät keinen Ton. Bringt der Wechsel nichts, bleibt die bisherige Einstellung. Danach die Latenz neu messen.
  - `Monitoring ohne Plugins`: Das Mikrofon geht an den Plugins vorbei auf den Kopfhörer, Lautstärke und Panorama der Spur gelten weiter. Die Aufnahme und ihre Wiedergabe ändern sich nicht.
  - `Raum aufnehmen`: Drei Sekunden Stille als Rauschprofil, mit Anzeige des Grundrauschens und Hinweis auf Netzbrummen oder tiefe Störungen. `Entrauschen` im Audio-Editor verwendet dieses Profil.
  - Monitoring und die freie Aufnahmezeit für die aufnahmebereiten Spuren.
- **Punch:** Aufnahme nur im markierten Bereich. Der Bereich wird mit der rechten Maustaste im Lineal festgelegt und gilt auch für den Loop.
- **Lyrics (F7):** Eine Zeile je Takt. Mehrzeiliger Text wird beim Einfügen auf die Takte verteilt. Bei Wiedergabe und Aufnahme werden die aktuelle und die folgende Zeile angezeigt. Die Zeilen sind an ihren Songteil gebunden.
- **Getrenntes Audiogerät:** Wird das gewählte Mikrofon oder der Kopfhörer abgezogen, läuft der Ton über den Standard-Ausgang weiter, ein anderes Mikrofon wird nicht geöffnet. Eine laufende Aufnahme endet, das Material bis dahin bleibt erhalten. Nach dem Anstecken verbindet sich das Gerät von selbst, auch an einem anderen USB-Port. Ausgenommen sind Geräte über ASIO.
- **Überwachung:** Fehlendes Eingangssignal, Übersteuerung und fehlender Speicherplatz werden in der Statuszeile gemeldet. Bei vollem Datenträger stoppt die Aufnahme, bereits aufgenommenes Material bleibt erhalten.

### Arrangement

- **Songteile:** Ziehen im Streifen über dem Lineal legt einen Songteil an. Verschieben bewegt den Inhalt aller Spuren, mit Strg entsteht eine Kopie. Ziehen an den Rändern ändert nur die Markierung.
- **Verknüpfte Kopien:** Über das Kontextmenü oder Strg+Umschalt+Ziehen. Änderungen an Clips, Noten und Takes gelten für alle verknüpften Teile. Automation bleibt je Teil unabhängig. Eine abweichende Länge oder `Verknüpfung lösen` hebt die Verknüpfung auf.
- **Spuren:** Das Kontextmenü im Spurkopf enthält Duplizieren, Farbe, Gruppe und Einfrieren. Gruppen sind zugleich Ordner und Mischbus. Ohne eigene Farbe richtet sich eine Spur nach ihrer Art: Drums, Bass, Instrumente, Audio, Gruppen und Effekte haben je einen Farbton, der auch Clips und Mixerkanal färbt. Songteile mit gleichem Namen haben die gleiche Farbe.
- **Einfrieren:** Rendert die Spur und entlädt ihre Plugins. Lautstärke, Pan und Sends bleiben regelbar. Bearbeitung oder Aufnahme hebt das Einfrieren auf.
- **Tempospur (T):** Klicken und Ziehen setzt Tempowechsel, Doppelklick öffnet die Werteingabe, Rechtsklick Taktart und Löschen. Strg+Ziehen an einer Taktlinie im Lineal richtet das Raster an der Aufnahme aus, mit Umschalt einschließlich aller folgenden Takte. Aufnahmen bleiben unverändert.
- **Tempo aus Vocals (G):** Erzeugt eine Tempospur aus Vocals, die ohne Metronom aufgenommen wurden, automatisch über `Tempo erkennen` oder manuell über `Tap-Tempo`. `Takt −1`, `Takt +1`, `½ Tempo` und `2x Tempo` korrigieren das Ergebnis. Der Regler von `Fest` bis `Variabel` bestimmt, wie genau das Raster der Aufnahme folgt.
- **Groove (K):** Zeitversatz bis ±50 ms je Spur, bei Drum-Spuren zusätzlich je Gruppe. Clips und Noten bleiben im Raster.

### Clip-Werkzeugleiste

Die Leiste über den Spuren enthält die Werkzeuge der Maus und die Funktionen für ausgewählte Clips. Ist das Fenster schmal, entfallen die hinteren Gruppen, alle Funktionen bleiben über Kontextmenü und Tastenkürzel erreichbar.

- **Auswahl (1):** Verschieben, Kürzen, Fades. Esc wechselt von jedem Werkzeug hierher zurück.
- **Zeichnen (2):** Zieht auf einer Instrumentenspur ein leeres Pattern auf, ein Klick legt einen Takt an.
- **Teilen (3):** Schneidet den Clip an der Klickstelle. Eine Linie zeigt die Schnittposition.
- **Löschen (4)** und **Stumm (6):** Clips anklicken oder mit gedrückter Maustaste überstreichen.
- **Verbinden (5):** Fügt den Clip mit dem folgenden derselben Spur zusammen, bei mehreren ausgewählten Clips alle.
- **Slip (7):** Verschiebt den Inhalt, der Clip bleibt an seiner Stelle.
- **Time-Stretch (8):** Dehnt oder staucht Audio-Clips am näher gelegenen Ende.
- **Fade (9):** Fade-In in der linken, Fade-Out in der rechten Clip-Hälfte ziehen. Nach oben oder unten ändert sich die Kurve.
- **Aktionen:** Ausschneiden, Kopieren, Einfügen, Verdoppeln, Löschen, Normalisieren, Umkehren. `Pegel` und `Tonhöhe` gelten für alle ausgewählten Audio-Clips.
- **Pausen:** Entfernt in den ausgewählten Clips alle Pausen ab der gewählten Länge. Die Teile bleiben an ihrer Stelle im Song und erhalten kurze Fades. Atmer gehören nicht zur Pause und bleiben erhalten.
- **Atmer:** Senkt erkannte Atmer um 6, 12 oder 18 dB ab oder schaltet sie stumm. Die Absenkung liegt in der Clip-Automation und lässt sich dort nachbearbeiten, `Zurücksetzen` hebt sie auf.
- **Doubles:** Gleicht die ausgewählten Doubles Silbe für Silbe an die Lead-Spur an. Als Lead gilt eine Spur mit Lead, Main oder Haupt im Namen, sonst die einzige passende Audiospur im selben Zeitraum. Kommen mehrere infrage, erscheint eine Auswahl. Die Aufnahmen dürfen höchstens 0,3 Sekunden voneinander abweichen.
- **Anzeige:** Clip-Automation, Timing, Zoom und das Raster. `Auto` richtet sich nach dem Zoom, feste Werte reichen von Takt bis 1/32 einschließlich Triolen. Alt deaktiviert das Raster vorübergehend.

### Audiobearbeitung

- **Clips:** Ziehen verschiebt, Ziehen am Rand kürzt, die Punkte in den oberen Ecken setzen Fades. Alt deaktiviert das Raster vorübergehend. Mehrere Clips werden mit einem Auswahlrahmen oder mit Strg+Klick markiert.
- **Clip-Funktionen:** Stummschalten, Lautstärke, Normalisieren auf −1 dB, Umkehren und Konsolidieren. Originaldateien bleiben unverändert.
- **Crossfades:** Überlappende Audio-Clips werden automatisch überblendet. `Automatische Crossfades` im Kontextmenü schaltet dies projektweit ab.
- **Präzision:** Der Zoom reicht bis auf einzelne Samples. Umschalt+Ziehen im Clip verschiebt nur den Inhalt (Slip). Alt+Pfeiltaste verschiebt um 1 ms, mit Umschalt um 10 ms, Strg+Pfeiltaste um ein Sample.
- **Clip-Automation (V):** Lautstärkeverlauf im Clip. Klicken setzt Punkte, Rechtsklick löscht sie. Umschalt+Klick wählt eine ganze Silbe oder einen Schlag.
- **Timing (B):** Zeigt erkannte Transienten. Ziehen verschiebt einzelne Silben oder Schläge. Das Kontextmenü enthält Audio quantisieren, Timing angleichen, Phase prüfen und Polarität umkehren.
- **Time-Stretch:** Loops an das Projekttempo anpassen, Clips dem Tempo folgen lassen, Tonhöhe ändern. Umschalt+Ziehen am rechten Rand dehnt frei.
- **Audio-Editor (N):** Doppelklick auf einen Clip oder `N` öffnet Wellenform und Spektrogramm der Spur, siehe nächster Abschnitt.

### Audio-Editor

Der Audio-Editor zeigt die Spur des gewählten Clips. Schnitte sind normale Clip-Schnitte und erscheinen sofort im Arrangement. Die Originalaufnahme bleibt unverändert.

- **Auswahl:** Ziehen in der Wellenform wählt einen Zeitbereich, Ziehen im Spektrogramm zusätzlich einen Frequenzbereich. Strg+Mausrad zoomt.
- **Wiedergabe:** `Auswahl abspielen` spielt nur den gewählten Bereich, `Schleife` wiederholt ihn, `Vorlauf` beginnt eine Sekunde früher.
- **Löschen (Entf):** Entfernt den Bereich und lässt eine Lücke.
- **Aufrücken (Umschalt+Entf):** Entfernt den Bereich und schließt die Lücke mit einem kurzen Crossfade. Mitgeschoben werden nur direkt anschließende Clips, nach einer Pause bleibt das Timing erhalten.
- **Stille, Zuschneiden, Fade, Pegel:** Pause einfügen, auf die Auswahl kürzen, ein- und ausblenden, Lautstärke des Bereichs ändern.
- **Marker (M):** Setzt einen Marker in der Aufnahme. Doppelklick benennt ihn um, Rechtsklick öffnet das Menü. `An Markern teilen` im Kontextmenü der Wellenform teilt die Auswahl oder den Clip an allen Markern.
- **Reparatur:** De-Click, Mouth De-Click und Entrauschen in der Auswahl oder im ganzen Clip, De-Hum in der ganzen Aufnahme. Reparieren, Absenken und Entfernen gelten für die Auswahl, auch für einen Ausschnitt im Spektrogramm. Die Berechnung läuft im Hintergrund, `Abbrechen` beendet sie. Jede Bearbeitung erzeugt eine neue Datei.
- **Entrauschen:** Senkt das Grundrauschen um 6, 12 oder 18 dB und verwendet das Raumprofil aus dem Aufnahme-Fenster. Mikrofon und Raum müssen dieselben sein, ein unpassendes Profil wird gemeldet.
- **Vocals:** Pausen entfernen und Atmer absenken, in der Auswahl oder im ganzen Clip.

### MIDI-Controller

Controller werden beim Anschließen erkannt, auch im laufenden Programm. Tasten, Pads, Pitchbend, Modulationsrad, Aftertouch und Sustain-Pedal funktionieren ohne Zuweisung auf der ausgewählten Instrumentenspur. Pitchbend, Modulationsrad und Aftertouch werden mit aufgenommen und lassen sich über `A` an der Spur als Linie bearbeiten. In den eingebauten Synths und Samplern reicht Pitchbend zwei Halbtöne weit, Modulationsrad und Aftertouch steuern ein Vibrato. Plugin-Instrumente erhalten alle MIDI-Daten.

Regler, Fader und Knöpfe zuweisen:

1. `Datei`, `MIDI-Controller` öffnen und `Zuweisen` einschalten. Zuweisbare Elemente sind umrandet.
2. Das Element im Hauptfenster anklicken. `Funktion` listet auch alles, was gerade nicht zu sehen ist. Bei Plugins den Regler im Plugin-Fenster bewegen.
3. Den Regler am Controller nach rechts drehen oder die Taste drücken. Die Zuweisung erscheint in der Liste.
4. `Zuweisen` ausschalten.

- Potis, Fader und Endlosregler werden unterschieden. Läuft ein Endlosregler verkehrt oder springt er, in der Liste eine andere Art wählen.
- `Mackie Control` belegt acht Kanäle mit Fader, Pan, R, S und M sowie Transport und Bankwechsel. Dafür den Controller auf den Modus Mackie Control stellen. Motorfader und Displays werden nicht angesteuert.
- Transporttasten, die MMC oder MIDI-Start und -Stop senden, funktionieren ohne Zuweisung.
- `Sprünge vermeiden`: Ein Regler greift erst, wenn er den angezeigten Wert erreicht hat.
- Automatisierte Regler folgen der Automation, nicht dem Controller.
- Zuweisungen gelten für alle Projekte, nur die zu Plugins gehören zum Projekt. Kanal 1 ist die oberste Spur.
- Die Zeile `Empfangen` zeigt, was der Controller sendet. Bleibt sie leer, ist das Gerät nicht verbunden oder in einem anderen Programm geöffnet.

### Beats

1. `+ Spur` und Instrument oder Drumpad wählen, oder einen Sound aus dem Browser auf die Spuren ziehen.
2. Step-Sequencer: Klicken oder Ziehen setzt Steps, Rechtsklick öffnet Velocity, Roll und Wahrscheinlichkeit.
3. Piano Roll: Klicken setzt Noten, Ziehen bestimmt die Länge, Rechtsklick löscht, Strg+Ziehen markiert. Pfeiltasten verschieben, mit Umschalt um eine Oktave.
4. Werkzeuge: Skala, Akkorde, Quantisieren, Swing, Roll, Wahrscheinlichkeit, Arpeggio, Humanize, MIDI-Import und -Export.
5. `Tastatur als MIDI`: Auf Synth- und Sampler-Spuren sind A bis L die weißen und W E T Z U O P die schwarzen Tasten, Komma und Punkt wechseln die Oktave. Drums liegen auf 1234, QWER, ASDF und YXCV. Aufnahme dort mit Strg+R. MIDI-Keyboards werden beim Anschließen erkannt, siehe Abschnitt MIDI-Controller.
6. Loop-Aufnahmen ergänzen das Pattern bei jedem Durchgang. `Eingabequantisierung` richtet eingespielte Noten am Raster aus.
7. `A` bis `D` in der Piano Roll wählen die Pattern-Variante des Clips. Alle Clips einer Spur mit derselben Variante teilen ihren Inhalt, eine unbenutzte Variante beginnt als Kopie. Rechtsklick kopiert, leert oder löst eine Variante.
8. Patterns werden durch Ziehen am rechten Rand wiederholt. Audio-Clips lassen sich in einen Sampler laden oder auf 16 Pads aufteilen.
9. Der Browser (F8) durchsucht Samples, MIDI, Kits und Sounds, mit Vorhören und Favoriten.

Datenbank im Browser:

- **Seiten:** `Samples` zeigt Audiodateien, `MIDI` MIDI-Dateien, `Sounds` Kits und Presets. `+ Ordner` bindet eigene Ordner ein, Unterordner eingeschlossen. Die Dateien bleiben an ihrem Platz.
- **Ordner:** Sounds und MIDI-Dateien sind nach Gruppen sortiert, zum Beispiel `Kicks`, `Snares` oder `Hi-Hats` mit `Closed Hats` und `Open Hats`, innerhalb der Gruppe alphabetisch. Eigene Sounds stehen in `Eigene Sounds`, MIDI-Dateien ohne erkennbare Art in `Unsortiert`. Suche, Filter und Favoriten gehen über alle Ordner.
- **Filter:** Art, Tonart und Tempo lassen sich mit der Suche kombinieren. `Passend zum Song` zeigt bei der Tonart auch die Paralleltonart und beim Tempo auch halbes und doppeltes Tempo, jeweils bis 5 % Abweichung. Drums passen zu jeder Tonart.
- **Dateinamen:** Art, Tonart und Tempo stammen aus dem Dateinamen, sonst aus den beiden Ordnern darüber, zum Beispiel `Piano Dm 140BPM.mid` oder `Drill 142BPM Am\Kick.mid`. Was dort nicht steht, bleibt leer und erscheint bei gesetztem Filter nicht.
- **Einfügen:** Doppelklick, Eingabetaste oder Ziehen auf die Spuren. In einem leeren Projekt übernimmt der Song Tempo und Tonart. `In Song-Tonart einfügen` im Kontextmenü transponiert.
- **Passender Sound:** MIDI-Dateien mit einem einzelnen Drum-Sound erhalten diesen Sound als eigene Spur oder landen auf dem passenden Pad der ausgewählten Drumpad-Spur. 808 und Bass werden oktavweise in die Basslage gesetzt.

Piano Roll im Einzelnen:

- **Instrument in der Piano Roll:** Links oben steht der Sound der Spur. Ein anderer Sound kommt aus dem Browser: auf die Spur oder in die Piano Roll ziehen, die Noten bleiben. Samples lassen sich ebenso ablegen.
- **MIDI in der Piano Roll:** Eine MIDI-Datei, in die Piano Roll gezogen, ersetzt die Noten des offenen Patterns. Ein einzelner Drum-Sound ersetzt auf dem Drumpad nur die Noten seines Pads. Ohne offenes Pattern entsteht eines am Abspielpunkt.
- **Länge in der Piano Roll:** Den Griff am Pattern-Ende im Lineal ziehen, bis 64 Takte. Mit Strg wird der Inhalt wiederholt, mit Alt rastet er auf Zählzeiten. Ein Klick hinter dem Ende verlängert das Pattern bis dorthin.
- **Ansicht der Piano Roll:** Strg+Mausrad zoomt, Umschalt+Mausrad scrollt, Doppelklick auf das Lineal zeigt das ganze Pattern. Die Höhe des Editors lässt sich am Trenner ziehen.

### Mix

- **Kanäle:** Der Master und ein Kanal je Spur mit Pan, Fader, Pegelanzeige, Stumm und Solo. Solange der Mixer offen ist, zeigen die Spurköpfe diese Regler nicht ein zweites Mal. Sends, Ausgang und Automation stehen im Kanal.
- **Plugins im Kanal:** Die Plugins stehen im Kanal untereinander, das Signal läuft von oben nach unten durch sie. `+ Plugin` hängt ein Plugin an. Ein Klick auf den Namen öffnet das Plugin-Fenster, der Punkt links schaltet Bypass. Ein Rechtsklick öffnet das Menü, dort steht auch die Reihenfolge (`Nach vorn`, `Nach hinten`). Bei einer Spur mit Plugin-Instrument steht das Instrument fest an erster Stelle.
- **Mix A bis D:** Vier Mixe desselben Songs, umschaltbar im Mixer, auch während der Wiedergabe. Ein Klick wechselt Pegel, Pan, Stumm, Sends und Plugin-Einstellungen. Ein unbenutzter Mix beginnt als Kopie, Rechtsklick kopiert den aktuellen Mix oder löscht. Automation, Solo und die Reihenfolge der Plugins gelten für alle Mixe. Ein Plugin, das in einem Mix neu dazukommt, steht in den anderen auf Bypass.
- **Referenztrack:** `Referenztrack laden` im Mixer legt einen fertigen Song zum Vergleich ins Projekt. `Referenz` schaltet bei laufender Wiedergabe zwischen Mix und Referenztrack um, ein Klick in die Wellenform setzt die Startstelle, `Pegelausgleich` stellt ihn auf die Lautheit des Mix ein. Gelesen werden höchstens die ersten 8 Minuten. Der Referenztrack wird nicht exportiert und nicht in den Projektordner kopiert.
- **Plugins:** Die eigenen Plugins stehen im Menü als `AS1 PAC - Name`: V0K4LZ (Vocal-Kette), Master Channel (Mastering-Kette), EQ, Auto EQ (4 Bänder mit Analyse), Smooth Comp, Bummble-G (FET-Kompressor), Limiter, Hall und Delay. `Datei`, `Plugins`, `Installierte VST3-Plugins anzeigen` ergänzt die Plugins des Rechners. Pitch & Formant und die früheren freien Effekte und Instrumente stehen nicht mehr im Menü, Projekte damit laden und klingen unverändert.
- **Anzeige der integrierten Plugins:** Zeigt die Wirkung der aktuellen Einstellungen als Frequenzgang, Kennlinie, Wellenform mit Obertönen, Ausklang, Tonhöhe, Spektrum oder Klangverlauf. Gemessen wird mit einem Testsignal an einer Kopie des Plugins, das Audiosignal der Spur bleibt unberührt. Doppelklick auf einen Drehregler stellt den Standardwert wieder her, ein Klick auf den Wert erlaubt die Eingabe.
- **Auslastung:** Die Statuszeile zeigt, welchen Anteil der verfügbaren Zeit die Audioberechnung benötigt. Ab 70 % steht das Plugin mit dem höchsten Anteil dabei, der Tooltip der Statuszeile nennt die ersten fünf. Einfrieren entlastet die Spur.
- **Ruhende Plugins:** Die integrierten Effekte pausieren, wenn an Eingang und Ausgang mindestens zehn Sekunden kein Signal anliegt, und arbeiten mit dem ersten Signal weiter. Das spart Rechenleistung auf Spuren mit langen Pausen. Installierte Plugins, der Master Channel und der Export sind davon ausgenommen.
- **Plugin-Ordner:** VST3-Dateien in `Musik\M4NU DAW\Plugins\64 Bit` oder `32 Bit` erscheinen direkt im Menü. Der Ordner wird bei jedem Start und über `Plugin-Ordner neu einlesen` geprüft. Projekte mit ausgeblendeten Plugins laden unverändert.
- **Plugin-Fenster:** Skalierbare Plugins behalten beim Ziehen an Rand oder Ecke ihr Seitenverhältnis und die Grenzen, die das Plugin vorgibt.
- **Bitbreite:** Die 64-Bit-Version lädt 64-Bit-Plugins, die 32-Bit-Version 32-Bit-Plugins.
- **EQ:** Punkte ziehen ändert Frequenz und Pegel, das Mausrad die Güte, ein Doppelklick setzt zurück.
- **Auto EQ:** Vier Bänder mit den Filtern des Master Channel, je Band Bell, Low Shelf, High Shelf, Low Cut oder High Cut. `Analyse` misst bei laufender Wiedergabe acht Sekunden Signal und stellt alle vier Bänder ein, Stille zählt nicht mit. Das Profil bestimmt den Maßstab: `Vocals` und `Mix` vergleichen mit einer Zielkurve, `Neutral` sucht nur Resonanzen und Löcher im Signal selbst. Korrigiert wird höchstens um +4 und −8 dB. `Stärke` skaliert den Gain aller Bänder, `Vorher` wechselt zwischen den Bändern vor und nach der Analyse. Alle Werte bleiben von Hand änderbar, ein Rechtsklick auf einen Punkt schaltet das Band aus. Die Zielkurven sind Richtwerte.
- **Smooth Comp:** Weicher Kompressor für Vocals, Bus und Pads. Er misst den mittleren Pegel statt der Spitzen, setzt über einen Bereich von 18 dB allmählich ein und lässt nach kurzen Spitzen schnell, nach längerer Kompression langsam los. Projekte mit dem früheren Kompressor klingen unverändert.
- **Bummble-G:** Eigener FET-Feedback-Kompressor mit den Ratios 4, 8, 12, 20 und ALL, Sidechain-Hochpass, Auto-Release, Make-up und Mix. Attack reicht von 20 bis 800 µs (0,02 bis 0,8 ms). Make-up wirkt vor Mix auf das komprimierte Signal; ein im älteren Projekt verstellter Output steht jetzt dort. Neue Instanzen starten mit Threshold −24 dB und Ratio 8:1, bestehende Projekte behalten ihre Werte. Die Nadel zeigt die stärkste Reduktion seit der letzten Aktualisierung. Input hat keinen Regler; wurde er in einem älteren Projekt verstellt, setzt `INPUT AUF 0` ihn zurück. Er bildet kein bestimmtes Gerät nach und wurde nicht mit Hardware verglichen. Er braucht deutlich mehr Rechenleistung als die anderen Effekte.
- **Limiter:** True-Peak-Limiter mit Gain, Ceiling und Release, vorgesehen als letztes Plugin auf dem Master.
- **Routing:** `+ Send` sendet an eine Effektspur, wahlweise Pre-Fader (Rechtsklick auf den Send), der Ausgang wählt Master oder Gruppe. `Einzelausgänge für Pads` legt Mixerkanäle für einzelne Pads oder Drum-Gruppen an.
- **Sidechain:** Rechtsklick auf das Plugin, `Sidechain-Quelle`. Das Signal wird vor dem Fader abgegriffen. `SC-Tiefpass` im Smooth Comp begrenzt die Auswertung auf tiefe Frequenzen.
- **Automation (A):** Lautstärke, Pan, Sends und alle Plugin-Parameter. Klicken setzt Punkte, Rechtsklick löscht sie. Der zuletzt bewegte Parameter steht oben in der Liste.
- Plugin-Latenzen werden zwischen den Spuren ausgeglichen. Parameteränderungen in Plugin-Fenstern sind nicht Teil der Undo-Historie, werden aber gespeichert.

### Export

Strg+E. Unter `Ziel` stehen Voreinstellungen für Streaming, Video, Demo, Mastering und Stems. Exportiert werden der Stereo-Mix, Stems mit Effekten oder Stems ohne Effekte, für den ganzen Song, den markierten Bereich oder einen Songteil, als WAV, FLAC oder MP3. MP3 nutzt den Encoder von Windows und entfällt, wenn dieser fehlt.

Die Pegeloption `Streaming` passt nur die Lautstärke an und bearbeitet die Dynamik nicht: bis −14 LUFS bei höchstens −1 dBTP, bei lauteren Mixen höchstens −2 dBTP, entsprechend den Empfehlungen von Spotify. `Lautheit messen` zeigt LUFS und True Peak ohne Export.

### Projekte

- **Eine Datei:** `Datei`, `Als eine Datei speichern` packt das Projekt mit allen Audiodateien in eine `.as1`-Datei, zum Archivieren oder Weitergeben. Beim Öffnen wird sie in einen neuen Ordner entpackt, vorhandene Ordner bleiben unberührt. Nicht enthalten sind Projektstände, der Referenztrack und Plugins. Obergrenze: 2 GB. Die Datei ist ein normales ZIP-Archiv und lässt sich auch ohne AS1 PAC entpacken.
- **Verlauf:** `Datei`, `Verlauf` oder ein Rechtsklick auf `Undo` öffnet die Liste der letzten 500 Bearbeitungsschritte. Ein Klick stellt den Stand nach diesem Schritt her. Spätere Schritte bleiben erhalten, bis eine neue Änderung folgt. Der Verlauf gilt bis zum Schließen des Projekts.
- **Projektstände:** Strg+Umschalt+S speichert den aktuellen Stand unter einem Namen. Vor dem Wiederherstellen wird der geöffnete Stand automatisch gesichert.
- **Vorlagen:** Jedes Projekt lässt sich als Vorlage speichern, mit oder ohne Clips, und als Standardvorlage festlegen.
- **Spur-Presets:** Speichern Instrument und Plugin-Kette einer Spur. Lautstärke, Pan, Sends und Automation sind nicht enthalten.
- **Automatische Sicherung:** Einmal pro Minute sowie vor und nach jeder Aufnahme. Nach einem Absturz bietet AS1 PAC die Wiederherstellung an. Eine dabei unterbrochene Aufnahme liegt danach als Take auf ihrer Spur, bis auf die letzten rund 3 Sekunden.
- **Plugin-Abstürze:** Ein Plugin, das beim Laden, Abspielen oder Speichern abstürzt, wird abgeschaltet und gemeldet. Die Spur läuft ohne das Plugin weiter, seine letzten bekannten Einstellungen bleiben im Projekt. Reißt ein Plugin AS1 PAC mit, nennt der nächste Start das Plugin, und das Projekt lässt sich ohne dieses Plugin wiederherstellen. Ein Klick auf den Plugin-Eintrag lädt es wieder. Nicht jeder Absturz lässt sich abfangen.
- **Fehlende Dateien:** Beim Öffnen oder über `Datei` kann ein Ordner einschließlich Unterordnern durchsucht werden.
- **Ansichtsgröße:** `Datei`, `Ansichtsgröße` skaliert die gesamte Oberfläche von 70 % bis 125 %, Standard sind 80 %.
- **Tastenkürzel:** F1 zeigt alle Belegungen. Bereits vergebene Tasten werden der neuen Funktion zugewiesen, die bisherige Funktion wird angezeigt.

### Updates

- **Update-Hinweis:** Beim Start sieht AS1 PAC im Hintergrund auf der Website nach, ob es eine neuere Version gibt. Falls ja, erscheint oben rechts die Schaltfläche `Update` mit der Versionsnummer, nie während Wiedergabe oder Aufnahme. Ein Klick darauf bietet den Download an, geladen und installiert wird nichts von selbst. Ohne Internetverbindung entfällt der Hinweis.
- **Ausschalten:** `Datei`, `Hilfe`, `Beim Start nach Updates suchen`. Die Fassung aus dem Microsoft Store sucht nicht selbst, sie wird über den Store aktualisiert.

## Dateien

`Name.m4nu` ist die Projektdatei, `Name Audio` enthält die verwendeten Audiodateien, `Name Stände` die Projektstände. Zum Sichern oder Weitergeben alles gemeinsam kopieren. Aufnahmen aus nicht gespeicherten Projekten liegen in `Musik\M4NU DAW\Aufnahmen`, Vorlagen und Spur-Presets in `Vorlagen` und `Spur-Presets` im selben Ordner. Das Rauschprofil liegt als `Raumprofil.wav` in `%APPDATA%\M4NU`.

## Aufbau

- `Source/engine/`: der Kern. Kennt weder Fenster noch Audiogerät (Ausnahmen: `DeviceIO`, `DeviceKeeper`, `LatencyTuner`).
  - `Song`: das Projekt als reine Daten. Undo ist eine Kopie davon.
  - `Notes`: Noten, Pattern und Instrumente als Daten. `Sounds`: Werksounds, Samples und die Stimmen, die daraus Ton machen.
  - `LoopInfo`: liest Art, Tonart und Tempo aus Dateinamen und filtert danach. `FactoryMidi`: Platz für mitgelieferte MIDI-Patterns, zurzeit leer. `SoundLibrary`: Sounds, Index der eigenen Ordner und Vorhören.
  - `SongVariants`: Pattern-Varianten einer Spur.
  - `SongMixes`: Mix A bis D.
  - `SongChanges`: benennt den Unterschied zwischen zwei Ständen für den Verlauf.
  - `SongStream`: ein Durchlauf durch den Song ab einer Stelle, alle Spuren vorausberechnet.
  - `VocalWords`: ordnet die Wörter einer Zeile der Aufnahme zu.
  - `PluginHost`: besitzt die laufenden Plugins. `Mixer`: Plugins, Sends, Gruppen, Automation und Latenzausgleich.
  - `PlaybackEngine`: tauscht Streams, Metronom, Mithören. `Recording`: schreibt Aufnahmen. `InputHistory`: die letzten 30 Sekunden des Eingangs. `InputFilter`: Low Cut und Netzbrummen am Eingang. `InputTest`: Latenzmessung und Raumaufnahme. `LatencyTuner`: sucht den kleinsten Puffer ohne Aussetzer. `DeviceKeeper`: hält am gewählten Audiogerät fest und öffnet es wieder, sobald es da ist. `VocalParts`: Sprechpausen und Atmer. `Exporter`: Mix, Stems und eingefrorene Spuren. `Mp3Writer`: MP3 über Windows.
- `Source/ui/`: die Oberfläche. `Elements`: was unter den Spuren aufgeht, dazu das Aufnahme-Menü. `MixStage`, `ReferencePanel`: Mix A bis D und Referenztrack. `Stage`: Farben und Schaltflächen, die mehrere Teile gemeinsam haben. `HistoryPanel`: der Verlauf.
- `Source/Session`: das offene Projekt mit Undo, Import, Aufnahme, Speichern. `SessionFiles`: Projektstände, Vorlagen und Presets. `ProjectPackage`: Projekt samt Audio in einer Datei.
- `Source/Manual`: Anleitung und Lizenzen unter `Datei`, `Hilfe`. Die Anleitung entsteht aus den Abschnitten Bedienung und Dateien dieser README.
- `Source/UpdateCheck`: fragt beim Start die Datei `as1-pac-version.txt` der Website ab. Darin steht nur die Nummer der neuesten Version, zum Beispiel `0.74.0`. Bei jedem neuen Download auf der Website muss sie mitgeändert werden. `tests/update_check.cpp` prüft die Abfrage mit einem eigenen kleinen Server.
- `Source/PluginLibrary`: sucht VST3-Plugins, jedes in einem eigenen Prozess, damit fehlerhafte Plugins AS1 PAC nicht beenden. `Source/BackupKeeper`: automatische Sicherung. `Source/CrashNote`: hält fest, in welchem Plugin AS1 PAC abgestürzt ist.
- `Source/ui/`: Oberfläche. `Shortcuts`: Tastenbelegung.
- `plugins/`: eigene Effekte, dazu V0K4LZ (`vok4lz/`) und Master Channel (`master/`) mit unverändertem Quellcode der Einzel-Plugins (V0K4LZ 1.1.1, Master Channel 1.1.0, beide ohne Werks-Presets) und Auto EQ (`as1eq/`, Quellcode wie im Repo AS1-EQ). Außerdem freie Plugins anderer, alle unter MIT-Lizenz, die Lizenztexte stehen in `Lizenzen.txt` und müssen beim Weitergeben dabei sein: `airwindows/` (Chris Johnson, Paul Walker), `mda/` (Paul Kellett, M.I. Hollemans), `signalsmith/` (Geraint Luff, verwendet in Pitch & Formant).
- `tests/engine_check.cpp`: prüft Kern und Projektverwaltung ohne Audiogerät. `tests/plugin_check.cpp`: prüft die eingebauten Plugins. `tests/load_check.cpp`: misst Ladezeiten, Speicher und Auslastung mit einem Projekt aus 58 Spuren (Ziel `daw_load_check`, wird nur auf Anforderung gebaut). `tools/check-plugins.ps1` lädt alle installierten VST3 einzeln und protokolliert Fehler.

Regeln im Kern: Der Audio-Thread nimmt keine Locks und belegt keinen Speicher. Dateien liest und schreibt nur der Disk-Thread. Ein Sprung oder Schnitt baut immer einen neuen Stream. Die Zeitachse läuft auch bei Aussetzern weiter, damit Aufnahmen im Takt bleiben. Ein Schnitt ändert nie `fileStart`, deshalb bleiben beide Hälften samplegenau.
