# PDC / Chain-Latency Audit

## Scope
Static review of the MASTER CHANNEL processor's reported plugin delay compensation (PDC), internal fixed delays, limiter lookahead, and compare/bypass alignment. No tonal or dynamics settings were changed.

## Findings and corrections

### Compressor lookahead was incorrectly coupled to limiter attack
The compressor delay line uses `compressorLookaheadSamples` as a fixed read offset. The header defines the intended fixed delay as `compressorLookaheadMs = 1.5f`, but `prepareToPlay` previously derived the compressor delay from the live limiter-attack parameter. This made the compressor delay vary with limiter attack at preparation time and could clamp it at high sample rates because the compressor ring has a 2048-sample capacity.

The preparation code now derives the compressor delay only from the fixed 1.5 ms constant. Limiter lookahead remains independently derived from the limiter-attack parameter and is included in `chainLatencySamples`.

### Compare/bypass alignment capacity
The compare delay and bypass delay use the same fixed ring capacity. The previous 8192-sample capacity could clamp alignment when the complete chain latency exceeded 8191 base-rate samples, which is possible at high sample rates once limiter lookahead, oversampling filter latency, compressor lookahead, and true-peak delay are combined.

The shared capacity is now 16384 samples. This is allocated/cleared during preparation and does not add callback-time allocation.

## PDC accounting reviewed
The reported chain latency is composed of:
- Main 8x oversampling latency in the JUCE oversampler's reported input-rate sample domain.
- Clipper oversampling latency converted from the clipper's 8x input domain to base-rate samples by multiplying by 1/8.
- Limiter lookahead converted to base-rate samples from milliseconds and host sample rate.
- Fixed compressor lookahead (1.5 ms, rounded to the nearest base-rate sample).
- Fixed true-peak delay (128 base-rate samples).

The limiter's internal lookahead ring runs at 8x, so its sample count is converted to base-rate time by the same host-rate × milliseconds relationship used in the PDC formula.

## Validation status
- Static source review: completed for the paths described above.
- Native JUCE build: not run in this environment.
- CTest/DSP probes: not run in this environment.
- Sample-accurate impulse measurement against JUCE's actual oversampler latency and host-reported PDC: still requires a native build and host/test harness. The oversampling latency terms therefore remain source-level accounting, not an experimentally confirmed end-to-end measurement.
