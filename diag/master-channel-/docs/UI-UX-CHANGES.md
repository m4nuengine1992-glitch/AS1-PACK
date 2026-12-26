# M4NU Master Channel — UI/UX Update

> **Status 22.12.2026: not applied.** The source code does not contain these changes. The patch is kept as `archive/m4nu-ui-ux-fix.patch`; it was written against an older state and must be rebased before it can be applied.

## Changes in this package

- A/B compare now draws the inactive compare bank's combined EQ response as a subdued silver reference curve while the active bank remains gold and editable.
- EQ cut bands (including band 1 low-cut and band 6 high-cut) no longer change Q during ordinary frequency positioning. Hold Shift while dragging vertically to adjust Q. Gain-type bands retain vertical gain control.
- EQ graph tooltip documents the interaction model; mouse wheel continues to adjust Q for Q-capable filters.
- Input/output correlation captions are now explicit (`INPUT CORR` / `OUTPUT CORR`) instead of the ambiguous `L/R PHASE` label. The measurement itself is unchanged; it is not a second stereo-width control.
- Bypass button is fully labelled `BYPASS`; comparison tooltips now describe their exact behavior.
- Saturation remains before stereo image in the DSP signal flow (EQ → compressor → saturation → stereo image → clipper → limiter). No DSP order or parameter changes were made.

## Validation status

- Source-level review completed for the edited sections.
- No MSVC build or CTest run was performed in this environment. Build and host validation remain required on the user's Windows machine.
- No GitLab pipeline was started.

## Files changed

- `Source/PluginProcessor.h`
- `Source/PluginProcessor.cpp`
- `Source/PluginEditor.h`
- `Source/PluginEditor.cpp`
- `Source/EqGraph.h`
