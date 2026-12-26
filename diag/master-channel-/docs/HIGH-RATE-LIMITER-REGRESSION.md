# MASTER CHANNEL – High-Rate Limiter Regression Follow-up

## Additional issue found

Increasing the limiter rings to 65,536 entries made three two-channel ring families substantially larger. Keeping those arrays inline in the processor object would add roughly 1.5 MiB to the object footprint, which is an avoidable stack/host-allocation risk for tests or hosts that instantiate processors in constrained contexts.

## Fix

- Replaced the large inline limiter delay, detector, and monotonic-deque index arrays with heap-backed vectors.
- The vectors are sized and zero-initialized in `prepareToPlay`, outside the audio callback.
- The callback retains fixed-capacity indexing and performs no vector growth or resizing.
- Limiter ring indices and deque counts are reset during preparation.

## Regression coverage added

The existing real-time allocation probe now exercises 192 kHz and 384 kHz stereo callbacks with the limiter lookahead set to 20 ms, in addition to its prior cases. This expands the intended runtime coverage but does not constitute a passing result until the Windows test executable is built and run.

## Validation boundary

Static changes only. Native compilation and execution remain outstanding. The allocation probe intercepts C++ `operator new` and `operator new[]`; it does not prove absence of direct `malloc`, aligned allocation, platform allocation, or hidden synchronization in third-party code.
