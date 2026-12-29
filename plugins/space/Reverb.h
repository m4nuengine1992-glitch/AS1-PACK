#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include <vector>

// Eight-line feedback delay network with a Hadamard matrix + stereo early reflections.
// Each line's loss is set from the decay time (RT60) and its own length, so DECAY is the real
// reverberation time; damping shortens the high-frequency decay with a first-order loss filter per line.
// Switching off closes the input and lets the tail ring out.
class FdnReverb
{
public:
    static constexpr int lineCount = 8;
    static constexpr int earlyTapCount = 8;

    void prepare(double sampleRate)
    {
        sr = sampleRate > 1.0 ? sampleRate : 44100.0;
        const double scale = sr / 48000.0;
        // Tighter, denser mutually prime hall lengths to eliminate metallic slapback/ringing.
        static constexpr int baseLengths[lineCount] { 1307, 1511, 1741, 1987, 2267, 2557, 2887, 3253 };
        modDepth = (float) (9.5 * scale);
        longestLine = 0;
        for (int k = 0; k < lineCount; ++k)
        {
            lengths[(size_t) k] = juce::jmax(64, (int) std::lround(baseLengths[k] * scale) | 1);
            lines[(size_t) k].assign((size_t) (lengths[(size_t) k] + (int) modDepth + 12), 0.0f);
            longestLine = juce::jmax(longestLine, (int) lines[(size_t) k].size());
            const double rate = 0.27 + 0.11 * k;
            const double w = juce::MathConstants<double>::twoPi * rate / sr;
            lfoCos[(size_t) k] = (float) std::cos(w);
            lfoSin[(size_t) k] = (float) std::sin(w);
        }
        static constexpr double diffuserMs[2][diffuserCount] { { 3.71, 5.23, 8.97, 13.41 }, { 4.13, 5.87, 9.61, 14.17 } };
        for (int side = 0; side < 2; ++side)
            for (int d = 0; d < diffuserCount; ++d)
                diffusers[(size_t) side][(size_t) d].assign((size_t) juce::jmax(4, (int) std::lround(diffuserMs[side][d] * 0.001 * sr)), 0.0f);
        // Stereo early reflection delay taps (ms) for immediate lush room depth.
        static constexpr double earlyMsL[earlyTapCount] { 7.3, 12.1, 18.7, 24.3, 31.9, 39.1, 47.7, 56.3 };
        static constexpr double earlyMsR[earlyTapCount] { 8.9, 14.3, 20.1, 27.7, 34.1, 42.9, 50.3, 59.7 };
        for (int t = 0; t < earlyTapCount; ++t)
        {
            earlyDelaysL[(size_t) t] = juce::jmax(2, (int) std::lround(earlyMsL[t] * 0.001 * sr));
            earlyDelaysR[(size_t) t] = juce::jmax(2, (int) std::lround(earlyMsR[t] * 0.001 * sr));
        }
        earlyLength = juce::jmax(earlyDelaysL[earlyTapCount - 1], earlyDelaysR[earlyTapCount - 1]) + 8;
        earlyBufL.assign((size_t) earlyLength, 0.0f);
        earlyBufR.assign((size_t) earlyLength, 0.0f);

        predelayLength = juce::jmax(8, (int) std::ceil(0.16 * sr) + 8);
        predelayL.assign((size_t) predelayLength, 0.0f);
        predelayR.assign((size_t) predelayLength, 0.0f);
        paramCoef = (float) (1.0 - std::exp(-1.0 / (0.020 * sr)));
        gateCoef = (float) (1.0 - std::exp(-1.0 / (0.005 * sr)));
        dcCoef = (float) (1.0 - std::exp(-juce::MathConstants<double>::twoPi * 18.0 / sr));
        primed = false;
        reset();
    }

    void reset() noexcept
    {
        for (auto& line : lines)
            std::fill(line.begin(), line.end(), 0.0f);
        for (auto& side : diffusers)
            for (auto& d : side)
                std::fill(d.begin(), d.end(), 0.0f);
        diffuserWrite = {};
        std::fill(earlyBufL.begin(), earlyBufL.end(), 0.0f);
        std::fill(earlyBufR.begin(), earlyBufR.end(), 0.0f);
        earlyWrite = 0;
        earlyLpL = earlyLpR = 0.0f;
        std::fill(predelayL.begin(), predelayL.end(), 0.0f);
        std::fill(predelayR.begin(), predelayR.end(), 0.0f);
        lineWrite.fill(0);
        lossState.fill(0.0f);
        dcState.fill(0.0f);
        predelayWrite = 0;
        for (int k = 0; k < lineCount; ++k)
        {
            const double phase = juce::MathConstants<double>::twoPi * k / lineCount;
            lfoX[(size_t) k] = (float) std::cos(phase);
            lfoY[(size_t) k] = (float) std::sin(phase);
        }
        inputGate = 0.0f;
        quietSamples = 2 * longestLine;
        primed = false;
    }

    bool idle() const noexcept { return inputGate <= 0.0f && quietSamples >= 2 * longestLine; }

    void process(float* left, float* right, int samples, bool on, float decaySeconds, float mix, float damp,
        float predelayMs, float width, float diffusion) noexcept
    {
        if (lines[0].empty())
            return;
        const float targetMix = juce::jlimit(0.0f, 1.0f, mix);
        const float targetWidth = juce::jlimit(0.0f, 1.0f, width);
        const float targetDiffusion = juce::jlimit(0.0f, 1.0f, diffusion);
        const float targetPredelay = juce::jlimit(0.0f, (float) predelayLength - 2.0f, predelayMs * 0.001f * (float) sr);
        const float targetDecay = juce::jlimit(0.1f, 20.0f, decaySeconds);
        const float targetDamp = juce::jlimit(0.0f, 1.0f, damp);
        if (! primed)
        {
            wetGain = targetMix;
            stereoWidth = targetWidth;
            diffuseAmount = targetDiffusion;
            predelaySamples = targetPredelay;
            decay = targetDecay;
            dampAmount = targetDamp;
            inputGate = on ? 1.0f : 0.0f;
            primed = true;
        }
        if (! on && idle())
        {
            wetGain = targetMix;
            stereoWidth = targetWidth;
            diffuseAmount = targetDiffusion;
            predelaySamples = targetPredelay;
            decay = targetDecay;
            dampAmount = targetDamp;
            return;
        }

        const float blockCoef = 1.0f - std::pow(1.0f - paramCoef, (float) samples);
        decay += (targetDecay - decay) * blockCoef;
        dampAmount += (targetDamp - dampAmount) * blockCoef;
        updateLoss();

        const float gateTarget = on ? 1.0f : 0.0f;
        constexpr float injection = 0.42f;
        constexpr float outputScale = 0.62f;
        static constexpr float earlyGains[earlyTapCount] { 0.24f, 0.20f, 0.17f, 0.14f, 0.12f, 0.09f, 0.07f, 0.05f };
        for (int i = 0; i < samples; ++i)
        {
            wetGain += (targetMix - wetGain) * paramCoef;
            stereoWidth += (targetWidth - stereoWidth) * paramCoef;
            diffuseAmount += (targetDiffusion - diffuseAmount) * paramCoef;
            predelaySamples += (targetPredelay - predelaySamples) * paramCoef;
            inputGate += (gateTarget - inputGate) * gateCoef;
            if (! on && inputGate < 1.0e-5f)
                inputGate = 0.0f;
            else if (on && inputGate > 0.99999f)
                inputGate = 1.0f;

            const float inL = left[i];
            const float inR = right != nullptr ? right[i] : inL;
            predelayL[(size_t) predelayWrite] = inL * inputGate;
            predelayR[(size_t) predelayWrite] = inR * inputGate;
            float preL = readLinear(predelayL, predelayWrite, predelaySamples);
            float preR = readLinear(predelayR, predelayWrite, predelaySamples);
            predelayWrite = predelayWrite + 1 < predelayLength ? predelayWrite + 1 : 0;

            // Stereo early reflections for immediate realistic room depth & width.
            earlyBufL[(size_t) earlyWrite] = preL;
            earlyBufR[(size_t) earlyWrite] = preR;
            float erL = 0.0f, erR = 0.0f;
            for (int t = 0; t < earlyTapCount; ++t)
            {
                int idxL = earlyWrite - earlyDelaysL[(size_t) t];
                if (idxL < 0) idxL += earlyLength;
                int idxR = earlyWrite - earlyDelaysR[(size_t) t];
                if (idxR < 0) idxR += earlyLength;
                const float g = earlyGains[(size_t) t];
                if ((t & 1) == 0)
                {
                    erL += earlyBufL[(size_t) idxL] * g;
                    erR += earlyBufR[(size_t) idxR] * g;
                }
                else
                {
                    erL += earlyBufR[(size_t) idxR] * g * 0.85f;
                    erR += earlyBufL[(size_t) idxL] * g * 0.85f;
                }
            }
            earlyWrite = earlyWrite + 1 < earlyLength ? earlyWrite + 1 : 0;
            const float erDamp = 0.25f + 0.55f * (1.0f - (float) dampAmount);
            earlyLpL += erDamp * (erL - earlyLpL);
            earlyLpR += erDamp * (erR - earlyLpR);

            // Feed diffused signal + subtle early energy into the FDN tank.
            const float g1 = 0.52f + 0.26f * diffuseAmount;
            const float g2 = 0.42f + 0.25f * diffuseAmount;
            float sendL = diffuse(0, preL + 0.25f * earlyLpL, g1, g2);
            float sendR = diffuse(1, preR + 0.25f * earlyLpR, g1, g2);

            std::array<float, lineCount> taps {};
            for (int k = 0; k < lineCount; ++k)
            {
                const float x = lfoX[(size_t) k], y = lfoY[(size_t) k];
                lfoX[(size_t) k] = x * lfoCos[(size_t) k] - y * lfoSin[(size_t) k];
                lfoY[(size_t) k] = y * lfoCos[(size_t) k] + x * lfoSin[(size_t) k];
                const float delayed = readHermite(lines[(size_t) k], lineWrite[(size_t) k],
                    (float) lengths[(size_t) k] + modDepth * x);
                lossState[(size_t) k] = lossB0[(size_t) k] * delayed + lossA1[(size_t) k] * lossState[(size_t) k];
                // Subtle DC blocker keeps long hall tails clean and balanced.
                dcState[(size_t) k] += dcCoef * (lossState[(size_t) k] - dcState[(size_t) k]);
                taps[(size_t) k] = lossState[(size_t) k] - dcState[(size_t) k];
            }
            if ((i & 1023) == 0)
                for (int k = 0; k < lineCount; ++k)
                {
                    const float norm = 1.0f / std::sqrt(lfoX[(size_t) k] * lfoX[(size_t) k] + lfoY[(size_t) k] * lfoY[(size_t) k]);
                    lfoX[(size_t) k] *= norm;
                    lfoY[(size_t) k] *= norm;
                }

            float outL = 0.0f, outR = 0.0f;
            for (int k = 0; k < lineCount; ++k)
            {
                outL += ((k & 1) == 0 ? taps[(size_t) k] : -taps[(size_t) k]);
                outR += ((k & 2) == 0 ? taps[(size_t) k] : -taps[(size_t) k]);
            }
            outL = outL * outputScale + earlyLpL * 0.65f;
            outR = outR * outputScale + earlyLpR * 0.65f;

            hadamard(taps);
            float loudest = 0.0f;
            for (int k = 0; k < lineCount; ++k)
            {
                const float inject = (k & 1) == 0 ? sendL : sendR;
                const float value = taps[(size_t) k] + injection * ((k & 4) == 0 ? inject : -inject);
                auto& line = lines[(size_t) k];
                auto& w = lineWrite[(size_t) k];
                line[(size_t) w] = value;
                w = w + 1 < (int) line.size() ? w + 1 : 0;
                loudest = juce::jmax(loudest, std::abs(value));
            }
            if (loudest > 1.0e-6f)
                quietSamples = 0;
            else if (quietSamples < 2 * longestLine)
                ++quietSamples;

            const float mid = 0.5f * (outL + outR);
            const float sideSignal = 0.5f * (outL - outR) * stereoWidth;
            left[i] = inL + (mid + sideSignal) * wetGain;
            if (right != nullptr)
                right[i] = inR + (mid - sideSignal) * wetGain;
        }
        if (! on && quietSamples >= 2 * longestLine)
            clearTail();
    }

    // Public for the test.
    static float readLinear(const std::vector<float>& line, int write, float delaySamples) noexcept
    {
        const int length = (int) line.size();
        float position = (float) write - delaySamples;
        while (position < 0.0f)
            position += (float) length;
        if (position >= (float) length) // a hair below zero rounds up to the length
            position = 0.0f;
        const int index = (int) position;
        const int next = index + 1 < length ? index + 1 : 0;
        const float frac = position - (float) index;
        return line[(size_t) index] + (line[(size_t) next] - line[(size_t) index]) * frac;
    }

private:
    static constexpr int diffuserCount = 4;

    void updateLoss() noexcept
    {
        // Damping sets how much shorter the decay is at Nyquist than at DC (1x down to 0.15x).
        const double highRatio = 1.0 - 0.85 * dampAmount;
        for (int k = 0; k < lineCount; ++k)
        {
            const double samplesPerPass = (double) lengths[(size_t) k];
            const double gainLow = std::pow(10.0, -3.0 * samplesPerPass / (decay * sr));
            const double gainHigh = std::pow(10.0, -3.0 * samplesPerPass / (decay * highRatio * sr));
            const double a1 = (gainLow - gainHigh) / (gainLow + gainHigh);
            lossA1[(size_t) k] = (float) a1;
            lossB0[(size_t) k] = (float) (gainLow * (1.0 - a1));
        }
    }

    void clearTail() noexcept
    {
        for (auto& line : lines)
            std::fill(line.begin(), line.end(), 0.0f);
        for (auto& side : diffusers)
            for (auto& d : side)
                std::fill(d.begin(), d.end(), 0.0f);
        diffuserWrite = {};
        std::fill(earlyBufL.begin(), earlyBufL.end(), 0.0f);
        std::fill(earlyBufR.begin(), earlyBufR.end(), 0.0f);
        earlyWrite = 0;
        earlyLpL = earlyLpR = 0.0f;
        std::fill(predelayL.begin(), predelayL.end(), 0.0f);
        std::fill(predelayR.begin(), predelayR.end(), 0.0f);
        predelayWrite = 0;
        lossState.fill(0.0f);
        dcState.fill(0.0f);
    }

    float diffuse(int side, float input, float g1, float g2) noexcept
    {
        float x = input;
        for (int d = 0; d < diffuserCount; ++d)
        {
            auto& line = diffusers[(size_t) side][(size_t) d];
            auto& w = diffuserWrite[(size_t) side][(size_t) d];
            const float g = d < 2 ? g1 : g2;
            const float delayed = line[(size_t) w];
            const float v = x + g * delayed;
            line[(size_t) w] = v;
            w = w + 1 < (int) line.size() ? w + 1 : 0;
            x = delayed - g * v;
        }
        return x;
    }

    static void hadamard(std::array<float, lineCount>& v) noexcept
    {
        for (int span = 1; span < lineCount; span <<= 1)
            for (int start = 0; start < lineCount; start += span << 1)
                for (int k = start; k < start + span; ++k)
                {
                    const float a = v[(size_t) k], b = v[(size_t) (k + span)];
                    v[(size_t) k] = a + b;
                    v[(size_t) (k + span)] = a - b;
                }
        constexpr float norm = 0.35355339059327373f;
        for (auto& x : v)
            x *= norm;
    }

    // Linear interpolation would low-pass the loop on every pass and shorten the decay of the highs.
    static float readHermite(const std::vector<float>& line, int write, float delaySamples) noexcept
    {
        const int length = (int) line.size();
        float position = (float) write - delaySamples;
        while (position < 0.0f)
            position += (float) length;
        const int index = (int) position;
        const float t = position - (float) index;
        auto at = [&](int offset)
        {
            int n = index + offset;
            if (n < 0) n += length;
            else if (n >= length) n -= length;
            return line[(size_t) n];
        };
        const float xm1 = at(-1), x0 = at(0), x1 = at(1), x2 = at(2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    double sr = 44100.0;
    std::array<std::vector<float>, lineCount> lines;
    std::array<int, lineCount> lengths {}, lineWrite {};
    std::array<float, lineCount> lossB0 {}, lossA1 {}, lossState {}, dcState {};
    std::array<float, lineCount> lfoX {}, lfoY {}, lfoCos {}, lfoSin {};
    std::array<std::array<std::vector<float>, diffuserCount>, 2> diffusers;
    std::array<std::array<int, diffuserCount>, 2> diffuserWrite {};
    std::array<int, earlyTapCount> earlyDelaysL {}, earlyDelaysR {};
    std::vector<float> earlyBufL, earlyBufR;
    int earlyLength = 0, earlyWrite = 0;
    float earlyLpL = 0.0f, earlyLpR = 0.0f;
    std::vector<float> predelayL, predelayR;
    int predelayLength = 0, predelayWrite = 0, longestLine = 0, quietSamples = 0;
    float modDepth = 0.0f, paramCoef = 1.0f, gateCoef = 1.0f, dcCoef = 0.002f;
    float wetGain = 0.0f, stereoWidth = 1.0f, diffuseAmount = 0.5f, predelaySamples = 0.0f;
    double decay = 1.4, dampAmount = 0.4;
    float inputGate = 0.0f;
    bool primed = false;
};
