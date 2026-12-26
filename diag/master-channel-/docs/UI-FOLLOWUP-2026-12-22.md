# M4NU Master Channel — UI Follow-up

Date: 2026-12-22

## Limiter layout
- The four primary limiter controls now use the same balanced 2x2 placement helper as the compressor, saturation and imager modules.
- Knob sizing, row spacing and alignment are therefore consistent with the neighboring modules.
- Clipper auxiliary controls remain hidden in the compact limiter face; DSP parameters and processing are unchanged.

## EQ response ribbons
- Individual non-cut band response ribbons now include the active low-cut and high-cut responses as contextual shaping.
- Moving or enabling either cut therefore updates the visual response of the remaining EQ bands, rather than leaving their isolated traces visually unchanged.
- The full summed EQ response remains the main highlighted curve.
- No EQ DSP coefficients, parameter ranges, parameter IDs or audio routing were changed.

## Validation
- Source edits are applied.
- A fresh JUCE/MSVC build and FL Studio visual verification have not been run after these edits.
- The project CMake configuration expects JUCE through `JUCE_DIR` or `M4NU_JUCE_DIR`.
