#pragma once

#include "ReverbParams.h"

#include <array>
#include <cmath>
#include <vector>

namespace finsta_reverb
{
// Dual-window +12 semitone granular octave shifter for silky Shimmer injection.
class OctaveShimmer
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 1.0 ? sampleRate : 44100.0;
        winLen = juce::jmax (512, static_cast<int> (std::lround (0.048 * sr)));
        bufSize = winLen * 2 + 16;
        bufL.assign (static_cast<size_t> (bufSize), 0.0f);
        bufR.assign (static_cast<size_t> (bufSize), 0.0f);
        reset();
    }

    void reset() noexcept
    {
        std::fill (bufL.begin(), bufL.end(), 0.0f);
        std::fill (bufR.begin(), bufR.end(), 0.0f);
        writePos = 0;
        phaseA = 0.0;
        phaseB = 0.5;
        lpL = lpR = 0.0f;
    }

    void processSample (float inL, float inR, float& outL, float& outR) noexcept
    {
        bufL[static_cast<size_t> (writePos)] = inL;
        bufR[static_cast<size_t> (writePos)] = inR;

        // +12 st = read pointer advances 2x faster => delay shrinks by 1 sample/sample
        const double step = 1.0 / static_cast<double> (winLen);
        phaseA += step;
        if (phaseA >= 1.0) phaseA -= 1.0;
        phaseB += step;
        if (phaseB >= 1.0) phaseB -= 1.0;

        const float dA = static_cast<float> ((1.0 - phaseA) * static_cast<double> (winLen)) + 2.0f;
        const float dB = static_cast<float> ((1.0 - phaseB) * static_cast<double> (winLen)) + 2.0f;
        const float wA = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * static_cast<float> (phaseA));
        const float wB = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * static_cast<float> (phaseB));

        const float sL = readLin (bufL, dA) * wA + readLin (bufL, dB) * wB;
        const float sR = readLin (bufR, dA) * wA + readLin (bufR, dB) * wB;

        // Gentle HF smoothing removes grain sparkle harshness
        lpL += 0.35f * (sL - lpL);
        lpR += 0.35f * (sR - lpR);
        outL = lpL;
        outR = lpR;

        writePos = (writePos + 1 < bufSize) ? (writePos + 1) : 0;
    }

private:
    float readLin (const std::vector<float>& b, float delay) const noexcept
    {
        float pos = static_cast<float> (writePos) - delay;
        while (pos < 0.0f) pos += static_cast<float> (bufSize);
        if (pos >= static_cast<float> (bufSize)) pos -= static_cast<float> (bufSize);
        const int i0 = static_cast<int> (pos);
        const int i1 = (i0 + 1 < bufSize) ? (i0 + 1) : 0;
        const float f = pos - static_cast<float> (i0);
        return b[static_cast<size_t> (i0)] + (b[static_cast<size_t> (i1)] - b[static_cast<size_t> (i0)]) * f;
    }

    double sr = 44100.0;
    int winLen = 2048, bufSize = 4112, writePos = 0;
    double phaseA = 0.0, phaseB = 0.5;
    float lpL = 0.0f, lpR = 0.0f;
    std::vector<float> bufL, bufR;
};

// Flagship 8-line Hadamard FDN Space Engine with 6 acoustic modes, stereo early reflections,
// 4-stage allpass diffusion, octave Shimmer, true Freeze, and integrated vocal ducking.
class ReverbEngine
{
public:
    static constexpr int kLines = 8;
    static constexpr int kDiffusers = 4;
    static constexpr int kEarlyTaps = 8;

    void prepare (double sampleRate)
    {
        sr = sampleRate > 1.0 ? sampleRate : 44100.0;
        const double scale = sr / 48000.0;

        static constexpr int kBasePrimes[kLines] { 1307, 1511, 1741, 1987, 2267, 2557, 2887, 3253 };
        maxModSamples = static_cast<float> (24.0 * scale);
        for (int k = 0; k < kLines; ++k)
        {
            baseLengths[static_cast<size_t> (k)] = static_cast<float> (kBasePrimes[k] * scale);
            const int cap = static_cast<int> (std::ceil (baseLengths[static_cast<size_t> (k)] * 2.2 + maxModSamples + 32));
            lines[static_cast<size_t> (k)].assign (static_cast<size_t> (cap), 0.0f);
        }

        static constexpr double kDiffMs[2][kDiffusers] {
            { 3.47, 5.41, 8.83, 13.73 },
            { 3.97, 6.01, 9.47, 14.39 }
        };
        for (int side = 0; side < 2; ++side)
            for (int d = 0; d < kDiffusers; ++d)
                diffusers[static_cast<size_t> (side)][static_cast<size_t> (d)].assign (
                    static_cast<size_t> (juce::jmax (8, static_cast<int> (std::lround (kDiffMs[side][d] * 0.001 * sr)))), 0.0f);

        static constexpr double kErMsL[kEarlyTaps] { 6.7, 11.3, 17.9, 23.7, 31.1, 38.9, 47.3, 56.9 };
        static constexpr double kErMsR[kEarlyTaps] { 8.1, 13.7, 19.3, 26.9, 33.7, 42.1, 50.9, 60.1 };
        int maxEr = 8;
        for (int t = 0; t < kEarlyTaps; ++t)
        {
            erBaseL[static_cast<size_t> (t)] = static_cast<float> (kErMsL[t] * 0.001 * sr);
            erBaseR[static_cast<size_t> (t)] = static_cast<float> (kErMsR[t] * 0.001 * sr);
            maxEr = juce::jmax (maxEr, static_cast<int> (std::ceil (juce::jmax (erBaseL[static_cast<size_t> (t)], erBaseR[static_cast<size_t> (t)]) * 1.9)) + 16);
        }
        erBufL.assign (static_cast<size_t> (maxEr), 0.0f);
        erBufR.assign (static_cast<size_t> (maxEr), 0.0f);

        preLen = juce::jmax (16, static_cast<int> (std::ceil (0.55 * sr)) + 16);
        preBufL.assign (static_cast<size_t> (preLen), 0.0f);
        preBufR.assign (static_cast<size_t> (preLen), 0.0f);

        shimmerUnit.prepare (sr);

        paramCoef = 1.0f - std::exp (-1.0f / static_cast<float> (0.020 * sr));
        sizeCoef  = 1.0f - std::exp (-1.0f / static_cast<float> (0.045 * sr));
        dcCoef    = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 16.0f / static_cast<float> (sr));
        duckAtk   = 1.0f - std::exp (-1.0f / static_cast<float> (0.006 * sr));
        duckRel   = 1.0f - std::exp (-1.0f / static_cast<float> (0.240 * sr));

        reset();
    }

    void reset() noexcept
    {
        for (auto& l : lines) std::fill (l.begin(), l.end(), 0.0f);
        for (auto& s : diffusers) for (auto& d : s) std::fill (d.begin(), d.end(), 0.0f);
        std::fill (erBufL.begin(), erBufL.end(), 0.0f);
        std::fill (erBufR.begin(), erBufR.end(), 0.0f);
        std::fill (preBufL.begin(), preBufL.end(), 0.0f);
        std::fill (preBufR.begin(), preBufR.end(), 0.0f);
        lineWrite.fill (0);
        diffWrite = {};
        lossState.fill (0.0f);
        dcState.fill (0.0f);
        erWrite = preWrite = 0;
        erLpL = erLpR = 0.0f;
        hpStateL = hpStateR = lpStateL = lpStateR = 0.0f;
        shimmerLpL = shimmerLpR = 0.0f;
        duckEnv = 0.0f;
        for (int k = 0; k < kLines; ++k)
            lfoPhase[static_cast<size_t> (k)] = static_cast<double> (k) / static_cast<double> (kLines);
        shimmerUnit.reset();
        primed = false;
    }

    struct Telemetry
    {
        float wetPeak = 0.0f;
        float duckGainReduction = 0.0f; // 0..1
    };

    Telemetry process (float* left, float* right, int numSamples, const ParamSnapshot& p, double bpm) noexcept
    {
        Telemetry tel;
        if (lines[0].empty() || numSamples <= 0)
            return tel;

        // Mode-specific acoustic shaping
        float modeSizeMul = 1.0f;
        float modeErBoost = 1.0f;
        float modeDiffBias = 0.0f;
        float modeDampBias = 0.0f;
        float modeShimmerFloor = 0.0f;
        float modeHighShelf = 1.0f;

        switch (p.mode)
        {
            case Hall:      modeSizeMul = 1.05f; modeErBoost = 1.00f; modeDiffBias =  0.00f; modeDampBias =  0.00f; break;
            case Plate:     modeSizeMul = 0.72f; modeErBoost = 0.35f; modeDiffBias =  0.16f; modeDampBias = -0.18f; modeHighShelf = 1.15f; break;
            case Room:      modeSizeMul = 0.56f; modeErBoost = 1.45f; modeDiffBias = -0.10f; modeDampBias =  0.12f; break;
            case Cathedral: modeSizeMul = 1.48f; modeErBoost = 0.85f; modeDiffBias =  0.12f; modeDampBias = -0.05f; break;
            case DarkVoid:  modeSizeMul = 1.32f; modeErBoost = 0.65f; modeDiffBias =  0.14f; modeDampBias =  0.34f; modeHighShelf = 0.80f; break;
            case Shimmer:   modeSizeMul = 1.28f; modeErBoost = 0.70f; modeDiffBias =  0.14f; modeDampBias = -0.10f; modeShimmerFloor = 0.38f; break;
            default: break;
        }

        // Effective Pre-Delay (Free ms or BPM-synced)
        float preMs = p.predelay;
        if (p.preSync > SyncFree)
        {
            static constexpr double kBeats[6] { 0.0, 0.0625, 0.125, 0.25, 1.0 / 3.0, 0.5 };
            const double safeBpm = juce::jlimit (30.0, 300.0, bpm);
            preMs = static_cast<float> (kBeats[juce::jlimit (1, 5, p.preSync)] * 60000.0 / safeBpm);
        }
        const float targetPreSamp = juce::jlimit (0.0f, static_cast<float> (preLen - 4), preMs * 0.001f * static_cast<float> (sr));
        const float targetSize = juce::jlimit (0.35f, 1.95f, p.size * modeSizeMul);
        const float targetDecay = juce::jlimit (0.12f, 22.0f, p.decay);
        const float targetDamp = juce::jlimit (0.0f, 0.98f, p.damp + modeDampBias);
        const float targetDiff = juce::jlimit (0.05f, 0.98f, p.diffusion + modeDiffBias);
        const float targetEr   = juce::jlimit (0.0f, 1.5f, p.erLevel * modeErBoost);
        const float targetShim = juce::jlimit (0.0f, 1.0f, juce::jmax (p.shimmer, modeShimmerFloor));
        const float targetMix  = juce::jlimit (0.0f, 1.0f, p.mix);
        const float targetWid  = juce::jlimit (0.0f, 2.0f, p.width);
        const float targetOut  = juce::Decibels::decibelsToGain (juce::jlimit (-18.0f, 12.0f, p.outDb));
        const float targetGate = p.freeze ? 0.0f : 1.0f;

        if (! primed)
        {
            curPreSamp = targetPreSamp; curSize = targetSize; curDecay = targetDecay;
            curDamp = targetDamp; curDiff = targetDiff; curEr = targetEr;
            curShim = targetShim; curMix = targetMix; curWidth = targetWid;
            curOut = targetOut; curGate = targetGate;
            primed = true;
        }

        const float blockCoef = 1.0f - std::pow (1.0f - paramCoef, static_cast<float> (numSamples));
        curDecay += (targetDecay - curDecay) * blockCoef;
        curDamp  += (targetDamp  - curDamp)  * blockCoef;
        updateLoss (p.freeze);

        const float hpCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jlimit (20.0f, 1500.0f, p.lowCut) / static_cast<float> (sr));
        const float lpCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jlimit (800.0f, 20000.0f, p.highCut) / static_cast<float> (sr));
        const float modPx  = juce::jlimit (0.0f, 1.0f, p.modDepth) * maxModSamples;
        const double baseModRate = juce::jlimit (0.05, 4.5, static_cast<double> (p.modRate));

        static constexpr float kErGains[kEarlyTaps] { 0.26f, 0.22f, 0.18f, 0.15f, 0.12f, 0.09f, 0.07f, 0.05f };
        constexpr float kInject = 0.42f;
        constexpr float kOutScale = 0.56f;

        for (int i = 0; i < numSamples; ++i)
        {
            curPreSamp += (targetPreSamp - curPreSamp) * paramCoef;
            curSize    += (targetSize    - curSize)    * sizeCoef;
            curDiff    += (targetDiff    - curDiff)    * paramCoef;
            curEr      += (targetEr      - curEr)      * paramCoef;
            curShim    += (targetShim    - curShim)    * paramCoef;
            curMix     += (targetMix     - curMix)     * paramCoef;
            curWidth   += (targetWid     - curWidth)   * paramCoef;
            curOut     += (targetOut     - curOut)     * paramCoef;
            curGate    += (targetGate    - curGate)    * paramCoef;

            const float inL = left[i];
            const float inR = right != nullptr ? right[i] : inL;

            // Input envelope follower for vocal/lead ducking
            const float dryAbs = juce::jmax (std::abs (inL), std::abs (inR));
            duckEnv += (dryAbs - duckEnv) * (dryAbs > duckEnv ? duckAtk : duckRel);
            const float duckGr = juce::jlimit (0.0f, 0.88f, p.duck * duckEnv * 2.2f);
            const float duckGain = 1.0f - duckGr;
            tel.duckGainReduction = juce::jmax (tel.duckGainReduction, duckGr);

            // Pre-delay line
            preBufL[static_cast<size_t> (preWrite)] = inL * curGate;
            preBufR[static_cast<size_t> (preWrite)] = inR * curGate;
            const float preL = readLinear (preBufL, preWrite, curPreSamp);
            const float preR = readLinear (preBufR, preWrite, curPreSamp);
            preWrite = (preWrite + 1 < preLen) ? (preWrite + 1) : 0;

            // Stereo Early Reflections
            const int erLen = static_cast<int> (erBufL.size());
            erBufL[static_cast<size_t> (erWrite)] = preL;
            erBufR[static_cast<size_t> (erWrite)] = preR;
            float erL = 0.0f, erR = 0.0f;
            const float erScale = juce::jlimit (0.45f, 1.75f, curSize);
            for (int t = 0; t < kEarlyTaps; ++t)
            {
                const int dL = juce::jlimit (2, erLen - 2, static_cast<int> (erBaseL[static_cast<size_t> (t)] * erScale));
                const int dR = juce::jlimit (2, erLen - 2, static_cast<int> (erBaseR[static_cast<size_t> (t)] * erScale));
                int idxL = erWrite - dL; if (idxL < 0) idxL += erLen;
                int idxR = erWrite - dR; if (idxR < 0) idxR += erLen;
                const float g = kErGains[t];
                if ((t & 1) == 0) { erL += erBufL[static_cast<size_t> (idxL)] * g; erR += erBufR[static_cast<size_t> (idxR)] * g; }
                else              { erL += erBufR[static_cast<size_t> (idxR)] * g * 0.85f; erR += erBufL[static_cast<size_t> (idxL)] * g * 0.85f; }
            }
            erWrite = (erWrite + 1 < erLen) ? (erWrite + 1) : 0;
            const float erDampCoef = 0.22f + 0.62f * (1.0f - curDamp);
            erLpL += erDampCoef * (erL - erLpL);
            erLpR += erDampCoef * (erR - erLpR);

            // 4-stage allpass input diffusion
            const float g1 = 0.44f + 0.34f * curDiff;
            const float g2 = 0.36f + 0.32f * curDiff;
            const float sendL = diffuse (0, preL + 0.22f * erLpL, g1, g2);
            const float sendR = diffuse (1, preR + 0.22f * erLpR, g1, g2);

            // 8-line Modulated Hermite FDN Tank
            std::array<float, kLines> taps {};
            for (int k = 0; k < kLines; ++k)
            {
                const double rate = baseModRate * (0.72 + 0.13 * k);
                lfoPhase[static_cast<size_t> (k)] += rate / sr;
                if (lfoPhase[static_cast<size_t> (k)] >= 1.0) lfoPhase[static_cast<size_t> (k)] -= 1.0;
                const float mod = modPx * std::sin (juce::MathConstants<float>::twoPi * static_cast<float> (lfoPhase[static_cast<size_t> (k)]));

                const auto& line = lines[static_cast<size_t> (k)];
                const float dSamp = juce::jlimit (16.0f, static_cast<float> (line.size() - 6),
                                                  baseLengths[static_cast<size_t> (k)] * curSize + mod);
                const float delayed = readHermite (line, lineWrite[static_cast<size_t> (k)], dSamp);
                lossState[static_cast<size_t> (k)] = lossB0[static_cast<size_t> (k)] * delayed + lossA1[static_cast<size_t> (k)] * lossState[static_cast<size_t> (k)];
                dcState[static_cast<size_t> (k)] += dcCoef * (lossState[static_cast<size_t> (k)] - dcState[static_cast<size_t> (k)]);
                taps[static_cast<size_t> (k)] = lossState[static_cast<size_t> (k)] - dcState[static_cast<size_t> (k)];
            }

            float tankL = 0.0f, tankR = 0.0f;
            for (int k = 0; k < kLines; ++k)
            {
                tankL += ((k & 1) == 0 ? taps[static_cast<size_t> (k)] : -taps[static_cast<size_t> (k)]);
                tankR += ((k & 2) == 0 ? taps[static_cast<size_t> (k)] : -taps[static_cast<size_t> (k)]);
            }
            tankL *= kOutScale;
            tankR *= kOutScale;

            // Optional Octave Shimmer injection into tank feedback
            float shimL = 0.0f, shimR = 0.0f;
            if (curShim > 0.002f)
            {
                shimmerUnit.processSample (tankL, tankR, shimL, shimR);
                const float sAmt = curShim * (p.freeze ? 0.14f : 0.34f);
                shimmerLpL += 0.25f * (shimL * sAmt - shimmerLpL);
                shimmerLpR += 0.25f * (shimR * sAmt - shimmerLpR);
            }
            else
            {
                shimmerLpL *= 0.995f;
                shimmerLpR *= 0.995f;
            }

            hadamard (taps);
            for (int k = 0; k < kLines; ++k)
            {
                const float inj = (k & 1) == 0 ? (sendL + shimmerLpL) : (sendR + shimmerLpR);
                float val = taps[static_cast<size_t> (k)] + kInject * ((k & 4) == 0 ? inj : -inj);
                // Soft protection keeps Freeze + Shimmer bounded and musical
                if (std::abs (val) > 1.25f)
                    val = 1.25f * std::tanh (val / 1.25f);
                auto& line = lines[static_cast<size_t> (k)];
                auto& w = lineWrite[static_cast<size_t> (k)];
                line[static_cast<size_t> (w)] = val;
                w = (w + 1 < static_cast<int> (line.size())) ? (w + 1) : 0;
            }

            // Combine Early Reflections + Tank -> Wet Tone EQ (HP + LP)
            float wetL = tankL * modeHighShelf + erLpL * curEr * 0.85f;
            float wetR = tankR * modeHighShelf + erLpR * curEr * 0.85f;

            hpStateL += hpCoef * (wetL - hpStateL);
            hpStateR += hpCoef * (wetR - hpStateR);
            wetL -= hpStateL;
            wetR -= hpStateR;

            lpStateL += lpCoef * (wetL - lpStateL);
            lpStateR += lpCoef * (wetR - lpStateR);
            wetL = lpStateL;
            wetR = lpStateR;

            // Mid/Side Stereo Width + Ducking
            const float mid  = 0.5f * (wetL + wetR);
            const float side = 0.5f * (wetL - wetR) * curWidth;
            wetL = (mid + side) * duckGain;
            wetR = (mid - side) * duckGain;

            tel.wetPeak = juce::jmax (tel.wetPeak, std::abs (wetL), std::abs (wetR));

            // Equal-power-leaning smooth dry/wet crossfade + output trim + safety clip
            const float dryG = std::cos (curMix * juce::MathConstants<float>::halfPi);
            const float wetG = std::sin (curMix * juce::MathConstants<float>::halfPi);
            float outL = (inL * dryG + wetL * wetG) * curOut;
            float outR = (inR * dryG + wetR * wetG) * curOut;
            if (std::abs (outL) > 1.5f) outL = 1.5f * std::tanh (outL / 1.5f);
            if (std::abs (outR) > 1.5f) outR = 1.5f * std::tanh (outR / 1.5f);

            left[i] = outL;
            if (right != nullptr) right[i] = outR;
        }

        return tel;
    }

private:
    void updateLoss (bool freeze) noexcept
    {
        if (freeze)
        {
            for (int k = 0; k < kLines; ++k)
            {
                lossA1[static_cast<size_t> (k)] = 0.04f;
                lossB0[static_cast<size_t> (k)] = 0.9595f;
            }
            return;
        }

        const double highRatio = 1.0 - 0.84 * static_cast<double> (curDamp);
        for (int k = 0; k < kLines; ++k)
        {
            const double samplesPerPass = static_cast<double> (baseLengths[static_cast<size_t> (k)] * curSize);
            const double gLow  = std::pow (10.0, -3.0 * samplesPerPass / (static_cast<double> (curDecay) * sr));
            const double gHigh = std::pow (10.0, -3.0 * samplesPerPass / (static_cast<double> (curDecay) * highRatio * sr));
            const double a1 = (gLow - gHigh) / (gLow + gHigh + 1.0e-12);
            lossA1[static_cast<size_t> (k)] = static_cast<float> (a1);
            lossB0[static_cast<size_t> (k)] = static_cast<float> (gLow * (1.0 - a1));
        }
    }

    float diffuse (int side, float x, float g1, float g2) noexcept
    {
        for (int d = 0; d < kDiffusers; ++d)
        {
            auto& line = diffusers[static_cast<size_t> (side)][static_cast<size_t> (d)];
            auto& w = diffWrite[static_cast<size_t> (side)][static_cast<size_t> (d)];
            const float g = d < 2 ? g1 : g2;
            const float delayed = line[static_cast<size_t> (w)];
            const float v = x + g * delayed;
            line[static_cast<size_t> (w)] = v;
            w = (w + 1 < static_cast<int> (line.size())) ? (w + 1) : 0;
            x = delayed - g * v;
        }
        return x;
    }

    static void hadamard (std::array<float, kLines>& v) noexcept
    {
        for (int span = 1; span < kLines; span <<= 1)
            for (int start = 0; start < kLines; start += span << 1)
                for (int k = start; k < start + span; ++k)
                {
                    const float a = v[static_cast<size_t> (k)];
                    const float b = v[static_cast<size_t> (k + span)];
                    v[static_cast<size_t> (k)] = a + b;
                    v[static_cast<size_t> (k + span)] = a - b;
                }
        constexpr float norm = 0.35355339059327373f;
        for (auto& x : v) x *= norm;
    }

    static float readLinear (const std::vector<float>& b, int write, float delay) noexcept
    {
        const int len = static_cast<int> (b.size());
        float pos = static_cast<float> (write) - delay;
        while (pos < 0.0f) pos += static_cast<float> (len);
        if (pos >= static_cast<float> (len)) pos = 0.0f;
        const int i0 = static_cast<int> (pos);
        const int i1 = (i0 + 1 < len) ? (i0 + 1) : 0;
        const float f = pos - static_cast<float> (i0);
        return b[static_cast<size_t> (i0)] + (b[static_cast<size_t> (i1)] - b[static_cast<size_t> (i0)]) * f;
    }

    static float readHermite (const std::vector<float>& b, int write, float delay) noexcept
    {
        const int len = static_cast<int> (b.size());
        float pos = static_cast<float> (write) - delay;
        while (pos < 0.0f) pos += static_cast<float> (len);
        if (pos >= static_cast<float> (len)) pos -= static_cast<float> (len);
        const int idx = static_cast<int> (pos);
        const float t = pos - static_cast<float> (idx);
        auto at = [&] (int off) noexcept
        {
            int n = idx + off;
            if (n < 0) n += len;
            else if (n >= len) n -= len;
            return b[static_cast<size_t> (n)];
        };
        const float xm1 = at (-1), x0 = at (0), x1 = at (1), x2 = at (2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    double sr = 44100.0;
    std::array<std::vector<float>, kLines> lines;
    std::array<float, kLines> baseLengths {}, lossB0 {}, lossA1 {}, lossState {}, dcState {};
    std::array<int, kLines> lineWrite {};
    std::array<double, kLines> lfoPhase {};

    std::array<std::array<std::vector<float>, kDiffusers>, 2> diffusers;
    std::array<std::array<int, kDiffusers>, 2> diffWrite {};

    std::array<float, kEarlyTaps> erBaseL {}, erBaseR {};
    std::vector<float> erBufL, erBufR, preBufL, preBufR;
    int erWrite = 0, preLen = 0, preWrite = 0;
    float erLpL = 0.0f, erLpR = 0.0f;
    float hpStateL = 0.0f, hpStateR = 0.0f, lpStateL = 0.0f, lpStateR = 0.0f;
    float shimmerLpL = 0.0f, shimmerLpR = 0.0f;
    float duckEnv = 0.0f;
    float maxModSamples = 12.0f, paramCoef = 0.01f, sizeCoef = 0.01f, dcCoef = 0.002f, duckAtk = 0.01f, duckRel = 0.001f;

    float curPreSamp = 0.0f, curSize = 1.0f, curDecay = 2.6f, curDamp = 0.42f, curDiff = 0.78f;
    float curEr = 0.45f, curShim = 0.0f, curMix = 0.35f, curWidth = 1.15f, curOut = 1.0f, curGate = 1.0f;
    bool primed = false;

    OctaveShimmer shimmerUnit;
};
} // namespace finsta_reverb

