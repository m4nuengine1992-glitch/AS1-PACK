# M4NU DAW (Arbeitstitel)

Eigene DAW für Windows 10 (ab Version 1607), 64 und 32 Bit. Eigener Kern, JUCE 9 für Fenster und Audiogerät.

Stand: Etappe 1. Eine Audiodatei öffnen, abspielen, springen, Lautstärke, Audiogerät wählen.

## Bauen

Nötig: Visual Studio 2022 (Desktopentwicklung mit C++) und CMake 3.22 oder neuer. JUCE wird unter `C:\safe\Juce\JUCE` gesucht (oder über `JUCE_DIR`), sonst in Version 9.0.7 geladen.

`tools\build.cmd` baut beide Versionen, lässt die Prüfungen laufen und legt die Programme in `out\` ab.

## Bedienung

| Taste | Funktion |
| --- | --- |
| Leertaste | Play / Stopp |
| Pos1 | Zum Anfang |
| Strg+O | Datei öffnen |

## Aufbau

- `Source/engine/`: der Kern. Kennt weder Fenster noch Audiogerät (Ausnahme: `DeviceOutput`).
- `Source/ui/`: Oberfläche.
- `tests/engine_check.cpp`: prüft den Kern ohne Audiogerät.

Regeln im Kern: Der Audio-Thread nimmt keine Locks und belegt keinen Speicher. Dateien liest nur der Disk-Thread. Ein Sprung baut immer einen neuen Stream, ein laufender wird nie zurückgespult.
