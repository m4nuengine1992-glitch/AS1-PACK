# M4NU Master Channel — Realtime hardening

## Changes in this revision

1. **FFT moved off the audio callback.** `processBlock()` now copies stereo analysis frames into fixed-size, preallocated single-producer/single-consumer queues. The processor's JUCE message-thread timer drains those queues and performs the FFT/aggregation. If a queue is full, analysis frames are dropped; the audio thread never waits.
2. **Host latency reporting moved off the audio callback.** `processBlock()` publishes a pending latency through an atomic integer. `setLatencySamples()` is called by the processor message-thread timer.
3. **Spectrum reset is message-thread-owned.** Audio-thread reset requests are atomic flags; the timer performs the non-real-time analyzer reset. This avoids concurrent access to FFT state.
4. **DSP/UI translation-unit separation.** The processor implementation no longer includes `PluginEditor.h`; `createEditor()` is implemented in `Source/PluginEditorFactory.cpp`.
5. **Regression targets.** CMake/CTest now registers engine, DSP, clipper and callback-allocation probes.
6. **Callback allocation probe.** `tests/realtime_alloc_check.cpp` tracks C++ `operator new`/`new[]` across 512 prepared callback invocations with an active signal.

## Remaining verification

- The allocation probe covers C++ `new`/`new[]`; it does not intercept every possible direct `malloc`, platform allocator or aligned allocation path.
- Full transitive lock-freedom still needs runtime instrumentation and host stress tests.
- SIMD is not force-enabled. Release builds should be profiled on supported x86-64 and ARM hosts before introducing architecture-specific code or compiler flags.
- CMake/CTest and VST3 host tests require the configured JUCE checkout and Windows toolchain; this environment has not built the native plugin after these changes.
- Existing CPU baselines are historical and must not be presented as post-change performance measurements.