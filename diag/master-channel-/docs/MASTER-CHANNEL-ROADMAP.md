# M4NU Master Channel — Engineering Roadmap

Stand: 21.12.2026
Basis: Repository branch `main`, native JUCE project at repository root.

## Product boundary and delivery order

The Master Channel is an independent native JUCE plugin. V0K4LZ is a separate product and is not part of this project.

**Native DSP and the VST3 are the primary product.** All mastering algorithms, parameter behavior, latency, metering, state compatibility and release validation are implemented and qualified in the native JUCE processor first. The browser edition is deliberately deferred until the native DSP/VST3 behavior is stable and accepted. It must not drive native DSP design or be used as evidence of native audio quality.

Delivery order:
1. Native JUCE DSP implementation and regression measurements.
2. Native VST3 build and DAW host validation; Standalone is a secondary native validation target.
3. Freeze and document the native parameter/DSP behavior and reference results.
4. Build the web edition afterward, mapping its controls and behavior to the validated native design where technically feasible.

Keep plugin code, plugin identifiers, parameter state, presets, tests and release artifacts independent from V0K4LZ.

## Verified baseline

- Native JUCE project: `CMakeLists.txt`, target `M4NUMasterChannel`.
- Formats configured: VST3 and Standalone.
- Processor/editor sources: `Source/PluginProcessor.*`, `Source/PluginEditor.*`.
- Six-band parametric EQ with Stereo/Mid/Side modes and Bell, shelf and cut filter types.
- Stereo-linked compressor with adjustable 0–18 dB soft knee, peak/RMS detector blend, sidechain high-pass, latency-aligned parallel blend, manual makeup and smoothed auto-makeup.
- Three saturation modes, 8x saturation/stereo-image oversampling.
- Three-band M/S stereo-width stage with nominal 180 Hz / 2.5 kHz LR4 crossovers, independent low/mid/high width controls, global width and bass-mono control.
- Adaptive ADAA clipper with 16x processing relative to the host rate (2x after the 8x main oversampling stage), including smoothed transient and sustain response controls.
- Sample limiter plus a separate 16x oversampled true-peak stage and lookahead.
- Input/output peak and RMS, correlation, spectrum, LUFS M/S/I, LRA and true-peak metering.
- Bypass, match, delta, monitor modes, user presets and reference-spectrum workflow.

## Target architecture gaps

The following requested mastering features are not yet implemented as specified:

1. Input stage: explicit smoothed trim/DC blocker and a documented input peak/RMS stage.
2. EQ: retain six-band compatibility while adding a deliberate per-band M/S mastering workflow and validated filter transitions.
3. Bus compressor: configurable soft knee, peak/RMS blend, sidechain HPF, auto release, manual/smoothed auto-makeup and latency-correct parallel mix. Implemented in source; measurement and host validation remain open.
4. Saturation: 8x path implemented; calibrated pre-/de-emphasis, asymmetric harmonic models and verified DC/alias measurements remain open.
5. Stereo imaging: three LR4 bands (low/mid/high) with independent width parameters and existing bass-mono/global width are now implemented in the native processor. Correlation protection, dedicated crossover controls, editor controls and crossover/reconstruction measurements remain open.
6. Clipper: separately controllable enable, maximum reduction, drive and transient/sustain response with ADAA and oversampling. Mix, knee control and Delta audition remain open.
7. True-peak limiter: validated inter-sample detector, lookahead and release behavior against an independent reference; publish a ceiling guarantee only after measurement.
8. Output: optional TPDF/noise-shaped dither, K-weighted loudness and separately exposed clipper/limiter gain reduction.

## Implementation order and acceptance gates

### Stage 0 — Baseline preservation
- Preserve all existing parameter IDs, plugin codes, session compatibility and factory presets.
- Capture baseline test output and build metadata before DSP changes.
- Browser edition is deferred; do not develop browser DSP in parallel with native DSP.

### Stage 1 — Realtime and metering correctness
- Re-run the existing latency, oversized-block, preset/state and realtime-allocation probes.
- Add tests for mono/stereo bus layouts, NaN/Inf recovery, sample-rate changes and parameter automation.
- Verify that all host latency changes are published safely and match measured impulse latency.
- Validate LUFS and LRA against known reference signals and an independent implementation.

### Stage 2 — Compressor
- [x] Add soft-knee control and peak/RMS blend while preserving existing defaults.
- [x] Add latency-aligned parallel mix and smoothed auto-makeup controls.
- [ ] Measure static curve, attack/release, stereo linking, sidechain filtering, auto-makeup response and null/latency alignment.
- Add deterministic tests for static curve, attack/release, stereo linking, sidechain filtering and null/latency alignment.

### Stage 3 — Multiband stereo imaging
- [x] Implement fixed 180 Hz / 2.5 kHz complementary LR4 splits and independent low/mid/high M/S width controls.
- [x] Preserve the existing global width and bass-mono controls; smooth all three band-width parameters.
- [x] Add optional correlation protection: 50 ms M/S power estimate, side-energy cap at mid energy, 10 ms attack / 100 ms recovery smoothing. Dedicated mono/correlation response measurements remain required.
- [x] Expose independent low/mid/high width controls in the native editor.
- [x] Expose low/high LR4 crossover parameters (60–600 Hz and 800–10 kHz); 50 ms smoothing and coefficient updates per host block. Editor controls and measured reconstruction validation remain open.
- [ ] Test crossover magnitude/phase, reconstruction, mono compatibility and stereo-width response.

### Stage 4 — Saturation and clipper
- [x] Raise the native saturation/stereo-image path to 8x; the downstream clipper now runs at 16x relative to the host rate.
- [x] Add smoothed transient and sustain response controls to the native clipper.
- [x] Connect the registered clipper enable and maximum-reduction parameters to the DSP (previously the clipper enable followed the limiter toggle and reduction was hard-coded).
- [ ] Validate oversampling factors, filter latency, CPU cost and alias rejection explicitly.
- Add selectable saturation behavior only with measured harmonic/aliasing results.
- [x] Add a smoothed clipper drive control with inverse linear compensation around the ADAA curve.
- [x] Add a latency-aligned clipper dry/wet mix inside the shared 16x oversampled block; no unaligned host-rate branch is crossfaded.
- [x] Add smoothed ADAA clipper knee control.
- [x] Add a dedicated clipper Delta audition (local wet-minus-dry, scaled by the clipper mix); it is independent of the global chain Delta.
- Test THD, THD+N, alias energy, DC offset, peak behavior and latency.

### Stage 5 — True-peak limiter and output
- Validate the true-peak detector against an independent oversampled or standards-based reference corpus.
- Test inter-sample peaks, ceiling error, lookahead, release, stereo linking and bypass alignment.
- Verify dither statistics and noise shaping at 16/24-bit output.
- Verify LUFS M/S/I and LRA against reference measurements.

### Stage 6 — Native VST3 release qualification
- Clean Windows x64 Release build using the declared JUCE version.
- VST3 host validation is the primary release gate; Standalone audio-device validation is secondary.
- Preset/state round-trip, automation, mono/stereo, sample rates and block sizes.
- CPU and memory measurements with editor closed and open.
- No release download until all native acceptance gates pass.

### Stage 7 — Web edition (deferred)
- Begin only after the native DSP and VST3 behavior have passed their acceptance gates.
- Treat browser audio limitations explicitly; do not claim bit-identical parity unless measured.
- Port the approved parameter model and user-facing behavior, not an unvalidated parallel DSP design.

## Change-control rules

- Do not silently rename or reuse existing parameter IDs.
- New controls receive stable, versioned IDs and explicit defaults.
- DSP changes must include focused regression tests and updated measurement records.
- Never describe an unrun build, host check or measurement as passed.
- Browser behavior is not evidence of native DSP parity.
