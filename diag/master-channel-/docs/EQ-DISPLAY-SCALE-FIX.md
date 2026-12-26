# M4NU Master Channel — EQ display scale fix

- EQ response display is fixed at +18 dB to -18 dB, matching the ±18 dB band gain range.
- Activating Low Cut or High Cut does not change the graph's vertical scale.
- Cut response is clipped at the plot boundary; no extra lower range or secondary display region is drawn.
- EQ filter coefficients, DSP processing, parameter IDs, and audio path are unchanged.

History: an intermediate version used -24 dB as the floor (see `Source/PATCH_NOTES.txt`). The code review of 22.12.2026 set it to -18 dB as described here.

Validation: MSVC Release build passed on 22.12.2026. A visual check in FL Studio is still pending.
