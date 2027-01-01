#pragma once

#include "../AbyssParams.h"
#include "AbyssDsp.h"

#include <array>
#include <cmath>
#include <vector>

namespace abyss::dsp
{
/** Dark FX Chain for ABYSS:
    Stereo Dimension Chorus -> Ping-Pong Damped Delay -> Abyssal 8-Line Hadamard FDN Reverb
    -> 3-Band Sculpt EQ (Sub/Low, Mid, High) -> Output Gain + Transparent Soft Limiter. */
class AbyssFxRack
{
public:
    void prepare (double sampleRate)
    {
        sr = std::max (8000.0, sampleRate);
        invSr = 1.0 / sr;

        chorusL.assign (static_cast<size_t> (sr * 0.08) + 64, 0.0f);
        chorusR.assign (static_cast<size_t> (sr * 0.08) + 64, 0.0f);
        delayL.assign  (static_cast<size_t> (sr * 1.5) + 64, 0.0f);
        delayR.assign  (static_cast<size_t> (sr * 1.5) + 64, 0.0f);

        static constexpr int kBaseFdn[kLines] { 1217, 1483, 1741, 2029, 2339, 2677, 3023, 3407 };
        const double sc = sr / 44100.0;
        for (int i = 0; i < kLines; ++i)
        {
            fdn[static_cast<size_t> (i)].assign (static_cast<size_t> (std::max (64.0, std::round (kBaseFdn[i] * sc))), 0.0f);
            fdnPos[static_cast<size_t> (i)] = 0;
            fdnDamp[static_cast<size_t> (i)] = 0.0f;
        }

        reset();
    }

    void reset() noexcept
    {
        std::fill (chorusL.begin(), chorusL.end(), 0.0f);
        std::fill (chorusR.begin(), chorusR.end(), 0.0f);
        std::fill (delayL.begin(), delayL.end(), 0.0f);
        std::fill (delayR.begin(), delayR.end(), 0.0f);
        for (auto& b : fdn) std::fill (b.begin(), b.end(), 0.0f);
        fdnPos.fill (0);
        fdnDamp.fill (0.0f);
        cPos = dPos = 0;
        cPhase = 0.0;
        delayDampL = delayDampR = 0.0f;
        for (int c = 0; c < 2; ++c)
        {
            eqLow[c].reset(); eqMid[c].reset(); eqHigh[c].reset();
            revHp[c].reset();
        }
        lastEqLow = lastEqMid = lastEqHigh = -999.0f;
        inited = false;
    }

    void process (float* left, float* right, int numSamples, const ParamSnapshot& p) noexcept
    {
        updateEq (p);

        const float outGain = std::pow (10.0f, p.gainDb * 0.05f);
        const size_t cLen = chorusL.size();
        const size_t dLen = delayL.size();
        const float dSamples = clampf (static_cast<float> (sr) * p.delayTime, 16.0f, static_cast<float> (dLen - 4));
        const float dFb = p.delayMix > 0.001f ? p.delayFb : 0.0f;

        const double avgDelay = 2240.0 / 44100.0;
        const float revFb = clampf (static_cast<float> (std::pow (10.0, -3.0 * avgDelay / std::max (0.3, static_cast<double> (p.reverbSize)))), 0.12f, 0.968f);
        const float darkHz = 12000.0f * std::pow (900.0f / 12000.0f, clampf (p.reverbDark, 0.0f, 1.0f));
        const float revDampCoeff = static_cast<float> (std::exp (-kTwoPi * static_cast<double> (darkHz) * invSr));
        const float delDampCoeff = static_cast<float> (std::exp (-kTwoPi * 3600.0 * invSr));

        for (int i = 0; i < numSamples; ++i)
        {
            float l = left[i];
            float r = right[i];

            // 1. Stereo Dimension Chorus
            chorusL[cPos] = l;
            chorusR[cPos] = r;
            if (p.chorus > 0.001f)
            {
                cPhase += 0.55 * invSr;
                if (cPhase >= 1.0) cPhase -= 1.0;
                const float mod = std::sin (static_cast<float> (kTwoPi * cPhase));
                const float tapL = readFrac (chorusL, cPos, static_cast<float> ((0.012 + 0.004 * mod) * sr));
                const float tapR = readFrac (chorusR, cPos, static_cast<float> ((0.016 - 0.004 * mod) * sr));
                l = l * (1.0f - p.chorus * 0.42f) + tapR * p.chorus * 0.55f;
                r = r * (1.0f - p.chorus * 0.42f) + tapL * p.chorus * 0.55f;
            }
            if (++cPos >= cLen) cPos = 0;

            // 2. Ping-Pong Dark Delay
            const float delRawL = readFrac (delayL, dPos, dSamples);
            const float delRawR = readFrac (delayR, dPos, dSamples * 0.994f);
            delayDampL = flushDenormal (delRawL * (1.0f - delDampCoeff) + delayDampL * delDampCoeff);
            delayDampR = flushDenormal (delRawR * (1.0f - delDampCoeff) + delayDampR * delDampCoeff);
            delayL[dPos] = flushDenormal (l + delayDampR * dFb);
            delayR[dPos] = flushDenormal (r + delayDampL * dFb);
            if (++dPos >= dLen) dPos = 0;
            if (p.delayMix > 0.001f)
            {
                l += delayDampL * p.delayMix * 0.7f;
                r += delayDampR * p.delayMix * 0.7f;
            }

            // 3. Abyssal 8-Line FDN Dark Reverb (bass-cleaned input so subs stay punchy!)
            if (p.reverbMix > 0.0005f)
            {
                const float rInL = revHp[0].process (l);
                const float rInR = revHp[1].process (r);
                float taps[kLines];
                for (int k = 0; k < kLines; ++k)
                {
                    auto& b = fdn[static_cast<size_t> (k)];
                    const float raw = b[fdnPos[static_cast<size_t> (k)]];
                    fdnDamp[static_cast<size_t> (k)] = flushDenormal (raw * (1.0f - revDampCoeff) + fdnDamp[static_cast<size_t> (k)] * revDampCoeff);
                    taps[k] = fdnDamp[static_cast<size_t> (k)];
                }
                float h[kLines];
                hadamard8 (taps, h);
                for (int k = 0; k < kLines; ++k)
                {
                    auto& b = fdn[static_cast<size_t> (k)];
                    b[fdnPos[static_cast<size_t> (k)]] = flushDenormal (((k % 2 == 0) ? rInL : rInR) * 0.36f + h[k] * revFb);
                    if (++fdnPos[static_cast<size_t> (k)] >= b.size()) fdnPos[static_cast<size_t> (k)] = 0;
                }
                const float wL = (taps[0] + taps[2] - taps[4] + taps[6]) * 0.45f;
                const float wR = (taps[1] - taps[3] + taps[5] + taps[7]) * 0.45f;
                l = l * (1.0f - p.reverbMix * 0.25f) + wL * p.reverbMix;
                r = r * (1.0f - p.reverbMix * 0.25f) + wR * p.reverbMix;
            }

            // 4. 3-Band Master Sculpt EQ
            l = eqHigh[0].process (eqMid[0].process (eqLow[0].process (l)));
            r = eqHigh[1].process (eqMid[1].process (eqLow[1].process (r)));

            // 5. Output Gain + Smooth Soft Limiter
            left[i]  = softLimit (l * outGain);
            right[i] = softLimit (r * outGain);
        }
    }

private:
    static constexpr int kLines = 8;

    struct Bq
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0;
        void reset() noexcept { z1 = z2 = 0.0; }
        float process (float x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return static_cast<float> (y);
        }
        void setHp (double sr, double freq) noexcept
        {
            const double w0 = kTwoPi * clampd (freq, 20.0, sr * 0.44) / sr;
            const double cw = std::cos (w0), alpha = std::sin (w0) / 1.41421356;
            const double a0 = 1.0 + alpha;
            b0 = ((1.0 + cw) * 0.5) / a0; b1 = -(1.0 + cw) / a0; b2 = b0;
            a1 = (-2.0 * cw) / a0; a2 = (1.0 - alpha) / a0;
        }
        void setLowShelf (double sr, double freq, double db) noexcept
        {
            const double A = std::pow (10.0, db / 40.0), w0 = kTwoPi * freq / sr;
            const double cw = std::cos (w0), beta = std::sqrt (A) * std::sin (w0) * 1.41421356;
            const double a0 = (A + 1.0) + (A - 1.0) * cw + beta;
            b0 = (A * ((A + 1.0) - (A - 1.0) * cw + beta)) / a0;
            b1 = (2.0 * A * ((A - 1.0) - (A + 1.0) * cw)) / a0;
            b2 = (A * ((A + 1.0) - (A - 1.0) * cw - beta)) / a0;
            a1 = (-2.0 * ((A - 1.0) + (A + 1.0) * cw)) / a0;
            a2 = ((A + 1.0) + (A - 1.0) * cw - beta) / a0;
        }
        void setPeak (double sr, double freq, double q, double db) noexcept
        {
            const double A = std::pow (10.0, db / 40.0), w0 = kTwoPi * freq / sr;
            const double cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * q);
            const double a0 = 1.0 + alpha / A;
            b0 = (1.0 + alpha * A) / a0; b1 = (-2.0 * cw) / a0; b2 = (1.0 - alpha * A) / a0;
            a1 = b1; a2 = (1.0 - alpha / A) / a0;
        }
        void setHighShelf (double sr, double freq, double db) noexcept
        {
            const double A = std::pow (10.0, db / 40.0), w0 = kTwoPi * freq / sr;
            const double cw = std::cos (w0), beta = std::sqrt (A) * std::sin (w0) * 1.41421356;
            const double a0 = (A + 1.0) - (A - 1.0) * cw + beta;
            b0 = (A * ((A + 1.0) + (A - 1.0) * cw + beta)) / a0;
            b1 = (-2.0 * A * ((A - 1.0) + (A + 1.0) * cw)) / a0;
            b2 = (A * ((A + 1.0) + (A - 1.0) * cw - beta)) / a0;
            a1 = (2.0 * ((A - 1.0) - (A + 1.0) * cw)) / a0;
            a2 = ((A + 1.0) - (A - 1.0) * cw - beta) / a0;
        }
    };

    static float softLimit (float x) noexcept
    {
        const float a = std::abs (x);
        if (a < 0.82f) return x;
        const float l = 0.82f + 0.17f * std::tanh ((a - 0.82f) / 0.17f);
        return x < 0.0f ? -l : l;
    }

    static float readFrac (const std::vector<float>& b, size_t wp, float delay) noexcept
    {
        const size_t len = b.size();
        float p = static_cast<float> (wp) - delay;
        if (p < 0.0f) p += static_cast<float> (len);
        const size_t i0 = static_cast<size_t> (p) % len;
        const size_t i1 = (i0 + 1) % len;
        const float f = p - std::floor (p);
        return b[i0] + f * (b[i1] - b[i0]);
    }

    static void hadamard8 (const float in[8], float out[8]) noexcept
    {
        constexpr float s = 0.35355339f;
        float a[8], b[8];
        for (int i = 0; i < 8; i += 2) { a[i] = in[i] + in[i + 1]; a[i + 1] = in[i] - in[i + 1]; }
        for (int i = 0; i < 8; i += 4)
        {
            b[i] = a[i] + a[i + 2]; b[i + 1] = a[i + 1] + a[i + 3];
            b[i + 2] = a[i] - a[i + 2]; b[i + 3] = a[i + 1] - a[i + 3];
        }
        for (int i = 0; i < 4; ++i)
        {
            out[i]     = (b[i] + b[i + 4]) * s;
            out[i + 4] = (b[i] - b[i + 4]) * s;
        }
    }

    void updateEq (const ParamSnapshot& p) noexcept
    {
        if (! inited)
        {
            inited = true;
            for (auto& f : revHp) f.setHp (sr, 180.0);
        }
        if (lastEqLow != p.eqLow)   { lastEqLow = p.eqLow;   for (auto& f : eqLow)  f.setLowShelf (sr, 120.0, p.eqLow); }
        if (lastEqMid != p.eqMid)   { lastEqMid = p.eqMid;   for (auto& f : eqMid)  f.setPeak     (sr, 950.0, 0.85, p.eqMid); }
        if (lastEqHigh != p.eqHigh) { lastEqHigh = p.eqHigh; for (auto& f : eqHigh) f.setHighShelf(sr, 5200.0, p.eqHigh); }
    }

    double sr = 44100.0, invSr = 1.0 / 44100.0, cPhase = 0.0;
    std::vector<float> chorusL, chorusR, delayL, delayR;
    size_t cPos = 0, dPos = 0;
    float delayDampL = 0.0f, delayDampR = 0.0f;
    std::array<std::vector<float>, kLines> fdn;
    std::array<size_t, kLines> fdnPos {};
    std::array<float, kLines> fdnDamp {};
    std::array<Bq, 2> eqLow, eqMid, eqHigh, revHp;
    float lastEqLow = -999.0f, lastEqMid = -999.0f, lastEqHigh = -999.0f;
    bool inited = false;
};
} // namespace abyss::dsp

