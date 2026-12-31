// Studio preamp with 4x oversampled nonlinear shaping (Clean, Tube, Console, Tape).

#include "BuiltInBase.h"
#include "BuiltInPlugins.h"
#include "PluginFace.h"

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <cmath>

namespace
{
class Preamp final : public BuiltInBase
{
public:
    enum Mode { clean = 0, tube, console, tape };

    Preamp() : BuiltInBase ("Preamp")
    {
        const auto dB = [] (float v) { return (v > 0.0f ? "+" : "") + juce::String (v, 1).replaceCharacter ('.', ',') + " dB"; };
        const auto pct = [] (float v) { return juce::String (v, 0) + " %"; };
        const auto hz = [] (float v) { return v < 21.0f ? juce::String ("aus") : juce::String (v, 0) + " Hz"; };

        mode = new juce::AudioParameterChoice (juce::ParameterID ("mode", 1), "Modus",
                                               juce::StringArray { "Clean", "Tube", "Console", "Tape" }, tube);
        addParameter (mode);

        input  = add ("input",  "Eingang",  -12.0f, 24.0f, 0.0f,  0.0f,   dB);
        drive  = add ("drive",  "Drive",      0.0f, 100.0f, 35.0f, 25.0f, pct);
        lowCut = add ("lowCut", "Hochpass",  20.0f, 250.0f, 80.0f, 20.0f, hz);
        tone   = add ("tone",   "Klang",     -6.0f, 6.0f, 0.0f,  0.0f,   dB);
        output = add ("output", "Ausgang",  -24.0f, 12.0f, 0.0f,  0.0f,   dB);
        mix    = add ("mix",    "Mix",        0.0f, 100.0f, 50.0f, 100.0f, pct);
    }

    void prepareToPlay (double rate, int maxBlock) override
    {
        sampleRate = juce::jmax (8000.0, rate);
        oversampling = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
        oversampling->initProcessing ((size_t) juce::jmax (64, maxBlock));
        oversampling->reset();
        setLatencySamples (juce::roundToInt (oversampling->getLatencyInSamples()));

        dry.setSize (2, juce::jmax (64, maxBlock));
        hpState = {};
        lpState = {};
        dcIn = {};
        dcOut = {};
        tapeEnv = {};

        inGainSmoothed = juce::Decibels::decibelsToGain (input->get());
        outGainSmoothed = juce::Decibels::decibelsToGain (output->get());
        driveSmoothed = drive->get() * 0.01f;
        mixSmoothed = mix->get() * 0.01f;
    }

    void releaseResources() override
    {
        oversampling.reset();
    }

    using AudioProcessor::processBlock;

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        const int numFrames = audio.getNumSamples();

        if (numFrames <= 0 || oversampling == nullptr)
            return;

        if (dry.getNumSamples() < numFrames)
            dry.setSize (2, numFrames, false, false, true);

        for (int c = 0; c < 2; ++c)
            dry.copyFrom (c, 0, audio, c, 0, numFrames);

        const float smooth = 1.0f - std::exp (-1.0f / (0.015f * (float) sampleRate));
        const float targetIn = juce::Decibels::decibelsToGain (input->get());
        const float targetOut = juce::Decibels::decibelsToGain (output->get());
        const float targetDrive = drive->get() * 0.01f;
        const float targetMix = mix->get() * 0.01f;

        // 12 dB/oct TPT high-pass (when >= 21 Hz)
        const float hpFreq = lowCut->get();
        const bool hpActive = hpFreq >= 21.0f;
        const float gHp = std::tan (juce::MathConstants<float>::pi * juce::jmin (hpFreq, (float) sampleRate * 0.45f) / (float) sampleRate);
        const float kHp = 1.41421356f;
        const float a1Hp = 1.0f / (1.0f + gHp * (gHp + kHp));
        const float a2Hp = gHp * a1Hp;
        const float a3Hp = gHp * a2Hp;

        for (int i = 0; i < numFrames; ++i)
        {
            inGainSmoothed += smooth * (targetIn - inGainSmoothed);

            for (int c = 0; c < 2; ++c)
            {
                float s = audio.getSample (c, i) * inGainSmoothed;

                if (hpActive)
                {
                    auto& m = hpState[(size_t) c];
                    const float v3 = s - m[1];
                    const float v1 = a1Hp * m[0] + a2Hp * v3;
                    const float v2 = m[1] + a2Hp * m[0] + a3Hp * v3;
                    m[0] = 2.0f * v1 - m[0];
                    m[1] = 2.0f * v2 - m[1];
                    s = s - kHp * v1 - v2;
                }

                audio.setSample (c, i, s);
            }
        }

        // 4x oversampled nonlinear preamp stage
        juce::dsp::AudioBlock<float> block (audio.getArrayOfWritePointers(), 2, (size_t) numFrames);
        auto upBlock = oversampling->processSamplesUp (block);
        const int upFrames = (int) upBlock.getNumSamples();
        const int activeMode = mode->getIndex();
        const float osSmooth = 1.0f - std::exp (-1.0f / (0.015f * (float) (sampleRate * 4.0)));

        // Tape HF damping coefficient at 4x rate
        const float tapeCutoff = juce::jmap (targetDrive, 0.0f, 1.0f, 18000.0f, 7500.0f);
        const float tapeCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * tapeCutoff / (float) (sampleRate * 4.0));

        for (int i = 0; i < upFrames; ++i)
        {
            driveSmoothed += osSmooth * (targetDrive - driveSmoothed);
            const float d = driveSmoothed;

            for (size_t c = 0; c < 2; ++c)
            {
                float x = upBlock.getSample ((int) c, i);

                switch (activeMode)
                {
                    case clean:
                    {
                        const float g = 1.0f + d * 1.4f;
                        const float y = x * g + 0.04f * d * x * x;
                        x = y / (1.0f + 0.25f * std::abs (y));
                        x /= g;
                        break;
                    }
                    case tube:
                    {
                        // Asymmetric triode transfer + bias -> rich 2nd + 3rd harmonics
                        const float g = 1.0f + d * 5.0f;
                        const float bias = 0.14f * d;
                        const float y = std::tanh (x * g + bias) - std::tanh (bias);
                        x = y / (g * 0.72f + 0.28f);
                        break;
                    }
                    case console:
                    {
                        // Punchy solid-state console stage with crisp odd/even saturation
                        const float g = 1.0f + d * 4.0f;
                        const float s = x * g;
                        const float soft = s / std::sqrt (1.0f + s * s);
                        x = (0.7f * soft + 0.3f * std::tanh (s * 1.25f)) / (g * 0.75f + 0.25f);
                        break;
                    }
                    case tape:
                    default:
                    {
                        // Soft-knee tape compression + gentle HF roll-off
                        const float g = 1.0f + d * 3.5f;
                        auto& env = tapeEnv[c];
                        env += 0.002f * (std::abs (x) - env);
                        const float dyn = 1.0f / (1.0f + env * d * 1.6f);
                        const float sat = std::tanh (x * g * dyn) / (g * 0.78f + 0.22f);
                        auto& lp = lpState[c];
                        lp += tapeCoeff * (sat - lp);
                        x = lp;
                        break;
                    }
                }

                upBlock.setSample ((int) c, i, x);
            }
        }

        oversampling->processSamplesDown (block);

        // DC blocker (10 Hz) + Tone tilt + Output gain + Dry/Wet Mix
        const float dcR = 1.0f - (juce::MathConstants<float>::twoPi * 10.0f / (float) sampleRate);
        const float toneDb = tone->get();
        const float toneGain = juce::Decibels::decibelsToGain (toneDb);
        const float toneCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 1000.0f / (float) sampleRate);

        for (int i = 0; i < numFrames; ++i)
        {
            outGainSmoothed += smooth * (targetOut - outGainSmoothed);
            mixSmoothed += smooth * (targetMix - mixSmoothed);

            for (size_t c = 0; c < 2; ++c)
            {
                float x = audio.getSample ((int) c, i);

                // DC block
                const float y = x - dcIn[c] + dcR * dcOut[c];
                dcIn[c] = x;
                dcOut[c] = y;
                x = y;

                // Subtle 1 kHz tilt
                if (std::abs (toneDb) > 0.05f)
                {
                    auto& low = toneState[c];
                    low += toneCoeff * (x - low);
                    const float high = x - low;
                    x = low / std::sqrt (toneGain) + high * std::sqrt (toneGain);
                }

                x *= outGainSmoothed;
                const float d = dry.getSample ((int) c, i);
                audio.setSample ((int) c, i, d + mixSmoothed * (x - d));
            }
        }
    }

    juce::AudioProcessorEditor* createEditor() override { return makePluginFace (*this, "preamp"); }

private:
    juce::AudioParameterChoice* mode = nullptr;
    juce::AudioParameterFloat *input = nullptr, *drive = nullptr, *lowCut = nullptr,
                              *tone = nullptr, *output = nullptr, *mix = nullptr;

    double sampleRate = 44100.0;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    juce::AudioBuffer<float> dry;
    std::array<std::array<float, 2>, 2> hpState {};
    std::array<float, 2> lpState {}, dcIn {}, dcOut {}, tapeEnv {}, toneState {};
    float inGainSmoothed = 1.0f, outGainSmoothed = 1.0f, driveSmoothed = 0.25f, mixSmoothed = 1.0f;
};
}

std::unique_ptr<juce::AudioProcessor> createPreamp() { return std::make_unique<Preamp>(); }

