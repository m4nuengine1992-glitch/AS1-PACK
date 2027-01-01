#pragma once

#include <JuceHeader.h>
#include <array>
#include <memory>
#include <vector>

namespace finsta_drumpad
{
inline constexpr int kNumPads = 16;
inline constexpr int kMaxVoices = 32;
inline constexpr int kNumFactoryWav = 30;
inline constexpr int kNumSynthDrums = 12;
inline constexpr int kNumFactorySounds = kNumFactoryWav + kNumSynthDrums;

namespace ParamIDs
{
    inline constexpr const char* busPunch   = "busPunch";
    inline constexpr const char* busClip    = "busClip";
    inline constexpr const char* verbMix    = "verbMix";
    inline constexpr const char* verbSize   = "verbSize";
    inline constexpr const char* dlyMix     = "dlyMix";
    inline constexpr const char* dlyTime    = "dlyTime";
    inline constexpr const char* dlyFb      = "dlyFb";
    inline constexpr const char* outDb      = "outDb";
}

struct MasterSnapshot
{
    float busPunch = 0.25f;
    float busClip  = 0.20f;
    float verbMix  = 0.28f;
    float verbSize = 1.40f;
    float dlyMix   = 0.24f;
    float dlyTime  = 0.375f;
    float dlyFb    = 0.35f;
    float outDb    = -1.5f;
};

struct SampleBuffer
{
    juce::AudioBuffer<float> audio;
    double sampleRate = 44100.0;
    juce::String name;
    juce::String sourcePath;
    bool isCustom = false;
};

struct PadConfig
{
    int   midiNote   = 36;      // 0..127 (C1 = 36)
    int   soundIndex = 0;       // 0..41 factory sound, -1 = custom user sample
    juce::String name { "Kick 01 Punch" };
    juce::String customPath;

    float volumeDb   = 0.0f;    // -36 .. +12 dB
    float pan        = 0.0f;    // -1 .. +1
    float tune       = 0.0f;    // -24 .. +24 semitones
    float startFrac  = 0.0f;    // 0 .. 0.90
    float endFrac    = 1.0f;    // 0.05 .. 1.0
    float attackSec  = 0.001f;  // 0.001 .. 0.25 s
    float decaySec   = 1.80f;   // 0.02 .. 5.0 s
    float filterHz   = 19500.0f;// 120 .. 20000 Hz
    float filterRes  = 0.10f;   // 0 .. 0.85
    float drive      = 0.0f;    // 0 .. 1
    float verbSend   = 0.0f;    // 0 .. 1
    float dlySend    = 0.0f;    // 0 .. 1
    int   chokeGroup = 0;       // 0 = Off, 1..4
    bool  oneShot    = true;
    bool  reverse    = false;
    bool  chromatic  = false;   // plays pitched across MIDI keys!
    bool  mute       = false;
    bool  solo       = false;
};

inline juce::String midiNoteToName (int note)
{
    static const char* kNames[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int n = juce::jlimit (0, 127, note);
    const int oct = (n / 12) - 2; // C1 = 36 (standard MPC / Ableton / FL convention)
    return juce::String (kNames[n % 12]) + juce::String (oct);
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace ParamIDs;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    auto addF = [&] (const char* id, const char* name, float lo, float hi, float def, const char* unit = "")
    {
        p.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id, 1), name, juce::NormalisableRange<float> (lo, hi, 0.005f), def,
            juce::AudioParameterFloatAttributes().withLabel (unit)));
    };

    addF (busPunch, "Bus Punch",  0.0f,  1.0f,  0.25f, "%");
    addF (busClip,  "Bus Clip",   0.0f,  1.0f,  0.20f, "%");
    addF (verbMix,  "Reverb Ret", 0.0f,  1.0f,  0.28f, "%");
    addF (verbSize, "Verb Size",  0.3f,  4.0f,  1.40f, "s");
    addF (dlyMix,   "Delay Ret",  0.0f,  1.0f,  0.24f, "%");
    addF (dlyTime,  "Delay Time", 0.06f, 0.85f, 0.375f, "s");
    addF (dlyFb,    "Delay Fb",   0.0f,  0.80f, 0.35f, "%");
    addF (outDb,    "Output",   -18.0f, 12.0f, -1.5f,  "dB");

    return { p.begin(), p.end() };
}
} // namespace finsta_drumpad

