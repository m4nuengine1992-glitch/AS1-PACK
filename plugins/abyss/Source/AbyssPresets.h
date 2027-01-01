#pragma once

#include "AbyssParams.h"
#include "dsp/AbyssDsp.h"

#include <functional>
#include <vector>

namespace abyss
{
struct FactoryPreset
{
    juce::String name;
    juce::String category;
    ParamSnapshot snap;
};

inline const std::vector<FactoryPreset>& getFactoryPresets()
{
    static const auto list = []
    {
        std::vector<FactoryPreset> out;
        auto add = [&] (const char* name, const char* cat, std::function<void (ParamSnapshot&)> fn)
        {
            ParamSnapshot s;
            s.wave1 = Saw; s.wave2 = Saw; s.oscMix = 0.5f; s.osc2Semi = -12.0f; s.osc2Detune = 8.0f;
            s.morph = 0.35f; s.fm = 0.0f; s.ringMod = 0.0f; s.sub = 0.5f; s.subWave = SubSine; s.subOct = 0; s.noise = 0.03f;
            s.unison = 5.0f; s.uniDetune = 24.0f; s.uniSpread = 0.8f; s.drift = 0.18f;
            s.fltMode = Ladder24; s.cutoff = 850.0f; s.res = 0.30f; s.fltDrive = 0.25f; s.fEnv = 2.4f; s.fVel = 0.35f;
            s.fAtk = 0.01f; s.fDec = 0.6f; s.fSus = 0.4f; s.fRel = 0.3f; s.keyTrack = 0.45f;
            s.aAtk = 0.006f; s.aDec = 0.5f; s.aSus = 0.82f; s.aRel = 0.28f;
            s.pEnv = 0.0f; s.pDec = 0.04f;
            s.lfo1Shape = LfoSine; s.lfo1Rate = 0.4f; s.lfo1Filter = 0.2f; s.lfo1Pitch = 0.04f;
            s.lfo2Rate = 0.8f; s.lfo2Morph = 0.0f; s.lfo2Amp = 0.0f;
            s.voiceMode = Poly16; s.glide = 0.0f; s.bendRange = 2.0f;
            s.arpMode = ArpOff; s.arpRate = 2; s.arpOctaves = 0; s.arpGate = 0.65f;
            s.dirtMode = Tube; s.drive = 0.45f; s.chorus = 0.3f;
            s.delayMix = 0.0f; s.delayTime = 0.375f; s.delayFb = 0.38f;
            s.reverbMix = 0.16f; s.reverbSize = 2.6f; s.reverbDark = 0.55f;
            s.eqLow = 0.0f; s.eqMid = 0.0f; s.eqHigh = 0.0f; s.gainDb = -4.5f;
            fn (s);
            out.push_back ({ name, cat, s });
        };

        // --- 12 Classic ABYSS Signature Presets ---
        add ("Evil Reese",       "Bass",  [] (auto& s) { s.wave1 = Saw; s.wave2 = Saw; s.oscMix = 0.55f; s.osc2Semi = -12; s.osc2Detune = 9; s.sub = 0.85f; s.unison = 7; s.uniDetune = 36; s.uniSpread = 0.92f; s.drift = 0.22f; s.cutoff = 480; s.res = 0.38f; s.fEnv = 2.8f; s.fDec = 0.75f; s.fSus = 0.52f; s.drive = 0.72f; s.chorus = 0.48f; s.lfo1Rate = 0.35f; s.lfo1Filter = 0.55f; s.lfo1Pitch = 0.08f; s.voiceMode = Legato; s.glide = 0.08f; s.reverbMix = 0.06f; });
        add ("Hell Brass",       "Brass", [] (auto& s) { s.wave1 = Saw; s.wave2 = Saw; s.oscMix = 0.65f; s.osc2Semi = -12; s.osc2Detune = 6; s.sub = 0.70f; s.unison = 7; s.uniDetune = 28; s.uniSpread = 0.88f; s.cutoff = 920; s.res = 0.26f; s.fEnv = 3.6f; s.fAtk = 0.025f; s.aAtk = 0.022f; s.aRel = 0.36f; s.drive = 0.68f; s.chorus = 0.42f; s.reverbMix = 0.26f; s.reverbSize = 3.4f; });
        add ("Drill Glide 808",  "808",   [] (auto& s) { s.wave1 = Sine; s.wave2 = Tri; s.oscMix = 0.18f; s.osc2Semi = -12; s.osc2Detune = 0; s.sub = 0.95f; s.fm = 0.35f; s.unison = 1; s.uniDetune = 0; s.uniSpread = 0; s.cutoff = 820; s.res = 0.18f; s.fEnv = 1.4f; s.fAtk = 0.001f; s.fDec = 0.24f; s.aAtk = 0.002f; s.aDec = 3.5f; s.aSus = 0; s.aRel = 0.22f; s.pEnv = 24; s.pDec = 0.042f; s.drive = 0.80f; s.chorus = 0; s.reverbMix = 0; s.voiceMode = Legato; s.glide = 0.13f; s.gainDb = -2.5f; });
        add ("Dread Drone",      "Pad",   [] (auto& s) { s.wave1 = Square; s.wave2 = DarkTable; s.oscMix = 0.58f; s.osc2Semi = -12; s.osc2Detune = 11; s.sub = 0.75f; s.noise = 0.10f; s.fm = 0.25f; s.unison = 5; s.uniDetune = 42; s.uniSpread = 1.0f; s.drift = 0.45f; s.cutoff = 380; s.res = 0.32f; s.fEnv = 1.8f; s.fAtk = 0.85f; s.fDec = 2.2f; s.aAtk = 0.7f; s.aDec = 1.8f; s.aSus = 0.9f; s.aRel = 2.6f; s.drive = 0.58f; s.chorus = 0.75f; s.lfo1Rate = 0.22f; s.lfo1Filter = 0.85f; s.lfo2Morph = 0.55f; s.reverbMix = 0.42f; s.reverbSize = 5.2f; });
        add ("Acid Filth",       "Lead",  [] (auto& s) { s.wave1 = Saw; s.wave2 = Square; s.oscMix = 0.40f; s.osc2Semi = 0; s.osc2Detune = 4; s.sub = 0.45f; s.fm = 0.20f; s.unison = 3; s.uniDetune = 16; s.fltMode = AcidLp12; s.cutoff = 310; s.res = 0.82f; s.fEnv = 4.4f; s.fAtk = 0.002f; s.fDec = 0.26f; s.aAtk = 0.002f; s.aDec = 0.45f; s.aRel = 0.14f; s.dirtMode = Fold; s.drive = 0.78f; s.lfo1Rate = 3.2f; s.lfo1Filter = 0.45f; s.voiceMode = Legato; s.glide = 0.055f; s.delayMix = 0.18f; });
        add ("Screaming FM",     "Lead",  [] (auto& s) { s.wave1 = Saw; s.wave2 = Sine; s.oscMix = 0.35f; s.osc2Semi = 7; s.osc2Detune = 3; s.sub = 0.30f; s.fm = 3.4f; s.unison = 3; s.uniDetune = 22; s.cutoff = 2200; s.res = 0.46f; s.fEnv = 2.6f; s.pEnv = 12; s.dirtMode = Hard; s.drive = 0.82f; s.lfo1Rate = 5.2f; s.lfo1Filter = 0.35f; s.lfo1Pitch = 0.22f; s.voiceMode = Legato; s.glide = 0.04f; s.delayMix = 0.22f; s.reverbMix = 0.20f; });
        add ("Dark Choir",       "Pad",   [] (auto& s) { s.wave1 = ChoirTable; s.wave2 = Pulse; s.oscMix = 0.45f; s.osc2Semi = 12; s.osc2Detune = 8; s.sub = 0.40f; s.noise = 0.06f; s.unison = 7; s.uniDetune = 30; s.uniSpread = 0.95f; s.drift = 0.35f; s.cutoff = 1350; s.res = 0.22f; s.fEnv = 1.2f; s.fAtk = 0.35f; s.aAtk = 0.28f; s.aDec = 1.2f; s.aSus = 0.88f; s.aRel = 1.5f; s.drive = 0.32f; s.chorus = 0.82f; s.lfo2Rate = 0.35f; s.lfo2Morph = 0.45f; s.reverbMix = 0.44f; s.reverbSize = 4.6f; });
        add ("Sub Terror",       "808",   [] (auto& s) { s.wave1 = Sine; s.wave2 = Square; s.oscMix = 0.32f; s.osc2Semi = -12; s.sub = 1.0f; s.subWave = SubTri; s.fm = 0.65f; s.unison = 3; s.uniDetune = 14; s.uniSpread = 0.40f; s.cutoff = 260; s.res = 0.25f; s.fEnv = 2.4f; s.aDec = 1.6f; s.aSus = 0.65f; s.pEnv = 18; s.pDec = 0.055f; s.dirtMode = Fold; s.drive = 0.76f; s.chorus = 0.15f; s.reverbMix = 0; s.voiceMode = Legato; s.glide = 0.09f; s.gainDb = -3.0f; });
        add ("Grime Lead",       "Lead",  [] (auto& s) { s.wave1 = Square; s.wave2 = Pulse; s.oscMix = 0.52f; s.osc2Semi = 0; s.osc2Detune = 7; s.sub = 0.55f; s.unison = 5; s.uniDetune = 24; s.cutoff = 1650; s.res = 0.40f; s.dirtMode = Hard; s.drive = 0.70f; s.lfo1Rate = 4.5f; s.lfo1Pitch = 0.16f; s.voiceMode = Legato; s.glide = 0.045f; s.delayMix = 0.20f; });
        add ("Haunted Bell",     "Bell",  [] (auto& s) { s.wave1 = MetalBell; s.wave2 = Tri; s.oscMix = 0.38f; s.osc2Semi = 19; s.osc2Detune = 4; s.sub = 0.18f; s.fm = 1.8f; s.unison = 3; s.uniDetune = 18; s.uniSpread = 0.85f; s.cutoff = 3600; s.res = 0.18f; s.fEnv = 1.6f; s.fAtk = 0.001f; s.fDec = 1.2f; s.fSus = 0.05f; s.aAtk = 0.001f; s.aDec = 2.4f; s.aSus = 0; s.aRel = 2.2f; s.drive = 0.35f; s.chorus = 0.65f; s.delayMix = 0.28f; s.reverbMix = 0.42f; s.reverbSize = 4.2f; });
        add ("Razor Bass",       "Bass",  [] (auto& s) { s.wave1 = Saw; s.wave2 = Pulse; s.oscMix = 0.48f; s.osc2Semi = -12; s.osc2Detune = 12; s.sub = 0.80f; s.fm = 0.30f; s.unison = 5; s.uniDetune = 26; s.cutoff = 680; s.res = 0.52f; s.fEnv = 3.4f; s.pEnv = 7; s.pDec = 0.028f; s.dirtMode = Crush; s.drive = 0.62f; s.voiceMode = Legato; s.glide = 0.06f; s.reverbMix = 0.04f; });
        add ("Industrial Stomp", "FX",    [] (auto& s) { s.wave1 = Square; s.wave2 = Saw; s.oscMix = 0.60f; s.osc2Semi = -12; s.sub = 0.90f; s.noise = 0.18f; s.fm = 1.2f; s.ringMod = 0.35f; s.unison = 5; s.uniDetune = 32; s.cutoff = 780; s.res = 0.48f; s.fEnv = 3.8f; s.fAtk = 0.001f; s.fDec = 0.18f; s.aAtk = 0.001f; s.aDec = 0.65f; s.aSus = 0.2f; s.pEnv = 24; s.pDec = 0.048f; s.dirtMode = Crush; s.drive = 0.84f; s.reverbMix = 0.28f; });

        // --- 12 NEW Flagship Dark Instrument Presets ---
        add ("Obsidian Arp",     "Arp",   [] (auto& s) { s.wave1 = DarkTable; s.wave2 = Saw; s.oscMix = 0.45f; s.osc2Semi = 12; s.sub = 0.35f; s.unison = 5; s.uniDetune = 20; s.cutoff = 640; s.res = 0.38f; s.fEnv = 3.4f; s.fAtk = 0.001f; s.fDec = 0.22f; s.fSus = 0.08f; s.aAtk = 0.001f; s.aDec = 0.26f; s.aSus = 0.12f; s.aRel = 0.24f; s.arpMode = ArpUpDown; s.arpRate = 2; s.arpOctaves = 1; s.arpGate = 0.58f; s.delayMix = 0.32f; s.delayTime = 0.375f; s.reverbMix = 0.28f; });
        add ("Trap Pluck Ritual","Pluck", [] (auto& s) { s.wave1 = DarkTable; s.wave2 = MetalBell; s.oscMix = 0.35f; s.osc2Semi = 12; s.sub = 0.25f; s.unison = 3; s.uniDetune = 14; s.cutoff = 520; s.res = 0.32f; s.fEnv = 4.2f; s.fAtk = 0.001f; s.fDec = 0.19f; s.fSus = 0.0f; s.aAtk = 0.001f; s.aDec = 0.38f; s.aSus = 0.0f; s.aRel = 0.35f; s.drive = 0.42f; s.delayMix = 0.30f; s.reverbMix = 0.32f; });
        add ("Cathedral Organ",  "Pad",   [] (auto& s) { s.wave1 = ChoirTable; s.wave2 = DarkTable; s.oscMix = 0.55f; s.osc2Semi = 12; s.sub = 0.65f; s.subWave = SubSquare; s.unison = 5; s.uniDetune = 16; s.uniSpread = 0.9f; s.cutoff = 1900; s.res = 0.15f; s.fEnv = 0.9f; s.aAtk = 0.04f; s.aSus = 0.95f; s.aRel = 1.4f; s.drive = 0.30f; s.chorus = 0.55f; s.reverbMix = 0.52f; s.reverbSize = 5.5f; });
        add ("Cyber Ring Lead",  "Lead",  [] (auto& s) { s.wave1 = Saw; s.wave2 = Square; s.oscMix = 0.45f; s.osc2Semi = 7; s.ringMod = 0.55f; s.unison = 3; s.uniDetune = 18; s.cutoff = 1800; s.res = 0.42f; s.fEnv = 2.5f; s.dirtMode = Fold; s.drive = 0.55f; s.voiceMode = Legato; s.glide = 0.05f; s.delayMix = 0.25f; s.reverbMix = 0.22f; });
        add ("Ghost Piano",      "Keys",  [] (auto& s) { s.wave1 = Tri; s.wave2 = MetalBell; s.oscMix = 0.28f; s.osc2Semi = 12; s.osc2Detune = 14; s.sub = 0.20f; s.unison = 3; s.uniDetune = 12; s.drift = 0.38f; s.cutoff = 1400; s.res = 0.12f; s.fEnv = 2.2f; s.fAtk = 0.002f; s.fDec = 1.1f; s.fSus = 0.08f; s.aAtk = 0.003f; s.aDec = 2.6f; s.aSus = 0.05f; s.aRel = 1.8f; s.drive = 0.28f; s.chorus = 0.40f; s.reverbMix = 0.45f; s.reverbSize = 4.4f; s.reverbDark = 0.75f; });
        add ("Nightmare Arp",    "Arp",   [] (auto& s) { s.wave1 = MetalBell; s.wave2 = Square; s.oscMix = 0.40f; s.osc2Semi = -12; s.fm = 1.4f; s.unison = 3; s.uniDetune = 22; s.cutoff = 1100; s.res = 0.48f; s.fEnv = 3.0f; s.fDec = 0.16f; s.aAtk = 0.001f; s.aDec = 0.22f; s.aSus = 0.0f; s.arpMode = ArpDarkRnd; s.arpRate = 2; s.arpOctaves = 2; s.arpGate = 0.48f; s.dirtMode = Hard; s.drive = 0.50f; s.delayMix = 0.36f; s.reverbMix = 0.34f; });
        add ("Neuro Growl",      "Bass",  [] (auto& s) { s.wave1 = DarkTable; s.wave2 = Saw; s.oscMix = 0.50f; s.osc2Semi = 0; s.osc2Detune = 16; s.sub = 0.90f; s.fm = 0.85f; s.unison = 5; s.uniDetune = 30; s.fltMode = BandPass12; s.cutoff = 420; s.res = 0.68f; s.fltDrive = 0.70f; s.fEnv = 3.2f; s.lfo1Shape = LfoSaw; s.lfo1Rate = 1.8f; s.lfo1Filter = 1.6f; s.lfo2Rate = 0.9f; s.lfo2Morph = 0.85f; s.dirtMode = Fold; s.drive = 0.72f; s.voiceMode = Legato; s.glide = 0.07f; s.reverbMix = 0.08f; s.eqLow = 3.0f; });
        add ("Shadow Brass Hit", "Brass", [] (auto& s) { s.wave1 = DarkTable; s.wave2 = Saw; s.oscMix = 0.62f; s.osc2Semi = -12; s.sub = 0.85f; s.subOct = 1; s.unison = 7; s.uniDetune = 34; s.uniSpread = 0.95f; s.cutoff = 520; s.res = 0.28f; s.fltDrive = 0.55f; s.fEnv = 4.4f; s.fAtk = 0.015f; s.fDec = 0.55f; s.aAtk = 0.012f; s.aDec = 0.8f; s.aSus = 0.65f; s.aRel = 0.6f; s.drive = 0.75f; s.reverbMix = 0.38f; s.reverbSize = 4.2f; s.eqLow = 2.5f; });
        add ("Abyssal Pad",      "Pad",   [] (auto& s) { s.wave1 = DarkTable; s.wave2 = ChoirTable; s.oscMix = 0.52f; s.osc2Semi = 7; s.sub = 0.55f; s.unison = 7; s.uniDetune = 38; s.uniSpread = 1.0f; s.drift = 0.40f; s.cutoff = 620; s.res = 0.24f; s.fEnv = 1.8f; s.fAtk = 1.2f; s.aAtk = 1.1f; s.aDec = 2.2f; s.aSus = 0.9f; s.aRel = 3.2f; s.lfo1Rate = 0.18f; s.lfo1Filter = 0.9f; s.lfo2Rate = 0.25f; s.lfo2Morph = 0.75f; s.chorus = 0.72f; s.delayMix = 0.26f; s.reverbMix = 0.55f; s.reverbSize = 5.8f; });
        add ("UK Drill Pluck",   "Pluck", [] (auto& s) { s.wave1 = Pulse; s.wave2 = Tri; s.oscMix = 0.42f; s.osc2Semi = 12; s.morph = 0.22f; s.sub = 0.35f; s.unison = 3; s.uniDetune = 15; s.cutoff = 420; s.res = 0.36f; s.fEnv = 4.0f; s.fAtk = 0.001f; s.fDec = 0.16f; s.fSus = 0.02f; s.aAtk = 0.001f; s.aDec = 0.28f; s.aSus = 0.0f; s.aRel = 0.22f; s.drive = 0.48f; s.delayMix = 0.26f; s.delayTime = 0.28f; s.reverbMix = 0.28f; });
        add ("Detroit Acid 303", "Arp",   [] (auto& s) { s.wave1 = Saw; s.wave2 = Square; s.oscMix = 0.15f; s.osc2Semi = 0; s.sub = 0.35f; s.unison = 1; s.fltMode = AcidLp12; s.cutoff = 240; s.res = 0.84f; s.fltDrive = 0.65f; s.fEnv = 4.8f; s.fAtk = 0.001f; s.fDec = 0.18f; s.fSus = 0.05f; s.aAtk = 0.001f; s.aDec = 0.22f; s.aSus = 0.2f; s.arpMode = ArpUp; s.arpRate = 2; s.arpOctaves = 1; s.arpGate = 0.52f; s.dirtMode = Tube; s.drive = 0.68f; s.delayMix = 0.24f; s.reverbMix = 0.14f; });
        add ("Sub Zero 808",     "808",   [] (auto& s) { s.wave1 = Sine; s.wave2 = Sine; s.oscMix = 0.0f; s.sub = 1.0f; s.subWave = SubSine; s.unison = 1; s.uniDetune = 0; s.uniSpread = 0; s.cutoff = 380; s.res = 0.10f; s.fEnv = 0.8f; s.aAtk = 0.002f; s.aDec = 4.2f; s.aSus = 0.25f; s.aRel = 0.30f; s.pEnv = 14; s.pDec = 0.032f; s.dirtMode = Tube; s.drive = 0.38f; s.chorus = 0; s.reverbMix = 0; s.voiceMode = Legato; s.glide = 0.10f; s.eqLow = 3.0f; s.gainDb = -2.0f; });

        return out;
    }();
    return list;
}

inline ParamSnapshot randomizeDarkPatch (uint32_t seedVal)
{
    uint32_t st = seedVal == 0u ? 0x13579bdfu : seedVal;
    auto rnd = [&] () -> float
    {
        st = st * 1664525u + 1013904223u;
        return static_cast<float> ((st >> 8u) & 0xffffffu) / 16777216.0f;
    };

    const auto& all = getFactoryPresets();
    auto s = all[static_cast<size_t> (rnd() * static_cast<float> (all.size())) % all.size()].snap;
    s.wave1 = static_cast<int> (rnd() * 8.0f) % 8;
    s.wave2 = static_cast<int> (rnd() * 8.0f) % 8;
    s.oscMix = 0.15f + rnd() * 0.7f;
    s.morph = 0.12f + rnd() * 0.76f;
    s.fm = rnd() < 0.45f ? rnd() * 2.4f : 0.0f;
    s.ringMod = rnd() < 0.25f ? rnd() * 0.5f : 0.0f;
    s.unison = static_cast<float> (1 + (static_cast<int> (rnd() * 4.0f) * 2));
    s.uniDetune = 8.0f + rnd() * 34.0f;
    s.cutoff = 180.0f * std::pow (24.0f, rnd());
    s.res = 0.10f + rnd() * 0.62f;
    s.fltDrive = rnd() * 0.65f;
    s.fEnv = 0.5f + rnd() * 4.0f;
    s.dirtMode = static_cast<int> (rnd() * 4.0f) % 4;
    s.drive = 0.25f + rnd() * 0.60f;
    s.chorus = rnd() * 0.65f;
    s.delayMix = rnd() < 0.5f ? rnd() * 0.30f : 0.0f;
    s.reverbMix = 0.08f + rnd() * 0.38f;
    return s;
}
} // namespace abyss

