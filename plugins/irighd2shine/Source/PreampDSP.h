#pragma once

#include <juce_dsp/juce_dsp.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

struct PreampParams
{
    // Character & Mic Compensation
    int   micType      = 0;       // 0: Condenser USB, 1: Dynamic USB, 2: Bright / Headset, 3: Flat / Neutral
    int   preampModel  = 1;       // 0: Clean Studio, 1: Tube Valve, 2: Neve Iron, 3: API Punch

    // Stage 1: Input
    float inputGainDb  = 8.0f;    // -12 to +36 dB
    bool  phaseInvert  = false;
    bool  monoSum      = true;

    // Stage 2: Rumble / Proximity HPF & Dynamic Plosive Tamer
    float hpfFreqHz    = 85.0f;   // 20 (Off) to 250 Hz
    float plosivePct   = 40.0f;   // 0 to 100 %

    // Stage 3: Adaptive USB Noise Suppressor & Downward Expander Gate
    float deNoisePct   = 25.0f;   // 0 to 100 %
    float gateThreshDb = -60.0f;  // -80 (Off) to -20 dB

    // Stage 4: Tone Sculpt (Body, De-Box, Presence)
    float bodyDb       = 2.0f;    // 0 to +6 dB @ 140 Hz
    float boxCutDb     = 2.5f;    // 0 to 6 dB cut @ 320 Hz
    float presenceDb   = 1.5f;    // -4 to +6 dB @ 3.2 kHz

    // Stage 5: Dual-Stage Vocal Compressor (FET Peak -> Opto RMS)
    float compPct      = 40.0f;   // 0 to 100 %

    // Stage 6: Split-Band Relative De-Esser
    float deEssPct     = 35.0f;   // 0 to 100 %

    // Stage 7: 2x-Oversampled Analog Preamp Warmth
    float warmthPct    = 25.0f;   // 0 to 100 %

    // Stage 8: Silky Air / Shine (+ Ultrasonic Roll-Off)
    float shineDb      = 3.0f;    // -3 to +9 dB @ 12 kHz

    // Stage 9: Output Trim & True-Peak Lookahead Safety Limiter
    float outputGainDb = 0.0f;    // -24 to +12 dB
    bool  limiterOn    = true;
    bool  bypass       = false;
};

struct PreampCalibrationResult
{
    bool  valid        = false;
    float inputGainDb  = 8.0f;
    float gateThreshDb = -60.0f;
    float deNoisePct   = 25.0f;
    float boxCutDb     = 2.5f;
    float deEssPct     = 35.0f;
    float compPct      = 40.0f;
    float hpfFreqHz    = 85.0f;
    float noiseFloorDb = -65.0f;
    float speechPeakDb = -12.0f;
};

class PreampDSP
{
public:
    static constexpr int maxChannels  = 2;
    static constexpr int maxLookahead = 256;

    /** Allocation-free Direct Form II Transposed Biquad (RBJ Audio EQ Cookbook). */
    struct Biquad
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
        float a1 = 0.0f, a2 = 0.0f;
        float z1 = 0.0f, z2 = 0.0f;

        void reset() noexcept
        {
            z1 = 0.0f;
            z2 = 0.0f;
        }

        void setBypass() noexcept
        {
            b0 = 1.0f; b1 = 0.0f; b2 = 0.0f;
            a1 = 0.0f; a2 = 0.0f;
        }

        float processSample (float x) noexcept
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }

        static double safeFreq (double freq, double sr) noexcept
        {
            return std::clamp (freq, 10.0, sr * 0.46);
        }

        void setHighPass (double sr, double freq, double q) noexcept
        {
            const double w0    = 2.0 * juce::MathConstants<double>::pi * safeFreq (freq, sr) / sr;
            const double cosw0 = std::cos (w0);
            const double alpha = std::sin (w0) / (2.0 * std::max (0.1, q));
            const double a0Inv = 1.0 / (1.0 + alpha);

            b0 = static_cast<float> ((1.0 + cosw0) * 0.5 * a0Inv);
            b1 = static_cast<float> (-(1.0 + cosw0) * a0Inv);
            b2 = b0;
            a1 = static_cast<float> (-2.0 * cosw0 * a0Inv);
            a2 = static_cast<float> ((1.0 - alpha) * a0Inv);
        }

        void setLowPass (double sr, double freq, double q) noexcept
        {
            const double w0    = 2.0 * juce::MathConstants<double>::pi * safeFreq (freq, sr) / sr;
            const double cosw0 = std::cos (w0);
            const double alpha = std::sin (w0) / (2.0 * std::max (0.1, q));
            const double a0Inv = 1.0 / (1.0 + alpha);

            b0 = static_cast<float> ((1.0 - cosw0) * 0.5 * a0Inv);
            b1 = static_cast<float> ((1.0 - cosw0) * a0Inv);
            b2 = b0;
            a1 = static_cast<float> (-2.0 * cosw0 * a0Inv);
            a2 = static_cast<float> ((1.0 - alpha) * a0Inv);
        }

        void setBandPass (double sr, double freq, double q) noexcept
        {
            const double w0    = 2.0 * juce::MathConstants<double>::pi * safeFreq (freq, sr) / sr;
            const double cosw0 = std::cos (w0);
            const double alpha = std::sin (w0) / (2.0 * std::max (0.1, q));
            const double a0Inv = 1.0 / (1.0 + alpha);

            b0 = static_cast<float> (alpha * a0Inv);
            b1 = 0.0f;
            b2 = -b0;
            a1 = static_cast<float> (-2.0 * cosw0 * a0Inv);
            a2 = static_cast<float> ((1.0 - alpha) * a0Inv);
        }

        void setPeak (double sr, double freq, double q, double gainDb) noexcept
        {
            if (std::abs (gainDb) < 0.02)
            {
                setBypass();
                return;
            }
            const double A     = std::pow (10.0, gainDb / 40.0);
            const double w0    = 2.0 * juce::MathConstants<double>::pi * safeFreq (freq, sr) / sr;
            const double cosw0 = std::cos (w0);
            const double alpha = std::sin (w0) / (2.0 * std::max (0.1, q));
            const double a0Inv = 1.0 / (1.0 + alpha / A);

            b0 = static_cast<float> ((1.0 + alpha * A) * a0Inv);
            b1 = static_cast<float> (-2.0 * cosw0 * a0Inv);
            b2 = static_cast<float> ((1.0 - alpha * A) * a0Inv);
            a1 = b1;
            a2 = static_cast<float> ((1.0 - alpha / A) * a0Inv);
        }

        void setLowShelf (double sr, double freq, double q, double gainDb) noexcept
        {
            if (std::abs (gainDb) < 0.02)
            {
                setBypass();
                return;
            }
            const double A      = std::pow (10.0, gainDb / 40.0);
            const double w0     = 2.0 * juce::MathConstants<double>::pi * safeFreq (freq, sr) / sr;
            const double cosw0  = std::cos (w0);
            const double alpha  = std::sin (w0) / (2.0 * std::max (0.1, q));
            const double twoSqA = 2.0 * std::sqrt (A) * alpha;
            const double a0Inv  = 1.0 / ((A + 1.0) + (A - 1.0) * cosw0 + twoSqA);

            b0 = static_cast<float> (A * ((A + 1.0) - (A - 1.0) * cosw0 + twoSqA) * a0Inv);
            b1 = static_cast<float> (2.0 * A * ((A - 1.0) - (A + 1.0) * cosw0) * a0Inv);
            b2 = static_cast<float> (A * ((A + 1.0) - (A - 1.0) * cosw0 - twoSqA) * a0Inv);
            a1 = static_cast<float> (-2.0 * ((A - 1.0) + (A + 1.0) * cosw0) * a0Inv);
            a2 = static_cast<float> (((A + 1.0) + (A - 1.0) * cosw0 - twoSqA) * a0Inv);
        }

        void setHighShelf (double sr, double freq, double q, double gainDb) noexcept
        {
            if (std::abs (gainDb) < 0.02)
            {
                setBypass();
                return;
            }
            const double A      = std::pow (10.0, gainDb / 40.0);
            const double w0     = 2.0 * juce::MathConstants<double>::pi * safeFreq (freq, sr) / sr;
            const double cosw0  = std::cos (w0);
            const double alpha  = std::sin (w0) / (2.0 * std::max (0.1, q));
            const double twoSqA = 2.0 * std::sqrt (A) * alpha;
            const double a0Inv  = 1.0 / ((A + 1.0) - (A - 1.0) * cosw0 + twoSqA);

            b0 = static_cast<float> (A * ((A + 1.0) + (A - 1.0) * cosw0 + twoSqA) * a0Inv);
            b1 = static_cast<float> (-2.0 * A * ((A - 1.0) + (A + 1.0) * cosw0) * a0Inv);
            b2 = static_cast<float> (A * ((A + 1.0) + (A - 1.0) * cosw0 - twoSqA) * a0Inv);
            a1 = static_cast<float> (2.0 * ((A - 1.0) - (A + 1.0) * cosw0) * a0Inv);
            a2 = static_cast<float> (((A + 1.0) - (A - 1.0) * cosw0 - twoSqA) * a0Inv);
        }
    };

    void prepare (const juce::dsp::ProcessSpec& spec) noexcept
    {
        sampleRate = std::max (8000.0, spec.sampleRate);
        dcCoeff    = std::exp (-2.0f * juce::MathConstants<float>::pi * 7.0f / static_cast<float> (sampleRate));

        lookaheadSamples = std::clamp (static_cast<int> (std::llround (0.0015 * sampleRate)), 16, maxLookahead - 4);
        calTargetSamples = static_cast<int> (std::llround (2.5 * sampleRate));
        calBlockSamples  = std::max (64, static_cast<int> (std::llround (0.100 * sampleRate)));
        gateHoldSamples  = std::max (32, static_cast<int> (std::llround (0.065 * sampleRate)));

        // Time constants
        const auto coeffForMs = [this] (double ms) noexcept -> float
        {
            return std::exp (-1.0f / static_cast<float> (std::max (1.0, sampleRate * (ms * 0.001))));
        };

        monoActCoeff        = coeffForMs (40.0);
        plosiveAttackCoeff  = coeffForMs (0.8);
        plosiveReleaseCoeff = coeffForMs (45.0);
        plosiveEnvAttCoeff  = coeffForMs (0.5);
        plosiveEnvRelCoeff  = coeffForMs (25.0);

        dnFastCoeff         = coeffForMs (4.0);
        dnSlowUpCoeff       = coeffForMs (1800.0);
        dnGainAttCoeff      = coeffForMs (3.0);
        dnGainRelCoeff      = coeffForMs (85.0);

        gateEnvAttCoeff     = coeffForMs (1.5);
        gateEnvRelCoeff     = coeffForMs (90.0);
        gateGainAttCoeff    = coeffForMs (2.0);
        gateGainRelCoeff    = coeffForMs (130.0);

        harshAttCoeff       = coeffForMs (3.0);
        harshRelCoeff       = coeffForMs (60.0);

        fetAttCoeff         = coeffForMs (1.5);
        fetRelCoeff         = coeffForMs (55.0);
        optoAttCoeff        = coeffForMs (12.0);
        optoRelFastCoeff    = coeffForMs (85.0);
        optoRelSlowCoeff    = coeffForMs (280.0);

        deEssEnvAttCoeff    = coeffForMs (0.8);
        deEssEnvRelCoeff    = coeffForMs (32.0);
        deEssGainAttCoeff   = coeffForMs (1.0);
        deEssGainRelCoeff   = coeffForMs (42.0);

        limGainRelCoeff     = coeffForMs (65.0);
        limGainAttCoeff     = coeffForMs (0.4);

        // Fixed filter banks (zero allocations in process)
        for (int ch = 0; ch < maxChannels; ++ch)
        {
            plosiveLow[ch].setLowPass (sampleRate, 130.0, 0.707);
            plosiveMid[ch].setBandPass (sampleRate, 600.0, 0.8);
            deNoiseHp[ch].setHighPass (sampleRate, 3500.0, 0.707);
            harshBp[ch].setBandPass (sampleRate, 3400.0, 1.6);
            nevePreShelf[ch].setLowShelf (sampleRate, 120.0, 0.707, 2.0);
            nevePostShelf[ch].setLowShelf (sampleRate, 120.0, 0.707, -2.0);
            apiMidShelf[ch].setPeak (sampleRate, 2000.0, 0.9, 1.2);
            apiMidPost[ch].setPeak (sampleRate, 2000.0, 0.9, -1.2);
            // Anti-aliasing LP at 2x sample rate (cutoff = 0.42 * base Fs)
            satAaLp[ch].setLowPass (sampleRate * 2.0, std::min (sampleRate * 0.42, 19500.0), 0.707);
            // Ultrasonic self-noise roll-off (protects Air boost against cheap USB ADC noise)
            ultraLp[ch].setLowPass (sampleRate, std::min (18500.0, sampleRate * 0.44), 0.707);
            // Calibration analysis filters
            calMudBp[ch].setBandPass (sampleRate, 320.0, 1.2);
            calMidBp[ch].setBandPass (sampleRate, 1200.0, 0.9);
            calSibBp[ch].setBandPass (sampleRate, 6800.0, 1.1);
        }

        // Force dynamic EQ update on first block
        lastHpfFreq  = -1.0f;
        lastMicType  = -1;
        lastBodyDb   = -999.0f;
        lastBoxCutDb = -999.0f;
        lastPresDb   = -999.0f;
        lastShineDb  = -999.0f;

        smoothedInputGain.reset (sampleRate, 0.02);
        smoothedOutputGain.reset (sampleRate, 0.02);
        smoothedWarmth.reset (sampleRate, 0.02);

        reset();
    }

    void reset() noexcept
    {
        for (int ch = 0; ch < maxChannels; ++ch)
        {
            dcInX[ch] = dcInY[ch] = 0.0f;
            dcPostX[ch] = dcPostY[ch] = 0.0f;
            prevSatSample[ch] = 0.0f;

            hpf1[ch].reset();
            hpf2[ch].reset();
            plosiveLow[ch].reset();
            plosiveMid[ch].reset();
            deNoiseHp[ch].reset();
            micFilter1[ch].reset();
            micFilter2[ch].reset();
            micFilter3[ch].reset();
            bodyFilter[ch].reset();
            boxFilter[ch].reset();
            presenceFilter[ch].reset();
            harshBp[ch].reset();
            deEssBp[ch].reset();
            nevePreShelf[ch].reset();
            nevePostShelf[ch].reset();
            apiMidShelf[ch].reset();
            apiMidPost[ch].reset();
            satAaLp[ch].reset();
            shineFilter[ch].reset();
            ultraLp[ch].reset();
            calMudBp[ch].reset();
            calMidBp[ch].reset();
            calSibBp[ch].reset();

            delayBuf[ch].fill (0.0f);
            bypassBuf[ch].fill (0.0f);
        }

        peakHist.fill (0.0f);
        delayWriteIdx = 0;
        bypassWriteIdx = 0;

        leftActivity  = 0.0f;
        rightActivity = 0.0f;

        plosiveLowEnv = 0.0f;
        plosiveMidEnv = 0.0f;
        plosiveGain   = 1.0f;

        dnBroadEnv     = 0.0f;
        dnHfEnv        = 0.0f;
        dnBroadFloorDb = -65.0f;
        dnHfFloorDb    = -70.0f;
        dnHfGain       = 1.0f;
        dnBroadGain    = 1.0f;

        gateEnv        = 0.0f;
        gateGain       = 1.0f;
        gateOpen       = false;
        gateHoldLeft   = 0;

        harshBandEnv   = 0.0f;
        harshBroadEnv  = 0.0f;
        harshGain      = 1.0f;

        fetEnv         = 0.0f;
        optoRmsSq      = 0.0f;
        compAutoMakeup = 1.0f;

        deEssSibEnv    = 0.0f;
        deEssFullEnv   = 0.0f;
        deEssGain      = 1.0f;

        limGainNow     = 1.0f;
    }

    int getLatencySamples() const noexcept { return lookaheadSamples; }

    // ================= Auto-Set Calibration Control =================
    void startCalibration() noexcept
    {
        calSamplesDone   = 0;
        calBlockCount    = 0;
        calBlockSq       = 0.0;
        calBlockPeak     = 0.0f;
        calMinBlockDb    = 0.0f;
        calSpeechRmsSq   = 0.0;
        calSpeechBlocks  = 0;
        calSpeechPeak    = 0.0f;
        calMudSq         = 0.0;
        calMidSq         = 0.0;
        calSibSq         = 0.0;
        calHasBlock      = false;
        calibrationReady.store (false, std::memory_order_relaxed);
        calibrationProgress.store (0.0f, std::memory_order_relaxed);
        calibrating.store (true, std::memory_order_release);
    }

    bool isCalibrating() const noexcept         { return calibrating.load (std::memory_order_acquire); }
    float getCalibrationProgress() const noexcept { return calibrationProgress.load (std::memory_order_relaxed); }

    bool consumeCalibrationResult (PreampCalibrationResult& out) noexcept
    {
        if (! calibrationReady.exchange (false, std::memory_order_acquire))
            return false;
        out = calResult;
        return out.valid;
    }

    // ================= Main Audio Processing =================
    void process (juce::AudioBuffer<float>& buffer, const PreampParams& p) noexcept
    {
        const int nChannels = std::min (buffer.getNumChannels(), maxChannels);
        const int nSamples  = buffer.getNumSamples();
        if (nChannels <= 0 || nSamples <= 0)
            return;

        // Input metering (raw incoming signal)
        float inPeak = 0.0f;
        for (int ch = 0; ch < nChannels; ++ch)
            inPeak = std::max (inPeak, buffer.getMagnitude (ch, 0, nSamples));
        inputPeakLinear.store (inPeak, std::memory_order_relaxed);

        // Bypass keeps constant lookahead latency so DAW PDC never glitches.
        if (p.bypass)
        {
            for (int i = 0; i < nSamples; ++i)
            {
                for (int ch = 0; ch < nChannels; ++ch)
                {
                    const float in = buffer.getSample (ch, i);
                    const int readIdx = (bypassWriteIdx + maxLookahead - lookaheadSamples) % maxLookahead;
                    const float out = bypassBuf[ch][readIdx];
                    bypassBuf[ch][bypassWriteIdx] = in;
                    buffer.setSample (ch, i, out);
                    // Keep active delay line warm/clear
                    delayBuf[ch][delayWriteIdx] = in;
                }
                bypassWriteIdx = (bypassWriteIdx + 1) % maxLookahead;
                delayWriteIdx  = (delayWriteIdx + 1) % maxLookahead;
            }
            outputPeakLinear.store (inPeak, std::memory_order_relaxed);
            gateActive.store (false, std::memory_order_relaxed);
            plosiveReductionDb.store (0.0f, std::memory_order_relaxed);
            compReductionDb.store (0.0f, std::memory_order_relaxed);
            deEssReductionDb.store (0.0f, std::memory_order_relaxed);
            limiterReductionDb.store (0.0f, std::memory_order_relaxed);
            return;
        }

        // Update static EQ coefficients only when parameters change (zero alloc)
        updateCoefficientsIfNeeded (p);

        const float micGainCompDb = (p.micType == 1) ? 2.5f : 0.0f; // Dynamic USB mics need extra clean gain
        smoothedInputGain.setTargetValue (juce::Decibels::decibelsToGain (p.inputGainDb + micGainCompDb));
        smoothedOutputGain.setTargetValue (juce::Decibels::decibelsToGain (p.outputGainDb));
        smoothedWarmth.setTargetValue (std::clamp (p.warmthPct * 0.01f, 0.0f, 1.0f));

        const bool  hpfOn        = (p.hpfFreqHz > 20.5f);
        const float plosiveNorm  = std::clamp (p.plosivePct * 0.01f, 0.0f, 1.0f);
        const float deNoiseNorm  = std::clamp (p.deNoisePct * 0.01f, 0.0f, 1.0f);
        const bool  gateEnabled  = (p.gateThreshDb > -79.5f);
        const float compNorm     = std::clamp (p.compPct * 0.01f, 0.0f, 1.0f);
        const float deEssNorm    = std::clamp (p.deEssPct * 0.01f, 0.0f, 1.0f);
        const int   model        = std::clamp (p.preampModel, 0, 3);
        const bool  isCalib      = calibrating.load (std::memory_order_acquire);

        // Dual-stage compressor constants
        const float fetThreshDb  = -6.0f - compNorm * 14.0f;
        const float fetRatio     = 4.0f;
        const float optoThreshDb = -10.0f - compNorm * 18.0f;
        const float optoRatio    = 1.5f + compNorm * 2.5f;
        const float baseMakeupDb = compNorm * 4.2f;

        // Limiter constants (-0.5 dBTP ceiling)
        constexpr float limCeiling = 0.94406088f; // 10^(-0.5/20)
        constexpr float limHardCap = 0.98855309f; // 10^(-0.1/20)
        const float limAttStep     = 1.0f / static_cast<float> (std::max (1, lookaheadSamples));

        // Track LED peaks for this block
        bool  isGating     = false;
        float maxPlosGrDb  = 0.0f;
        float maxCompGrDb  = 0.0f;
        float maxDeEssGrDb = 0.0f;
        float maxLimGrDb   = 0.0f;
        float outPeak      = 0.0f;

        float* chPtrs[maxChannels] {};
        for (int ch = 0; ch < nChannels; ++ch)
            chPtrs[ch] = buffer.getWritePointer (ch);

        for (int i = 0; i < nSamples; ++i)
        {
            const float inGain  = smoothedInputGain.getNextValue();
            const float outGain = smoothedOutputGain.getNextValue();
            const float warmth  = smoothedWarmth.getNextValue();

            // ---- Stage 1: Input DC Blocker + Smart Mono Sum + Phase Invert ----
            float s[maxChannels] { 0.0f, 0.0f };
            for (int ch = 0; ch < nChannels; ++ch)
            {
                const float x = chPtrs[ch][i];
                const float y = x - dcInX[ch] + dcCoeff * dcInY[ch];
                dcInX[ch] = x;
                dcInY[ch] = y;
                s[ch] = y;
            }

            // Smart Mono Sum: if one channel of a stereo USB interface is virtually silent,
            // route the active channel at 1.0x instead of losing -6 dB.
            if (p.monoSum && nChannels >= 2)
            {
                const float aL = std::abs (s[0]);
                const float aR = std::abs (s[1]);
                leftActivity  = monoActCoeff * leftActivity  + (1.0f - monoActCoeff) * aL;
                rightActivity = monoActCoeff * rightActivity + (1.0f - monoActCoeff) * aR;

                float mono;
                if (leftActivity > 1.0e-5f && rightActivity < leftActivity * 0.01f)
                    mono = s[0];
                else if (rightActivity > 1.0e-5f && leftActivity < rightActivity * 0.01f)
                    mono = s[1];
                else
                    mono = 0.5f * (s[0] + s[1]);

                s[0] = mono;
                s[1] = mono;
            }

            if (p.phaseInvert)
            {
                for (int ch = 0; ch < nChannels; ++ch)
                    s[ch] = -s[ch];
            }

            // Auto-Set calibration listens to clean post-DC/post-mono input (unity gain)
            if (isCalib)
                accumulateCalibration (nChannels >= 2 ? 0.5f * (s[0] + s[1]) : s[0]);

            // Apply smooth input gain
            for (int ch = 0; ch < nChannels; ++ch)
                s[ch] *= inGain;

            // ---- Stage 2: 24 dB/oct Butterworth HPF + Dynamic Plosive Tamer (De-Pop) ----
            if (hpfOn)
            {
                for (int ch = 0; ch < nChannels; ++ch)
                    s[ch] = hpf2[ch].processSample (hpf1[ch].processSample (s[ch]));
            }

            if (plosiveNorm > 0.005f)
            {
                float lowBand[maxChannels] { 0.0f, 0.0f };
                float lPeak = 0.0f;
                float mPeak = 0.0f;
                for (int ch = 0; ch < nChannels; ++ch)
                {
                    lowBand[ch] = plosiveLow[ch].processSample (s[ch]);
                    const float mid = plosiveMid[ch].processSample (s[ch]);
                    lPeak = std::max (lPeak, std::abs (lowBand[ch]));
                    mPeak = std::max (mPeak, std::abs (mid));
                }

                const float lCoeff = (lPeak > plosiveLowEnv) ? plosiveEnvAttCoeff : plosiveEnvRelCoeff;
                const float mCoeff = (mPeak > plosiveMidEnv) ? plosiveEnvAttCoeff : plosiveEnvRelCoeff;
                plosiveLowEnv = lCoeff * plosiveLowEnv + (1.0f - lCoeff) * lPeak;
                plosiveMidEnv = mCoeff * plosiveMidEnv + (1.0f - mCoeff) * mPeak;

                float targetPlosGain = 1.0f;
                constexpr float plosMinLin = 0.0199526f; // -34 dBFS
                if (plosiveLowEnv > plosMinLin && plosiveLowEnv > plosiveMidEnv * 1.35f)
                {
                    const float ratioOver = plosiveLowEnv / (plosiveMidEnv * 1.35f + 1.0e-6f);
                    const float cutDb = std::min (12.0f * plosiveNorm, 20.0f * std::log10 (ratioOver) * plosiveNorm * 1.4f);
                    targetPlosGain = dbToLin (-cutDb);
                    maxPlosGrDb = std::max (maxPlosGrDb, cutDb);
                }

                const float pgCoeff = (targetPlosGain < plosiveGain) ? plosiveAttackCoeff : plosiveReleaseCoeff;
                plosiveGain = pgCoeff * plosiveGain + (1.0f - pgCoeff) * targetPlosGain;

                const float subAmt = 1.0f - plosiveGain;
                if (subAmt > 0.001f)
                {
                    for (int ch = 0; ch < nChannels; ++ch)
                        s[ch] -= subAmt * lowBand[ch];
                }
            }
            else
            {
                plosiveGain = 1.0f;
            }

            // ---- Stage 3: Adaptive USB Noise Suppressor (De-Noise) + Downward Expander Gate ----
            if (deNoiseNorm > 0.005f)
            {
                float hfBand[maxChannels] { 0.0f, 0.0f };
                float bPeak = 0.0f;
                float hPeak = 0.0f;
                for (int ch = 0; ch < nChannels; ++ch)
                {
                    hfBand[ch] = deNoiseHp[ch].processSample (s[ch]);
                    bPeak = std::max (bPeak, std::abs (s[ch]));
                    hPeak = std::max (hPeak, std::abs (hfBand[ch]));
                }

                dnBroadEnv = dnFastCoeff * dnBroadEnv + (1.0f - dnFastCoeff) * bPeak;
                dnHfEnv    = dnFastCoeff * dnHfEnv    + (1.0f - dnFastCoeff) * hPeak;

                const float bDb = linToDb (dnBroadEnv);
                const float hDb = linToDb (dnHfEnv);

                // Track quiet floor: fast down, very slow up (clamped -75..-32 dBFS)
                if (bDb < dnBroadFloorDb)
                    dnBroadFloorDb = 0.995f * dnBroadFloorDb + 0.005f * bDb;
                else
                    dnBroadFloorDb = dnSlowUpCoeff * dnBroadFloorDb + (1.0f - dnSlowUpCoeff) * std::min (bDb, -32.0f);
                dnBroadFloorDb = std::clamp (dnBroadFloorDb, -75.0f, -32.0f);

                if (hDb < dnHfFloorDb)
                    dnHfFloorDb = 0.995f * dnHfFloorDb + 0.005f * hDb;
                else
                    dnHfFloorDb = dnSlowUpCoeff * dnHfFloorDb + (1.0f - dnSlowUpCoeff) * std::min (hDb, -36.0f);
                dnHfFloorDb = std::clamp (dnHfFloorDb, -78.0f, -36.0f);

                // HF hiss reduction when HF approaches its noise floor
                const float hfSnrDb = hDb - dnHfFloorDb;
                float targetHfGain = 1.0f;
                if (hfSnrDb < 10.0f)
                {
                    const float amt = std::clamp ((10.0f - hfSnrDb) / 10.0f, 0.0f, 1.0f);
                    targetHfGain = dbToLin (-14.0f * deNoiseNorm * amt);
                }

                // Gentle broadband noise floor attenuation
                const float bSnrDb = bDb - dnBroadFloorDb;
                float targetBroadGain = 1.0f;
                if (bSnrDb < 8.0f)
                {
                    const float amt = std::clamp ((8.0f - bSnrDb) / 8.0f, 0.0f, 1.0f);
                    targetBroadGain = dbToLin (-6.0f * deNoiseNorm * amt);
                }

                const float hCoeff = (targetHfGain < dnHfGain) ? dnGainAttCoeff : dnGainRelCoeff;
                dnHfGain = hCoeff * dnHfGain + (1.0f - hCoeff) * targetHfGain;

                const float bCoeff = (targetBroadGain < dnBroadGain) ? dnGainAttCoeff : dnGainRelCoeff;
                dnBroadGain = bCoeff * dnBroadGain + (1.0f - bCoeff) * targetBroadGain;

                const float hfCut = 1.0f - dnHfGain;
                for (int ch = 0; ch < nChannels; ++ch)
                {
                    s[ch] -= hfCut * hfBand[ch];
                    s[ch] *= dnBroadGain;
                }
            }
            else
            {
                dnHfGain = 1.0f;
                dnBroadGain = 1.0f;
            }

            if (gateEnabled)
            {
                float gPeak = 0.0f;
                for (int ch = 0; ch < nChannels; ++ch)
                    gPeak = std::max (gPeak, std::abs (s[ch]));

                const float geCoeff = (gPeak > gateEnv) ? gateEnvAttCoeff : gateEnvRelCoeff;
                gateEnv = geCoeff * gateEnv + (1.0f - geCoeff) * gPeak;
                const float envDb = linToDb (gateEnv);

                // 4 dB hysteresis + 65 ms hold time prevents chattering on trailing words
                if (envDb >= p.gateThreshDb)
                {
                    gateOpen = true;
                    gateHoldLeft = gateHoldSamples;
                }
                else if (gateOpen && envDb < (p.gateThreshDb - 4.0f))
                {
                    if (gateHoldLeft > 0)
                        --gateHoldLeft;
                    else
                        gateOpen = false;
                }

                float targetGateGain = 1.0f;
                if (! gateOpen)
                {
                    // Smooth 2.5:1 downward expansion down to -30 dB floor
                    const float underDb = std::max (0.0f, (p.gateThreshDb - 4.0f) - envDb);
                    const float expGrDb = std::min (30.0f, underDb * (1.0f - 1.0f / 2.5f) * 2.5f);
                    targetGateGain = dbToLin (-expGrDb);
                }

                const float ggCoeff = (targetGateGain > gateGain) ? gateGainAttCoeff : gateGainRelCoeff;
                gateGain = ggCoeff * gateGain + (1.0f - ggCoeff) * targetGateGain;
                if (gateGain < 0.85f)
                    isGating = true;

                for (int ch = 0; ch < nChannels; ++ch)
                    s[ch] *= gateGain;
            }
            else
            {
                gateGain = 1.0f;
                gateOpen = true;
            }

            // ---- Stage 4: Mic Profile Contour + Tone Sculpt + Dynamic Harshness Tamer ----
            float harshPeak = 0.0f;
            float eqPeak    = 0.0f;
            float harshBand[maxChannels] { 0.0f, 0.0f };

            for (int ch = 0; ch < nChannels; ++ch)
            {
                float x = s[ch];
                if (p.micType != 3)
                {
                    x = micFilter1[ch].processSample (x);
                    x = micFilter2[ch].processSample (x);
                    x = micFilter3[ch].processSample (x);
                }
                x = bodyFilter[ch].processSample (x);
                x = boxFilter[ch].processSample (x);
                x = presenceFilter[ch].processSample (x);

                harshBand[ch] = harshBp[ch].processSample (x);
                harshPeak = std::max (harshPeak, std::abs (harshBand[ch]));
                eqPeak    = std::max (eqPeak, std::abs (x));
                s[ch] = x;
            }

            // Gentle automatic harshness tamer around 3.4 kHz (zero alloc, zero zipper)
            {
                const float hC = (harshPeak > harshBandEnv) ? harshAttCoeff : harshRelCoeff;
                harshBandEnv  = hC * harshBandEnv  + (1.0f - hC) * harshPeak;
                harshBroadEnv = hC * harshBroadEnv + (1.0f - hC) * eqPeak;
                const float hDb = linToDb (harshBandEnv);
                const float relDb = hDb - linToDb (harshBroadEnv);

                float targetHarshGain = 1.0f;
                if (hDb > -18.0f && relDb > -11.0f)
                {
                    const float over = std::min (hDb - (-18.0f), relDb - (-11.0f));
                    const float cutDb = std::min (3.5f, over * 0.6f);
                    targetHarshGain = dbToLin (-cutDb);
                }
                const float hgC = (targetHarshGain < harshGain) ? harshAttCoeff : harshRelCoeff;
                harshGain = hgC * harshGain + (1.0f - hgC) * targetHarshGain;

                const float hSub = 1.0f - harshGain;
                if (hSub > 0.001f)
                {
                    for (int ch = 0; ch < nChannels; ++ch)
                        s[ch] -= hSub * harshBand[ch];
                }
            }

            // ---- Stage 5: Dual-Stage Vocal Compressor (FET Peak -> Opto RMS) ----
            if (compNorm > 0.005f)
            {
                float cPeak = 0.0f;
                for (int ch = 0; ch < nChannels; ++ch)
                    cPeak = std::max (cPeak, std::abs (s[ch]));

                // Stage A: Fast FET peak catcher (soft knee 6 dB)
                const float fC = (cPeak > fetEnv) ? fetAttCoeff : fetRelCoeff;
                fetEnv = fC * fetEnv + (1.0f - fC) * cPeak;
                const float fetGrDb = computeSoftKneeGrDb (linToDb (fetEnv), fetThreshDb, fetRatio, 6.0f);

                // Stage B: Smooth Opto RMS leveller (soft knee 8 dB, program-dependent release)
                const float postFetPeak = cPeak * dbToLin (-fetGrDb);
                const float sq = postFetPeak * postFetPeak;
                const float oRel = (optoRmsSq > 0.02f) ? optoRelSlowCoeff : optoRelFastCoeff;
                const float oC = (sq > optoRmsSq) ? optoAttCoeff : oRel;
                optoRmsSq = oC * optoRmsSq + (1.0f - oC) * sq;
                const float optoGrDb = computeSoftKneeGrDb (linToDb (std::sqrt (optoRmsSq + 1.0e-12f)), optoThreshDb, optoRatio, 8.0f);

                const float totalGrDb = fetGrDb + optoGrDb;
                maxCompGrDb = std::max (maxCompGrDb, totalGrDb);

                // Reduce makeup smoothly when gate is closed so silence isn't boosted
                const float targetMakeup = dbToLin (baseMakeupDb * (gateEnabled ? std::clamp (gateGain, 0.25f, 1.0f) : 1.0f));
                compAutoMakeup = 0.995f * compAutoMakeup + 0.005f * targetMakeup;

                const float compGain = dbToLin (-totalGrDb) * compAutoMakeup;
                for (int ch = 0; ch < nChannels; ++ch)
                    s[ch] *= compGain;
            }

            // ---- Stage 6: Zero-Allocation Split-Band Relative De-Esser ----
            if (deEssNorm > 0.005f)
            {
                float sibBand[maxChannels] { 0.0f, 0.0f };
                float sibPeak  = 0.0f;
                float fullPeak = 0.0f;
                for (int ch = 0; ch < nChannels; ++ch)
                {
                    sibBand[ch] = deEssBp[ch].processSample (s[ch]);
                    sibPeak  = std::max (sibPeak, std::abs (sibBand[ch]));
                    fullPeak = std::max (fullPeak, std::abs (s[ch]));
                }

                const float dsC = (sibPeak > deEssSibEnv) ? deEssEnvAttCoeff : deEssEnvRelCoeff;
                deEssSibEnv  = dsC * deEssSibEnv  + (1.0f - dsC) * sibPeak;
                deEssFullEnv = dsC * deEssFullEnv + (1.0f - dsC) * fullPeak;

                const float sibDb  = linToDb (deEssSibEnv);
                const float fullDb = linToDb (deEssFullEnv);
                const float floorDb = -20.0f - deEssNorm * 14.0f; // -20..-34 dBFS
                const float relThreshDb = fullDb - 6.0f + (1.0f - deEssNorm) * 8.0f;
                const float effectiveThresh = std::max (floorDb, relThreshDb);

                float targetSibGain = 1.0f;
                if (sibDb > effectiveThresh)
                {
                    const float over = sibDb - effectiveThresh;
                    const float cutDb = std::min (12.0f, over * (0.65f + 0.5f * deEssNorm));
                    targetSibGain = dbToLin (-cutDb);
                    maxDeEssGrDb = std::max (maxDeEssGrDb, cutDb);
                }

                const float dgC = (targetSibGain < deEssGain) ? deEssGainAttCoeff : deEssGainRelCoeff;
                deEssGain = dgC * deEssGain + (1.0f - dgC) * targetSibGain;

                const float sibSub = 1.0f - deEssGain;
                if (sibSub > 0.001f)
                {
                    for (int ch = 0; ch < nChannels; ++ch)
                        s[ch] -= sibSub * sibBand[ch];
                }
            }
            else
            {
                deEssGain = 1.0f;
            }

            // ---- Stage 7: 2x-Oversampled Analog Preamp Saturation + Post-Sat DC Blocker ----
            if (warmth > 0.001f)
            {
                for (int ch = 0; ch < nChannels; ++ch)
                {
                    float x = s[ch];
                    if (model == 2)
                        x = nevePreShelf[ch].processSample (x);
                    else if (model == 3)
                        x = apiMidShelf[ch].processSample (x);

                    // 2x linear midpoint upsample -> waveshaper -> 2x AA low-pass -> decimate
                    const float mid = 0.5f * (prevSatSample[ch] + x);
                    prevSatSample[ch] = x;

                    const float yMid = satAaLp[ch].processSample (applyPreampShaper (mid, warmth, model));
                    const float yCur = satAaLp[ch].processSample (applyPreampShaper (x, warmth, model));
                    float out = 0.5f * (yMid + yCur);

                    if (model == 2)
                        out = nevePostShelf[ch].processSample (out);
                    else if (model == 3)
                        out = apiMidPost[ch].processSample (out);

                    // Post-saturation DC blocker removes any asymmetric valve/iron DC offset
                    const float dcOut = out - dcPostX[ch] + dcCoeff * dcPostY[ch];
                    dcPostX[ch] = out;
                    dcPostY[ch] = dcOut;
                    s[ch] = dcOut;
                }
            }

            // ---- Stage 8: Pultec/Maag Silky Shine Air Band + Ultrasonic Roll-Off ----
            for (int ch = 0; ch < nChannels; ++ch)
            {
                s[ch] = shineFilter[ch].processSample (s[ch]);
                s[ch] = ultraLp[ch].processSample (s[ch]);
                s[ch] *= outGain;
            }

            // ---- Stage 9: True-Peak Lookahead Safety Limiter (1.5 ms, -0.5 dBTP) ----
            if (p.limiterOn)
            {
                // 4-point inter-sample peak estimate across channels
                float estPeak = 0.0f;
                for (int ch = 0; ch < nChannels; ++ch)
                {
                    const int i0 = delayWriteIdx;
                    const int i1 = (delayWriteIdx + maxLookahead - 1) % maxLookahead;
                    const int i2 = (delayWriteIdx + maxLookahead - 2) % maxLookahead;
                    const float y0 = delayBuf[ch][i2];
                    const float y1 = delayBuf[ch][i1];
                    const float y2 = delayBuf[ch][i0];
                    const float y3 = s[ch];

                    const float absMax = std::max (std::abs (s[ch]), std::abs (y2));
                    // Midpoint cubic Hermite interpolation at t = 0.5
                    const float midInterp = std::abs (-0.0625f * y0 + 0.5625f * y1 + 0.5625f * y2 - 0.0625f * y3);
                    estPeak = std::max (estPeak, std::max (absMax, midInterp));
                }

                // Store incoming sample in circular lookahead buffer
                for (int ch = 0; ch < nChannels; ++ch)
                    delayBuf[ch][delayWriteIdx] = s[ch];
                bypassBuf[0][bypassWriteIdx] = chPtrs[0][i];
                if (nChannels >= 2)
                    bypassBuf[1][bypassWriteIdx] = chPtrs[1][i];

                peakHist[delayWriteIdx] = estPeak;

                // Maximum peak inside the lookahead window
                float winPeak = 0.0f;
                for (int k = 0; k < lookaheadSamples; ++k)
                {
                    const int idx = (delayWriteIdx + maxLookahead - k) % maxLookahead;
                    winPeak = std::max (winPeak, peakHist[idx]);
                }

                const float targetLimGain = (winPeak > limCeiling) ? (limCeiling / (winPeak + 1.0e-6f)) : 1.0f;
                if (targetLimGain < limGainNow)
                    limGainNow = std::max (targetLimGain, limGainNow - std::max (limAttStep, (limGainNow - targetLimGain) * 0.45f));
                else
                    limGainNow = limGainRelCoeff * limGainNow + (1.0f - limGainRelCoeff) * targetLimGain;

                const int readIdx = (delayWriteIdx + maxLookahead - lookaheadSamples) % maxLookahead;
                for (int ch = 0; ch < nChannels; ++ch)
                {
                    float out = delayBuf[ch][readIdx] * limGainNow;
                    if (! std::isfinite (out))
                        out = 0.0f;
                    // Gentle safety cap at -0.1 dBFS
                    out = std::clamp (out, -limHardCap, limHardCap);
                    chPtrs[ch][i] = out;
                    outPeak = std::max (outPeak, std::abs (out));
                }

                if (limGainNow < 0.995f)
                    maxLimGrDb = std::max (maxLimGrDb, -linToDb (limGainNow));

                delayWriteIdx  = (delayWriteIdx + 1) % maxLookahead;
                bypassWriteIdx = (bypassWriteIdx + 1) % maxLookahead;
            }
            else
            {
                // Keep constant latency even when limiter is toggled off
                const int readIdx = (delayWriteIdx + maxLookahead - lookaheadSamples) % maxLookahead;
                for (int ch = 0; ch < nChannels; ++ch)
                {
                    delayBuf[ch][delayWriteIdx] = s[ch];
                    bypassBuf[ch][bypassWriteIdx] = chPtrs[ch][i];
                    peakHist[delayWriteIdx] = 0.0f;
                    float out = delayBuf[ch][readIdx];
                    if (! std::isfinite (out))
                        out = 0.0f;
                    chPtrs[ch][i] = out;
                    outPeak = std::max (outPeak, std::abs (out));
                }
                limGainNow = 1.0f;
                delayWriteIdx  = (delayWriteIdx + 1) % maxLookahead;
                bypassWriteIdx = (bypassWriteIdx + 1) % maxLookahead;
            }
        }

        // Output metering & LEDs
        outputPeakLinear.store (outPeak, std::memory_order_relaxed);
        gateActive.store (isGating, std::memory_order_relaxed);
        plosiveReductionDb.store (maxPlosGrDb, std::memory_order_relaxed);
        compReductionDb.store (maxCompGrDb, std::memory_order_relaxed);
        deEssReductionDb.store (maxDeEssGrDb, std::memory_order_relaxed);
        limiterReductionDb.store (maxLimGrDb, std::memory_order_relaxed);
    }

    float getInputPeakLinear() const noexcept    { return inputPeakLinear.load (std::memory_order_relaxed); }
    float getOutputPeakLinear() const noexcept   { return outputPeakLinear.load (std::memory_order_relaxed); }
    bool  isGateActive() const noexcept          { return gateActive.load (std::memory_order_relaxed); }
    float getPlosiveReductionDb() const noexcept { return plosiveReductionDb.load (std::memory_order_relaxed); }
    float getCompReductionDb() const noexcept    { return compReductionDb.load (std::memory_order_relaxed); }
    float getDeEssReductionDb() const noexcept   { return deEssReductionDb.load (std::memory_order_relaxed); }
    float getLimiterReductionDb() const noexcept { return limiterReductionDb.load (std::memory_order_relaxed); }

private:
    static inline float linToDb (float lin) noexcept
    {
        return 20.0f * std::log10 (std::max (lin, 1.0e-5f));
    }

    static inline float dbToLin (float db) noexcept
    {
        return std::pow (10.0f, db * 0.05f);
    }

    static inline float computeSoftKneeGrDb (float inputDb, float threshDb, float ratio, float kneeDb) noexcept
    {
        if (ratio <= 1.001f)
            return 0.0f;

        const float halfKnee = kneeDb * 0.5f;
        const float slope    = 1.0f - 1.0f / ratio;
        const float diff     = inputDb - threshDb;

        if (diff <= -halfKnee)
            return 0.0f;
        if (diff >= halfKnee)
            return diff * slope;

        const float x = diff + halfKnee;
        return (slope * x * x) / (2.0f * kneeDb);
    }

    static inline float applyPreampShaper (float x, float warmth, int model) noexcept
    {
        switch (model)
        {
            case 0: // Clean Studio: subtle clean gloss
            {
                const float drive = 1.0f + warmth * 1.2f;
                const float norm  = std::tanh (x * drive) / std::tanh (drive);
                return x * (1.0f - warmth * 0.65f) + norm * (warmth * 0.65f);
            }
            case 1: // Tube Valve: warm asymmetric triode saturation (rich 2nd harmonics)
            {
                const float drive = 1.0f + warmth * 2.8f;
                const float bias  = 0.12f * warmth;
                const float sat   = std::tanh (x * drive + bias) - std::tanh (bias);
                const float norm  = sat / std::tanh (drive);
                return x * (1.0f - warmth) + norm * warmth;
            }
            case 2: // Neve Iron: smooth transformer odd/even blend
            {
                const float drive = 1.0f + warmth * 2.4f;
                const float bias  = 0.06f * warmth;
                const float u     = std::clamp (x * drive, -2.5f, 2.5f);
                const float t     = std::tanh (u + bias) - std::tanh (bias);
                const float cubic = u - (u * u * u) * 0.08f;
                const float blend = (0.72f * t + 0.28f * std::tanh (cubic)) / std::tanh (drive);
                return x * (1.0f - warmth) + blend * warmth;
            }
            case 3: // API Punch: tighter symmetric punch drive
            default:
            {
                const float drive = 1.0f + warmth * 3.1f;
                const float u     = x * drive;
                const float soft  = u / std::sqrt (1.0f + u * u * 0.85f);
                const float norm  = soft * (std::sqrt (1.0f + drive * drive * 0.85f) / drive);
                return x * (1.0f - warmth * 0.9f) + norm * (warmth * 0.9f);
            }
        }
    }

    void updateCoefficientsIfNeeded (const PreampParams& p) noexcept
    {
        if (std::abs (p.hpfFreqHz - lastHpfFreq) > 0.1f)
        {
            for (int ch = 0; ch < maxChannels; ++ch)
            {
                hpf1[ch].setHighPass (sampleRate, p.hpfFreqHz, 0.5411961);
                hpf2[ch].setHighPass (sampleRate, p.hpfFreqHz, 1.3065630);
            }
            lastHpfFreq = p.hpfFreqHz;
        }

        if (p.micType != lastMicType)
        {
            const double sibFc = (p.micType == 2) ? 7400.0 : 6600.0;
            for (int ch = 0; ch < maxChannels; ++ch)
            {
                deEssBp[ch].setBandPass (sampleRate, sibFc, 1.05);
                switch (p.micType)
                {
                    case 0: // Condenser USB: tame typical 3.8 kHz capsule peak
                        micFilter1[ch].setPeak (sampleRate, 3800.0, 1.6, -1.2);
                        micFilter2[ch].setBypass();
                        micFilter3[ch].setBypass();
                        break;
                    case 1: // Dynamic USB: articulation & air lift
                        micFilter1[ch].setPeak (sampleRate, 4500.0, 1.0, 1.5);
                        micFilter2[ch].setHighShelf (sampleRate, 10000.0, 0.707, 1.0);
                        micFilter3[ch].setBypass();
                        break;
                    case 2: // Bright / Headset: add low-mid body, calm harsh highs
                        micFilter1[ch].setPeak (sampleRate, 160.0, 0.9, 1.5);
                        micFilter2[ch].setPeak (sampleRate, 3600.0, 1.5, -2.0);
                        micFilter3[ch].setPeak (sampleRate, 7500.0, 1.2, -1.8);
                        break;
                    case 3: // Flat / Neutral
                    default:
                        micFilter1[ch].setBypass();
                        micFilter2[ch].setBypass();
                        micFilter3[ch].setBypass();
                        break;
                }
            }
            lastMicType = p.micType;
        }

        if (std::abs (p.bodyDb - lastBodyDb) > 0.04f)
        {
            for (int ch = 0; ch < maxChannels; ++ch)
                bodyFilter[ch].setPeak (sampleRate, 140.0, 0.85, p.bodyDb);
            lastBodyDb = p.bodyDb;
        }

        if (std::abs (p.boxCutDb - lastBoxCutDb) > 0.04f)
        {
            for (int ch = 0; ch < maxChannels; ++ch)
                boxFilter[ch].setPeak (sampleRate, 320.0, 1.25, -p.boxCutDb);
            lastBoxCutDb = p.boxCutDb;
        }

        if (std::abs (p.presenceDb - lastPresDb) > 0.04f)
        {
            for (int ch = 0; ch < maxChannels; ++ch)
                presenceFilter[ch].setPeak (sampleRate, 3200.0, 0.95, p.presenceDb);
            lastPresDb = p.presenceDb;
        }

        if (std::abs (p.shineDb - lastShineDb) > 0.04f)
        {
            for (int ch = 0; ch < maxChannels; ++ch)
                shineFilter[ch].setHighShelf (sampleRate, 12000.0, 0.65, p.shineDb);
            lastShineDb = p.shineDb;
        }
    }

    void accumulateCalibration (float x) noexcept
    {
        const float mud = calMudBp[0].processSample (x);
        const float mid = calMidBp[0].processSample (x);
        const float sib = calSibBp[0].processSample (x);

        calBlockSq   += static_cast<double> (x) * x;
        calBlockPeak  = std::max (calBlockPeak, std::abs (x));
        calMudSq     += static_cast<double> (mud) * mud;
        calMidSq     += static_cast<double> (mid) * mid;
        calSibSq     += static_cast<double> (sib) * sib;

        ++calBlockCount;
        ++calSamplesDone;

        if (calBlockCount >= calBlockSamples)
        {
            const float blockRms = static_cast<float> (std::sqrt (calBlockSq / static_cast<double> (calBlockCount)));
            const float blockDb  = linToDb (blockRms);
            if (! calHasBlock || blockDb < calMinBlockDb)
            {
                calMinBlockDb = blockDb;
                calHasBlock   = true;
            }
            if (blockDb > calMinBlockDb + 8.0f && blockDb > -48.0f)
            {
                calSpeechRmsSq += calBlockSq / static_cast<double> (calBlockCount);
                ++calSpeechBlocks;
                calSpeechPeak = std::max (calSpeechPeak, calBlockPeak);
            }
            calBlockCount = 0;
            calBlockSq    = 0.0;
            calBlockPeak  = 0.0f;
        }

        const float progress = std::clamp (static_cast<float> (calSamplesDone) / static_cast<float> (std::max (1, calTargetSamples)), 0.0f, 1.0f);
        calibrationProgress.store (progress, std::memory_order_relaxed);

        if (calSamplesDone >= calTargetSamples)
        {
            PreampCalibrationResult res;
            res.valid = true;

            const float floorDb = calHasBlock ? std::clamp (calMinBlockDb, -80.0f, -25.0f) : -65.0f;
            float speechRmsDb = -24.0f;
            float speechPeakDb = -10.0f;

            if (calSpeechBlocks > 0)
            {
                speechRmsDb  = linToDb (static_cast<float> (std::sqrt (calSpeechRmsSq / static_cast<double> (calSpeechBlocks))));
                speechPeakDb = linToDb (calSpeechPeak);
            }
            else if (calHasBlock)
            {
                speechRmsDb  = std::max (floorDb + 12.0f, -36.0f);
                speechPeakDb = speechRmsDb + 10.0f;
            }

            // Target healthy vocal peak around -9 dBFS / RMS around -18 dBFS
            const float gainForPeak = -9.0f - speechPeakDb;
            const float gainForRms  = -18.0f - speechRmsDb;
            res.inputGainDb  = std::clamp (0.5f * (gainForPeak + gainForRms), -6.0f, 30.0f);
            res.noiseFloorDb = floorDb;
            res.speechPeakDb = speechPeakDb;

            const float postFloorDb = floorDb + res.inputGainDb;
            res.gateThreshDb = std::clamp (postFloorDb + 6.0f, -72.0f, -32.0f);
            res.deNoisePct   = std::clamp ((postFloorDb + 68.0f) * 2.2f, 10.0f, 75.0f);

            // Spectral tilt checks for Boxiness (320 Hz vs 1.2 kHz) and Sibilance (6.8 kHz vs 1.2 kHz)
            const float midRms = static_cast<float> (std::sqrt (calMidSq + 1.0e-12));
            const float mudRms = static_cast<float> (std::sqrt (calMudSq + 1.0e-12));
            const float sibRms = static_cast<float> (std::sqrt (calSibSq + 1.0e-12));

            const float mudRatioDb = linToDb (mudRms / midRms);
            res.boxCutDb = std::clamp (2.0f + (mudRatioDb + 2.0f) * 0.45f, 1.0f, 5.5f);

            const float sibRatioDb = linToDb (sibRms / midRms);
            res.deEssPct = std::clamp (30.0f + (sibRatioDb + 10.0f) * 3.5f, 15.0f, 80.0f);

            // Dynamic range drives compressor amount
            const float crestDb = std::max (6.0f, speechPeakDb - speechRmsDb);
            res.compPct   = std::clamp (25.0f + (crestDb - 8.0f) * 3.5f, 20.0f, 70.0f);
            res.hpfFreqHz = (mudRatioDb > 2.0f) ? 95.0f : 80.0f;

            calResult = res;
            calibrating.store (false, std::memory_order_release);
            calibrationReady.store (true, std::memory_order_release);
        }
    }

    double sampleRate = 48000.0;
    float  dcCoeff    = 0.999f;

    int lookaheadSamples = 72;
    int gateHoldSamples  = 3120;
    int calTargetSamples = 120000;
    int calBlockSamples  = 4800;

    // Scalar per-channel Biquad filters (zero heap allocation)
    std::array<Biquad, maxChannels> hpf1, hpf2;
    std::array<Biquad, maxChannels> plosiveLow, plosiveMid;
    std::array<Biquad, maxChannels> deNoiseHp;
    std::array<Biquad, maxChannels> micFilter1, micFilter2, micFilter3;
    std::array<Biquad, maxChannels> bodyFilter, boxFilter, presenceFilter;
    std::array<Biquad, maxChannels> harshBp, deEssBp;
    std::array<Biquad, maxChannels> nevePreShelf, nevePostShelf;
    std::array<Biquad, maxChannels> apiMidShelf, apiMidPost;
    std::array<Biquad, maxChannels> satAaLp;
    std::array<Biquad, maxChannels> shineFilter, ultraLp;
    std::array<Biquad, maxChannels> calMudBp, calMidBp, calSibBp;

    // DC blocker & oversampling states
    std::array<float, maxChannels> dcInX {}, dcInY {};
    std::array<float, maxChannels> dcPostX {}, dcPostY {};
    std::array<float, maxChannels> prevSatSample {};

    // Lookahead & matched bypass circular buffers
    std::array<std::array<float, maxLookahead>, maxChannels> delayBuf {};
    std::array<std::array<float, maxLookahead>, maxChannels> bypassBuf {};
    std::array<float, maxLookahead> peakHist {};
    int delayWriteIdx  = 0;
    int bypassWriteIdx = 0;

    juce::SmoothedValue<float> smoothedInputGain;
    juce::SmoothedValue<float> smoothedOutputGain;
    juce::SmoothedValue<float> smoothedWarmth;

    // Envelope states
    float leftActivity = 0.0f, rightActivity = 0.0f;
    float plosiveLowEnv = 0.0f, plosiveMidEnv = 0.0f, plosiveGain = 1.0f;
    float dnBroadEnv = 0.0f, dnHfEnv = 0.0f;
    float dnBroadFloorDb = -65.0f, dnHfFloorDb = -70.0f;
    float dnHfGain = 1.0f, dnBroadGain = 1.0f;
    float gateEnv = 0.0f, gateGain = 1.0f;
    bool  gateOpen = false;
    int   gateHoldLeft = 0;
    float harshBandEnv = 0.0f, harshBroadEnv = 0.0f, harshGain = 1.0f;
    float fetEnv = 0.0f, optoRmsSq = 0.0f, compAutoMakeup = 1.0f;
    float deEssSibEnv = 0.0f, deEssFullEnv = 0.0f, deEssGain = 1.0f;
    float limGainNow = 1.0f;

    // Time-constant coefficients
    float monoActCoeff = 0.0f;
    float plosiveAttackCoeff = 0.0f, plosiveReleaseCoeff = 0.0f;
    float plosiveEnvAttCoeff = 0.0f, plosiveEnvRelCoeff = 0.0f;
    float dnFastCoeff = 0.0f, dnSlowUpCoeff = 0.0f, dnGainAttCoeff = 0.0f, dnGainRelCoeff = 0.0f;
    float gateEnvAttCoeff = 0.0f, gateEnvRelCoeff = 0.0f, gateGainAttCoeff = 0.0f, gateGainRelCoeff = 0.0f;
    float harshAttCoeff = 0.0f, harshRelCoeff = 0.0f;
    float fetAttCoeff = 0.0f, fetRelCoeff = 0.0f;
    float optoAttCoeff = 0.0f, optoRelFastCoeff = 0.0f, optoRelSlowCoeff = 0.0f;
    float deEssEnvAttCoeff = 0.0f, deEssEnvRelCoeff = 0.0f, deEssGainAttCoeff = 0.0f, deEssGainRelCoeff = 0.0f;
    float limGainRelCoeff = 0.0f, limGainAttCoeff = 0.0f;

    // Last applied coefficients
    float lastHpfFreq  = -1.0f;
    int   lastMicType  = -1;
    float lastBodyDb   = -999.0f;
    float lastBoxCutDb = -999.0f;
    float lastPresDb   = -999.0f;
    float lastShineDb  = -999.0f;

    // Calibration accumulators (audio thread writes while calibrating == true)
    int    calSamplesDone  = 0;
    int    calBlockCount   = 0;
    double calBlockSq      = 0.0;
    float  calBlockPeak    = 0.0f;
    float  calMinBlockDb   = 0.0f;
    double calSpeechRmsSq  = 0.0;
    int    calSpeechBlocks = 0;
    float  calSpeechPeak   = 0.0f;
    double calMudSq        = 0.0;
    double calMidSq        = 0.0;
    double calSibSq        = 0.0;
    bool   calHasBlock     = false;
    PreampCalibrationResult calResult;

    // Atomics for UI & host
    std::atomic<bool>  calibrating { false };
    std::atomic<bool>  calibrationReady { false };
    std::atomic<float> calibrationProgress { 0.0f };

    std::atomic<float> inputPeakLinear { 0.0f };
    std::atomic<float> outputPeakLinear { 0.0f };
    std::atomic<bool>  gateActive { false };
    std::atomic<float> plosiveReductionDb { 0.0f };
    std::atomic<float> compReductionDb { 0.0f };
    std::atomic<float> deEssReductionDb { 0.0f };
    std::atomic<float> limiterReductionDb { 0.0f };
};
