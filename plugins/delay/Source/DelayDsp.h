#pragma once

#include "DelayParams.h"

#include <array>
#include <cmath>
#include <vector>

namespace finsta_delay
{
// Flagship Multi-Engine Stereo Echo (Digital, Tape, BBD Analog, Lo-Fi, Diffusion Wash)
// with Stereo / Ping-Pong / Dual-Tap / Wide-M/S topologies, Hold/Freeze, Hermite interpolation,
// click-free crossfade (or tape glide), feedback tone sculpting, and integrated vocal ducking.
class DelayEngine
{
public:
    static constexpr double kMaxSec = 3.2;

    void prepare (double sampleRate)
    {
        sr = sampleRate > 1.0 ? sampleRate : 44100.0;
        bufLen = juce::jmax (64, static_cast<int> (std::ceil (kMaxSec * sr)) + 32);
        lineL.assign (static_cast<size_t> (bufLen), 0.0f);
        lineR.assign (static_cast<size_t> (bufLen), 0.0f);

        // 2-stage allpass diffusion per channel for Diffusion Wash mode / Diffusion knob
        static constexpr double kDiffMs[2][2] { { 11.3, 27.7 }, { 13.7, 31.3 } };
        for (int ch = 0; ch < 2; ++ch)
            for (int s = 0; s < 2; ++s)
                diffBuf[static_cast<size_t> (ch)][static_cast<size_t> (s)].assign (
                    static_cast<size_t> (juce::jmax (8, static_cast<int> (std::lround (kDiffMs[ch][s] * 0.001 * sr)))), 0.0f);

        paramCoef = 1.0f - std::exp (-1.0f / static_cast<float> (0.018 * sr));
        tapeGlide = 1.0f - std::exp (-1.0f / static_cast<float> (0.085 * sr));
        digGlide  = 1.0f - std::exp (-1.0f / static_cast<float> (0.025 * sr));
        fadeStep  = 1.0f / static_cast<float> (0.035 * sr);
        dcCoef    = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 16.0f / static_cast<float> (sr));
        duckAtk   = 1.0f - std::exp (-1.0f / static_cast<float> (0.005 * sr));
        duckRel   = 1.0f - std::exp (-1.0f / static_cast<float> (0.220 * sr));
        maxModSamp = static_cast<float> (0.0045 * sr); // up to 4.5 ms lush tape wow

        reset();
    }

    void reset() noexcept
    {
        std::fill (lineL.begin(), lineL.end(), 0.0f);
        std::fill (lineR.begin(), lineR.end(), 0.0f);
        for (auto& ch : diffBuf) for (auto& d : ch) std::fill (d.begin(), d.end(), 0.0f);
        diffW = {};
        writePos = 0;
        hpL = hpR = lpL = lpR = dcL = dcR = bbdLpL = bbdLpR = 0.0f;
        lofiHoldL = lofiHoldR = 0.0f;
        lofiCount = 0;
        duckEnv = 0.0f;
        modPhase = flutterPhase = 0.0;
        fadePosL = fadePosR = 1.0f;
        primed = false;
    }

    struct Telemetry
    {
        float wetPeakL = 0.0f;
        float wetPeakR = 0.0f;
        float duckGr   = 0.0f;
        float effectiveMsL = 375.0f;
        float effectiveMsR = 375.0f;
    };

    Telemetry process (float* left, float* right, int numSamples, const ParamSnapshot& p, double bpm) noexcept
    {
        Telemetry tel;
        if (lineL.empty() || numSamples <= 0)
            return tel;

        const double safeBpm = juce::jlimit (30.0, 300.0, bpm);
        float msL = p.timeMs;
        float msR = p.timeMs;
        if (p.sync)
        {
            msL = static_cast<float> (divisionToBeats (p.divL) * 60000.0 / safeBpm);
            msR = (p.routing == DualTap)
                      ? static_cast<float> (divisionToBeats (p.divR) * 60000.0 / safeBpm)
                      : msL;
        }
        // Apply L/R Swing / Offset (-50% .. +50%)
        const float swing = juce::jlimit (-0.5f, 0.5f, p.lrOffset * 0.01f);
        if (swing > 0.0f) msR *= (1.0f + swing);
        else if (swing < 0.0f) msL *= (1.0f - swing);

        msL = juce::jlimit (1.0f, 2950.0f, msL);
        msR = juce::jlimit (1.0f, 2950.0f, msR);
        tel.effectiveMsL = msL;
        tel.effectiveMsR = msR;

        const float minS = 4.0f + maxModSamp;
        const float maxS = static_cast<float> (bufLen) - 8.0f - maxModSamp;
        const float targetSampL = juce::jlimit (minS, maxS, msL * 0.001f * static_cast<float> (sr));
        const float targetSampR = juce::jlimit (minS, maxS, msR * 0.001f * static_cast<float> (sr));

        const float targetFb    = p.hold ? 0.996f : juce::jlimit (0.0f, 1.08f, p.feedback);
        const float targetDrive = juce::jlimit (0.0f, 1.0f, p.drive);
        const float targetDiff  = juce::jlimit (0.0f, 0.92f, p.engine == Diffuse ? juce::jmax (0.58f, p.diffusion) : p.diffusion);
        const float targetMix   = juce::jlimit (0.0f, 1.0f, p.mix);
        const float targetWid   = juce::jlimit (0.0f, 2.0f, p.width);
        const float targetOut   = juce::Decibels::decibelsToGain (juce::jlimit (-18.0f, 12.0f, p.outDb));
        const float targetGate  = p.hold ? 0.0f : 1.0f;

        if (! primed)
        {
            curSampL = oldSampL = targetSampL;
            curSampR = oldSampR = targetSampR;
            fadePosL = fadePosR = 1.0f;
            curFb = targetFb; curDrive = targetDrive; curDiff = targetDiff;
            curMix = targetMix; curWidth = targetWid; curOut = targetOut; curGate = targetGate;
            primed = true;
        }

        // Digital / Lo-Fi / Diffuse use clean cosine crossfade on big time jumps; Tape & BBD pitch-glide!
        const bool tapePitchStyle = (p.engine == Tape || p.engine == AnalogBbd);
        if (! tapePitchStyle)
        {
            if (fadePosL >= 1.0f && std::abs (targetSampL - curSampL) > 0.015f * curSampL + 8.0f)
            {
                oldSampL = curSampL; curSampL = targetSampL; fadePosL = 0.0f;
            }
            if (fadePosR >= 1.0f && std::abs (targetSampR - curSampR) > 0.015f * curSampR + 8.0f)
            {
                oldSampR = curSampR; curSampR = targetSampR; fadePosR = 0.0f;
            }
        }

        // Character-aware tone ceilings
        float effHighCut = juce::jlimit (500.0f, 18500.0f, p.highCut);
        float effLowCut  = juce::jlimit (20.0f, 1600.0f, p.lowCut);
        if (p.engine == AnalogBbd) effHighCut = juce::jmin (effHighCut, 4400.0f);
        if (p.engine == LoFi)      { effHighCut = juce::jmin (effHighCut, 3400.0f); effLowCut = juce::jmax (effLowCut, 260.0f); }

        const float hpCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * effLowCut / static_cast<float> (sr));
        const float lpCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * effHighCut / static_cast<float> (sr));
        const float modPx  = juce::jlimit (0.0f, 1.0f, p.modDepth) * maxModSamp * (p.engine == Tape ? 1.15f : 0.75f);
        const double modStep = juce::jlimit (0.05, 6.5, static_cast<double> (p.modRate)) / sr;
        const double flutterStep = 6.7 / sr;
        const int decimateFactor = (p.engine == LoFi) ? juce::jmax (2, static_cast<int> (std::lround (sr / 11025.0))) : 1;

        for (int i = 0; i < numSamples; ++i)
        {
            const float timeAlpha = tapePitchStyle ? tapeGlide : digGlide;
            curSampL += (targetSampL - curSampL) * timeAlpha;
            curSampR += (targetSampR - curSampR) * timeAlpha;
            curFb    += (targetFb    - curFb)    * paramCoef;
            curDrive += (targetDrive - curDrive) * paramCoef;
            curDiff  += (targetDiff  - curDiff)  * paramCoef;
            curMix   += (targetMix   - curMix)   * paramCoef;
            curWidth += (targetWid   - curWidth) * paramCoef;
            curOut   += (targetOut   - curOut)   * paramCoef;
            curGate  += (targetGate  - curGate)  * paramCoef;

            const float inL = left[i];
            const float inR = right != nullptr ? right[i] : inL;

            // Input envelope follower for vocal ducking
            const float dryAbs = juce::jmax (std::abs (inL), std::abs (inR));
            duckEnv += (dryAbs - duckEnv) * (dryAbs > duckEnv ? duckAtk : duckRel);
            const float duckGr = juce::jlimit (0.0f, 0.88f, p.duck * duckEnv * 2.2f);
            const float duckGain = 1.0f - duckGr;
            tel.duckGr = juce::jmax (tel.duckGr, duckGr);

            // Modulation (wow + subtle tape flutter)
            modPhase += modStep; if (modPhase >= 1.0) modPhase -= 1.0;
            flutterPhase += flutterStep; if (flutterPhase >= 1.0) flutterPhase -= 1.0;
            const float wow = std::sin (juce::MathConstants<float>::twoPi * static_cast<float> (modPhase));
            const float flutter = (p.engine == Tape) ? 0.18f * std::sin (juce::MathConstants<float>::twoPi * static_cast<float> (flutterPhase)) : 0.0f;
            const float modL = modPx * (wow + flutter);
            const float modR = modPx * (-wow + flutter);

            float dL = readHermite (lineL, curSampL + modL);
            float dR = readHermite (lineR, curSampR + modR);

            if (fadePosL < 1.0f)
            {
                fadePosL = juce::jmin (1.0f, fadePosL + fadeStep);
                const float gNew = 0.5f - 0.5f * std::cos (fadePosL * juce::MathConstants<float>::pi);
                dL = dL * gNew + readHermite (lineL, oldSampL + modL) * (1.0f - gNew);
            }
            if (fadePosR < 1.0f)
            {
                fadePosR = juce::jmin (1.0f, fadePosR + fadeStep);
                const float gNew = 0.5f - 0.5f * std::cos (fadePosR * juce::MathConstants<float>::pi);
                dR = dR * gNew + readHermite (lineR, oldSampR + modR) * (1.0f - gNew);
            }

            // Character processing inside feedback loop
            dL = shapeCharacter (dL, p.engine, curDrive, true);
            dR = shapeCharacter (dR, p.engine, curDrive, false);

            if (p.engine == LoFi)
            {
                if (++lofiCount >= decimateFactor)
                {
                    lofiCount = 0;
                    const float steps = 20.0f + (1.0f - curDrive) * 90.0f;
                    lofiHoldL = std::round (dL * steps) / steps;
                    lofiHoldR = std::round (dR * steps) / steps;
                }
                dL = lofiHoldL;
                dR = lofiHoldR;
            }

            // Optional 2-stage allpass diffusion smear
            if (curDiff > 0.005f)
            {
                const float g = 0.56f * curDiff;
                dL = diffuse (0, dL, g);
                dR = diffuse (1, dR, g);
            }

            // Feedback tone shaping (HP + LP + DC block)
            hpL += hpCoef * (dL - hpL); hpR += hpCoef * (dR - hpR);
            const float hL = dL - hpL, hR = dR - hpR;
            lpL += lpCoef * (hL - lpL); lpR += lpCoef * (hR - lpR);
            dcL += dcCoef * (lpL - dcL); dcR += dcCoef * (lpR - dcR);
            const float tapL = lpL - dcL;
            const float tapR = lpR - dcR;

            // Topology routing into delay lines
            float nextL = 0.0f, nextR = 0.0f;
            if (p.routing == PingPong)
            {
                const float monoIn = 0.5f * (inL + inR) * curGate;
                nextL = monoIn + softFb (tapR * curFb);
                nextR = softFb (tapL * curFb);
            }
            else if (p.routing == WideMs)
            {
                const float cross = 0.25f;
                nextL = inL * curGate + softFb ((tapL * (1.0f - cross) + tapR * cross) * curFb);
                nextR = inR * curGate + softFb ((tapR * (1.0f - cross) - tapL * cross) * curFb);
            }
            else // Stereo & DualTap
            {
                nextL = inL * curGate + softFb (tapL * curFb);
                nextR = inR * curGate + softFb (tapR * curFb);
            }

            lineL[static_cast<size_t> (writePos)] = nextL;
            lineR[static_cast<size_t> (writePos)] = nextR;
            writePos = (writePos + 1 < bufLen) ? (writePos + 1) : 0;

            // Mid/Side Stereo Width + Ducking on wet output
            const float mid  = 0.5f * (tapL + tapR);
            const float side = 0.5f * (tapL - tapR) * curWidth;
            const float wetL = (mid + side) * duckGain;
            const float wetR = (mid - side) * duckGain;

            tel.wetPeakL = juce::jmax (tel.wetPeakL, std::abs (wetL));
            tel.wetPeakR = juce::jmax (tel.wetPeakR, std::abs (wetR));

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
    static float softFb (float x) noexcept
    {
        return 1.25f * std::tanh (x / 1.25f);
    }

    float shapeCharacter (float x, int eng, float drv, bool isL) noexcept
    {
        if (eng == Digital || eng == Diffuse)
            return drv > 0.01f ? std::tanh (x * (1.0f + drv * 1.4f)) / std::tanh (1.0f + drv * 1.4f) : x;

        if (eng == Tape)
        {
            const float g = 1.15f + drv * 2.8f;
            // Subtle asymmetric tape hysteresis warmth
            const float biased = x * g + 0.045f * drv;
            return (std::tanh (biased) - std::tanh (0.045f * drv)) / std::tanh (g);
        }

        if (eng == AnalogBbd)
        {
            const float g = 1.1f + drv * 2.2f;
            const float sat = std::tanh (x * g) / std::tanh (g);
            float& st = isL ? bbdLpL : bbdLpR;
            st += 0.32f * (sat - st);
            return st;
        }

        // Lo-Fi pre-drive
        const float g = 1.2f + drv * 3.5f;
        return std::tanh (x * g);
    }

    float diffuse (int ch, float x, float g) noexcept
    {
        for (int s = 0; s < 2; ++s)
        {
            auto& b = diffBuf[static_cast<size_t> (ch)][static_cast<size_t> (s)];
            auto& w = diffW[static_cast<size_t> (ch)][static_cast<size_t> (s)];
            const float d = b[static_cast<size_t> (w)];
            const float v = x + g * d;
            b[static_cast<size_t> (w)] = v;
            w = (w + 1 < static_cast<int> (b.size())) ? (w + 1) : 0;
            x = d - g * v;
        }
        return x;
    }

    float readHermite (const std::vector<float>& b, float delay) const noexcept
    {
        float pos = static_cast<float> (writePos) - delay;
        while (pos < 0.0f) pos += static_cast<float> (bufLen);
        if (pos >= static_cast<float> (bufLen)) pos -= static_cast<float> (bufLen);
        const int idx = static_cast<int> (pos);
        const float t = pos - static_cast<float> (idx);
        auto at = [&] (int off) noexcept
        {
            int n = idx + off;
            if (n < 0) n += bufLen;
            else if (n >= bufLen) n -= bufLen;
            return b[static_cast<size_t> (n)];
        };
        const float xm1 = at (-1), x0 = at (0), x1 = at (1), x2 = at (2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    double sr = 44100.0;
    int bufLen = 0, writePos = 0, lofiCount = 0;
    std::vector<float> lineL, lineR;
    std::array<std::array<std::vector<float>, 2>, 2> diffBuf;
    std::array<std::array<int, 2>, 2> diffW {};

    float hpL = 0.0f, hpR = 0.0f, lpL = 0.0f, lpR = 0.0f, dcL = 0.0f, dcR = 0.0f;
    float bbdLpL = 0.0f, bbdLpR = 0.0f, lofiHoldL = 0.0f, lofiHoldR = 0.0f;
    float duckEnv = 0.0f;
    float paramCoef = 0.01f, tapeGlide = 0.005f, digGlide = 0.01f, fadeStep = 0.001f;
    float dcCoef = 0.002f, duckAtk = 0.01f, duckRel = 0.001f, maxModSamp = 100.0f;

    float curSampL = 1000.0f, curSampR = 1000.0f, oldSampL = 1000.0f, oldSampR = 1000.0f;
    float fadePosL = 1.0f, fadePosR = 1.0f;
    float curFb = 0.4f, curDrive = 0.25f, curDiff = 0.0f, curMix = 0.35f, curWidth = 1.15f, curOut = 1.0f, curGate = 1.0f;
    double modPhase = 0.0, flutterPhase = 0.0;
    bool primed = false;
};
} // namespace finsta_delay

