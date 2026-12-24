# M4NU DAW (Arbeitstitel)

Eigene DAW für Windows 10 (ab Version 1607), 64 und 32 Bit. Eigener Kern, JUCE 9 für Fenster und Audiogerät.

Stand: Etappe 2. Mehrere Spuren, Aufnahme mit Vorzähler, Metronom und Punch, Schneiden, Fades, Mixer, Undo, Projekte, WAV-Export.

## Bauen

Nötig: Visual Studio 2022 (Desktopentwicklung mit C++) und CMake 3.22 oder neuer. JUCE wird unter `C:\safe\Juce\JUCE` gesucht (oder über `JUCE_DIR`), sonst in Version 9.0.7 geladen.

`tools\build.cmd` baut beide Versionen, lässt die Prüfungen laufen und legt die Programme in `out\` ab.

## Bedienung

| Taste | Funktion |
| --- | --- |
| Leertaste | Play / Stopp |
| R | Aufnahme an / aus (auf alle Spuren mit rotem R) |
| Pos1 | Zum Anfang |
| S | Clip am Abspielkopf teilen |
| Entf | Clip löschen |
| Strg+D | Clip verdoppeln |
| Strg+Z / Strg+Y | Rückgängig / Wiederholen |
| Strg+S / Strg+O / Strg+I | Speichern / Öffnen / Audio importieren |
| F | Alles zeigen |
| Strg+Mausrad / Umschalt+Mausrad | Zoom / seitlich scrollen |

Maus: Clip ziehen verschiebt ihn (auch auf andere Spuren), am Rand ziehen kürzt ihn, die Punkte oben in den Ecken sind die Fades. Alt schaltet das Raster kurz aus. Im Lineal: links klicken springt, rechts ziehen setzt den Punch-Bereich.

## Projekte

`Name.m4nu` ist die Projektdatei, `Name Audio` daneben enthält alle benutzten Audiodateien. Beides zusammen kopieren oder hochladen. Aufnahmen aus nie gespeicherten Projekten liegen in `Musik\M4NU DAW\Aufnahmen`.

## Aufbau

- `Source/engine/`: der Kern. Kennt weder Fenster noch Audiogerät (Ausnahme: `DeviceIO`).
  - `Song`: das Projekt als reine Daten. Undo ist eine Kopie davon.
  - `SongStream`: ein Durchlauf durch den Song ab einer Stelle, alle Spuren vorausberechnet.
  - `PlaybackEngine`: tauscht Streams, Metronom, Mithören. `Recording`: schreibt Aufnahmen. `Exporter`: WAV-Export.
- `Source/Session`: das offene Projekt mit Undo, Import, Aufnahme, Speichern.
- `Source/ui/`: Oberfläche.
- `tests/engine_check.cpp`: prüft Kern und Projektverwaltung ohne Audiogerät.

Regeln im Kern: Der Audio-Thread nimmt keine Locks und belegt keinen Speicher. Dateien liest und schreibt nur der Disk-Thread. Ein Sprung oder Schnitt baut immer einen neuen Stream. Die Zeitachse läuft auch bei Aussetzern weiter, damit Aufnahmen im Takt bleiben. Ein Schnitt ändert nie `fileStart`, deshalb bleiben beide Hälften samplegenau.
