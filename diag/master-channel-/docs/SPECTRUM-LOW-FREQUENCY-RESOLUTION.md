# Spectrum analyzer – low-frequency resolution update

> **Status 22.12.2026: not applied.** The live analyzer still uses a 4,096-sample window (`SpectrumAnalyzer::ring`); the reference analysis uses a 4,096 window with 2,048 hop. The patch is kept as `archive/spectrum-resolution.patch`.

## Changes
- Live analyzer window increased from 4,096 to 16,384 real samples. The FFT remains 16,384 points, so low-frequency bin spacing is now sample-rate / 16,384 (about 2.93 Hz at 48 kHz), instead of the 4,096-sample window's 11.72 Hz effective resolution.
- Analyzer update hop is 4,096 samples (25% of the window), reducing the update frequency while retaining the same FFT size.
- Reference-spectrum analysis uses the same 16,384-sample window and 8,192-sample hop so live/reference spectral detail is comparable.
- Analyzer traces use mitered joins rather than curved joins to avoid visually rounding narrow local peaks.

## Scope and validation
- EQ filter coefficients, parameter IDs, DSP signal path, and reported plugin latency are unchanged.
- This is an analyzer display/resolution change, not an EQ audio-processing change.
- MSVC Release build and FL Studio visual/audio validation have not yet been run.
