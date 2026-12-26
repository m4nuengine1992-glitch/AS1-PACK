# M4NU Master Channel — DSP/UI fixes (2026-12-22)

## Implemented

- Replaced the stereo-image low/mid/high subtraction split with complementary LR4 LP/HP pairs. The low branch is phase-aligned with a high-crossover all-pass; the three bands sum to the expected all-pass response.
- Replaced the bass-mono high-pass/subtraction construction with a complementary LR4 low/high split. Bass mono attenuates the side component below the selected crossover while preserving a flat all-pass magnitude response.
- Added the missing audio-thread smoother target updates for clipper mix/knee and all five multiband-image controls.
- Made the true-peak limiter's release envelope follow the Auto/Manual release setting.
- Scaled clipper idle memory by drive and made the shaping gate account for drive and knee.
- Clamped rolling loudness sums after ring-buffer subtraction to prevent negative floating-point residue.
- Reworked EQ graph caches and spectrum traces to fixed-size arrays and reusable preallocated paths; removed per-frame path/vector construction.
- Added a visible CLIP enable control alongside DELTA in the expanded limiter/clipper panel; removed the ineffective saturation SET control.
- Explicitly reset RMS blend, multiband image values/crossovers and clipper delta when applying factory presets. All slider origin-reset registrations remain automatic through the common knob setup.
- Retained safe asynchronous editor callbacks and reduced the editor timer to 30 Hz.
- Added JUCE GUI initialisation to the PDC impulse and realtime-allocation probes.

## Validation

- `image_lr4_check`: PASS; complementary bass split and three-band LR4 magnitude errors are below 1e-8 over 20 Hz–20 kHz.
- Existing standalone `bass_lr4_check`: executes successfully.
- Static check: EQ graph contains no `std::vector` cache or local per-paint trace `juce::Path`.
- Full JUCE configure/build and JUCE-backed CTest suite were not executable in this environment: the archive contains generated Windows build output but not the JUCE source tree (`JUCE/CMakeLists.txt`). The project expects JUCE at `C:/safe/juce/juce` on the user's Windows machine. The active build helpers use this same path.

## Not claimed

No Windows VST3/Standalone build, FL Studio host validation, realtime-allocation test run, or complete JUCE DSP suite pass is claimed by this report.
