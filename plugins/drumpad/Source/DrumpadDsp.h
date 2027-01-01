#pragma once

#include "DrumpadParams.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace finsta_drumpad
{
struct FactorySoundInfo
{
    const char* name;
    const char* category;
    int defaultChoke;
    bool defaultChromatic;
};

inline const std::array<FactorySoundInfo, kNumFactorySounds>& getFactorySoundList()
{
    static const std::array<FactorySoundInfo, kNumFactorySounds> list {{
        // 30 Studio One-Shot WAVs (indices 0..29 match OneShotData)
        { "Kick 01 Punch",       "Kicks",    0, false },
        { "Kick 02 Heavy",       "Kicks",    0, false },
        { "Kick 03 Tight",       "Kicks",    0, false },
        { "Kick 04 Deep",        "Kicks",    0, false },
        { "Kick 05 Crunch",      "Kicks",    0, false },
        { "Snare 01 Crack",      "Snares",   0, false },
        { "Snare 02 Fat",        "Snares",   0, false },
        { "Snare 03 Rim",        "Snares",   0, false },
        { "Snare 04 Crunch",     "Snares",   0, false },
        { "Clap 01 Tight",       "Claps",    0, false },
        { "Clap 02 Long",        "Claps",    0, false },
        { "Closed Hat 01 Sharp", "Hi-Hats",  1, false },
        { "Closed Hat 02 Tick",  "Hi-Hats",  1, false },
        { "Closed Hat 03 Metal", "Hi-Hats",  1, false },
        { "Closed Hat 04 Crisp", "Hi-Hats",  1, false },
        { "Closed Hat 05 Crunch","Hi-Hats",  1, false },
        { "Open Hat 01 Sharp",   "Hi-Hats",  1, false },
        { "Open Hat 02 Metal",   "Hi-Hats",  1, false },
        { "808 01 Punch C",      "808 Bass", 2, true  },
        { "808 02 Distorted C",  "808 Bass", 2, true  },
        { "808 03 Short C",      "808 Bass", 2, true  },
        { "808 04 Crunch C",     "808 Bass", 2, true  },
        { "Dusty Stab Cm",       "Synths",   3, false },
        { "Dusty Stab Dim C",    "Synths",   3, false },
        { "Dusty Keys C",        "Synths",   3, false },
        { "Dusty Lead C",        "Synths",   3, false },
        { "Dusty Reese C",       "Synths",   2, false },
        { "Dusty Pad Cm",        "Synths",   3, false },
        { "Dusty Brass C",       "Synths",   3, false },
        { "Dusty Pluck C",       "Synths",   3, false },

        // 12 Synthesized Analog Drum Hits (indices 30..41)
        { "808 Sub Kick",        "Analog",   2, false },
        { "909 Punch Kick",      "Analog",   0, false },
        { "Soft Acoustic Kick",  "Analog",   0, false },
        { "808 Crisp Snare",     "Analog",   0, false },
        { "909 Snap Snare",      "Analog",   0, false },
        { "Analog Wood Rim",     "Analog",   0, false },
        { "808 Classic Clap",    "Analog",   0, false },
        { "Analog Closed Hat",   "Analog",   1, false },
        { "Analog Open Hat",     "Analog",   1, false },
        { "Analog Low Tom",      "Analog",   0, false },
        { "Analog Mid Tom",      "Analog",   0, false },
        { "808 Cowbell",         "Analog",   0, false }
    }};
    return list;
}

// Decodes embedded OneShotData WAVs and generates synthesized analog drum hits.
class FactorySampleBank
{
public:
    static std::shared_ptr<const SampleBuffer> getSound (int index)
    {
        if (index < 0 || index >= kNumFactorySounds)
            return nullptr;

        static FactorySampleBank bank;
        const juce::ScopedLock sl (bank.lock);
        auto& slot = bank.cache[static_cast<size_t> (index)];
        if (slot != nullptr)
            return slot;

        if (index < kNumFactoryWav)
            slot = loadEmbeddedWav (index);
        else
            slot = synthesizeAnalog (index - kNumFactoryWav);

        return slot;
    }

    static std::shared_ptr<const SampleBuffer> loadUserAudioFile (const juce::File& file)
    {
        if (! file.existsAsFile())
            return nullptr;
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
        if (reader == nullptr || reader->lengthInSamples <= 0)
            return nullptr;

        // Cap at 12 seconds to keep pad memory snappy & embeddable
        const int maxFrames = static_cast<int> (juce::jmin<juce::int64> (reader->lengthInSamples,
                                                static_cast<juce::int64> (reader->sampleRate * 12.0)));
        auto sb = std::make_shared<SampleBuffer>();
        sb->sampleRate = reader->sampleRate > 1.0 ? reader->sampleRate : 44100.0;
        sb->name = file.getFileNameWithoutExtension();
        sb->sourcePath = file.getFullPathName();
        sb->isCustom = true;
        sb->audio.setSize (2, maxFrames);
        reader->read (&sb->audio, 0, maxFrames, 0, true, reader->numChannels > 1);
        if (reader->numChannels == 1)
            sb->audio.copyFrom (1, 0, sb->audio, 0, 0, maxFrames);
        return sb;
    }

    static std::shared_ptr<const SampleBuffer> loadFromMemoryWav (const void* data, size_t size,
                                                                  const juce::String& name, const juce::String& path)
    {
        if (data == nullptr || size < 44)
            return nullptr;
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (
            fm.createReaderFor (std::make_unique<juce::MemoryInputStream> (data, size, true)));
        if (reader == nullptr || reader->lengthInSamples <= 0)
            return nullptr;
        const int frames = static_cast<int> (reader->lengthInSamples);
        auto sb = std::make_shared<SampleBuffer>();
        sb->sampleRate = reader->sampleRate > 1.0 ? reader->sampleRate : 44100.0;
        sb->name = name;
        sb->sourcePath = path;
        sb->isCustom = true;
        sb->audio.setSize (2, frames);
        reader->read (&sb->audio, 0, frames, 0, true, reader->numChannels > 1);
        if (reader->numChannels == 1)
            sb->audio.copyFrom (1, 0, sb->audio, 0, 0, frames);
        return sb;
    }

private:
    static std::shared_ptr<const SampleBuffer> loadEmbeddedWav (int index)
    {
        const auto fileName = juce::String (getFactorySoundList()[static_cast<size_t> (index)].name) + ".wav";
        for (int i = 0; i < OneShotData::namedResourceListSize; ++i)
        {
            if (fileName == OneShotData::originalFilenames[i])
            {
                int size = 0;
                if (const auto* data = OneShotData::getNamedResource (OneShotData::namedResourceList[i], size))
                {
                    juce::WavAudioFormat wav;
                    std::unique_ptr<juce::AudioFormatReader> r (
                        wav.createReaderFor (new juce::MemoryInputStream (data, static_cast<size_t> (size), false), true));
                    if (r != nullptr && r->lengthInSamples > 0)
                    {
                        const int n = static_cast<int> (r->lengthInSamples);
                        auto sb = std::make_shared<SampleBuffer>();
                        sb->sampleRate = r->sampleRate > 1.0 ? r->sampleRate : 44100.0;
                        sb->name = getFactorySoundList()[static_cast<size_t> (index)].name;
                        sb->audio.setSize (2, n);
                        r->read (&sb->audio, 0, n, 0, true, r->numChannels > 1);
                        if (r->numChannels == 1)
                            sb->audio.copyFrom (1, 0, sb->audio, 0, 0, n);
                        return sb;
                    }
                }
            }
        }
        return synthesizeAnalog (0);
    }

    static std::shared_ptr<const SampleBuffer> synthesizeAnalog (int kind)
    {
        constexpr double sr = 44100.0;
        static constexpr double kDur[kNumSynthDrums] {
            0.85, 0.42, 0.36, 0.28, 0.32, 0.14, 0.34, 0.11, 0.55, 0.42, 0.36, 0.40
        };
        const int n = static_cast<int> (sr * kDur[juce::jlimit (0, kNumSynthDrums - 1, kind)]);
        auto sb = std::make_shared<SampleBuffer>();
        sb->sampleRate = sr;
        sb->name = getFactorySoundList()[static_cast<size_t> (kNumFactoryWav + juce::jlimit (0, kNumSynthDrums - 1, kind))].name;
        sb->audio.setSize (2, n);

        uint32_t rng = 0x51a7c3d1u + static_cast<uint32_t> (kind) * 7919u;
        auto noise = [&] () -> float
        {
            rng = rng * 1664525u + 1013904223u;
            return static_cast<float> (static_cast<int32_t> (rng)) * (1.0f / 2147483648.0f);
        };

        double phase = 0.0, ph2 = 0.0;
        float hp = 0.0f, lp = 0.0f;
        float* l = sb->audio.getWritePointer (0);
        float* r = sb->audio.getWritePointer (1);

        for (int i = 0; i < n; ++i)
        {
            const double t = static_cast<double> (i) / sr;
            float s = 0.0f;
            const float twoPi = juce::MathConstants<float>::twoPi;

            switch (kind)
            {
                case 0: // 808 Sub Kick
                {
                    const double f = 43.0 + 145.0 * std::exp (-t * 38.0);
                    phase += f / sr;
                    const float click = static_cast<float> (std::exp (-t * 420.0)) * 0.45f;
                    s = std::tanh ((std::sin (twoPi * static_cast<float> (phase)) * static_cast<float> (std::exp (-t * 3.8)) + click) * 1.4f);
                    break;
                }
                case 1: // 909 Punch Kick
                {
                    const double f = 50.0 + 240.0 * std::exp (-t * 62.0);
                    phase += f / sr;
                    const float body = std::sin (twoPi * static_cast<float> (phase)) * static_cast<float> (std::exp (-t * 8.5));
                    const float punch = noise() * static_cast<float> (std::exp (-t * 280.0)) * 0.4f;
                    s = std::tanh ((body + punch) * 1.7f);
                    break;
                }
                case 2: // Soft Acoustic Kick
                {
                    const double f = 56.0 + 110.0 * std::exp (-t * 45.0);
                    phase += f / sr;
                    s = std::sin (twoPi * static_cast<float> (phase)) * static_cast<float> (std::exp (-t * 9.5)) * 0.92f;
                    break;
                }
                case 3: // 808 Crisp Snare
                case 4: // 909 Snap Snare
                {
                    const double fBody = (kind == 3 ? 185.0 : 210.0) + 120.0 * std::exp (-t * 55.0);
                    phase += fBody / sr;
                    const float body = std::sin (twoPi * static_cast<float> (phase)) * static_cast<float> (std::exp (-t * 18.0));
                    const float nz = noise();
                    hp += 0.28f * (nz - hp);
                    const float snare = (nz - hp) * static_cast<float> (std::exp (-t * (kind == 3 ? 14.0 : 11.0)));
                    s = std::tanh ((body * 0.65f + snare * 0.85f) * 1.3f);
                    break;
                }
                case 5: // Analog Wood Rim
                {
                    phase += 470.0 / sr; ph2 += 1680.0 / sr;
                    s = (std::sin (twoPi * static_cast<float> (phase)) * 0.65f + std::sin (twoPi * static_cast<float> (ph2)) * 0.45f)
                        * static_cast<float> (std::exp (-t * 58.0));
                    break;
                }
                case 6: // 808 Classic Clap (3-burst stagger + tail)
                {
                    float burst = 0.0f;
                    for (double off : { 0.0, 0.011, 0.022 })
                        if (t >= off) burst += static_cast<float> (std::exp (-(t - off) * 130.0));
                    const float tail = t >= 0.022 ? static_cast<float> (std::exp (-(t - 0.022) * 13.0)) * 0.65f : 0.0f;
                    const float nz = noise();
                    hp += 0.18f * (nz - hp); lp += 0.45f * ((nz - hp) - lp);
                    s = std::tanh (lp * (burst + tail) * 1.9f);
                    break;
                }
                case 7: // Analog Closed Hat
                case 8: // Analog Open Hat
                {
                    const float metal = std::sin (twoPi * static_cast<float> (t * 205.3))
                                      + std::sin (twoPi * static_cast<float> (t * 369.6))
                                      + std::sin (twoPi * static_cast<float> (t * 522.7))
                                      + std::sin (twoPi * static_cast<float> (t * 800.0)) + noise() * 1.6f;
                    hp += 0.62f * (metal - hp);
                    s = (metal - hp) * static_cast<float> (std::exp (-t * (kind == 7 ? 42.0 : 6.5))) * 0.35f;
                    break;
                }
                case 9:  // Analog Low Tom
                case 10: // Analog Mid Tom
                {
                    const double base = kind == 9 ? 82.0 : 128.0;
                    phase += (base + base * 1.1 * std::exp (-t * 24.0)) / sr;
                    s = std::tanh (std::sin (twoPi * static_cast<float> (phase)) * static_cast<float> (std::exp (-t * 7.2)) * 1.3f);
                    break;
                }
                default: // 808 Cowbell (540 Hz + 800 Hz square blend)
                {
                    const float sq1 = std::sin (twoPi * static_cast<float> (t * 540.0)) >= 0.0f ? 1.0f : -1.0f;
                    const float sq2 = std::sin (twoPi * static_cast<float> (t * 800.0)) >= 0.0f ? 1.0f : -1.0f;
                    lp += 0.22f * ((sq1 + sq2) * 0.35f - lp);
                    s = lp * static_cast<float> (std::exp (-t * 11.0));
                    break;
                }
            }
            const float fadeIn = i < 16 ? static_cast<float> (i) / 16.0f : 1.0f;
            const float fadeOut = i > n - 64 ? static_cast<float> (n - i) / 64.0f : 1.0f;
            l[i] = r[i] = juce::jlimit (-0.98f, 0.98f, s * fadeIn * fadeOut);
        }
        return sb;
    }

    juce::CriticalSection lock;
    std::array<std::shared_ptr<const SampleBuffer>, kNumFactorySounds> cache {};
};

// Lightweight built-in Drum Bus FX (Stereo Room Reverb + Ping-Pong Delay + Punch Comp + Soft Clipper)
class DrumBusFx
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 1.0 ? sampleRate : 44100.0;
        const double sc = sr / 44100.0;
        static constexpr int kPrime[4] { 1123, 1481, 1873, 2347 };
        for (int i = 0; i < 4; ++i)
            vLines[static_cast<size_t> (i)].assign (static_cast<size_t> (juce::jmax (64, static_cast<int> (kPrime[i] * sc))), 0.0f);
        vWrite.fill (0);
        vLp.fill (0.0f);

        dLen = juce::jmax (64, static_cast<int> (std::ceil (1.0 * sr)));
        dLineL.assign (static_cast<size_t> (dLen), 0.0f);
        dLineR.assign (static_cast<size_t> (dLen), 0.0f);
        dWrite = 0;
        dLpL = dLpR = compEnv = 0.0f;
    }

    void reset() noexcept
    {
        for (auto& v : vLines) std::fill (v.begin(), v.end(), 0.0f);
        std::fill (dLineL.begin(), dLineL.end(), 0.0f);
        std::fill (dLineR.begin(), dLineR.end(), 0.0f);
        vWrite.fill (0); vLp.fill (0.0f);
        dWrite = 0; dLpL = dLpR = compEnv = 0.0f;
    }

    void process (float& l, float& r, float verbInL, float verbInR, float dlyInL, float dlyInR, const MasterSnapshot& m) noexcept
    {
        // 1) 4-line Hadamard drum room reverb
        float vOutL = 0.0f, vOutR = 0.0f;
        if (m.verbMix > 0.002f && ! vLines[0].empty())
        {
            const float fb = juce::jlimit (0.35f, 0.90f, 0.45f + 0.42f * (m.verbSize / 4.0f));
            std::array<float, 4> t {};
            for (int k = 0; k < 4; ++k)
            {
                auto& line = vLines[static_cast<size_t> (k)];
                const float x = line[static_cast<size_t> (vWrite[static_cast<size_t> (k)])];
                vLp[static_cast<size_t> (k)] += 0.42f * (x - vLp[static_cast<size_t> (k)]);
                t[static_cast<size_t> (k)] = vLp[static_cast<size_t> (k)] * fb;
            }
            const float a = t[0] + t[1], b = t[0] - t[1], c = t[2] + t[3], d = t[2] - t[3];
            std::array<float, 4> mixed { 0.5f * (a + c), 0.5f * (b + d), 0.5f * (a - c), 0.5f * (b - d) };
            for (int k = 0; k < 4; ++k)
            {
                auto& line = vLines[static_cast<size_t> (k)];
                auto& w = vWrite[static_cast<size_t> (k)];
                const float inj = (k & 1) == 0 ? verbInL : verbInR;
                line[static_cast<size_t> (w)] = mixed[static_cast<size_t> (k)] + inj * 0.45f;
                w = (w + 1 < static_cast<int> (line.size())) ? (w + 1) : 0;
            }
            vOutL = (t[0] - t[1] + t[2]) * 0.55f * m.verbMix;
            vOutR = (t[1] - t[2] + t[3]) * 0.55f * m.verbMix;
        }

        // 2) Ping-Pong Delay
        float dOutL = 0.0f, dOutR = 0.0f;
        if (m.dlyMix > 0.002f && ! dLineL.empty())
        {
            const int dSamp = juce::jlimit (32, dLen - 4, static_cast<int> (m.dlyTime * sr));
            int rd = dWrite - dSamp; if (rd < 0) rd += dLen;
            const float tL = dLineL[static_cast<size_t> (rd)];
            const float tR = dLineR[static_cast<size_t> (rd)];
            dLpL += 0.35f * (tL - dLpL);
            dLpR += 0.35f * (tR - dLpR);
            const float fb = juce::jlimit (0.0f, 0.80f, m.dlyFb);
            dLineL[static_cast<size_t> (dWrite)] = 0.5f * (dlyInL + dlyInR) + std::tanh (dLpR * fb);
            dLineR[static_cast<size_t> (dWrite)] = std::tanh (dLpL * fb);
            dWrite = (dWrite + 1 < dLen) ? (dWrite + 1) : 0;
            dOutL = dLpL * m.dlyMix;
            dOutR = dLpR * m.dlyMix;
        }

        l += vOutL + dOutL;
        r += vOutR + dOutR;

        // 3) Drum Bus Punch Compressor (slow attack lets transients snap!)
        if (m.busPunch > 0.005f)
        {
            const float pk = juce::jmax (std::abs (l), std::abs (r));
            const float atk = 1.0f - std::exp (-1.0f / static_cast<float> (0.018 * sr));
            const float rel = 1.0f - std::exp (-1.0f / static_cast<float> (0.110 * sr));
            compEnv += (pk - compEnv) * (pk > compEnv ? atk : rel);
            const float thresh = 0.38f - 0.20f * m.busPunch;
            float gr = 1.0f;
            if (compEnv > thresh)
                gr = std::pow (thresh / (compEnv + 1.0e-6f), 0.55f * m.busPunch);
            const float makeup = 1.0f + 0.55f * m.busPunch;
            l *= gr * makeup;
            r *= gr * makeup;
        }

        // 4) Master Bus Clipper + Output Trim
        const float outG = juce::Decibels::decibelsToGain (juce::jlimit (-18.0f, 12.0f, m.outDb));
        const float clipDrv = 1.0f + m.busClip * 2.2f;
        l = std::tanh (l * clipDrv) / std::tanh (clipDrv) * outG;
        r = std::tanh (r * clipDrv) / std::tanh (clipDrv) * outG;
        if (std::abs (l) > 1.4f) l = 1.4f * std::tanh (l / 1.4f);
        if (std::abs (r) > 1.4f) r = 1.4f * std::tanh (r / 1.4f);
    }

private:
    double sr = 44100.0;
    std::array<std::vector<float>, 4> vLines;
    std::array<int, 4> vWrite {};
    std::array<float, 4> vLp {};
    std::vector<float> dLineL, dLineR;
    int dLen = 0, dWrite = 0;
    float dLpL = 0.0f, dLpR = 0.0f, compEnv = 0.0f;
};

struct DrumVoice
{
    bool active = false;
    int padIndex = 0;
    int midiNote = 36;
    int chokeGroup = 0;
    bool oneShot = true;
    bool reverse = false;
    bool choking = false;
    bool released = false;

    std::shared_ptr<const SampleBuffer> sample;
    double pos = 0.0;
    double step = 1.0;
    double startFrame = 0.0;
    double endFrame = 0.0;

    float vel = 1.0f;
    float gainL = 1.0f, gainR = 1.0f;
    float verbSend = 0.0f, dlySend = 0.0f;
    float drive = 0.0f;

    float env = 0.0f;
    float atkStep = 1.0f;
    float decCoef = 0.9999f;
    float chokeGain = 1.0f;
    float chokeStep = 0.01f;

    // 12 dB TPT SVF per voice
    float fG = 0.5f, fK = 1.8f;
    float ic1L = 0.0f, ic2L = 0.0f, ic1R = 0.0f, ic2R = 0.0f;
    bool filterOn = false;
    uint64_t age = 0;
};
} // namespace finsta_drumpad

