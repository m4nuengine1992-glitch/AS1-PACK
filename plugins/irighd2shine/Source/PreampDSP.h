#pragma once

#include <juce_dsp/juce_dsp.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <cmath>
#include <vector>

struct PreampParams
{
    // Phase 1: Input
    float inputGainDb  = 8.0f;    // -12 to +24 dB
    bool  phaseInvert  = false;
    bool  monoSum      = true;

    // Phase 2: Rumble / Proximity HPF
    float hpfFreqHz    = 85.0f;   // 20 (Off) to 250 Hz

    // Phase 3: Noise Gate
    float gateThreshDb = -60.0f;  // -80 (Off) to -20 dB

    // Phase 4: iRig HD2 Box-Cut & Body
    float bodyDb       = 2.0f;    // 0 to +6 dB @ 140 Hz
    float boxCutDb     = 2.5f;    // 0 to 6 dB cut @ 320 Hz

    // Phase 5: Vocal Compressor
    float compPct      = 40.0f;   // 0 to 100 %

    // Phase 6: Dynamic De-Esser
    float deEssPct     = 35.0f;   // 0 to 100 %

    // Phase 7: Analog Warmth
    float warmthPct    = 25.0f;   // 0 to 100 %

    // Phase 8: Silky Air / Shine
    float shineDb      = 3.0f;    // -3 to +9 dB @ 10.5 kHz

    // Phase 9: Output & Limiter
    float outputGainDb = 0.0f;    // -24 to +12 dB
    bool  limiterOn    = true;
    bool  bypass       = false;
};

class PreampDSP
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate  = spec.sampleRate;
        numChannels = static_cast<int> (spec.numChannels);

        hpfFilter.prepare (spec);
        hpfFilter.setType (juce::dsp::StateVariableTPTFilterType::highpass);
        hpfFilter.reset();

        bodyFilters.resize (static_cast<size_t> (numChannels));
        boxFilters.resize (static_cast<size_t> (numChannels));
        shineFilters.resize (static_cast<size_t> (numChannels));
        deEssSidechain.resize (static_cast<size_t> (numChannels));
        deEssCutFilters.resize (static_cast<size_t> (numChannels));

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto idx = static_cast<size_t> (ch);
            bodyFilters[idx].prepare (spec);
            boxFilters[idx].prepare (spec);
            shineFilters[idx].prepare (spec);
            deEssSidechain[idx].prepare (spec);
            deEssCutFilters[idx].prepare (spec);

            bodyFilters[idx].reset();
            boxFilters[idx].reset();
            shineFilters[idx].reset();
            deEssSidechain[idx].reset();
            deEssCutFilters[idx].reset();
        }

        // Fixed sidechain bandpass at 6.5 kHz for sibilance detection
        auto scCoeffs = juce::dsp::IIR::Coefficients<float>::makeBandPass (sampleRate, 6500.0f, 1.4f);
        for (auto& f : deEssSidechain)
            *f.coefficients = *scCoeffs;

        smoothedInputGain.reset (sampleRate, 0.02);
        smoothedOutputGain.reset (sampleRate, 0.02);
        smoothedWarmth.reset (sampleRate, 0.02);

        gateEnv    = 0.0f;
        gateGain   = 1.0f;
        compEnv    = 0.0f;
        deEssEnv   = 0.0f;
        limiterEnv = 0.0f;

        gateAttackCoeff   = std::exp (-1.0f / static_cast<float> (sampleRate * 0.002));  // 2 ms
        gateReleaseCoeff  = std::exp (-1.0f / static_cast<float> (sampleRate * 0.140));  // 140 ms
        compAttackCoeff   = std::exp (-1.0f / static_cast<float> (sampleRate * 0.008));  // 8 ms
        compReleaseCoeff  = std::exp (-1.0f / static_cast<float> (sampleRate * 0.095));  // 95 ms
        deEssAttackCoeff  = std::exp (-1.0f / static_cast<float> (sampleRate * 0.001));  // 1 ms
        deEssReleaseCoeff = std::exp (-1.0f / static_cast<float> (sampleRate * 0.045));  // 45 ms
        limAttackCoeff    = std::exp (-1.0f / static_cast<float> (sampleRate * 0.0005)); // 0.5 ms
        limReleaseCoeff   = std::exp (-1.0f / static_cast<float> (sampleRate * 0.060));  // 60 ms

        lastHpfFreq   = -1.0f;
        lastBodyDb    = -999.0f;
        lastBoxCutDb  = -999.0f;
        lastShineDb   = -999.0f;
        lastDeEssCut  = 0.0f;
    }

    void reset()
    {
        hpfFilter.reset();
        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto idx = static_cast<size_t> (ch);
            bodyFilters[idx].reset();
            boxFilters[idx].reset();
            shineFilters[idx].reset();
            deEssSidechain[idx].reset();
            deEssCutFilters[idx].reset();
        }
        gateEnv = 0.0f;
        gateGain = 1.0f;
        compEnv = 0.0f;
        deEssEnv = 0.0f;
        limiterEnv = 0.0f;
    }

    void process (juce::AudioBuffer<float>& buffer, const PreampParams& p)
    {
        const int nChannels = buffer.getNumChannels();
        const int nSamples  = buffer.getNumSamples();
        if (nChannels == 0 || nSamples == 0)
            return;

        // Input metering
        float inPeak = 0.0f;
        for (int ch = 0; ch < nChannels; ++ch)
            inPeak = std::max (inPeak, buffer.getMagnitude (ch, 0, nSamples));
        inputPeakLinear.store (inPeak, std::memory_order_relaxed);

        if (p.bypass)
        {
            outputPeakLinear.store (inPeak, std::memory_order_relaxed);
            gateActive.store (false, std::memory_order_relaxed);
            compReductionDb.store (0.0f, std::memory_order_relaxed);
            deEssReductionDb.store (0.0f, std::memory_order_relaxed);
            limiterReductionDb.store (0.0f, std::memory_order_relaxed);
            return;
        }

        // Phase 1: Mono Sum & Phase Invert
        if (p.monoSum && nChannels >= 2)
        {
            auto* left  = buffer.getWritePointer (0);
            auto* right = buffer.getWritePointer (1);
            for (int i = 0; i < nSamples; ++i)
            {
                const float mono = 0.5f * (left[i] + right[i]);
                left[i]  = mono;
                right[i] = mono;
            }
        }

        if (p.phaseInvert)
            buffer.applyGain (-1.0f);

        // Phase 2: Rumble & Proximity High-Pass Filter
        if (p.hpfFreqHz > 20.5f)
        {
            if (std::abs (p.hpfFreqHz - lastHpfFreq) > 0.1f)
            {
                hpfFilter.setCutoffFrequency (p.hpfFreqHz);
                lastHpfFreq = p.hpfFreqHz;
            }
            juce::dsp::AudioBlock<float> block (buffer);
            juce::dsp::ProcessContextReplacing<float> ctx (block);
            hpfFilter.process (ctx);
        }

        // Phase 4 & 8: Update static EQ coefficients if changed
        if (std::abs (p.bodyDb - lastBodyDb) > 0.05f)
        {
            auto c = juce::dsp::IIR::Coefficients<float>::makePeakFilter (
                sampleRate, 140.0f, 0.85f, juce::Decibels::decibelsToGain (p.bodyDb));
            for (auto& f : bodyFilters)
                *f.coefficients = *c;
            lastBodyDb = p.bodyDb;
        }

        if (std::abs (p.boxCutDb - lastBoxCutDb) > 0.05f)
        {
            auto c = juce::dsp::IIR::Coefficients<float>::makePeakFilter (
                sampleRate, 320.0f, 1.25f, juce::Decibels::decibelsToGain (-p.boxCutDb));
            for (auto& f : boxFilters)
                *f.coefficients = *c;
            lastBoxCutDb = p.boxCutDb;
        }

        if (std::abs (p.shineDb - lastShineDb) > 0.05f)
        {
            auto c = juce::dsp::IIR::Coefficients<float>::makeHighShelf (
                sampleRate, 10500.0f, 0.707f, juce::Decibels::decibelsToGain (p.shineDb));
            for (auto& f : shineFilters)
                *f.coefficients = *c;
            lastShineDb = p.shineDb;
        }

        // Smooth gains
        smoothedInputGain.setTargetValue (juce::Decibels::decibelsToGain (p.inputGainDb));
        smoothedOutputGain.setTargetValue (juce::Decibels::decibelsToGain (p.outputGainDb));
        smoothedWarmth.setTargetValue (juce::jlimit (0.0f, 1.0f, p.warmthPct * 0.01f));

        const bool  gateEnabled   = (p.gateThreshDb > -79.5f);
        const float gateThreshLin = juce::Decibels::decibelsToGain (p.gateThreshDb);

        const float compNorm      = juce::jlimit (0.0f, 1.0f, p.compPct * 0.01f);
        const float compThreshDb  = -8.0f - compNorm * 22.0f; // -8 to -30 dB
        const float compRatio     = 1.0f + compNorm * 4.0f;   // 1:1 to 5:1
        const float compMakeupLin = juce::Decibels::decibelsToGain (compNorm * 4.5f);

        const float deEssNorm     = juce::jlimit (0.0f, 1.0f, p.deEssPct * 0.01f);
        const float deEssThreshDb = -16.0f - deEssNorm * 18.0f; // -16 to -34 dB

        const float limCeilingLin = juce::Decibels::decibelsToGain (-0.5f);

        bool  isGating     = false;
        float maxCompGrDb  = 0.0f;
        float maxDeEssGrDb = 0.0f;
        float maxLimGrDb   = 0.0f;

        for (int i = 0; i < nSamples; ++i)
        {
            const float inGain  = smoothedInputGain.getNextValue();
            const float outGain = smoothedOutputGain.getNextValue();
            const float warmth  = smoothedWarmth.getNextValue();

            // Apply Input Gain & detect peak for Gate
            float chPeak = 0.0f;
            for (int ch = 0; ch < nChannels; ++ch)
            {
                float s = buffer.getSample (ch, i) * inGain;
                buffer.setSample (ch, i, s);
                chPeak = std::max (chPeak, std::abs (s));
            }

            // Phase 3: Smart Noise Gate / Expander
            if (gateEnabled)
            {
                const float coeff = (chPeak > gateEnv) ? gateAttackCoeff : gateReleaseCoeff;
                gateEnv = coeff * gateEnv + (1.0f - coeff) * chPeak;

                const float targetGate = (gateEnv >= gateThreshLin) ? 1.0f
                                       : juce::jlimit (0.04f, 1.0f, (gateEnv / (gateThreshLin + 1e-6f)));
                const float gCoeff = (targetGate > gateGain) ? gateAttackCoeff : gateReleaseCoeff;
                gateGain = gCoeff * gateGain + (1.0f - gCoeff) * targetGate;
                if (gateGain < 0.85f)
                    isGating = true;
            }
            else
            {
                gateGain = 1.0f;
            }

            // Phase 4: Apply Gate + Body/Box EQ
            float eqPeak = 0.0f;
            float scPeak = 0.0f;
            for (int ch = 0; ch < nChannels; ++ch)
            {
                auto idx = static_cast<size_t> (ch);
                float s = buffer.getSample (ch, i) * gateGain;

                if (std::abs (p.bodyDb) > 0.05f && idx < bodyFilters.size())
                    s = bodyFilters[idx].processSample (s);
                if (p.boxCutDb > 0.05f && idx < boxFilters.size())
                    s = boxFilters[idx].processSample (s);

                buffer.setSample (ch, i, s);
                eqPeak = std::max (eqPeak, std::abs (s));

                if (deEssNorm > 0.01f && idx < deEssSidechain.size())
                    scPeak = std::max (scPeak, std::abs (deEssSidechain[idx].processSample (s)));
            }

            // Phase 5: Optical / FET Vocal Compressor
            float compGain = 1.0f;
            if (compNorm > 0.01f)
            {
                const float cCoeff = (eqPeak > compEnv) ? compAttackCoeff : compReleaseCoeff;
                compEnv = cCoeff * compEnv + (1.0f - cCoeff) * eqPeak;
                const float envDb = juce::Decibels::gainToDecibels (compEnv, -80.0f);

                if (envDb > compThreshDb)
                {
                    const float overDb = envDb - compThreshDb;
                    const float grDb   = overDb * (1.0f - 1.0f / compRatio);
                    compGain = juce::Decibels::decibelsToGain (-grDb);
                    maxCompGrDb = std::max (maxCompGrDb, grDb);
                }
                compGain *= compMakeupLin;
            }

            // Phase 6: Dynamic De-Esser envelope
            float targetDeEssCutDb = 0.0f;
            if (deEssNorm > 0.01f)
            {
                const float dCoeff = (scPeak > deEssEnv) ? deEssAttackCoeff : deEssReleaseCoeff;
                deEssEnv = dCoeff * deEssEnv + (1.0f - dCoeff) * scPeak;
                const float scDb = juce::Decibels::gainToDecibels (deEssEnv, -80.0f);
                if (scDb > deEssThreshDb)
                {
                    targetDeEssCutDb = juce::jlimit (0.0f, 9.0f, (scDb - deEssThreshDb) * 0.75f);
                    maxDeEssGrDb = std::max (maxDeEssGrDb, targetDeEssCutDb);
                }
            }

            // Update De-Esser filter every 16 samples to keep CPU ultra-low
            if ((i & 15) == 0 && std::abs (targetDeEssCutDb - lastDeEssCut) > 0.15f)
            {
                auto c = juce::dsp::IIR::Coefficients<float>::makePeakFilter (
                    sampleRate, 6500.0f, 1.3f, juce::Decibels::decibelsToGain (-targetDeEssCutDb));
                for (auto& f : deEssCutFilters)
                    *f.coefficients = *c;
                lastDeEssCut = targetDeEssCutDb;
            }

            // Phase 7, 8, 9: Compressor + De-Esser + Warmth + Shine + Output
            float postPeak = 0.0f;
            for (int ch = 0; ch < nChannels; ++ch)
            {
                auto idx = static_cast<size_t> (ch);
                float s = buffer.getSample (ch, i) * compGain;

                if (deEssNorm > 0.01f && lastDeEssCut > 0.1f && idx < deEssCutFilters.size())
                    s = deEssCutFilters[idx].processSample (s);

                // Phase 7: Analog Warmth (asymmetric even/odd saturation)
                if (warmth > 0.001f)
                {
                    const float drive = 1.0f + warmth * 3.0f;
                    const float bias  = 0.07f * warmth;
                    const float sat   = std::tanh (s * drive + bias) - std::tanh (bias);
                    const float norm  = sat / std::tanh (drive);
                    s = s * (1.0f - warmth) + norm * warmth;
                }

                // Phase 8: Silky Air / Shine
                if (std::abs (p.shineDb) > 0.05f && idx < shineFilters.size())
                    s = shineFilters[idx].processSample (s);

                s *= outGain;
                buffer.setSample (ch, i, s);
                postPeak = std::max (postPeak, std::abs (s));
            }

            // Phase 9: Safety Limiter
            if (p.limiterOn)
            {
                const float lCoeff = (postPeak > limiterEnv) ? limAttackCoeff : limReleaseCoeff;
                limiterEnv = lCoeff * limiterEnv + (1.0f - lCoeff) * postPeak;

                if (limiterEnv > limCeilingLin)
                {
                    const float limGain = limCeilingLin / (limiterEnv + 1e-6f);
                    for (int ch = 0; ch < nChannels; ++ch)
                    {
                        float s = buffer.getSample (ch, i) * limGain;
                        s = juce::jlimit (-0.988f, 0.988f, s);
                        buffer.setSample (ch, i, s);
                    }
                    const float grDb = -juce::Decibels::gainToDecibels (limGain);
                    maxLimGrDb = std::max (maxLimGrDb, grDb);
                }
            }
        }

        // Output metering
        float outPeak = 0.0f;
        for (int ch = 0; ch < nChannels; ++ch)
            outPeak = std::max (outPeak, buffer.getMagnitude (ch, 0, nSamples));

        outputPeakLinear.store (outPeak, std::memory_order_relaxed);
        gateActive.store (isGating, std::memory_order_relaxed);
        compReductionDb.store (maxCompGrDb, std::memory_order_relaxed);
        deEssReductionDb.store (maxDeEssGrDb, std::memory_order_relaxed);
        limiterReductionDb.store (maxLimGrDb, std::memory_order_relaxed);
    }

    float getInputPeakLinear() const noexcept     { return inputPeakLinear.load (std::memory_order_relaxed); }
    float getOutputPeakLinear() const noexcept    { return outputPeakLinear.load (std::memory_order_relaxed); }
    bool  isGateActive() const noexcept           { return gateActive.load (std::memory_order_relaxed); }
    float getCompReductionDb() const noexcept     { return compReductionDb.load (std::memory_order_relaxed); }
    float getDeEssReductionDb() const noexcept    { return deEssReductionDb.load (std::memory_order_relaxed); }
    float getLimiterReductionDb() const noexcept  { return limiterReductionDb.load (std::memory_order_relaxed); }

private:
    double sampleRate = 48000.0;
    int numChannels = 2;

    juce::dsp::StateVariableTPTFilter<float> hpfFilter;
    std::vector<juce::dsp::IIR::Filter<float>> bodyFilters;
    std::vector<juce::dsp::IIR::Filter<float>> boxFilters;
    std::vector<juce::dsp::IIR::Filter<float>> shineFilters;
    std::vector<juce::dsp::IIR::Filter<float>> deEssSidechain;
    std::vector<juce::dsp::IIR::Filter<float>> deEssCutFilters;

    juce::SmoothedValue<float> smoothedInputGain;
    juce::SmoothedValue<float> smoothedOutputGain;
    juce::SmoothedValue<float> smoothedWarmth;

    float gateEnv = 0.0f, gateGain = 1.0f;
    float compEnv = 0.0f;
    float deEssEnv = 0.0f;
    float limiterEnv = 0.0f;

    float gateAttackCoeff = 0.0f, gateReleaseCoeff = 0.0f;
    float compAttackCoeff = 0.0f, compReleaseCoeff = 0.0f;
    float deEssAttackCoeff = 0.0f, deEssReleaseCoeff = 0.0f;
    float limAttackCoeff = 0.0f, limReleaseCoeff = 0.0f;

    float lastHpfFreq = -1.0f;
    float lastBodyDb = -999.0f;
    float lastBoxCutDb = -999.0f;
    float lastShineDb = -999.0f;
    float lastDeEssCut = 0.0f;

    std::atomic<float> inputPeakLinear { 0.0f };
    std::atomic<float> outputPeakLinear { 0.0f };
    std::atomic<bool>  gateActive { false };
    std::atomic<float> compReductionDb { 0.0f };
    std::atomic<float> deEssReductionDb { 0.0f };
    std::atomic<float> limiterReductionDb { 0.0f };
};
