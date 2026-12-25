# AS1

Eigene DAW für Windows 10 (ab Version 1607), 64 und 32 Bit. Eigener Kern, JUCE 9 für Fenster und Audiogerät.

Stand: Etappe 4. Mehrere Spuren, Aufnahme mit Vorzähler, Metronom und Punch, Schneiden, Fades, Mixer, Undo, Projekte, WAV-Export. Dazu Beats: Drums, Synth, Sampler, Step-Sequencer, Piano Roll, Loop. Dazu Mix: freie Plugins an Bord, VST3-Plugins, Sends, Gruppen, Automation, automatische Sicherung.

## Bauen

Nötig: Visual Studio 2022 (Desktopentwicklung mit C++) und CMake 3.22 oder neuer. JUCE wird unter `C:\safe\Juce\JUCE` gesucht (oder über `JUCE_DIR`), sonst in Version 9.0.7 geladen.

`tools\build.cmd` baut beide Versionen, lässt die Prüfungen laufen und legt die Programme in `out\` ab.

Den Installer für 64 und 32 Bit macht NSIS aus `tools/installer.nsi` (Aufruf steht oben in der Datei). Er braucht keine Admin-Rechte und fasst Songs und Einstellungen nicht an.

## Bedienung

| Taste | Funktion |
| --- | --- |
| Leertaste | Play / Stopp |
| R | Aufnahme an / aus (auf alle Spuren mit rotem R) |
| P | Nochmal: verhaspelte Stelle neu aufnehmen |
| Strg+L | Loop an / aus |
| Pos1 | Zum Anfang |
| S | Clip am Abspielkopf teilen (nur auf Audiospuren, sonst über das Rechtsklick-Menü) |
| Entf | Clips löschen |
| Strg+C / Strg+X / Strg+V | Clips kopieren / ausschneiden / am Abspielkopf einfügen (im Piano Roll: markierte Noten) |
| Strg+M / Strg+J | Clips stumm schalten / zusammenkleben |
| Strg+A | Alle Clips auswählen (im Piano Roll: alle Noten) |
| Strg+D | Clips oder markierte Noten verdoppeln |
| Strg+Z / Strg+Y | Rückgängig / Wiederholen |
| Strg+S / Strg+O / Strg+I | Speichern / Öffnen / Audio importieren |
| F9 | Mixer an / aus |
| F | Alles zeigen (nur auf Audiospuren) |
| Strg+Mausrad / Umschalt+Mausrad | Zoom / seitlich scrollen |

Takes: Jede Aufnahme bleibt erhalten, auch wenn du drüber aufnimmst. Mit Loop an wird jeder Durchgang ein eigener Take. Der Knopf T an der Spur klappt sie auf: über ein Stück wischen nimmt genau das Stück, Doppelklick nimmt den ganzen Take, Rechtsklick benennt um oder löscht.

Nochmal: Verhaspelt? P (oder der Knopf `Nochmal` unten) hält das Bisherige als Take fest, geht zum Takt des Hängers zurück, spielt zwei Takte Vorlauf mit deiner Stimme und nimmt dann neu auf. Der Einstieg rutscht in die nächste Sprechpause, damit kein Wort zerschnitten wird. Im Vorlauf nochmal P geht einen Takt weiter zurück. Aus dem Stand steigt P am Abspielkopf ein, beim Anhören am Takt, den du gerade gehört hast. Mit Punch gilt der markierte Bereich, mit Loop beginnt der Loop von vorn. Rechtsklick auf den Knopf stellt den Vorlauf auf 1, 2 oder 4 Takte.

Songaufbau: Im Streifen über dem Lineal ziehen macht einen Teil (Intro, Part, Hook). Den Block ziehen schiebt den ganzen Teil auf allen Spuren an eine andere Stelle, mit Strg wird es eine Kopie. An den Rändern ziehen ändert nur die Markierung. Rechtsklick: Kopie, Loop, leerer Platz, umbenennen, löschen.

Loslegen: Beim Start fragt ein Fenster, womit du anfängst: auf einen fertigen Beat rappen, erst die Stimme, selbst einen Beat bauen oder ein Projekt öffnen. Daneben der Mikro-Check: Mikrofon wählen, ein paar Zeilen rappen, und es steht da, ob der Pegel passt. Das Fenster lässt sich abschalten und liegt immer unter `Datei`. Beim ersten Beat in einem leeren Projekt wird das Tempo erkannt und der Beat aufs Raster gelegt; Zurück (Strg+Z) nimmt nur das wieder weg. Kommt beim Aufnehmen nichts an oder hat ein Take übersteuert, steht das unten in der Zeile.

Text: F7 (oder der Knopf unten) öffnet deine Lyrics, eine Zeile je Takt. Enter springt in den nächsten Takt, ein ganzer eingefügter Part verteilt sich von selbst auf die Takte. Rechtsklick auf die Taktnummer schiebt alles ab dort einen Takt nach hinten oder zurück, ein Klick darauf springt hin. Bei Wiedergabe und Aufnahme steht oben groß, was dran ist, und darunter, was kommt. Die Zeilen stehen auch über den Spuren und wandern mit ihrem Songteil mit.

Pocket: K (oder der Knopf unten) öffnet ein kleines Fenster mit einem Regler je Spur, bei Drums dazu einer für Kick, Snare, Hi-Hat und den Rest. Links zieht bis zu 50 ms nach vorn, rechts lehnt sich zurück. Du kannst dabei weiter abspielen und loopen. Clips und Noten bleiben im Raster liegen, nur der Ton verschiebt sich. Neue Aufnahmen auf einer Spur mit Pocket werden mitverschoben.

Pads im Mixer: Rechtsklick auf den Kopf einer Drum-Spur, `Eigene Mixerkanäle für Pads`, teilt sie auf: Kick, Snare, Hi-Hat und Rest, oder jedes benutzte Pad einzeln. Einzelne Pads schickst du mit Rechtsklick auf das Pad, `Mixerkanal`, woanders hin. Jeder Kanal hat eigene Plugins, Sends, Pan und Regler, danach läuft alles weiter durch die Drum-Spur. So bekommt nur die Snare den Hall, und die 808 kann per Sidechain allein auf die Kick hören. In der Songansicht sind die Kanäle eingeklappt.

Verknüpfte Teile: `Verknüpfte Kopie` im Rechtsklick-Menü (oder Strg+Umschalt und ziehen) macht eine Wiederholung, die mitzieht. Änderst du Clips, Noten, Takes oder nimmst in einem davon neu auf, haben es alle, sobald du die Maus loslässt. Die Kette im Block zeigt, wer dazugehört. Automation bleibt bei jedem Teil eigen, damit der letzte Hook lauter sein darf. `Verknüpfung lösen` macht einen Teil selbstständig, eine andere Länge ebenso.

Time-Stretch: Rechtsklick auf einen Audio-Clip. `Diesen Loop ans Tempo anpassen` bringt ihn auf volle Takte, `Folgt dem Tempo` hält ihn beim Tempowechsel im Takt, `Tonhöhe` ändert nur den Ton. Umschalt und am rechten Rand ziehen dehnt frei.

Spuren ordnen: Rechtsklick auf den Spurkopf dupliziert die Spur mit allem (Clips, Takes, Plugins mit ihren Einstellungen), gibt ihr einen Farbstreifen oder steckt sie in eine Gruppe. Eine Gruppe ist Ordner und Mischbus in einem: Das Dreieck klappt sie ein, darunter siehst du weiter, wo etwas liegt. Spurköpfe lassen sich mit der Maus an eine andere Stelle ziehen, auch in eine Gruppe hinein und wieder heraus.

Fehlende Dateien: Findet ein Projekt eine Aufnahme oder ein Sample nicht mehr, fragt die DAW beim Öffnen nach einem Ordner und sucht darin und in allen Unterordnern nach dem Namen. Später geht das unter `Datei`. Läuft die Platte beim Aufnehmen voll, stoppt die Aufnahme sofort, und was da ist, bleibt.

Exportieren: Strg+E. Unter "Wofür" stehen fertige Einstellungen für Streaming, Video, Demo, Mastering und Stems. Mit dem Pegel "Für Streaming" wird der Song nur gedreht, nicht verbogen: Leises bis −14 LUFS, so weit die Spitzen es zulassen, Lautes bleibt laut und bekommt 2 dB Luft über den Spitzen (True Peak), wie Spotify es empfiehlt. Danach stehen Lautheit und Spitzen da; "Nur messen" sagt sie auch ohne Datei. Fertiger Mix, Stems wie im Mix oder rohe Stems, der ganze Song, der markierte Bereich oder ein Songteil, als WAV, FLAC oder MP3. MP3 schreibt der Encoder, der in Windows steckt; fehlt er, steht MP3 nicht zur Wahl.

Sidechain: Der Kompressor an Bord (und jedes Plugin mit zweitem Eingang) kann auf eine andere Spur hören. Im Mixer Rechtsklick auf das Plugin, "Sidechain: hört auf", dann die Spur wählen. So macht die 808 Platz für die Kick. Liegt die Kick mit anderen Drums auf einer Spur, hilft "Hört nur unter" auf etwa 100 Hz. Gehört wird vor dem Regler: Auch eine stumme Spur kann drücken.

Einfrieren: Rechtsklick auf den Spurkopf, dann "Einfrieren". Die Spur spielt danach eine fertige Datei, ihre Plugins werden entladen und kosten keine Rechenleistung mehr. Lautstärke, Pan und Sends bleiben frei. Sobald du an der Spur etwas änderst oder darauf aufnimmst, taut sie von selbst auf, ein Klick auf "Gefroren" tut dasselbe.

Tempospur: T (oder der Knopf links über den Spuren) blendet sie ein. Klicken und ziehen setzt einen Tempowechsel, Doppelklick lässt dich den Wert eintippen, Rechtsklick löscht ihn oder wechselt die Taktart. Umschalt macht das Ziehen feiner. Strg und ziehen an einer Taktlinie im Lineal biegt das Raster auf deine Aufnahme: Die Taktlinien daneben bleiben stehen, mit Umschalt dazu wandert alles dahinter mit. Aufnahmen bleiben dabei immer, wie sie sind; Noten, Metronom und Clips mit `Folgt dem Tempo` gehen mit. Das BPM-Feld und die Taktart oben gelten für die Stelle am Abspielkopf.

Beat folgt Stimme (G, oder der Knopf links über den Spuren): Für Vocals, die ohne Klick und ohne Tempo aufgenommen sind. Am schnellsten geht es mit `Datei`, `Neues Projekt: Vocals zuerst`. Dann:

1. Trocken aufnehmen, so wie es kommt.
2. `Takt vorschlagen` sucht den Takt aus den betonten Silben. Oder `Mittippen`: Die Stimme läuft, du tippst den Takt auf irgendeiner Buchstabentaste und fängst auf der Eins an. Ungenaue, doppelte und ausgelassene Schläge gleicht die DAW aus.
3. Sitzt die Eins falsch oder ist es doppelt so schnell: `Eins früher`, `Eins später`, `½ Tempo`, `2x Tempo`. Einzelne Taktlinien biegst du mit Strg im Lineal.
4. Der Regler geht von `Folgt dir` bis `Gerade`. Drums, 808 und Synth laufen auf diesem Raster mit, deine Stimme bleibt unverändert.

Mehrere Clips: über eine leere Stelle einen Rahmen ziehen oder mit Strg anklicken. Verschieben, kopieren, teilen und löschen gilt dann für alle, auch über mehrere Spuren. Eingefügt wird ab der gewählten Spur; passt eine Spur nicht (Audio, Drums, Melodie), nimmt der Clip die nächste passende oder macht eine neue auf.

Clip-Werkzeuge (Rechtsklick auf einen Clip oder eine Auswahl): stumm, Lautstärke, auf -1 dB normalisieren, rückwärts, zusammenkleben. Die Originaldateien bleiben dabei, wie sie sind. Zusammenkleben schreibt bei Audio eine neue Datei mit allen Blenden und Einstellungen.

Crossfades: Schiebst du einen Audio-Clip in den nächsten, blenden beide ineinander. Ziehst du sie wieder auseinander, ist die Blende weg. Rechtsklick, `Überlappungen überblenden` schaltet das für das Projekt ab. Wo zwei Takes aneinanderstoßen, blendet die DAW von selbst.

Präzision: Mit Strg+Mausrad geht der Zoom bis auf einzelne Samples. Umschalt und Ziehen im Clip schiebt nur den Inhalt, die Kanten bleiben. Alt+Pfeil links/rechts schiebt um 1 ms, mit Umschalt um 10 ms, Strg+Pfeil um ein Sample. Fades: waagerecht ziehen ändert die Länge, senkrecht die Form. Schnitte mitten in der Welle knacken nicht, die DAW blendet dort unhörbar kurz. Unten rechts steht, wo der Clip genau liegt.

Lautstärkelinie: V blendet in allen Audio-Clips eine Linie ein. Klicken und ziehen setzt Punkte, Rechtsklick oder Doppelklick auf einen Punkt löscht ihn. Mit Umschalt auf die Linie klicken nimmt die ganze Silbe oder den ganzen Schlag und zieht nur das lauter oder leiser. Die Linie klebt am Ton, auch beim Verschieben, Dehnen und Umkehren.

Timing: B zeigt in allen Audio-Clips, wo Silben und Schläge anfangen. Einen Strich ziehen verschiebt nur dieses Wort, der Rest bleibt unverändert; Alt schaltet das Raster dabei ab, Rechtsklick oder Doppelklick auf einen Anker löscht ihn. Per Rechtsklick auf den Clip: Timing aufs Raster (ganz oder nur ein Stück des Weges), Timing angleichen an eine andere Spur (für Doubles), Phase prüfen gegen eine andere Spur und Polarität drehen.

Spektrogramm und Reparatur: N zeigt den gewählten Audio-Clip als Bild, unten tiefe und oben hohe Töne. Knacksern, Schmatzern und Netzbrummen rücken eigene Knöpfe zu Leibe. Ein mit der Maus gezogenes Rechteck lässt sich heilen, leiser machen oder löschen (Umschalt: alle Tonhöhen). Mausrad zoomt, Umschalt+Mausrad scrollt. Jede Reparatur schreibt eine neue Datei, die alte Aufnahme bleibt liegen und Strg+Z holt sie zurück.

Maus: Clip ziehen verschiebt ihn (auch auf andere Spuren), am Rand ziehen kürzt ihn, die Punkte oben in den Ecken sind die Fades. Alt schaltet das Raster kurz aus. Im Lineal: links klicken springt, rechts ziehen setzt den Bereich für Loop und Punch.

### Beats

1. `+ Spur`, dann Drums, Synth oder Sampler. Unten gehen Sounds und Editor auf.
2. Drums: im Step-Sequencer klicken oder ziehen. Rechtsklick auf einen Schlag wechselt normal, laut, leise.
3. Melodien: im Piano Roll klicken, dabei ziehen macht die Note länger. Rechtsklick löscht, Strg+Ziehen markiert, Pfeile verschieben die markierten Noten (Umschalt: Oktave). Alt schaltet das Raster kurz aus.
4. Spielen ohne MIDI-Keyboard: Auf Instrument-Spuren sind A bis L die weißen und W E T Z U O P die schwarzen Tasten, Komma und Punkt wechseln die Oktave. Drums liegen wie die Pads auf dem Bildschirm auf 1234, QWER, ASDF und YXCV (Aufnahme dort mit Strg+R statt R). Ein MIDI-Keyboard wird beim Einstecken erkannt. Piano Roll: Tonart und Tonleiter halten neue Noten sauber, dazu Akkorde per Klick, Rolls, Zufall, Arpeggio und Humanize. Rechtsklick auf einen Step stellt Lautstärke, Rolls und Zufall ein. MIDI-Dateien lassen sich ins Fenster ziehen, speichern geht unter Datei oder mit dem Knopf MIDI. Im Synth und im Sampler lässt Glide überlappende Noten ineinander rutschen. Der Browser (F8) findet Samples, Kits und Sounds, spielt sie beim Anklicken vor und merkt sich Favoriten.
5. Mit Loop und Aufnahme kommt bei jedem Durchgang dazu, was du spielst. `Tight aufnehmen` legt es direkt aufs Raster.
6. Pattern in der Übersicht am rechten Rand länger ziehen wiederholt es. Doppelklick auf eine leere Stelle macht ein neues.
7. Rechtsklick auf einen Audio-Clip: Tempo an den Loop anpassen, in einen Sampler laden oder auf 16 Pads zerschneiden.

### Mix

1. `Mixer` unten zeigt alle Spuren nebeneinander, der Master steht immer rechts.
2. `+ Plugin`: EQ (Punkte mit der Maus ziehen, Mausrad macht schmal oder breit, Doppelklick setzt zurück, dahinter läuft das Spektrum), Kompressor, Limiter (lauter ohne Übersteuern, gehört ganz ans Ende vom Master), Hall, Delay, Dämon und rund 40 freie Plugins sind eingebaut. Installierte VST3 zeigt die DAW nur, wenn `Datei`, `Installierte VST3 mit anzeigen` an ist. Die 64-Bit-DAW lädt nur 64-Bit-Plugins, die 32-Bit-DAW nur 32-Bit-Plugins.
3. Punkt vor dem Plugin: an und aus. Name: Fenster. Rechte Maustaste: verschieben, entfernen.
4. `+ Send` schickt einen Teil der Spur auf eine Effektspur. Der Balken stellt ein, wie viel.
5. `→ Master` leitet die Spur in eine Gruppe um.
6. `A` zeigt eine Automationslinie in der Spur: Lautstärke, Pan, Sends und alle Regler der Plugins. Klick setzt einen Punkt, Ziehen verschiebt ihn, Rechtsklick löscht ihn. Der zuletzt bewegte Regler steht ganz oben.
7. Plugin-Instrumente: `+ Spur`, dann Mehr Instrumente (JX10, DX10, E-Piano, Klavier).

Reglerbewegungen in Plugin-Fenstern gehören nicht zum Undo der DAW, werden aber gespeichert. Latenz von Plugins gleicht die DAW zwischen den Spuren aus.

Einmal pro Minute wird das Projekt nebenbei gesichert. Nach einem Absturz fragt die DAW beim Start, ob sie die Sicherung zurückholen soll.

### Tastenkürzel

F1 oder `Datei`, `Tastenkürzel...` zeigt alle Kürzel auf einen Blick, mit Suche. Klick auf eine Taste und die neue drücken, x nimmt sie weg, `Standard` holt die alte zurück. Gehört die Taste schon zu etwas anderem, wechselt sie den Besitzer, und unten steht, wem sie jetzt fehlt. Menüs und Tooltips nennen immer die Taste, die gerade gilt. Auch Punch, Metronom, Spur stumm, solo, scharf, einfrieren und einiges mehr können eine Taste bekommen. Pfeil hoch und runter wechseln die Spur, + und - zoomen.

### Projektstände, Vorlagen, Presets

- `Datei`, `Projektstände`: Strg+Umschalt+S legt den jetzigen Stand unter einem Namen beiseite, das Projekt läuft normal weiter. Ein Klick bringt ihn zurück. Was dabei gerade offen war, wird vorher selbst als Stand abgelegt. Oder ein Stand wird ein neues Projekt.
- `Datei`, `Neues Projekt aus Vorlage`: jedes Projekt lässt sich als Vorlage sichern, nur mit Spuren, Sounds, Plugins und Mixer oder mit allem. Eine davon kann bei `Neues Projekt` immer genommen werden.
- Rechtsklick auf eine Spur oder `+ Plugin` im Mixer, `Eigene Presets`: sichert Instrument und Plugin-Kette einer Spur (auch vom Master) und lädt sie woanders. Lautstärke, Pan und Clips der Spur bleiben dabei stehen. Eine Kette ohne Instrument kommt hinter das Instrument der Spur. `+ Spur`, `Aus eigenem Preset` macht gleich eine neue Spur daraus. Automation, Sends und Sidechain-Wege gehören zum Song und kommen nicht mit.

## Projekte

`Name.m4nu` ist die Projektdatei, `Name Audio` daneben enthält alle benutzten Audiodateien. `Name Stände` die Projektstände. Alles zusammen kopieren oder hochladen. Aufnahmen aus nie gespeicherten Projekten liegen in `Musik\M4NU DAW\Aufnahmen`, Vorlagen und Spur-Presets daneben in `Vorlagen` und `Spur-Presets`.

## Aufbau

- `Source/engine/`: der Kern. Kennt weder Fenster noch Audiogerät (Ausnahme: `DeviceIO`).
  - `Song`: das Projekt als reine Daten. Undo ist eine Kopie davon.
  - `Notes`: Noten, Pattern und Instrumente als Daten. `Sounds`: Werksounds, Samples und die Stimmen, die daraus Ton machen.
  - `SongStream`: ein Durchlauf durch den Song ab einer Stelle, alle Spuren vorausberechnet.
  - `PluginHost`: besitzt die laufenden Plugins. `Mixer`: Plugins, Sends, Gruppen, Automation und Latenzausgleich.
  - `PlaybackEngine`: tauscht Streams, Metronom, Mithören. `Recording`: schreibt Aufnahmen. `Exporter`: Mix, Stems und eingefrorene Spuren. `Mp3Writer`: MP3 über Windows.
- `Source/Session`: das offene Projekt mit Undo, Import, Aufnahme, Speichern. `SessionFiles`: Projektstände, Vorlagen und Presets.
- `Source/PluginLibrary`: sucht VST3-Plugins, jedes in einem eigenen Prozess, damit ein kaputtes nichts mitreißt. `Source/BackupKeeper`: die Sicherung nebenbei.
- `Source/ui/`: Oberfläche. `Shortcuts`: welche Taste was macht.
- `plugins/`: Hall und Delay. V0K4LZ und Master Channel sind bewusst nicht dabei, sie bleiben Einzel-Plugins. Dazu freie Plugins anderer, alle unter MIT-Lizenz, die Lizenztexte stehen in `Lizenzen.txt` und müssen beim Weitergeben dabei sein: `airwindows/` (Chris Johnson, Paul Walker), `mda/` (Paul Kellett, M.I. Hollemans), `signalsmith/` (Geraint Luff, steckt im Dämon).
- `tests/engine_check.cpp`: prüft Kern und Projektverwaltung ohne Audiogerät. `tests/plugin_check.cpp`: prüft die eingebauten Plugins. `tools/check-plugins.ps1` lädt alle installierten VST3 einzeln und schreibt auf, welche nicht gehen.

Regeln im Kern: Der Audio-Thread nimmt keine Locks und belegt keinen Speicher. Dateien liest und schreibt nur der Disk-Thread. Ein Sprung oder Schnitt baut immer einen neuen Stream. Die Zeitachse läuft auch bei Aussetzern weiter, damit Aufnahmen im Takt bleiben. Ein Schnitt ändert nie `fileStart`, deshalb bleiben beide Hälften samplegenau.
