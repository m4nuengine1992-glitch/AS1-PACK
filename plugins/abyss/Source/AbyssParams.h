#pragma once

#include <JuceHeader.h>
#include <vector>

namespace abyss
{
enum OscWave   : int { Saw = 0, Square = 1, Pulse = 2, Tri = 3, Sine = 4, DarkTable = 5, ChoirTable = 6, MetalBell = 7 };
enum SubWave   : int { SubSine = 0, SubTri = 1, SubSquare = 2 };
enum FltMode   : int { Ladder24 = 0, AcidLp12 = 1, BandPass12 = 2, HighPass12 = 3 };
enum DirtMode  : int { Tube = 0, Fold = 1, Hard = 2, Crush = 3 };
enum LfoShape  : int { LfoSine = 0, LfoTri = 1, LfoSaw = 2, LfoSandH = 3 };
enum ArpMode   : int { ArpOff = 0, ArpUp = 1, ArpDown = 2, ArpUpDown = 3, ArpDarkRnd = 4 };
enum VoiceMode : int { Poly16 = 0, Mono = 1, Legato = 2 };

namespace ParamIDs
{
    inline constexpr const char* wave1      = "wave1";
    inline constexpr const char* wave2      = "wave2";
    inline constexpr const char* oscMix     = "oscMix";
    inline constexpr const char* osc2Semi   = "osc2Semi";
    inline constexpr const char* osc2Detune = "osc2Detune";
    inline constexpr const char* morph      = "morph";
    inline constexpr const char* fm         = "fm";
    inline constexpr const char* ringMod    = "ringMod";
    inline constexpr const char* sub        = "sub";
    inline constexpr const char* subWave    = "subWave";
    inline constexpr const char* subOct     = "subOct";
    inline constexpr const char* noise      = "noise";
    inline constexpr const char* unison     = "unison";
    inline constexpr const char* uniDetune  = "uniDetune";
    inline constexpr const char* uniSpread  = "uniSpread";
    inline constexpr const char* drift      = "drift";

    inline constexpr const char* fltMode    = "fltMode";
    inline constexpr const char* cutoff     = "cutoff";
    inline constexpr const char* res        = "res";
    inline constexpr const char* fltDrive   = "fltDrive";
    inline constexpr const char* fEnv       = "fEnv";
    inline constexpr const char* fVel       = "fVel";
    inline constexpr const char* fAtk       = "fAtk";
    inline constexpr const char* fDec       = "fDec";
    inline constexpr const char* fSus       = "fSus";
    inline constexpr const char* fRel       = "fRel";
    inline constexpr const char* keyTrack   = "keyTrack";

    inline constexpr const char* aAtk       = "aAtk";
    inline constexpr const char* aDec       = "aDec";
    inline constexpr const char* aSus       = "aSus";
    inline constexpr const char* aRel       = "aRel";
    inline constexpr const char* pEnv       = "pEnv";
    inline constexpr const char* pDec       = "pDec";

    inline constexpr const char* lfo1Shape  = "lfo1Shape";
    inline constexpr const char* lfo1Rate   = "lfo1Rate";
    inline constexpr const char* lfo1Filter = "lfo1Filter";
    inline constexpr const char* lfo1Pitch  = "lfo1Pitch";
    inline constexpr const char* lfo2Rate   = "lfo2Rate";
    inline constexpr const char* lfo2Morph  = "lfo2Morph";
    inline constexpr const char* lfo2Amp    = "lfo2Amp";

    inline constexpr const char* voiceMode  = "voiceMode";
    inline constexpr const char* glide      = "glide";
    inline constexpr const char* bendRange  = "bendRange";

    inline constexpr const char* arpMode    = "arpMode";
    inline constexpr const char* arpRate    = "arpRate";
    inline constexpr const char* arpOctaves = "arpOctaves";
    inline constexpr const char* arpGate    = "arpGate";

    inline constexpr const char* dirtMode   = "dirtMode";
    inline constexpr const char* drive      = "drive";
    inline constexpr const char* chorus     = "chorus";
    inline constexpr const char* delayMix   = "delayMix";
    inline constexpr const char* delayTime  = "delayTime";
    inline constexpr const char* delayFb    = "delayFb";
    inline constexpr const char* reverbMix  = "reverbMix";
    inline constexpr const char* reverbSize = "reverbSize";
    inline constexpr const char* reverbDark = "reverbDark";
    inline constexpr const char* eqLow      = "eqLow";
    inline constexpr const char* eqMid      = "eqMid";
    inline constexpr const char* eqHigh     = "eqHigh";
    inline constexpr const char* gainDb     = "gainDb";
}

struct ParamSnapshot
{
    int wave1 = 0, wave2 = 0, subWave = 0, subOct = 0, fltMode = 0, dirtMode = 0;
    int lfo1Shape = 0, voiceMode = 2, arpMode = 0, arpRate = 2, arpOctaves = 1;
    float oscMix = 0.55f, osc2Semi = -12.0f, osc2Detune = 9.0f, morph = 0.32f, fm = 0.0f, ringMod = 0.0f;
    float sub = 0.85f, noise = 0.03f;
    float unison = 7.0f, uniDetune = 36.0f, uniSpread = 0.92f, drift = 0.22f;
    float cutoff = 480.0f, res = 0.38f, fltDrive = 0.25f, fEnv = 2.8f, fVel = 0.35f;
    float fAtk = 0.01f, fDec = 0.75f, fSus = 0.52f, fRel = 0.35f, keyTrack = 0.45f;
    float aAtk = 0.008f, aDec = 0.6f, aSus = 0.88f, aRel = 0.28f;
    float pEnv = 0.0f, pDec = 0.04f;
    float lfo1Rate = 0.35f, lfo1Filter = 0.55f, lfo1Pitch = 0.08f;
    float lfo2Rate = 0.8f, lfo2Morph = 0.0f, lfo2Amp = 0.0f;
    float glide = 0.08f, bendRange = 2.0f, arpGate = 0.65f;
    float drive = 0.72f, chorus = 0.48f;
    float delayMix = 0.0f, delayTime = 0.375f, delayFb = 0.38f;
    float reverbMix = 0.14f, reverbSize = 2.8f, reverbDark = 0.55f;
    float eqLow = 0.0f, eqMid = 0.0f, eqHigh = 0.0f, gainDb = -5.0f;
};

inline juce::NormalisableRange<float> logRange (float lo, float hi, float mid)
{
    juce::NormalisableRange<float> r (lo, hi);
    r.setSkewForCentre (mid);
    return r;
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace ParamIDs;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    auto addF = [&] (const char* id, const char* name, juce::NormalisableRange<float> range, float def, const char* unit = "")
    {
        p.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id, 1), name, range, def,
            juce::AudioParameterFloatAttributes().withLabel (unit)));
    };
    auto addC = [&] (const char* id, const char* name, juce::StringArray choices, int def)
    {
        p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID (id, 1), name, choices, def));
    };

    const juce::StringArray oscWaves { "Saw", "Square", "Pulse", "Tri", "Sine", "Dark Table", "Choir", "Metal Bell" };
    addC (wave1,      "Osc 1 Wave",  oscWaves, 0);
    addC (wave2,      "Osc 2 Wave",  oscWaves, 0);
    addF (oscMix,     "Osc Mix",     { 0.0f, 1.0f, 0.005f }, 0.55f, "%");
    addF (osc2Semi,   "Osc 2 Semi",  { -24.0f, 24.0f, 1.0f }, -12.0f, "st");
    addF (osc2Detune, "Osc 2 Fine",  { -50.0f, 50.0f, 0.5f }, 9.0f, "ct");
    addF (morph,      "Morph / PW",  { 0.05f, 0.95f, 0.005f }, 0.32f, "%");
    addF (fm,         "FM Depth",    { 0.0f, 6.0f, 0.02f }, 0.0f);
    addF (ringMod,    "Ring Mod",    { 0.0f, 1.0f, 0.005f }, 0.0f, "%");
    addF (sub,        "Sub Level",   { 0.0f, 1.0f, 0.005f }, 0.85f, "%");
    addC (subWave,    "Sub Wave",    { "Sine", "Triangle", "Square" }, 0);
    addC (subOct,     "Sub Oct",     { "-1 Oct", "-2 Oct" }, 0);
    addF (noise,      "Noise",       { 0.0f, 1.0f, 0.005f }, 0.03f, "%");
    addF (unison,     "Unison",      { 1.0f, 7.0f, 1.0f }, 7.0f);
    addF (uniDetune,  "Uni Detune",  { 0.0f, 60.0f, 0.5f }, 36.0f, "ct");
    addF (uniSpread,  "Uni Spread",  { 0.0f, 1.0f, 0.01f }, 0.92f, "%");
    addF (drift,      "Analog Drift",{ 0.0f, 1.0f, 0.01f }, 0.22f, "%");

    addC (fltMode,    "Filter Mode", { "24dB Ladder", "12dB Acid LP", "12dB BP", "12dB HP" }, 0);
    addF (cutoff,     "Cutoff",      logRange (24.0f, 16500.0f, 700.0f), 480.0f, "Hz");
    addF (res,        "Resonance",   { 0.0f, 0.96f, 0.005f }, 0.38f, "%");
    addF (fltDrive,   "Filter Drive",{ 0.0f, 1.0f, 0.005f }, 0.25f, "%");
    addF (fEnv,       "Filter Env",  { -4.0f, 6.0f, 0.05f }, 2.8f, "oct");
    addF (fVel,       "Vel->Filter", { 0.0f, 1.0f, 0.01f }, 0.35f, "%");
    addF (fAtk,       "F Attack",    logRange (0.001f, 3.0f, 0.08f), 0.01f, "s");
    addF (fDec,       "F Decay",     logRange (0.01f, 5.0f, 0.45f), 0.75f, "s");
    addF (fSus,       "F Sustain",   { 0.0f, 1.0f, 0.005f }, 0.52f, "%");
    addF (fRel,       "F Release",   logRange (0.01f, 5.0f, 0.4f), 0.35f, "s");
    addF (keyTrack,   "Key Track",   { 0.0f, 1.0f, 0.01f }, 0.45f, "%");

    addF (aAtk,       "Attack",      logRange (0.001f, 3.0f, 0.08f), 0.008f, "s");
    addF (aDec,       "Decay",       logRange (0.01f, 6.0f, 0.5f), 0.6f, "s");
    addF (aSus,       "Sustain",     { 0.0f, 1.0f, 0.005f }, 0.88f, "%");
    addF (aRel,       "Release",     logRange (0.01f, 6.0f, 0.45f), 0.28f, "s");
    addF (pEnv,       "Pitch Punch", { -24.0f, 36.0f, 0.5f }, 0.0f, "st");
    addF (pDec,       "Pitch Decay", logRange (0.005f, 0.6f, 0.045f), 0.04f, "s");

    addC (lfo1Shape,  "LFO 1 Shape", { "Sine", "Triangle", "Saw Down", "S&H" }, 0);
    addF (lfo1Rate,   "LFO 1 Rate",  logRange (0.05f, 20.0f, 2.0f), 0.35f, "Hz");
    addF (lfo1Filter, "LFO->Filter", { 0.0f, 4.0f, 0.02f }, 0.55f, "oct");
    addF (lfo1Pitch,  "LFO->Pitch",  { 0.0f, 2.0f, 0.01f }, 0.08f, "st");
    addF (lfo2Rate,   "LFO 2 Rate",  logRange (0.05f, 20.0f, 1.8f), 0.8f, "Hz");
    addF (lfo2Morph,  "LFO2->Morph", { 0.0f, 1.0f, 0.01f }, 0.0f, "%");
    addF (lfo2Amp,    "LFO2->Trem",  { 0.0f, 1.0f, 0.01f }, 0.0f, "%");

    addC (voiceMode,  "Voice Mode",  { "Poly 16", "Mono", "Legato" }, 2);
    addF (glide,      "Glide",       logRange (0.0f, 0.6f, 0.08f), 0.08f, "s");
    addF (bendRange,  "Bend Range",  { 1.0f, 12.0f, 1.0f }, 2.0f, "st");

    addC (arpMode,    "Arp Mode",    { "Off", "Up", "Down", "Up/Down", "Dark Rnd" }, 0);
    addC (arpRate,    "Arp Rate",    { "1/4", "1/8", "1/16", "1/8T", "1/16T" }, 2);
    addC (arpOctaves, "Arp Octaves", { "1 Oct", "2 Oct", "3 Oct" }, 0);
    addF (arpGate,    "Arp Gate",    { 0.15f, 0.98f, 0.01f }, 0.65f, "%");

    addC (dirtMode,   "Dirt Mode",   { "Tube", "Wavefold", "Hard Clip", "Bit Crush" }, 0);
    addF (drive,      "Drive",       { 0.0f, 1.0f, 0.005f }, 0.72f, "%");
    addF (chorus,     "Chorus",      { 0.0f, 1.0f, 0.005f }, 0.48f, "%");
    addF (delayMix,   "Delay Mix",   { 0.0f, 1.0f, 0.005f }, 0.0f, "%");
    addF (delayTime,  "Delay Time",  logRange (0.04f, 1.2f, 0.35f), 0.375f, "s");
    addF (delayFb,    "Delay Fb",    { 0.0f, 0.85f, 0.005f }, 0.38f, "%");
    addF (reverbMix,  "Abyss Verb",  { 0.0f, 1.0f, 0.005f }, 0.14f, "%");
    addF (reverbSize, "Verb Size",   { 0.4f, 6.5f, 0.05f }, 2.8f, "s");
    addF (reverbDark, "Verb Dark",   { 0.0f, 1.0f, 0.01f }, 0.55f, "%");
    addF (eqLow,      "EQ Sub/Low",  { -12.0f, 12.0f, 0.25f }, 0.0f, "dB");
    addF (eqMid,      "EQ Mid",      { -12.0f, 12.0f, 0.25f }, 0.0f, "dB");
    addF (eqHigh,     "EQ High",     { -12.0f, 12.0f, 0.25f }, 0.0f, "dB");
    addF (gainDb,     "Output",      { -24.0f, 9.0f, 0.1f }, -5.0f, "dB");

    return { p.begin(), p.end() };
}
} // namespace abyss

