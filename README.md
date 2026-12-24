# M4NU DAW (Arbeitstitel)

Eigene DAW für Windows 10 (ab Version 1607), 64 und 32 Bit. Eigener Kern, JUCE 9 für Fenster und Audiogerät.

Stand: Etappe 3. Mehrere Spuren, Aufnahme mit Vorzähler, Metronom und Punch, Schneiden, Fades, Mixer, Undo, Projekte, WAV-Export. Dazu Beats: Drums, Synth, Sampler, Step-Sequencer, Piano Roll, Loop.

## Bauen

Nötig: Visual Studio 2022 (Desktopentwicklung mit C++) und CMake 3.22 oder neuer. JUCE wird unter `C:\safe\Juce\JUCE` gesucht (oder über `JUCE_DIR`), sonst in Version 9.0.7 geladen.

`tools\build.cmd` baut beide Versionen, lässt die Prüfungen laufen und legt die Programme in `out\` ab.

## Bedienung

| Taste | Funktion |
| --- | --- |
| Leertaste | Play / Stopp |
| R | Aufnahme an / aus (auf alle Spuren mit rotem R) |
| Strg+L | Loop an / aus |
| Pos1 | Zum Anfang |
| S | Clip am Abspielkopf teilen (nur auf Audiospuren, sonst über das Rechtsklick-Menü) |
| Entf | Clip löschen |
| Strg+D | Clip verdoppeln |
| Strg+Z / Strg+Y | Rückgängig / Wiederholen |
| Strg+S / Strg+O / Strg+I | Speichern / Öffnen / Audio importieren |
| F | Alles zeigen (nur auf Audiospuren) |
| Strg+Mausrad / Umschalt+Mausrad | Zoom / seitlich scrollen |

Maus: Clip ziehen verschiebt ihn (auch auf andere Spuren), am Rand ziehen kürzt ihn, die Punkte oben in den Ecken sind die Fades. Alt schaltet das Raster kurz aus. Im Lineal: links klicken springt, rechts ziehen setzt den Bereich für Loop und Punch.

### Beats

1. `+ Spur`, dann Drums, Synth oder Sampler. Unten gehen Sounds und Editor auf.
2. Drums: im Step-Sequencer klicken oder ziehen. Rechtsklick auf einen Schlag wechselt normal, laut, leise.
3. Melodien: im Piano Roll klicken, dabei ziehen macht die Note länger. Rechtsklick löscht, Strg+Ziehen markiert, Pfeile verschieben die markierten Noten (Umschalt: Oktave). Alt schaltet das Raster kurz aus.
4. Spielen ohne MIDI-Keyboard: Auf Instrument-Spuren sind A bis L die weißen und W E T Z U O P die schwarzen Tasten, Komma und Punkt wechseln die Oktave. Drums liegen wie die Pads auf dem Bildschirm auf 1234, QWER, ASDF und YXCV (Aufnahme dort mit Strg+R statt R). Ein MIDI-Keyboard wird beim Einstecken erkannt.
5. Mit Loop und Aufnahme kommt bei jedem Durchgang dazu, was du spielst. `Tight aufnehmen` legt es direkt aufs Raster.
6. Pattern in der Übersicht am rechten Rand länger ziehen wiederholt es. Doppelklick auf eine leere Stelle macht ein neues.
7. Rechtsklick auf einen Audio-Clip: Tempo an den Loop anpassen, in einen Sampler laden oder auf 16 Pads zerschneiden.

Audio-Clips folgen einer Tempoänderung nicht, Pattern schon. Time-Stretch gibt es noch nicht.

## Projekte

`Name.m4nu` ist die Projektdatei, `Name Audio` daneben enthält alle benutzten Audiodateien. Beides zusammen kopieren oder hochladen. Aufnahmen aus nie gespeicherten Projekten liegen in `Musik\M4NU DAW\Aufnahmen`.

## Aufbau

- `Source/engine/`: der Kern. Kennt weder Fenster noch Audiogerät (Ausnahme: `DeviceIO`).
  - `Song`: das Projekt als reine Daten. Undo ist eine Kopie davon.
  - `Notes`: Noten, Pattern und Instrumente als Daten. `Sounds`: Werksounds, Samples und die Stimmen, die daraus Ton machen.
  - `SongStream`: ein Durchlauf durch den Song ab einer Stelle, alle Spuren vorausberechnet.
  - `PlaybackEngine`: tauscht Streams, Metronom, Mithören. `Recording`: schreibt Aufnahmen. `Exporter`: WAV-Export.
- `Source/Session`: das offene Projekt mit Undo, Import, Aufnahme, Speichern.
- `Source/ui/`: Oberfläche.
- `tests/engine_check.cpp`: prüft Kern und Projektverwaltung ohne Audiogerät.

Regeln im Kern: Der Audio-Thread nimmt keine Locks und belegt keinen Speicher. Dateien liest und schreibt nur der Disk-Thread. Ein Sprung oder Schnitt baut immer einen neuen Stream. Die Zeitachse läuft auch bei Aussetzern weiter, damit Aufnahmen im Takt bleiben. Ein Schnitt ändert nie `fileStart`, deshalb bleiben beide Hälften samplegenau.
