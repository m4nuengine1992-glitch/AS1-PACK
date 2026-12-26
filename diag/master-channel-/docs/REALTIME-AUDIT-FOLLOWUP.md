# MASTER CHANNEL DSP / Real-Time Audit – Follow-up

## Static review scope
Reviewed the current `main` source for callback allocation/locking paths, oversampling preparation, analyzer queue ownership, block-size handling, and Windows build helper scripts.

## Findings

- The `referenceLock` uses are confined to reference-file/name access and state serialization. No call site was found in `processBlock` or its DSP helpers; it is not currently a callback lock.
- The analyzer uses a bounded power-of-two SPSC ring. The audio callback is the producer (`queueWrite`), and the 30 Hz timer is the consumer (`queueRead`). FFT/window/ring processing is performed by the timer-side service, not in the callback.
- Oversampling instances and scratch buffers are initialized in `prepareToPlay`. The 8x main oversampler is prepared for `preparedMaximumBlock`; the 2x clipper is prepared for the corresponding 8x high-rate block; its dry scratch is sized for the resulting 16x block. The 16x true-peak paths are prepared for the base-rate block size.
- Oversized host blocks are processed as pre-sized slices. The normal callback path has a defensive size check and returns without processing if an unchunked block exceeds prepared scratch capacity. This is safe from an out-of-bounds write, but would leave that block unprocessed if the chunking precondition were ever invalid.
- The true-peak meter and limiter share `truePeakScratch`, but their calls are sequential within the callback and each uses a distinct oversampling instance.
- The Windows `build_probe.cmd` and `build_bench.cmd` contained hard-coded paths from the original local checkout and manual linker invocations that did not match the repository CMake build graph.

## Changes in this follow-up
- Replaced `build_probe.cmd` with a compatibility wrapper around `run_checks.cmd`, so probe builds use the same repo-relative CMake/VS2022/JUCE configuration as the supported test path.
- Reworked `build_bench.cmd` to configure through CMake, build the existing `master_engine_bench` target, and run the resulting executable.
- No DSP algorithm or parameter behavior was changed.

## Validation status
This was a static source and build-script review. No native Windows/Visual Studio/JUCE build was executed in this environment. Therefore no compile, CTest, real-time allocation, benchmark, or DAW-host pass is claimed. Run `tools/run_checks.cmd` and `tools/build_bench.cmd` on a configured Windows machine to establish those results.
