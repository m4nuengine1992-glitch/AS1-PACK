# MASTER CHANNEL – Oversampling / Limiter Audit

## Confirmed capacity defect

The limiter operates after the main 8x oversampler. Its requested lookahead window is therefore calculated in oversampled samples:

`delaySamples = lookaheadMs × 0.001 × sampleRate × 8`

The previous `limiterDelayCapacity` was 16,384 samples. At 192 kHz and a 20 ms lookahead, the requested window is 30,720 samples, but the code clamps it to 16,382. The effective lookahead was consequently about 10.67 ms while the reported plugin latency continued to account for 20 ms. This caused a mismatch between requested and actual limiter lookahead at high host sample rates.

## Fix

- Increased the power-of-two delay ring capacity to 65,536 samples.
- Added a compile-time power-of-two assertion because the ring uses a bit mask.
- 65,536 samples cover 20 ms at 8x oversampling through 384 kHz host rate (61,440 samples).
- The change affects only limiter delay/detector/deque storage capacity. It does not change the gain algorithm, parameter ranges, or ordinary-rate delay behavior.

## Other reviewed paths

- The 8x main oversampler is initialized for the prepared base-rate maximum block.
- The 2x clipper is initialized for the 8x main oversampled block; its dry scratch is sized for the resulting 16x block.
- The true-peak oversamplers are initialized for the base-rate block and use separate state instances.
- The monotonic true-peak lookahead queue has capacity 256 for a 128-sample window; its bounded queue occupancy is below its capacity.
- The limiter monotonic deque uses a power-of-two ring and the configured lookahead is clamped below ring capacity.

## Validation

Static source review only. No native Windows/Visual Studio/JUCE compile or DSP/CTest execution was available during this change. The fix must be validated on the configured Windows build with at least 44.1, 48, 96, 192, and 384 kHz sample-rate cases and 0.5–20 ms limiter lookahead.
