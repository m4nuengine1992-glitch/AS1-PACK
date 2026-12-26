# V0K4LZ — Realtime hardening

Der detaillierte Änderungs- und Prüfstatus liegt im Quellcodepaket unter
`DSP-REALTIME-HARDENING.md`.

## Noch offen
- Vollständigen Source-Baum aus dem Archiv in diesen Ordner importieren.
- Native Windows/Visual Studio 2022 Build mit passender JUCE-Version ausführen.
- CTest und Callback-Allokationsprobe ausführen.
- Indirekte Allocator-/Lock-Aufrufe instrumentieren.
- Release-CPU-Profiling für x86-64 und ARM durchführen, erst danach SIMD-Hotspots gezielt optimieren.
