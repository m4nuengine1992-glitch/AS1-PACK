#include "../Source/dsp/Gate.h"
#include "../Source/dsp/DeEsser.h"
#include "../Source/EqResponse.h"
#include <cmath>
#include <iostream>

static float rms(const juce::AudioBuffer<float>& buffer, int start = 0)
{
    double sum = 0.0;
    const int n = buffer.getNumSamples();
    const int from = juce::jlimit(0, n, start);
    const int count = juce::jmax(1, n - from);
    for (int i = from; i < n; ++i)
    {
        const float s = buffer.getSample(0, i);
        sum += (double) s * (double) s;
    }
    return (float) std::sqrt(sum / (double) count);
}

static void fillSine(juce::AudioBuffer<float>& buffer, double sampleRate, float hz, float amplitude)
{
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const float t = (float) i / (float) sampleRate;
        buffer.setSample(0, i, amplitude * std::sin(2.0f * juce::MathConstants<float>::pi * hz * t));
    }
}

int main()
{
    constexpr double sampleRate = 48000.0;
    constexpr int samples = 48000;
    juce::AudioBuffer<float> quiet(1, samples);
    juce::AudioBuffer<float> loud(1, samples);
    fillSine(quiet, sampleRate, 220.0f, 0.002f);
    fillSine(loud, sampleRate, 220.0f, 0.25f);

    Gate gate;
    gate.prepare(sampleRate);
    gate.setParameters(true, -36.0f, 2.0f, 10.0f, 40.0f, -40.0f, 3.0f, true);
    auto gatedQuiet = quiet;
    auto gatedLoud = loud;
    for (int i = 0; i < samples; ++i)
    {
        float l = gatedQuiet.getSample(0, i), r = l;
        gate.process(l, r, 1);
        gatedQuiet.setSample(0, i, l);
    }
    gate.reset();
    gate.setParameters(true, -36.0f, 2.0f, 10.0f, 40.0f, -40.0f, 3.0f, true);
    for (int i = 0; i < samples; ++i)
    {
        float l = gatedLoud.getSample(0, i), r = l;
        gate.process(l, r, 1);
        gatedLoud.setSample(0, i, l);
    }

    const int tail = samples / 2;
    const float quietRatio = rms(gatedQuiet, tail) / juce::jmax(1.0e-9f, rms(quiet, tail));
    const float loudRatio = rms(gatedLoud, tail) / juce::jmax(1.0e-9f, rms(loud, tail));

    gate.reset();
    gate.setParameters(true, -36.0f, 2.0f, 80.0f, 40.0f, -40.0f, 6.0f, true);
    juce::AudioBuffer<float> burst(1, samples);
    burst.clear();
    for (int i = 0; i < 2400; ++i)
        burst.setSample(0, i, 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * (float) i / (float) sampleRate));
    for (int i = 2400; i < 2400 + 960; ++i)
        burst.setSample(0, i, 0.004f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * (float) i / (float) sampleRate));
    auto held = burst;
    for (int i = 0; i < samples; ++i)
    {
        float l = held.getSample(0, i), r = l;
        gate.process(l, r, 1);
        held.setSample(0, i, l);
    }
    const float holdRatio = rms(held, 2500) / juce::jmax(1.0e-9f, rms(burst, 2500));

    gate.reset();
    gate.setParameters(false, -36.0f, 8.0f, 40.0f, 180.0f, -24.0f, 3.0f, true);
    auto bypassed = loud;
    float maxStep = 0.0f;
    float previous = 0.0f;
    for (int i = 0; i < 512; ++i)
    {
        float l = bypassed.getSample(0, i), r = l;
        gate.process(l, r, 1);
        if (i > 0)
            maxStep = juce::jmax(maxStep, std::abs(l - previous));
        previous = l;
        bypassed.setSample(0, i, l);
    }
    const float bypassRatio = rms(bypassed, 0) / juce::jmax(1.0e-9f, rms(loud, 0));

    gate.reset();
    gate.setParameters(true, -36.0f, 2.0f, 10.0f, 40.0f, -40.0f, 3.0f, true, 20.0f, 5.0f, 0.0f, false, true);
    juce::AudioBuffer<float> impulse(1, 2048);
    impulse.clear();
    impulse.setSample(0, 64, 0.8f);
    int impulseIndex = -1;
    for (int i = 0; i < impulse.getNumSamples(); ++i)
    {
        float l = impulse.getSample(0, i), r = l;
        gate.process(l, r, 1);
        if (std::abs(l) > 0.2f && impulseIndex < 0)
            impulseIndex = i;
    }
    const int gateLookaheadLatency = gate.latencySamples();
    const int expectedLookahead = 64 + gateLookaheadLatency;

    gate.reset();
    gate.setParameters(true, -36.0f, 2.0f, 10.0f, 40.0f, -40.0f, 3.0f, true, 20.0f, 0.0f, 0.0f, false, true);
    float previousLookaheadOutput = 0.0f;
    float lookaheadTransitionStep = 0.0f;
    for (int i = 0; i < 4096; ++i)
    {
        if (i == 1024)
            gate.setParameters(true, -36.0f, 2.0f, 10.0f, 40.0f, -40.0f, 3.0f, true, 20.0f, 5.0f, 0.0f, false, true);
        float l = 0.2f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * (float) i / (float) sampleRate);
        float r = l;
        gate.process(l, r, 1);
        if (i > 0 && i >= 1024 && i < 2048)
            lookaheadTransitionStep = juce::jmax(lookaheadTransitionStep, std::abs(l - previousLookaheadOutput));
        previousLookaheadOutput = l;
    }

    gate.reset();
    gate.setParameters(true, -24.0f, 1.0f, 0.0f, 20.0f, -40.0f, 3.0f, true, 20.0f, 0.0f, 8.0f, false, false);
    juce::AudioBuffer<float> kneeTone(1, samples);
    fillSine(kneeTone, sampleRate, 220.0f, 0.04f);
    auto kneeOut = kneeTone;
    for (int i = 0; i < samples; ++i)
    {
        float l = kneeOut.getSample(0, i), r = l;
        gate.process(l, r, 1);
        kneeOut.setSample(0, i, l);
    }
    const float kneeRatio = rms(kneeOut, tail) / juce::jmax(1.0e-9f, rms(kneeTone, tail));

    gate.reset();
    gate.setParameters(true, -18.0f, 2.0f, 20.0f, 40.0f, -40.0f, 3.0f, true, 180.0f, 0.0f, 0.0f, false, false);
    juce::AudioBuffer<float> rumble(1, samples);
    fillSine(rumble, sampleRate, 40.0f, 0.25f);
    auto rumbleOut = rumble;
    for (int i = 0; i < samples; ++i)
    {
        float l = rumbleOut.getSample(0, i), r = l;
        gate.process(l, r, 1);
        rumbleOut.setSample(0, i, l);
    }
    const float rumbleRatio = rms(rumbleOut, tail) / juce::jmax(1.0e-9f, rms(rumble, tail));

    DeEsser deEsser;
    deEsser.prepare(sampleRate);
    deEsser.setParameters(true, 6500.0f, -30.0f, 12.0f, 100.0f, false, 1.2f, 60.0f);
    juce::AudioBuffer<float> sibilant(1, samples);
    juce::AudioBuffer<float> body(1, samples);
    fillSine(sibilant, sampleRate, 7500.0f, 0.3f);
    fillSine(body, sampleRate, 400.0f, 0.3f);
    auto deEssedS = sibilant;
    auto deEssedB = body;
    for (int i = 0; i < samples; ++i)
    {
        float l = deEssedS.getSample(0, i), r = l;
        deEsser.process(l, r, 1);
        deEssedS.setSample(0, i, l);
    }
    deEsser.reset();
    deEsser.setParameters(true, 6500.0f, -30.0f, 12.0f, 100.0f, false, 1.2f, 60.0f);
    for (int i = 0; i < samples; ++i)
    {
        float l = deEssedB.getSample(0, i), r = l;
        deEsser.process(l, r, 1);
        deEssedB.setSample(0, i, l);
    }
    const float sibRatio = rms(deEssedS, tail) / juce::jmax(1.0e-9f, rms(sibilant, tail));
    const float bodyRatio = rms(deEssedB, tail) / juce::jmax(1.0e-9f, rms(body, tail));

    deEsser.reset();
    deEsser.setParameters(true, 6500.0f, 0.0f, 0.0f, 0.0f, false, 1.2f, 60.0f);
    juce::AudioBuffer<float> flat(1, samples);
    fillSine(flat, sampleRate, 1000.0f, 0.25f);
    auto reconstructed = flat;
    for (int i = 0; i < samples; ++i)
    {
        float l = reconstructed.getSample(0, i), r = l;
        deEsser.process(l, r, 1);
        reconstructed.setSample(0, i, l);
    }
    const float reconstructRatio = rms(reconstructed, tail) / juce::jmax(1.0e-9f, rms(flat, tail));

    deEsser.reset();
    deEsser.setParameters(true, 6500.0f, -30.0f, 12.0f, 100.0f, false, 1.2f, 60.0f);
    float previousDeEss = 0.0f;
    for (int i = 0; i < 8000; ++i)
    {
        float l = sibilant.getSample(0, i), r = l;
        deEsser.process(l, r, 1);
        previousDeEss = l;
    }
    deEsser.setParameters(false, 6500.0f, -30.0f, 12.0f, 100.0f, false, 1.2f, 60.0f);
    float bypassStep = 0.0f;
    for (int i = 8000; i < 8096; ++i)
    {
        float l = sibilant.getSample(0, i), r = l;
        deEsser.process(l, r, 1);
        bypassStep = juce::jmax(bypassStep, std::abs(l - previousDeEss));
        previousDeEss = l;
    }

    deEsser.reset();
    deEsser.setParameters(true, 6500.0f, -30.0f, 12.0f, 100.0f, false, 1.2f, 60.0f, true, false, 12000.0f);
    auto wideBody = body;
    for (int i = 0; i < samples; ++i)
    {
        float l = wideBody.getSample(0, i), r = l;
        deEsser.process(l, r, 1);
        wideBody.setSample(0, i, l);
    }
    const float wideBodyRatio = rms(wideBody, tail) / juce::jmax(1.0e-9f, rms(body, tail));

    deEsser.reset();
    deEsser.setParameters(true, 6500.0f, -18.0f, 12.0f, 100.0f, false, 1.2f, 60.0f, false, true, 12000.0f);
    juce::AudioBuffer<float> brightVowel(1, samples);
    fillSine(brightVowel, sampleRate, 400.0f, 0.35f);
    for (int i = 0; i < samples; ++i)
        brightVowel.setSample(0, i, brightVowel.getSample(0, i)
            + 0.04f * std::sin(2.0f * juce::MathConstants<float>::pi * 7500.0f * (float) i / (float) sampleRate));
    auto adaptiveVowel = brightVowel;
    for (int i = 0; i < samples; ++i)
    {
        float l = adaptiveVowel.getSample(0, i), r = l;
        deEsser.process(l, r, 1);
        adaptiveVowel.setSample(0, i, l);
    }
    const float adaptiveBodyRatio = rms(adaptiveVowel, tail) / juce::jmax(1.0e-9f, rms(brightVowel, tail));

    deEsser.reset();
    deEsser.setParameters(true, 6500.0f, -30.0f, 12.0f, 100.0f, false, 1.2f, 60.0f, false, true, 12000.0f);
    auto adaptiveS = sibilant;
    for (int i = 0; i < samples; ++i)
    {
        float l = adaptiveS.getSample(0, i), r = l;
        deEsser.process(l, r, 1);
        adaptiveS.setSample(0, i, l);
    }
    const float adaptiveSibRatio = rms(adaptiveS, tail) / juce::jmax(1.0e-9f, rms(sibilant, tail));

    deEsser.reset();
    deEsser.setParameters(true, 6500.0f, -30.0f, 12.0f, 100.0f, false, 1.2f, 60.0f, true, false, 12000.0f);
    auto wideS = sibilant;
    for (int i = 0; i < samples; ++i)
    {
        float l = wideS.getSample(0, i), r = l;
        deEsser.process(l, r, 1);
        wideS.setSample(0, i, l);
    }
    const float wideSibRatio = rms(wideS, tail) / juce::jmax(1.0e-9f, rms(sibilant, tail));

    const auto bell = EqResponse::makePeak(sampleRate, 1000.0, 1.0, 6.0);
    const double bellAtCenter = EqResponse::magnitudeDb(bell, 1000.0, sampleRate);
    const double bellAtEdge = EqResponse::magnitudeDb(bell, 80.0, sampleRate);
    const auto lowCut = EqResponse::makeCut(sampleRate, 120.0, 0.7, true);
    const double cutBelow = EqResponse::magnitudeDb(lowCut, 40.0, sampleRate);
    const double cutAbove = EqResponse::magnitudeDb(lowCut, 1000.0, sampleRate);
    const auto shelf = EqResponse::makeShelf(sampleRate, 200.0, 4.0, false);
    const double shelfLow = EqResponse::magnitudeDb(shelf, 40.0, sampleRate);
    const double shelfHigh = EqResponse::magnitudeDb(shelf, 4000.0, sampleRate);
    const auto shelfNarrow = EqResponse::makeShelf(sampleRate, 200.0, 4.0, false, 0.4);
    const auto shelfWideQ = EqResponse::makeShelf(sampleRate, 200.0, 4.0, false, 1.6);
    const double shelfNarrowMid = EqResponse::magnitudeDb(shelfNarrow, 500.0, sampleRate);
    const double shelfWideMid = EqResponse::magnitudeDb(shelfWideQ, 500.0, sampleRate);

    std::cout << "gate quiet ratio " << quietRatio << "\n";
    std::cout << "gate loud ratio " << loudRatio << "\n";
    std::cout << "gate hold ratio " << holdRatio << "\n";
    std::cout << "gate bypass ratio " << bypassRatio << " max step " << maxStep << "\n";
    std::cout << "gate lookahead index " << impulseIndex << " expected " << expectedLookahead
              << " latency " << gateLookaheadLatency << "\n";
    std::cout << "gate lookahead transition max step " << lookaheadTransitionStep << "\n";
    std::cout << "gate knee ratio " << kneeRatio << "\n";
    std::cout << "gate sidechain rumble ratio " << rumbleRatio << "\n";
    std::cout << "deess sibilant ratio " << sibRatio << "\n";
    std::cout << "deess body ratio " << bodyRatio << "\n";
    std::cout << "deess reconstruct ratio " << reconstructRatio << "\n";
    std::cout << "deess bypass step " << bypassStep << "\n";
    std::cout << "deess wide body ratio " << wideBodyRatio << "\n";
    std::cout << "deess adaptive vowel ratio " << adaptiveBodyRatio << "\n";
    std::cout << "deess adaptive sibilant ratio " << adaptiveSibRatio << "\n";
    std::cout << "deess wide sibilant ratio " << wideSibRatio << "\n";
    std::cout << "eq bell center " << bellAtCenter << " edge " << bellAtEdge << "\n";
    std::cout << "eq low cut 40Hz " << cutBelow << " 1kHz " << cutAbove << "\n";
    std::cout << "eq low shelf 40Hz " << shelfLow << " 4kHz " << shelfHigh << "\n";
    std::cout << "eq shelf q 0.4 at 500Hz " << shelfNarrowMid << " q 1.6 " << shelfWideMid << "\n";

    const bool gateOk = quietRatio < 0.05f && loudRatio > 0.85f && holdRatio > 0.5f && bypassRatio > 0.98f
        && std::abs(impulseIndex - expectedLookahead) <= 2 && kneeRatio > 0.08f && kneeRatio < 0.98f
        && rumbleRatio < 0.20f && lookaheadTransitionStep < 0.035f;
    const bool deEssOk = sibRatio < 0.55f && bodyRatio > 0.80f && std::abs(reconstructRatio - 1.0f) < 0.08f
        && bypassStep < 0.20f && wideBodyRatio > 0.80f && adaptiveBodyRatio > 0.85f
        && adaptiveSibRatio < 0.70f && wideSibRatio < 0.70f;
    const bool eqOk = bellAtCenter > 5.5 && bellAtCenter < 6.5 && std::abs(bellAtEdge) < 0.6
        && cutBelow < -12.0 && std::abs(cutAbove) < 0.4
        && shelfLow > 3.2 && std::abs(shelfHigh) < 0.5
        && std::abs(shelfNarrowMid - shelfWideMid) > 0.15;
    std::cout << (gateOk ? "GATE PASS" : "GATE FAIL") << "\n";
    std::cout << (deEssOk ? "DEESS PASS" : "DEESS FAIL") << "\n";
    std::cout << (eqOk ? "EQ PASS" : "EQ FAIL") << "\n";
    return gateOk && deEssOk && eqOk ? 0 : 1;
}
