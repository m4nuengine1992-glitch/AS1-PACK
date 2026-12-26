# M4NU V0K4LZ — Realtime hardening work log

## Changes in this revision

1. **Host latency reporting moved out of `processBlock()`.** The audio callback now publishes the requested latency through an atomic integer. A JUCE message-thread timer applies `setLatencySamples()` at 30 Hz. This removes `AsyncUpdater::triggerAsyncUpdate()` from the audio callback and avoids host notification from the realtime thread.
2. **DSP/UI translation-unit separation.** `PluginProcessor.cpp` no longer includes `PluginEditor.h`. The `createEditor()` factory implementation is isolated in `Source/PluginEditorFactory.cpp`.
3. **Automated regression targets.** CMake/CTest now registers engine, chain, DSP, clipper, and callback-allocation probes.
4. **Callback allocation probe.** `tests/realtime_alloc_check.cpp` tracks C++ `operator new`/`new[]` allocations during 512 prepared callback invocations. It reports `REALTIME_CPP_HEAP_ALLOCATIONS` and fails when the count is non-zero.

## Remaining verification

- This environment does not contain the JUCE checkout configured by the project (`C:/safe/Juce/JUCE`). The updated targets have therefore not been compiled or run here.
- The allocation probe catches C++ `new`/`new[]`; it is not a complete interception of direct `malloc` calls, platform allocators, or all aligned allocation paths.
- Lock-freedom of every transitive JUCE/DSP call still requires runtime instrumentation and source review. No blanket claim of complete realtime safety is made.
- SIMD/AVX/NEON was not force-enabled. The plugin is cross-platform; architecture-specific flags without per-target profiling and fallback paths could reduce compatibility. The next valid step is release-build profiling on supported x86-64 and ARM hosts, then vectorize measured hotspots.
- Existing baseline measurements are historical and are not post-change performance results.

## Validation status

Source-level review completed for the edits above. Build, CTest, VST3 host validation, and post-change CPU measurements remain pending a Windows build with the configured JUCE version.


## Follow-up regression hardening

- Added Source/PluginEditorFactory.cpp to the plugin link target.
- Registered engine, chain, DSP, clipper and C++ callback-allocation probes with CTest. The missing historical vst3_load_probe.cpp is not treated as reproducible; VST3 host validation remains a separate manual/host check.
- Corrected user-preset restoration: APVTS PARAM.value is already normalized, so it is passed directly to setValueNotifyingHost. The chain probe covers skewed frequency and choice parameters.
- Global Bypass exits before DSP chain setup/processing after the latency-aligned comparison path and basic meter/spectrum updates.
- The true-peak limiter stage is skipped when the limiter is off; its 128-sample lookahead is included in reported chain latency only while enabled.
- Removed the unused bypassLatched member.
- Gate lookahead changes slew the fractional delay tap over approximately 5 ms while retaining configured target latency.
- These source changes require a fresh Windows/JUCE Release build and CTest run; no post-fix pass claim is made until that run completes.
