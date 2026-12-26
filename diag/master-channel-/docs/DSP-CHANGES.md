# DSP-Änderungen

Die Korrekturen aus dem Code-Review vom 22.12.2026 stehen in `CODE-REVIEW-2026-12-22.md`. Kompressor-Makeup/Parallel und Clipper-Drive/Mix/Knee sind inzwischen als echte Parameter vorhanden; der Abschnitt „Nicht Teil dieser Änderung“ beschreibt den damaligen Stand.

## Umgesetzt

- EQ-Koeffizienten nähern sich dem Ziel über 8 ms, statt bei jeder Reglerbewegung zu springen.
- Mono-Loudness summiert nur den vorhandenen Kanal.
- Integrated LUFS speichert bis 288000 Hops, etwa 8 Stunden bei 100 ms.
- Loudness Range nach EBU Tech 3342: Short-Term-Werte alle 100 ms, absolutes Gate −70 LUFS, relatives Gate −20 LU, Perzentile 10 und 95, Histogramm mit 0,1 LU.
- Die Fußzeile zeigt LRA neben M, S, I und TP. Zielabweichungen bleiben in der Output-Anzeige.
- Host-Blöcke über der vorbereiteten Größe werden in vorbereiteten Stücken verarbeitet. Der Audio-Callback vergrößert dafür keine Puffer.

## Unverändert

Parameter-IDs, Factory-Presets, Plugin-Kennung, VST3-Format, Signalkette und die bestehenden Reglerflächen. Es wurden keine neuen Bearbeitungsmodule und keine neuen Parameter angelegt.

## Nicht Teil dieser Änderung

Multiband, linearphasiger EQ, zusätzliche Saturationsmodelle, Clipper-Drive/Mix, Kompressor-Makeup und Parallel Compression. Diese Punkte des Ausbauauftrags sind nicht als Attrappen eingebaut.
