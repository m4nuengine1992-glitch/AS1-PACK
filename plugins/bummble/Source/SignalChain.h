#pragma once

#include "FETCircuitModel.h"
#include <algorithm>
#include <cmath>

namespace bummble {

constexpr int allButtonsIndex = 4;

// 12 dB/oct high-pass for the detector only (state-variable, safe to retune live).
struct SidechainFilter {
    float g = 0.0f, k = 1.41421356f, a1 = 1.0f, s1 = 0.0f, s2 = 0.0f;
    bool active = false;

    void setCutoff(float hz, double sampleRate) noexcept {
        active = hz > 20.5f; // bottom of the knob is "off"
        g = static_cast<float>(std::tan(3.14159265358979323846 * hz / sampleRate));
        a1 = 1.0f / (1.0f + g * (g + k));
    }
    float process(float x) noexcept {
        const float hp = (x - (g + k) * s1 - s2) * a1;
        const float bp = g * hp + s1;
        const float lp = g * bp + s2;
        s1 = g * hp + bp;
        s2 = g * bp + lp;
        return active ? hp : x;
    }
};

// One channel of the plugin's sample path. JUCE-free, so the tests run exactly
// what processBlock() runs.
struct ChannelChain {
    circuit::UreiStyleGainReduction cell;
    SidechainFilter sidechain;
    float dcIn = 0.0f, dcOut = 0.0f, dcCoeff = 0.999f;
    float dirtIn = 0.0f, dirtOut = 0.0f;

    void prepare(double sampleRate) noexcept {
        cell.prepare(sampleRate);
        dcCoeff = static_cast<float>(std::exp(-2.0 * 3.14159265358979323846 * 8.0 / sampleRate));
        dcIn = dcOut = dirtIn = dirtOut = 0.0f;
        sidechain = {};
    }

    // Behavioral input-transformer front end: DC blocking plus soft knee.
    float frontEnd(float dry, float inputGain) noexcept {
        const float in = std::clamp(dry * inputGain, -16.0f, 16.0f);
        const float hp = in - dcIn + dcCoeff * dcOut;
        dcIn = in; dcOut = hp;
        return 1.12f * std::tanh(hp / 1.12f);
    }

    // "All buttons" grit: lopsided clipping around the threshold level, so it bites
    // equally hard at any threshold. Behavioral, not a model of the real bias shift.
    // Only the added dirt is DC-blocked; amount 0..1 fades it in.
    float grit(float x, float thresholdDb, float amount) noexcept {
        float dirt = 0.0f;
        if (amount > 0.0f) {
            constexpr float bias = 0.35f, tanhBias = 0.33637554f;
            const float level = 0.9f * std::exp(0.11512925f * thresholdDb);
            const float shaped = (std::tanh(x / level + bias) - tanhBias) * level / (1.0f - tanhBias * tanhBias);
            dirt = amount * (shaped - x);
        }
        dirtOut = dirt - dirtIn + dcCoeff * dirtOut;
        dirtIn = dirt;
        return x + dirtOut;
    }

    // Cell and output stage make the wet signal; dry is the untouched input.
    float backEnd(float dry, float xfmr, float detector, float outputGain, float mix,
                  float thresholdDb = 0.0f, float allButtons = 0.0f) noexcept {
        const float cellOut = grit(cell.process(xfmr, detector), thresholdDb, allButtons);
        const float wet = 4.5f * std::tanh(cellOut * outputGain / 4.5f);
        const float out = dry + mix * (wet - dry);
        return std::isfinite(out) ? out : 0.0f;
    }

    float process(float dry, float inputGain, float outputGain, float mix) noexcept {
        const float x = frontEnd(dry, inputGain);
        return backEnd(dry, x, x, outputGain, mix);
    }
};

// Maps the front-panel values onto the circuit model.
inline circuit::CircuitParameters makeCircuitParameters(float thresholdDb, int ratioIndex,
                                                        float attackMs, float releaseMs,
                                                        bool autoRelease = false) noexcept {
    circuit::CircuitParameters cp;
    cp.control.attackSeconds = std::clamp(attackMs * 0.001f, 0.00002f, 0.0008f);
    cp.control.releaseSeconds = std::clamp(releaseMs * 0.001f, 0.05f, 1.1f);
    cp.control.thresholdDb = thresholdDb;
    cp.control.autoRelease = autoRelease;
    constexpr float ratios[] = { 4.0f, 8.0f, 12.0f, 20.0f, 20.0f };
    cp.control.ratio = ratios[std::clamp(ratioIndex, 0, allButtonsIndex)];
    if (ratioIndex == allButtonsIndex) {
        // The first transient slips through, then it clamps down and breathes fast.
        cp.control.attackSeconds *= 12.0f;
        cp.control.releaseSeconds *= 0.5f;
    }
    return cp;
}

} // namespace bummble
