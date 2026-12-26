#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
// Guards the fixes of 23.12.2026: true-peak ceiling, true-peak meter, host bypass, compressor attack time.
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>

namespace
{
constexpr double sampleRate = 48000.0;
constexpr int blockSize = 512;
using Stereo = std::array<std::vector<float>, 2>;
int failures = 0;

void check(const char* name, double value, double low, double high)
{
    const bool ok = std::isfinite(value) && value >= low && value <= high;
    failures += ok ? 0 : 1;
    std::cout << name << "  " << value << "  [" << low << " .. " << high << "]  " << (ok ? "PASS" : "FAIL") << "\n";
}

void setParam(M4NUMasterChannelAudioProcessor& p, const char* id, float v)
{
    auto* parameter = p.parameters.getParameter(id);
    if (parameter == nullptr) { std::cout << "missing parameter " << id << "\n"; ++failures; return; }
    parameter->setValueNotifyingHost(parameter->convertTo0to1(v));
}

// Runs whole blocks; returns the highest value the plugin's own output true-peak meter showed.
float render(M4NUMasterChannelAudioProcessor& p, Stereo& audio, bool hostBypass = false)
{
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    float meter = -100.0f;
    for (int start = 0; start + blockSize <= (int) audio[0].size(); start += blockSize)
    {
        for (int c = 0; c < 2; ++c)
            buffer.copyFrom(c, 0, audio[(size_t) c].data() + start, blockSize);
        if (hostBypass) p.processBlockBypassed(buffer, midi);
        else p.processBlock(buffer, midi);
        for (int c = 0; c < 2; ++c)
            std::copy_n(buffer.getReadPointer(c), blockSize, audio[(size_t) c].data() + start);
        meter = juce::jmax(meter, p.outputTruePeakDb.load());
    }
    return meter;
}

// True peak with the 4x FIR interpolator of ITU-R BS.1770 annex 2, independent of the plugin's own filters.
double ituTruePeakDb(const Stereo& audio)
{
    static const double phases[2][12] {
        { 0.001708984375, 0.010986328125, -0.0196533203125, 0.033203125, -0.0594482421875, 0.1373291015625,
          0.97216796875, -0.102294921875, 0.047607421875, -0.026611328125, 0.014892578125, -0.00830078125 },
        { -0.0291748046875, 0.029296875, -0.0517578125, 0.089111328125, -0.16650390625, 0.465087890625,
          0.77978515625, -0.2003173828125, 0.1015625, -0.0582275390625, 0.0330810546875, -0.0189208984375 }
    };
    double peak = 0.0;
    for (const auto& data : audio)
        for (size_t n = 11; n < data.size(); ++n)
            for (const auto& phase : phases)
            {
                double forward = 0.0, mirrored = 0.0;
                for (size_t k = 0; k < 12; ++k)
                {
                    forward += phase[k] * data[n - k];
                    mirrored += phase[11 - k] * data[n - k];
                }
                peak = std::max({ peak, std::abs(forward), std::abs(mirrored) });
            }
    return 20.0 * std::log10(std::max(1.0e-9, peak));
}

Stereo drums(int seed)
{
    juce::Random random(seed);
    const int length = (int) sampleRate * 4 / blockSize * blockSize;
    Stereo audio { std::vector<float>((size_t) length), std::vector<float>((size_t) length) };
    float previous[2] {};
    for (int n = 0; n < length; ++n)
    {
        const double u = (n % 19200) / sampleRate;
        const double kick = 0.75 * std::sin(6.283185307 * (48.0 * u + 3.333 * (1.0 - std::exp(-18.0 * u)))) * std::exp(-9.0 * u);
        const bool snare = (n / 19200) % 2 == 1;
        for (int c = 0; c < 2; ++c)
        {
            const float noise = 2.0f * random.nextFloat() - 1.0f;
            const double hat = 0.09 * (noise - previous[c]) * std::exp(-60.0 * u);
            previous[c] = noise;
            audio[(size_t) c][(size_t) n] = (float) (kick + hat + (snare ? 0.5 * noise * std::exp(-22.0 * u) : 0.0));
        }
    }
    return audio;
}

double attackTimeMs(float attackMs)
{
    auto p = std::make_unique<M4NUMasterChannelAudioProcessor>();
    for (auto* id : { "limiterOn", "clipOn", "satOn", "imageOn", "eqModuleOn" }) setParam(*p, id, 0.0f);
    setParam(*p, "compThreshold", -24.0f); setParam(*p, "compRatio", 4.0f); setParam(*p, "compKnee", 0.0f);
    setParam(*p, "compAttack", attackMs); setParam(*p, "compRelease", 200.0f);
    p->prepareToPlay(sampleRate, blockSize);
    const int length = 300 * blockSize, step = 96 * blockSize;
    Stereo audio;
    for (auto& channel : audio)
        for (int n = 0; n < length; ++n)
            channel.push_back((n < step ? 0.1f : 0.63f) * (float) std::sin(6.283185307179586 * 1000.0 * n / sampleRate));
    render(*p, audio);
    const int latency = p->getLatencySamples();
    auto gainDb = [&](int ms)
    {
        float peak = 0.0f;
        for (int k = 0; k < 48; ++k)
            peak = std::max(peak, std::abs(audio[0][(size_t) (step + latency + ms * 48 + k)]));
        return 20.0 * std::log10(peak / 0.63);
    };
    float beforePeak = 0.0f;
    for (int k = 480; k < 960; ++k) beforePeak = std::max(beforePeak, std::abs(audio[0][(size_t) (step + latency - k)]));
    const double before = 20.0 * std::log10(beforePeak / 0.1), settled = gainDb(1500);
    for (int ms = 0; ms < 1500; ++ms)
        if (gainDb(ms) <= before + 0.63 * (settled - before))
            return ms;
    return 1.0e6;
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;

    for (int seed = 1; seed <= 3; ++seed)
        for (float push : { 6.0f, 12.0f })
        {
            auto p = std::make_unique<M4NUMasterChannelAudioProcessor>();
            setParam(*p, "outputLevel", push);
            setParam(*p, "limiterCeiling", -1.0f);
            p->prepareToPlay(sampleRate, blockSize);
            auto audio = drums(seed);
            const double meter = render(*p, audio);
            const double truePeak = ituTruePeakDb(audio);
            check("drums into limiter, ITU true peak (dBTP)", truePeak, -2.0, -0.9);
            check("own meter minus ITU (dB)", meter - truePeak, -0.1, 0.3);
        }

    {
        auto p = std::make_unique<M4NUMasterChannelAudioProcessor>();
        check("host sees a bypass parameter", p->getBypassParameter() == p->parameters.getParameter("globalBypass") ? 1.0 : 0.0, 1.0, 1.0);
        for (int route = 0; route < 3; ++route) // 0 host callback, 1 parameter, 2 parameter while delta is on
        {
            if (route > 0) setParam(*p, "globalBypass", 1.0f);
            if (route == 2) setParam(*p, "compareDelta", 1.0f);
            p->prepareToPlay(sampleRate, blockSize);
            const auto dry = drums(9);
            auto wet = dry;
            render(*p, wet, route == 0);
            const auto latency = (size_t) p->getLatencySamples();
            double error = 0.0;
            for (size_t n = latency; n < wet[0].size(); ++n)
                error = std::max(error, (double) std::abs(wet[0][n] - dry[0][n - latency]));
            check("bypass equals input delayed by reported latency (error)", error, 0.0, 1.0e-7);
        }
    }

    for (float attack : { 5.0f, 10.0f, 25.0f, 50.0f, 100.0f })
        check("compressor attack: measured / dial", attackTimeMs(attack) / attack, 0.8, 1.2);

    std::cout << (failures == 0 ? "RELEASE_FIXES=PASS\n" : "RELEASE_FIXES=FAIL\n");
    return failures == 0 ? 0 : 1;
}
