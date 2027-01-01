#include "Sounds.h"
#include "OneShots.h"
#include "RecordedInstruments.h"
#include "StudioLibrary.h"
#include "FactoryDrums.h"
#include "Resampler.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr double pi = juce::MathConstants<double>::pi;
constexpr float silent = 1.0e-4f;

/** Factor per frame that takes a level down to -80 dB in the given time. */
float factorFor (double seconds, double rate)
{
    return (float) std::exp (std::log ((double) silent) / juce::jmax (1.0, seconds * rate));
}
}

//==============================================================================
const std::vector<SynthPatch::Parameter>& SynthPatch::getParameters()
{
    using P = SynthPatch;
    static const std::vector<Parameter> parameters
    {
        // Oscillators and filter: the left half of the editor
        { "wave1",       "Welle 1",        &P::wave1,       0, 3, 1.5f, 1 },
        { "wave2",       "Welle 2",        &P::wave2,       0, 3, 1.5f, 1 },
        { "mix",         "Mix 1/2",        &P::mix,         0, 1, 0.5f, 0 },
        { "tune2",       "Tonhöhe 2",      &P::tune2,       -24, 24, 0, 1 },
        { "fm",          "FM",             &P::fm,          0, 8, 2, 0 },
        { "spread",      "Breite",         &P::spread,      0, 50, 12, 0 },
        { "unison",      "Unison",         &P::unison,      1, 7, 4, 1 },
        { "detune",      "Verstimmung",    &P::detune,      0, 100, 25, 0 },
        { "noise",       "Rauschen",       &P::noise,       0, 1, 0.3f, 0 },
        { "sub",         "Sub",            &P::sub,         0, 1, 0.4f, 0 },
        { "cutoff",      "Filter",         &P::cutoff,      40, 16000, 1000, 0 },
        { "resonance",   "Resonanz",       &P::resonance,   0, 0.95f, 0.45f, 0 },
        { "filterEnv",   "Filter-Hüllk.",  &P::filterEnv,   0, 7, 3.5f, 0 },
        { "filterDecay", "Filter-Decay",   &P::filterDecay, 0.02f, 5, 0.5f, 0 },
        { "drive",       "Drive",          &P::drive,       0, 1, 0.4f, 0 },

        // How it moves: the right half
        { "attack",      "Attack",         &P::attack,      0.001f, 3, 0.2f, 0 },
        { "decay",       "Decay",          &P::decay,       0.02f, 8, 0.8f, 0 },
        { "sustain",     "Sustain",        &P::sustain,     0, 1, 0.5f, 0 },
        { "release",     "Release",        &P::release,     0.01f, 5, 0.5f, 0 },
        { "pitchEnv",    "Pitch-Hüllk.",   &P::pitchEnv,    0, 36, 12, 0 },
        { "pitchDecay",  "Pitch-Decay",    &P::pitchDecay,  0.01f, 1, 0.1f, 0 },
        { "filterVelocity", "Filter-Velocity", &P::filterVelocity, 0, 5, 2, 0 },
        { "mono",        "Einstimmig",     &P::mono,        0, 1, 0.5f, 1 },
        { "glide",       "Glide",          &P::glide,       0, 1, 0.15f, 0 },
        { "polyphony",   "Polyphonie",     &P::polyphony,   1, 48, 16, 1 },
        { "lfoRate",     "LFO-Rate",      &P::lfoRate,     0.05f, 20, 3, 0 },
        { "lfoSync",     "LFO im Takt",    &P::lfoSync,     0, (float) lfoBeats.size() - 1, 4, 1 },
        { "lfoPitch",    "LFO Tonhöhe",    &P::lfoPitch,    0, 12, 1, 0 },
        { "lfoFilter",   "LFO Filter",     &P::lfoFilter,   0, 5, 2, 0 },
        { "lfoVolume",   "LFO Lautst.",    &P::lfoVolume,   0, 1, 0.5f, 0 },
        { "volume",      "Lautstärke",     &P::volume,      -40, 6, -10, 0 }
    };
    return parameters;
}

const std::vector<std::pair<const char*, SynthPatch>>& SynthPatch::getPresets()
{
    //                       w1 w2 mix   t2  fm    spr noise cut   res   fenv fdec  att    dec   sus   rel   penv pdec  drive mono vol, glide uni det  rate sync lfo: pitch filter vol, sub velocity
    static const std::vector<std::pair<const char*, SynthPatch>> presets
    {
        { "808 Clean",     { 0, 0, 0,    0,  0,    0,  0,    2600, 0,    0,   0.3f, 0.001f, 4.0f, 0,    0.15f, 14, 0.05f, 0,     1, -4 } },
        { "808 Distorted", { 0, 0, 0,    0,  0,    0,  0,    1800, 0,    0,   0.3f, 0.001f, 4.5f, 0,    0.15f, 18, 0.05f, 0.9f,  1, -8 } },
        { "Analog Bass",   { 2, 3, 0.35f,-12,0,    2,  0,    260,  0.3f, 2.4f,0.35f,0.003f, 0.9f, 0.75f,0.12f, 0,  0.05f, 0,     1, -7,  0,     1, 20, 5, 0, 0, 0, 0,       0.7f, 1 } },
        { "Dark Bell",     { 0, 0, 0.12f,19, 1.5f, 2,  0,    3200, 0,    0.8f,1.2f, 0.001f, 4.5f, 0,    2.5f,  0,  0.05f, 0,     0, -9,  0,     1, 20, 5, 0, 0, 0, 0,       0.35f,1.5f } },
        { "Music Box",     { 0, 0, 0.1f, 24, 0.8f, 1,  0,    5000, 0,    0.6f,0.5f, 0.001f, 2.2f, 0,    1.4f,  0,  0.05f, 0,     0, -9,  0,     1, 20, 5, 0, 0, 0, 0,       0.15f,1.5f } },
        { "Dark Keys",     { 1, 0, 0.2f, 12, 0.6f, 2,  0,    700,  0.05f,2.2f,0.9f, 0.002f, 3.0f, 0.08f,0.45f, 0,  0.05f, 0,     0, -7,  0,     1, 20, 5, 0, 0, 0, 0,       0.3f, 2 } },
        { "Strings",       { 2, 2, 0.4f, 0,  0,    7,  0,    1500, 0,    0.7f,1.8f, 0.3f,   2.5f, 0.85f,0.8f,  0,  0.05f, 0,     0, -12, 0,     1, 20, 5, 0, 0, 0, 0,       0.15f,1 } },
        { "Cold Pad",      { 2, 1, 0.5f, -12,0,    6,  0,    600,  0.12f,1.0f,3.5f, 0.9f,   4.0f, 0.85f,2.0f,  0,  0.05f, 0,     0, -10, 0,     1, 20, 5, 0, 0, 0, 0,       0.2f, 1 } },
        { "Siren Lead",    { 3, 2, 0.4f, 0,  0,    4,  0,    1900, 0.2f, 1.2f,0.3f, 0.01f,  0.6f, 0.85f,0.2f,  0,  0.05f, 0,     1, -12, 0,     1, 20, 5, 0, 0, 0, 0,       0.3f, 1 } },
        { "Church Organ",  { 1, 0, 0.4f, 12, 0.5f, 1,  0,    4200, 0,    0,   0.3f, 0.03f,  1.0f, 1,    0.35f, 0,  0.05f, 0,     0, -11, 0,     1, 20, 5, 0, 0, 0, 0,       0.35f,0 } },
        { "808 Glide",     { 0, 0, 0,    0,  0,    0,  0,    2600, 0,    0,   0.3f, 0.001f, 5.0f, 0,    0.15f, 14, 0.05f, 0,     1, -5,  0.09f } },
        { "Wobble Bass",   { 2, 3, 0.35f,-12,0,    2,  0,    300,  0.5f, 0,   0.3f, 0.003f, 0.8f, 0.9f, 0.1f,  0,  0.05f, 0,     1, -8,  0.06f, 1, 20, 5, 4, 0, 2.4f, 0,    0.7f, 0 } },
        { "Supersaw",      { 2, 2, 0.35f,12, 0,    6,  0,    3600, 0.05f,0.9f,1.0f, 0.01f,  1.0f, 0.85f,0.4f,  0,  0.05f, 0,     0, -12, 0,     5, 24, 5, 0, 0, 0, 0,       0.25f,1 } },
        { "Vox Lead",      { 0, 1, 0.25f,12, 0,    1,  0.012f,1700,0.15f,0,   0.3f, 0.12f,  1.0f, 0.9f, 0.6f,  0,  0.05f, 0,     1, -9,  0.25f, 1, 20, 5.5f, 0, 0.3f, 0, 0,    0.2f, 1 } },
        { "Tape Keys",     { 1, 0, 0.3f, 12, 0.5f, 2,  0.015f,900, 0.05f,1.5f,0.8f, 0.004f, 2.5f, 0.2f, 0.5f,  0,  0.05f, 0,     0, -8,  0,     1, 20, 0.7f, 0, 0.3f, 0, 0,    0.3f, 1.5f } },
        { "Evil Reese",    { 2, 3, 0.55f,-12,0,    8,  0.02f, 520, 0.42f,2.6f,0.65f,0.008f, 2.2f, 0.9f, 0.25f, 0,  0.05f, 0.85f, 1, -10, 0.07f, 5, 34, 0.4f, 0, 0.1f, 0.8f, 0,  0.85f, 0.5f } },
        { "Screaming FM",  { 2, 1, 0.45f, 7, 3.8f, 3,  0.04f, 2400,0.55f,3.2f,0.35f,0.002f, 1.4f, 0.7f, 0.2f,  12, 0.04f, 0.95f, 1, -12, 0.04f, 3, 28, 6.0f, 0, 0.35f,0.5f, 0,  0.3f, 1.2f } },
        { "Drill Glide 808",{0, 0, 0.15f,-12,0.4f, 0,  0,     1100,0.12f,0.8f,0.22f,0.001f, 5.5f, 0.0f, 0.18f, 24, 0.04f, 0.95f, 1, -7,  0.14f, 1, 10, 0,    0, 0,    0,    0,  0.9f, 0 } },
        { "Horror Drone",  { 3, 2, 0.6f, -12,1.1f, 9,  0.08f, 440, 0.35f,1.4f,4.0f, 0.65f,  4.5f, 0.92f,2.8f,  0,  0.05f, 0.7f,  0, -13, 0,     5, 38, 0.25f,0, 0.45f,1.1f, 0,  0.65f, 0.5f } },
        { "Acid Filth",    { 2, 3, 0.4f,  0, 0.8f, 2,  0.01f, 380, 0.78f,4.2f,0.25f,0.001f, 0.9f, 0.72f,0.12f, 0,  0.05f, 0.92f, 1, -12, 0.05f, 1, 16, 4.0f, 1, 0,    1.4f, 0,  0.4f, 1.5f } },
        { "Rotten Brass",  { 2, 2, 0.65f,-12,0.3f, 7,  0.03f, 950, 0.28f,3.0f,0.55f,0.018f, 1.8f, 0.82f,0.32f, 5,  0.06f, 0.8f,  0, -13, 0,     7, 32, 0.6f, 0, 0.12f,0.3f, 0,  0.7f, 1.2f } }
    };
    return presets;
}

//==============================================================================
const char* Instrument::getKitName (int kit)
{
    static const char* names[] { "Punch", "Lo-Fi", "808", "ASIS", "Punch (alt)", "Lo-Fi (alt)", "808 (alt)" };
    return names[juce::jlimit (0, numKits + numOldKits - 1, kit)];
}

namespace
{
/** Projects store the number of a sound, so a number always stays the same sound. The kits drawn anew in 0.56
    got the numbers behind the first ones. */
constexpr std::array<int, Instrument::numKits + Instrument::numOldKits> kitNumbers { 4, 5, 6, 3, 0, 1, 2 };
}

Instrument Instrument::makeDrums (int kit)
{
    // In the order of the General MIDI drum map, so every pad controller fits.
    static const char* names[] { "Kick", "Rim", "Snare", "Clap", "Snare 2", "Low Tom", "Closed Hat", "Mid Tom",
                                 "Tight Hat", "High Tom", "Open Hat", "Bell", "808", "Crash", "Impact", "Noise" };
    Instrument result;
    result.type = Type::drums;

    for (int i = 0; i < numPads; ++i)
    {
        Pad pad;
        pad.name = names[i];
        pad.builtIn = kitNumbers[(size_t) juce::jlimit (0, numKits + numOldKits - 1, kit)] * numPads + i;
        pad.chokeGroup = i == 6 || i == 8 || i == 10 ? 1 : i == 12 ? 2 : 0;
        result.pads.push_back (pad);
    }

    return result;
}

Instrument Instrument::makeSampler (const Pad& pad)
{
    Instrument result;
    result.type = Type::sampler;
    auto& s = result.sampler;
    s.file = pad.file;
    s.builtIn = pad.builtIn;
    s.start = pad.start;
    s.end = pad.end;
    s.volume = pad.volume;
    s.tune = pad.tune;

    if (pad.builtIn < 0)
        return result;

    if (const auto* sound = OneShot::find (pad.builtIn))
    {
        s.root = sound->root;
        s.oneShot = ! sound->isTonal;
        s.mono = pad.chokeGroup == 2;       // 808
        return result;
    }

    // An 808 is a bass, and the bell has a pitch as well. Everything else sounds as it is on the middle C.
    const int kit = pad.builtIn / numPads, sound = pad.builtIn % numPads;
    const bool isBass = sound == 12;
    s.root = isBass ? (kit == 3 ? 28 : 29) : sound == 11 ? (kit == 3 ? 73 : 56) : 60;
    s.mono = isBass;
    s.oneShot = ! isBass;
    return result;
}

juce::String Instrument::getCurrentName (const juce::String& name)
{
    static constexpr std::pair<const char*, const char*> sounds[]
    {
        { "808 Bass", "808 Clean" }, { "808 verzerrt", "808 Distorted" }, { "Dreckiger Bass", "Analog Bass" }, { "Horror-Glocke", "Dark Bell" },
        { "Spieluhr", "Music Box" }, { "Düstere Tasten", "Dark Keys" }, { "Streicher", "Strings" }, { "Kalter Pad", "Cold Pad" },
        { "Sirenen-Lead", "Siren Lead" }, { "Kirchenorgel", "Church Organ" }, { "Wobble-Bass", "Wobble Bass" }, { "Säge-Wand", "Supersaw" },
        { "Geisterstimme", "Vox Lead" }, { "Kaputtes Band", "Tape Keys" },
        { "Tom tief", "Low Tom" }, { "Hi-Hat zu", "Closed Hat" }, { "Tom mittel", "Mid Tom" }, { "Hi-Hat kurz", "Tight Hat" },
        { "Tom hoch", "High Tom" }, { "Hi-Hat offen", "Open Hat" }, { "Glocke", "Bell" }, { "Einschlag", "Impact" }, { "Rauschen", "Noise" }
    };
    static constexpr std::pair<const char*, const char*> kits[] { { "Hart", "Punch" }, { "Dreckig", "Lo-Fi" }, { "808", "808" }, { "ASIS", "ASIS" } };

    for (const auto& [before, now] : sounds)
        if (name == juce::String::fromUTF8 (before))
            return now;

    for (const auto& [before, now] : kits)
    {
        if (name == before)
            return now;

        // One drum of a kit: "Hi-Hat zu Hart"
        if (name.endsWith (juce::String (" ") + before))
            return getCurrentName (name.dropLastCharacters ((int) std::strlen (before) + 1)) + " " + now;
    }

    return name;
}

juce::String Instrument::getSoundName() const
{
    if (type == Type::drums)
        return getKit() >= 0 ? juce::String ("Kit ") + getKitName (getKit()) : juce::String ("Eigenes Kit");

    if (type == Type::sampler)
        return sampler.studioInstrument.isNotEmpty() ? sampler.studioInstrument
             : RecordedInstrument::find (sampler.builtIn) != nullptr ? juce::String (RecordedInstrument::find (sampler.builtIn)->name)
             : OneShot::find (sampler.builtIn) != nullptr ? juce::String (OneShot::find (sampler.builtIn)->name)
             : sampler.builtIn >= 0 ? makeDrums (0).pads[(size_t) (sampler.builtIn % numPads)].name
             : sampler.file != juce::File() ? sampler.file.getFileNameWithoutExtension() : juce::String ("Sampler");

    if (type == Type::synth)
    {
        for (const auto& [name, patch] : SynthPatch::getPresets())
            if (patch == synth)
                return juce::String::fromUTF8 (name);

        return "Synth";
    }

    return {};
}

bool Instrument::isChopped() const
{
    return ! pads.empty() && pads.front().file != juce::File()
                         && std::all_of (pads.begin(), pads.end(), [this] (const auto& pad) { return pad.file == juce::File() || pad.file == pads.front().file; })
                         && std::none_of (pads.begin(), pads.end(), [] (const auto& pad) { return pad.builtIn >= 0; });
}

std::array<int, Instrument::numPads> Instrument::getPadOrder() const
{
    if (isChopped())
        return { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };

    return { 0, 12, 14, 15,     // kick, 808, impact, noise
             2, 4, 3, 1,        // snares, clap, rim
             6, 8, 10, 13,      // hats, crash
             5, 7, 9, 11 };     // toms, bell
}

bool Instrument::isPadHeard (int pad) const noexcept
{
    return juce::isPositiveAndBelow (pad, (int) pads.size()) && ! pads[(size_t) pad].mute
        && (pads[(size_t) pad].solo || std::none_of (pads.begin(), pads.end(), [] (const auto& p) { return p.solo; }));
}

int Instrument::getKit() const
{
    if ((int) pads.size() != numPads || pads.front().builtIn < 0)
        return -1;

    const int number = pads.front().builtIn / numPads;

    for (int i = 0; i < numPads; ++i)
        if (pads[(size_t) i].builtIn != number * numPads + i)
            return -1;

    const auto found = std::find (kitNumbers.begin(), kitNumbers.end(), number);
    return found != kitNumbers.end() ? (int) (found - kitNumbers.begin()) : -1;
}

//==============================================================================
namespace
{
/** The drums of ASIS: clean and dry, without any drive. Kick, snare, closed hat and 808 are its originals in
    the balance of its mixer. It has no others, so the rest are the same four recipes with other numbers. */
juce::AudioBuffer<float> makeAsisDrum (int pad, double rate)
{
    std::vector<double> out;
    juce::uint64 state = 0x9e3779b97f4a7c15ULL;
    const double step = 1.0 / rate;

    const auto prepare = [&] (double seconds) { out.assign ((size_t) (seconds * rate), 0.0); };
    const auto noise = [&]
    {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return (double) (juce::int32) (state >> 33) / 1073741824.0 - 1.0;
    };

    const auto addKick = [&] (double pitch, double bend, double fall, double fade, double click)
    {
        double phase = 0.0;

        for (size_t i = 0; i < out.size(); ++i)
        {
            const double t = (double) i * step;
            phase += pitch * (1.0 + bend * std::exp (-t * fall)) * step;
            const double tick = click * std::exp (-t * 600.0) * noise();
            out[i] += std::sin (2.0 * pi * phase) * std::exp (-t * fade) + tick;
        }
    };

    const auto addSnare = [&] (double pitch, double body, double bodyFade, double rattle, double rattleFade)
    {
        double phase = 0.0;

        for (size_t i = 0; i < out.size(); ++i)
        {
            const double t = (double) i * step;
            phase += pitch * step;
            out[i] += body * std::sin (2.0 * pi * phase) * std::exp (-t * bodyFade);
            out[i] += rattle * noise() * std::exp (-t * rattleFade);
        }
    };

    const auto addHat = [&] (double fade, double level = 1.0, double from = 0.0)
    {
        double last = 0.0;

        for (auto i = (size_t) (from * rate); i < out.size(); ++i)
        {
            const double now = noise();
            out[i] += level * (now - std::exchange (last, now)) * 0.5 * std::exp (-((double) i * step - from) * fade);
        }
    };

    double level = 0.8;

    switch (pad)
    {
        case 0:  prepare (0.6);  addKick (48.0, 2.2, 45.0, 9.0, 0.25); break;
        case 1:  prepare (0.12); addSnare (820.0, 0.8, 90.0, 0.3, 160.0); level = 0.6; break;
        case 2:  prepare (0.4);  addSnare (190.0, 0.45, 28.0, 0.55, 18.0); level = 0.7; break;
        case 3:  prepare (0.4);  for (const double at : { 0.0, 0.011, 0.022 }) addHat (140.0, 0.8, at);
                                 addHat (17.0, 1.0, 0.033); break;
        case 4:  prepare (0.6);  addSnare (150.0, 0.5, 18.0, 0.55, 10.0); level = 0.7; break;
        case 5:  prepare (0.8);  addKick (70.0, 0.9, 30.0, 7.0, 0.1); level = 0.7; break;
        case 6:  prepare (0.15); addHat (70.0); level = 0.5; break;
        case 7:  prepare (0.7);  addKick (105.0, 0.9, 30.0, 8.0, 0.1); level = 0.7; break;
        case 8:  prepare (0.08); addHat (160.0); level = 0.5; break;
        case 9:  prepare (0.6);  addKick (155.0, 0.9, 30.0, 9.0, 0.1); level = 0.7; break;
        case 10: prepare (0.6);  addHat (11.0); level = 0.45; break;
        case 11: prepare (0.7);  addKick (562.0, 0.0, 1.0, 11.0, 0.05); addKick (845.0, 0.0, 1.0, 14.0, 0.0); level = 0.3; break;
        case 12:
        {
            prepare (4.0);
            double phase = 0.0;

            for (size_t i = 0; i < out.size(); ++i)
            {
                const double t = (double) i * step;
                phase += 41.2 * (1.0 + 0.6 * std::exp (-t * 60.0)) * step;
                out[i] = std::tanh (1.4 * std::sin (2.0 * pi * phase)) * std::exp (-t * 2.4) * juce::jmin (1.0, t / 0.002);
            }

            level = 0.6;
            break;
        }
        case 13: prepare (2.2);  addHat (2.6); level = 0.45; break;
        case 14: prepare (2.0);  addKick (34.0, 3.0, 12.0, 2.4, 0.5); addSnare (60.0, 0.0, 1.0, 0.25, 7.0); level = 0.7; break;
        case 15: prepare (1.5);  addSnare (60.0, 0.0, 1.0, 0.8, 3.5); level = 0.5; break;
        default: prepare (0.1); break;
    }

    juce::AudioBuffer<float> result (2, (int) out.size());
    const double fade = 0.01 * rate;

    for (size_t i = 0; i < out.size(); ++i)
        for (int c = 0; c < 2; ++c)
            result.setSample (c, (int) i, (float) (out[i] * level * juce::jmin (1.0, (double) (out.size() - i) / fade)));

    return result;
}

/** Draws one factory drum. The first three kits are those up to 0.55. */
juce::AudioBuffer<float> makeBuiltIn (int index, double rate)
{
    const int kit = index / Instrument::numPads, pad = index % Instrument::numPads;

    if (kit == 3)
        return makeAsisDrum (pad, rate);

    if (kit > 3)
        return makeFactoryDrum (kit == 4 ? DrumStyle::hard : kit == 5 ? DrumStyle::dirty : DrumStyle::soft, pad, rate);

    const bool dirty = kit == 1, soft = kit == 2;
    juce::Random random (1000 + index);
    std::vector<float> out;

    const auto prepare = [&] (double seconds) { out.assign ((size_t) (seconds * rate), 0.0f); };
    const auto decay = [] (double t, double time) { return std::exp (-t / time); };

    // A sine that falls in pitch: kicks, toms, 808
    const auto addDrop = [&] (double high, double low, double fall, double time, double level)
    {
        double phase = 0.0;

        for (size_t i = 0; i < out.size(); ++i)
        {
            const double t = (double) i / rate;
            out[i] += (float) (level * std::sin (phase) * decay (t, time) * juce::jmin (1.0, t * 2000.0));
            phase += 2.0 * pi * (low + (high - low) * decay (t, fall)) / rate;
        }
    };

    // Noise between two frequencies
    const auto addNoise = [&] (double lowCut, double highCut, double time, double level, double start = 0.0)
    {
        const double a = 1.0 - std::exp (-2.0 * pi * juce::jmin (highCut, rate * 0.45) / rate), b = 1.0 - std::exp (-2.0 * pi * lowCut / rate);
        double smooth = 0.0, base1 = 0.0, base2 = 0.0;

        for (auto i = (size_t) (start * rate); i < out.size(); ++i)
        {
            const double t = (double) i / rate - start;
            smooth += a * (random.nextDouble() * 2.0 - 1.0 - smooth);
            base1 += b * (smooth - base1);
            const double high = smooth - base1;
            base2 += b * (high - base2);
            out[i] += (float) (level * (high - base2) * decay (t, time));
        }
    };

    // Six squares that do not fit together: metal
    const auto addMetal = [&] (double base, double lowCut, double time, double level)
    {
        static const double ratios[] { 1.0, 1.342, 1.2312, 1.6532, 1.9523, 2.1523 };
        const double b = 1.0 - std::exp (-2.0 * pi * lowCut / rate);
        double base1 = 0.0, base2 = 0.0;

        for (size_t i = 0; i < out.size(); ++i)
        {
            const double t = (double) i / rate;
            double sum = 0.0;

            for (const double ratio : ratios)
                sum += std::fmod (t * base * ratio, 1.0) < 0.5 ? 1.0 : -1.0;

            sum /= 6.0;
            base1 += b * (sum - base1);
            const double high = sum - base1;
            base2 += b * (high - base2);
            out[i] += (float) (level * (high - base2) * decay (t, time));
        }
    };

    double drive = dirty ? 3.0 : 1.4;

    switch (pad)
    {
        case 0:  prepare (soft ? 0.9 : 0.5);  addDrop (soft ? 160 : 320, soft ? 47 : 52, soft ? 0.03 : 0.022, soft ? 0.28 : 0.13, 1.0);
                 addNoise (1500, 7000, 0.004, soft ? 0.15 : 0.6); drive = soft ? 1.2 : dirty ? 5.0 : 2.4; break;
        case 1:  prepare (0.15);  addDrop (900, 820, 0.01, 0.018, 0.7); addNoise (1500, 6000, 0.012, 0.7); break;
        case 2:  prepare (0.45);  addDrop (soft ? 260 : 330, soft ? 170 : 185, 0.015, 0.07, 0.8); addNoise (700, 9000, soft ? 0.07 : 0.1, 1.1); break;
        case 3:  prepare (0.45);  for (const double at : { 0.0, 0.011, 0.023 }) addNoise (900, 5000, 0.006, 0.9, at);
                 addNoise (900, 5000, soft ? 0.12 : 0.08, 1.0, 0.034); break;
        case 4:  prepare (0.6);   addDrop (240, 140, 0.02, 0.1, 0.9); addNoise (400, 6000, 0.16, 1.2); drive *= 1.5; break;
        case 5:  prepare (0.7);   addDrop (150, 72, 0.05, 0.2, 1.0); addNoise (800, 4000, 0.006, 0.3); break;
        case 6:  prepare (0.12);  addMetal (soft ? 540 : 420, 7000, 0.022, 1.6); addNoise (7000, 16000, 0.018, 1.0); break;
        case 7:  prepare (0.6);   addDrop (220, 110, 0.05, 0.17, 1.0); addNoise (800, 4000, 0.006, 0.3); break;
        case 8:  prepare (0.07);  addMetal (soft ? 580 : 460, 8000, 0.01, 1.6); addNoise (8000, 16000, 0.009, 1.0); break;
        case 9:  prepare (0.5);   addDrop (320, 165, 0.05, 0.14, 1.0); addNoise (800, 4000, 0.006, 0.3); break;
        case 10: prepare (0.7);   addMetal (soft ? 540 : 420, 6500, 0.16, 1.5); addNoise (7000, 16000, 0.13, 0.9); break;
        case 11: prepare (2.5);   for (const double partial : { 1.0, 2.0, 2.4, 3.01, 4.2 })
                                      addDrop (207.65 * partial, 207.65 * partial, 1.0, 0.7 / std::sqrt (partial), 0.35 / partial);
                 drive = dirty ? 2.0 : 1.0; break;
        case 12: prepare (2.2);   addDrop (110, 43.65, 0.03, dirty ? 0.7 : 0.6, 1.0); drive = dirty ? 6.0 : soft ? 1.3 : 2.5; break;
        case 13: prepare (2.5);   addMetal (390, 4000, 0.55, 1.0); addNoise (4000, 15000, 0.6, 0.9); break;
        case 14: prepare (3.0);   addDrop (95, 31, 0.12, 0.8, 1.0); addNoise (30, 500, 0.7, 1.6); addNoise (500, 5000, 0.05, 0.6); drive *= 1.8; break;
        case 15: prepare (2.0);   addNoise (300, 7000, 0.6, 0.8);
                 for (auto& sample : out)
                     if (random.nextFloat() < 14.0 / rate)
                         sample += random.nextFloat() - 0.5f;
                 break;
        default: prepare (0.1); break;
    }

    // Drive, then level. The dirty kit also loses resolution, like an old sampler.
    float peak = 0.0f, held = 0.0f;
    double clock = 1.0;

    for (auto& x : out)
    {
        x = (float) std::tanh (x * drive);

        if (dirty)
        {
            if ((clock += 14000.0 / rate) >= 1.0)
            {
                clock -= 1.0;
                held = std::round (x * 100.0f) / 100.0f;
            }

            x = held;
        }

        peak = juce::jmax (peak, std::abs (x));
    }

    const float target = pad == 6 || pad == 8 || pad == 10 ? 0.45f : pad == 13 || pad == 15 ? 0.5f : 0.85f;
    const auto fade = (size_t) (0.01 * rate);
    juce::AudioBuffer<float> result (2, (int) out.size());

    for (size_t i = 0; i < out.size(); ++i)
    {
        const float end = juce::jmin (1.0f, (float) (out.size() - i) / (float) fade);

        for (int c = 0; c < 2; ++c)
            result.setSample (c, (int) i, out[i] * end * target / juce::jmax (0.001f, peak));
    }

    return result;
}
}

//==============================================================================
SampleStore& SampleStore::get()
{
    static SampleStore store;
    return store;
}

Sample SampleStore::getRecorded (int instrument, int key, double rate)
{
    const std::lock_guard guard (lock);
    auto& entry = recorded[{ instrument, key, rate }];

    if (auto existing = entry.lock())
        return existing;

    Sample result;
    juce::FlacAudioFormat format;

    if (auto stream = RecordedInstrument::open (instrument, key))
        result = read (std::unique_ptr<juce::AudioFormatReader> (format.createReaderFor (stream.release(), true)), rate, maxSeconds);

    entry = result;
    return result;
}

Sample SampleStore::getBuiltIn (int index, double rate)
{
    if (const auto* sound = RecordedInstrument::find (index))
    {
        // One of its keys stands for the whole
        const auto& keys = RecordedInstrument::getKeys (index - Instrument::firstRecorded);
        const auto key = std::lower_bound (keys.begin(), keys.end(), sound->middle);
        return getRecorded (index - Instrument::firstRecorded, key != keys.end() ? *key : keys.back(), rate);
    }

    const std::lock_guard guard (lock);
    auto& entry = builtIns[{ index, rate }];

    if (entry == nullptr && index >= Instrument::firstOneShot)
    {
        juce::WavAudioFormat format;

        if (auto stream = OneShot::open (index - Instrument::firstOneShot))
            entry = read (std::unique_ptr<juce::AudioFormatReader> (format.createReaderFor (stream.release(), true)), rate, maxSeconds);
    }
    else if (entry == nullptr)
    {
        entry = std::make_shared<const juce::AudioBuffer<float>> (makeBuiltIn (index, rate));
    }

    return entry;
}

Sample SampleStore::load (const juce::File& file, double rate)
{
    const std::lock_guard guard (lock);
    auto& entry = files[{ file.getFullPathName(), rate }];

    if (auto existing = entry.lock())
        return existing;

    const auto result = read (file, rate, maxSeconds);
    entry = result;
    return result;
}

Sample SampleStore::read (const juce::File& file, double rate, double limit)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    return read (std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (file)), rate, limit);
}

Sample SampleStore::read (std::unique_ptr<juce::AudioFormatReader> reader, double rate, double limit)
{
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->numChannels == 0 || reader->lengthInSamples <= 0)
        return nullptr;

    // Samples live in memory, so there has to be a limit. Five minutes are 115 MB.
    const auto sourceFrames = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * limit));
    const Resampler resampler (reader->sampleRate, rate);
    const int half = resampler.isPassThrough() ? 0 : resampler.getHalfWidth() + 1;
    juce::AudioBuffer<float> source (2, sourceFrames + 2 * half);
    reader->read (&source, 0, source.getNumSamples(), -half, true, true);

    if (resampler.isPassThrough())
        return std::make_shared<const juce::AudioBuffer<float>> (std::move (source));

    auto converted = std::make_shared<juce::AudioBuffer<float>> (2, (int) resampler.toOutputLength (sourceFrames));

    for (int i = 0; i < converted->getNumSamples(); ++i)
    {
        const auto [left, right] = resampler.interpolate (source.getReadPointer (0), source.getReadPointer (1), -half,
                                                          juce::jmin (resampler.toSourcePosition (i), (double) sourceFrames));
        converted->setSample (0, i, left);
        converted->setSample (1, i, right);
    }

    return converted;
}

//==============================================================================
PlayableInstrument::PlayableInstrument (const Instrument& instrument, double outputRate, double bpm)
    : type (instrument.type), rate (outputRate), patch (instrument.synth)
{
    const auto setRegion = [this] (Zone& zone, double start, double end)
    {
        const int length = zone.sample != nullptr ? zone.sample->getNumSamples() : 0;
        zone.start = juce::jlimit (0, length, juce::roundToInt (start * rate));
        zone.end = end > 0.0 ? juce::jlimit (zone.start, length, juce::roundToInt (end * rate)) : length;
    };

    if (type == Instrument::Type::synth)
    {
        glide = patch.glide >= 0.001f ? patch.glide : 0.0f;
        maxVoices = juce::jlimit (1, 48, juce::roundToInt (patch.polyphony));
        const double beats = SynthPatch::lfoBeats[(size_t) juce::jlimit (0, (int) SynthPatch::lfoBeats.size() - 1, juce::roundToInt (patch.lfoSync))];
        lfoStep = (beats > 0.0 ? bpm / 60.0 / beats : (double) patch.lfoRate) / rate;
    }
    else if (type == Instrument::Type::drums)
    {
        maxVoices = 24;
        for (int i = 0; i < (int) instrument.pads.size(); ++i)
        {
            const auto& pad = instrument.pads[(size_t) i];
            auto& zone = zones.emplace_back();

            // Without a sample it neither sounds nor cuts off others.
            if (! instrument.isPadHeard (i))
                continue;

            zone.sample = pad.builtIn >= 0 ? SampleStore::get().getBuiltIn (pad.builtIn, rate)
                        : pad.file != juce::File() ? SampleStore::get().load (pad.file, rate) : nullptr;
            setRegion (zone, pad.start, pad.end);
            const float gain = juce::Decibels::decibelsToGain (pad.volume, -60.0f);
            zone.left = gain * juce::jmin (1.0f, 1.0f - pad.pan);
            zone.right = gain * juce::jmin (1.0f, 1.0f + pad.pan);
            zone.tune = pad.tune;
            zone.group = pad.chokeGroup;
        }
    }
    else if (type == Instrument::Type::sampler)
    {
        const auto& s = instrument.sampler;
        glide = s.glide >= 0.001f ? s.glide : 0.0f;
        maxVoices = juce::jlimit (1, 48, s.polyphony);
        const auto addZone = [&] (Sample sample, int root) -> Zone&
        {
            auto& zone = zones.emplace_back();
            zone.sample = std::move (sample);
            setRegion (zone, s.start, s.end);
            zone.left = zone.right = juce::Decibels::decibelsToGain (s.volume, -60.0f);
            zone.root = root;
            zone.tune = s.tune;
            zone.attack = s.attack;
            zone.decay = s.decay;
            zone.sustain = s.sustain;
            zone.release = s.release;
            zone.oneShot = s.oneShot;
            zone.reverse = s.reverse;
            zone.group = s.mono || glides() ? 1 : 0;

            if (s.loop && ! zone.oneShot && zone.sample != nullptr && zone.end > zone.start)
            {
                const int lStart = s.loopStart > 0.0 ? juce::jlimit (zone.start, zone.end, juce::roundToInt (s.loopStart * rate)) : zone.start;
                const int lEnd = s.loopEnd > 0.0 ? juce::jlimit (lStart, zone.end, juce::roundToInt (s.loopEnd * rate)) : zone.end;

                if (lEnd - lStart >= 32)
                {
                    zone.loop = lStart;
                    zone.loopEnd = lEnd;
                }
            }

            return zone;
        };

        if (const auto* recorded = RecordedInstrument::find (s.builtIn))
        {
            const int index = s.builtIn - Instrument::firstRecorded;

            for (const int key : RecordedInstrument::getKeys (index))
            {
                // The root moves all keys together. At the middle C they are where they were recorded.
                auto& zone = addZone (SampleStore::get().getRecorded (index, key, rate), key + s.root - 60);
                const int from = juce::roundToInt (RecordedInstrument::loopStart * rate);

                if (recorded->isLooped && ! zone.oneShot && zone.sample != nullptr && zone.end == zone.sample->getNumSamples() && zone.start < from && from < zone.end)
                    zone.loop = from;
            }
        }
        else if (s.studioInstrument.isNotEmpty() && s.builtIn < 0 && s.file == juce::File())
        {
            auto diskZones = StudioLibrary::get().loadDiskZones (s.studioInstrument, s, rate);
            zones.insert (zones.end(),
                          std::make_move_iterator (diskZones.begin()),
                          std::make_move_iterator (diskZones.end()));
        }
        else
        {
            addZone (s.builtIn >= 0 ? SampleStore::get().getBuiltIn (s.builtIn, rate)
                   : s.file != juce::File() ? SampleStore::get().load (s.file, rate) : nullptr, s.root);
        }
    }
}

const PlayableInstrument::Zone* PlayableInstrument::findZone (int pitch) const noexcept
{
    int index = type == Instrument::Type::drums ? pitch - Instrument::firstPadNote : 0;

    // The nearest of the recorded keys
    if (type == Instrument::Type::sampler)
        for (int i = 1; i < (int) zones.size(); ++i)
            if (std::abs (zones[(size_t) i].root - pitch) < std::abs (zones[(size_t) index].root - pitch))
                index = i;

    if (! juce::isPositiveAndBelow (index, (int) zones.size()))
        return nullptr;

    const auto& zone = zones[(size_t) index];
    return zone.sample != nullptr && zone.end > zone.start ? &zone : nullptr;
}

int PlayableInstrument::getGroup (int pitch) const noexcept
{
    if (type == Instrument::Type::synth)
        return patch.mono >= 0.5f || glides() ? 1 : 0;

    const auto* zone = findZone (pitch);
    return zone != nullptr ? zone->group : 0;
}

juce::int64 PlayableInstrument::getDuration (int pitch, juce::int64 heldFrames) const noexcept
{
    if (type == Instrument::Type::synth)
    {
        const auto afterRelease = heldFrames + (juce::int64) (patch.release * rate) + 64;

        // Without sustain a note dies on its own.
        return patch.sustain <= silent ? juce::jmin (afterRelease, (juce::int64) ((patch.attack + patch.decay) * rate) + 64) : afterRelease;
    }

    const auto* zone = findZone (pitch);

    if (zone == nullptr)
        return 0;

    const auto getWhole = [&] (const Zone& z)
    {
        const double ratio = std::pow (2.0, ((type == Instrument::Type::drums ? 0 : pitch - z.root) + (double) z.tune) / 12.0);
        return (juce::int64) std::ceil ((z.end - z.start) / ratio) + 1;
    };
    auto whole = zone->loop >= 0 ? std::numeric_limits<juce::int64>::max() : getWhole (*zone);

    // A voice that slid here still plays the recording it began with.
    if (glides() && zone->loop < 0)
        for (const auto& other : zones)
            whole = juce::jmax (whole, getWhole (other));

    return zone->oneShot ? whole : juce::jmin (whole, heldFrames + (juce::int64) (zone->release * rate) + 64);
}

//==============================================================================
void Voice::start (const PlayableInstrument& newInstrument, int newPitch, float velocity) noexcept
{
    *this = Voice();
    instrument = &newInstrument;
    pitch = keys[0] = newPitch;
    numKeys = 1;
    group = newInstrument.getGroup (newPitch);
    chokeLeft = chokeFrames;
    gain = std::pow (juce::jlimit (0.0f, 1.0f, velocity), 1.5f);
    const double rate = newInstrument.rate;

    if (newInstrument.type == Instrument::Type::synth)
    {
        const auto& p = newInstrument.patch;
        gain *= juce::Decibels::decibelsToGain (p.volume);
        velocityShift = (double) p.filterVelocity * (juce::jlimit (0.0, 1.0, (double) velocity) - 1.0);
        attacking = true;
        attackStep = (float) (1.0 / juce::jmax (1.0, p.attack * rate));
        decayFactor = factorFor (p.decay, rate);
        releaseFactor = factorFor (p.release, rate);
        pitchLevel = p.pitchEnv;
        pitchFactor = std::pow (factorFor (p.pitchDecay * 9.0, rate), (float) controlInterval);
        filterLevel = 1.0f;
        filterFactor = std::pow (factorFor (p.filterDecay * 2.0, rate), (float) controlInterval);
        k = 2.0f * (1.0f - p.resonance);
        driveGain = 1.0f + p.drive * p.drive * 24.0f;
        driveMakeUp = 1.0f / std::tanh (driveGain);
        noiseState = 0x1234567u + (juce::uint32) newPitch * 7919u;
        sides[1].phase2 = 0.25; // a little width even without spread
        numExtras = juce::jlimit (0, maxExtra, juce::roundToInt (p.unison) - 1);
        float power = 1.0f;

        for (int i = 0; i < numExtras; ++i)
        {
            // Pairs around the first one: outer ones further off, one up and one down, one left and one right
            auto& extra = extras[(size_t) i];
            const double amount = (double) (i / 2 + 1) / (double) ((numExtras + 1) / 2);
            const bool up = i % 2 == 0;
            extra.detune = std::pow (2.0, (up ? 0.5 : -0.5) * amount * (double) p.detune / 1200.0);
            extra.phase1 = std::fmod ((i + 1) * 0.618034, 1.0);
            extra.phase2 = std::fmod ((i + 1) * 0.381966 + 0.1, 1.0);
            extra.left = up == (i / 2 % 2 == 0) ? 1.0f : 0.35f;
            extra.right = 1.35f - extra.left;
            power += (extra.left * extra.left + extra.right * extra.right) * 0.5f;
        }

        unisonGain = 1.0f / std::sqrt (power);
        active = true;
        return;
    }

    zone = newInstrument.findZone (newPitch);

    if (zone == nullptr)
        return;

    ratio = std::pow (2.0, ((newInstrument.type == Instrument::Type::drums ? 0 : newPitch - zone->root) + (double) zone->tune) / 12.0);
    position = zone->reverse ? (double) (zone->end - 1) : (double) zone->start;
    attacking = zone->attack > 0.0011f;
    level = attacking ? 0.0f : 1.0f;
    attackStep = (float) (1.0 / juce::jmax (1.0, zone->attack * rate));
    decayFactor = factorFor (zone->decay, rate);
    releaseFactor = factorFor (zone->release, rate);
    active = true;
}

void Voice::slideTo (int newPitch) noexcept
{
    if (numKeys == (int) keys.size())
    {
        std::copy (keys.begin() + 1, keys.end(), keys.begin());
        --numKeys;
    }

    keys[(size_t) numKeys++] = newPitch;
    aim();
}

void Voice::letGo (int key) noexcept
{
    for (int i = numKeys; --i >= 0;)
    {
        if (keys[(size_t) i] != key)
            continue;

        std::copy (keys.begin() + i + 1, keys.begin() + numKeys, keys.begin() + i);

        if (--numKeys == 0)
            released = true;
        else
            aim();

        return;
    }
}

void Voice::aim() noexcept
{
    const double target = keys[(size_t) numKeys - 1] - pitch;

    if (juce::exactlyEqual (target, bendTarget))
        return;

    bendTarget = target;
    glideLeft = juce::jmax (1, juce::roundToInt (instrument->glide * instrument->rate / controlInterval));
    bendStep = (bendTarget - bend) / glideLeft;
}

/** One control step. Returns true if the pitch moved. */
bool Voice::moveGlide() noexcept
{
    if (glideLeft == 0)
        return false;

    bend = --glideLeft == 0 ? bendTarget : bend + bendStep;
    return true;
}

void Voice::setWheels (float bendValue, float vibrato) noexcept
{
    wantedBend = bendValue;
    wantedVibrato = vibrato;

    if (age == 0)
    {
        bendNow = wantedBend;
        vibratoNow = wantedVibrato;
    }
}

/** One control step. Returns how far the pitch is off, in semitones. */
double Voice::moveWheels() noexcept
{
    if (wheels != nullptr)
    {
        const double time = wheelStart + (age - 1) / instrument->rate;
        bendNow = (*wheels)[bendWheel].getValue (time, 0.0f);
        vibratoNow = juce::jmax ((*wheels)[modulationWheel].getValue (time, 0.0f), (*wheels)[pressureWheel].getValue (time, 0.0f));
    }
    else
    {
        // A wheel sends steps, and they must not be heard as such.
        const auto approach = [] (float& now, float wanted) { now = std::abs (wanted - now) < 1.0e-4f ? wanted : now + (wanted - now) * 0.2f; };
        approach (bendNow, wantedBend);
        approach (vibratoNow, wantedVibrato);
    }

    vibratoPhase += vibratoRate * controlInterval / instrument->rate;
    vibratoPhase -= std::floor (vibratoPhase);
    return bendNow * bendRange + (vibratoNow > 0.0f ? vibratoNow * vibratoDepth * std::sin (2.0 * pi * vibratoPhase) : 0.0);
}

float Voice::nextChokeGain() noexcept
{
    if (! choking)
        return 1.0f;

    if (--chokeLeft <= 0)
        active = false;

    return (float) chokeLeft / (float) chokeFrames;
}

void Voice::render (float* left, float* right, int numFrames) noexcept
{
    if (! active)
        return;

    if (instrument->type == Instrument::Type::synth)
        renderSynth (left, right, numFrames);
    else
        renderSample (left, right, numFrames);
}

void Voice::renderSample (float* left, float* right, int numFrames) noexcept
{
    const float* in[] { zone->sample->getReadPointer (0), zone->sample->getReadPointer (1) };
    const bool wholeFile = zone->end == zone->sample->getNumSamples();
    const int loopEnd = (zone->loop >= 0 && zone->loopEnd > zone->loop && zone->loopEnd <= zone->end) ? zone->loopEnd : zone->end;
    const int loopLen = zone->loop >= 0 ? (loopEnd - zone->loop) : 0;
    float* out[] { left, right };
    const float sideGain[] { zone->left * gain, zone->right * gain };

    for (int i = 0; i < numFrames && active; ++i)
    {
        if (age++ % controlInterval == 0 && instrument->type != Instrument::Type::drums)
        {
            const bool glided = moveGlide();

            if (const double before = std::exchange (shift, moveWheels()); glided || ! juce::exactlyEqual (before, shift))
                ratio = std::pow (2.0, ((pitch - zone->root) + bend + shift + (double) zone->tune) / 12.0);
        }

        if (! zone->reverse)
        {
            if (loopLen > 0 && position >= loopEnd)
                position -= loopLen;

            if (position >= zone->end)
            {
                active = false;
                return;
            }
        }
        else
        {
            if (loopLen > 0 && position < zone->loop)
                position += loopLen;

            if (position < zone->start)
            {
                active = false;
                return;
            }
        }

        if (released && ! zone->oneShot)
            attacking = false;

        if (attacking)
        {
            if ((level += attackStep) >= 1.0f)
            {
                level = 1.0f;
                attacking = false;
            }
        }
        else if (released && ! zone->oneShot)
        {
            level *= releaseFactor;

            if (level < silent)
            {
                active = false;
                return;
            }
        }
        else if (! zone->oneShot && zone->sustain < 0.9999f)
        {
            level = zone->sustain + (level - zone->sustain) * decayFactor;

            if (level < silent && zone->sustain <= silent)
            {
                active = false;
                return;
            }
        }

        const int index = (int) std::floor (position);
        const auto t = (float) (position - index);
        const double remaining = zone->reverse ? (position - zone->start) : (zone->end - position);
        const double fadeLength = 96.0 * ratio;
        const float edge = (wholeFile && ! zone->reverse) || remaining >= fadeLength ? 1.0f : (float) juce::jmax (0.0, remaining / fadeLength);
        const float amount = level * edge * nextChokeGain();

        for (int side = 0; side < 2; ++side)
        {
            // Four-point Hermite. At whole positions it returns the sample itself.
            const auto at = [&] (int n)
            {
                if (loopLen > 0)
                {
                    if (! zone->reverse && n >= loopEnd)
                        n -= loopLen;
                    else if (zone->reverse && n < zone->loop)
                        n += loopLen;
                }

                return n >= zone->start && n < zone->end ? in[side][n] : 0.0f;
            };
            const float a = at (index - 1), b = at (index), c = at (index + 1), d = at (index + 2);
            const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
            out[side][i] += (((c3 * t + c2) * t + c1) * t + b) * amount * sideGain[side];
        }

        position += zone->reverse ? -ratio : ratio;
    }
}

int SamplerSettings::detectRootNote (const juce::AudioBuffer<float>& buffer, double sampleRate) noexcept
{
    if (sampleRate <= 0.0 || buffer.getNumSamples() < 512 || buffer.getNumChannels() <= 0)
        return 60;

    const int total = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();

    // Find peak to skip leading silence and analyze the steady tonal body
    float maxAbs = 0.0f;
    int peakPos = 0;
    const int scanLimit = juce::jmin (total, (int) (sampleRate * 1.5));

    for (int i = 0; i < scanLimit; ++i)
    {
        float v = 0.0f;
        for (int c = 0; c < numCh; ++c)
            v += std::abs (buffer.getSample (c, i));
        v /= (float) numCh;

        if (v > maxAbs)
        {
            maxAbs = v;
            peakPos = i;
        }
    }

    if (maxAbs < 1.0e-4f)
        return 60;

    const int minLag = juce::jmax (16, (int) std::floor (sampleRate / 2093.0));  // ~C7
    const int maxLag = juce::jmin (total / 2, (int) std::ceil (sampleRate / 32.7)); // ~C1
    const int window = juce::jmin (2048, total - maxLag - 1);

    if (window < 256 || maxLag <= minLag)
        return 60;

    const int start = juce::jlimit (0, juce::jmax (0, total - window - maxLag - 1), peakPos + juce::jmin (256, total / 20));

    std::vector<float> mono ((size_t) (window + maxLag), 0.0f);
    for (int i = 0; i < window + maxLag; ++i)
    {
        float sum = 0.0f;
        for (int c = 0; c < numCh; ++c)
            sum += buffer.getSample (c, start + i);
        mono[(size_t) i] = sum / (float) numCh;
    }

    // YIN difference & cumulative mean normalized difference function (CMND)
    std::vector<double> diff ((size_t) maxLag + 1, 0.0);
    std::vector<double> cmnd ((size_t) maxLag + 1, 1.0);
    double runningSum = 0.0;

    for (int tau = 1; tau <= maxLag; ++tau)
    {
        double sum = 0.0;
        for (int j = 0; j < window; ++j)
        {
            const double d = (double) mono[(size_t) j] - (double) mono[(size_t) (j + tau)];
            sum += d * d;
        }
        diff[(size_t) tau] = sum;
        runningSum += sum;
        cmnd[(size_t) tau] = runningSum > 1.0e-12 ? sum * (double) tau / runningSum : 1.0;
    }

    int bestTau = -1;
    constexpr double threshold = 0.16;

    for (int tau = minLag; tau < maxLag; ++tau)
    {
        if (cmnd[(size_t) tau] < threshold)
        {
            while (tau + 1 < maxLag && cmnd[(size_t) (tau + 1)] < cmnd[(size_t) tau])
                ++tau;
            bestTau = tau;
            break;
        }
    }

    if (bestTau < 0)
    {
        double bestVal = 0.45;
        for (int tau = minLag; tau < maxLag; ++tau)
            if (cmnd[(size_t) tau] < bestVal)
            {
                bestVal = cmnd[(size_t) tau];
                bestTau = tau;
            }
    }

    if (bestTau <= 0)
        return 60;

    // Parabolic interpolation around bestTau
    double betterTau = (double) bestTau;
    if (bestTau > minLag && bestTau + 1 <= maxLag)
    {
        const double s0 = cmnd[(size_t) (bestTau - 1)];
        const double s1 = cmnd[(size_t) bestTau];
        const double s2 = cmnd[(size_t) (bestTau + 1)];
        const double denom = 2.0 * (2.0 * s1 - s2 - s0);
        if (std::abs (denom) > 1.0e-12)
            betterTau += (s2 - s0) / denom;
    }

    if (betterTau <= 0.0)
        return 60;

    const double freq = sampleRate / betterTau;
    const int midiNote = juce::roundToInt (69.0 + 12.0 * std::log2 (freq / 440.0));
    return juce::jlimit (24, 96, midiNote);
}

namespace
{
/** Smooths the jump of a saw or square so it does not alias. */
double polyBlep (double phase, double step) noexcept
{
    if (phase < step)
    {
        const double t = phase / step;
        return t + t - t * t - 1.0;
    }

    if (phase > 1.0 - step)
    {
        const double t = (phase - 1.0) / step;
        return t * t + t + t + 1.0;
    }

    return 0.0;
}

double oscillator (int wave, double phase, double step) noexcept
{
    phase -= std::floor (phase);

    switch (wave)
    {
        case 1:  return 1.0 - 4.0 * std::abs (phase - 0.5);
        case 2:  return 2.0 * phase - 1.0 - polyBlep (phase, step);
        case 3:  return (phase < 0.5 ? 1.0 : -1.0) + polyBlep (phase, step) - polyBlep (std::fmod (phase + 0.5, 1.0), step);
        default: return std::sin (2.0 * pi * phase);
    }
}
}

void Voice::renderSynth (float* left, float* right, int numFrames) noexcept
{
    const auto& p = instrument->patch;
    const double rate = instrument->rate;
    const int wave1 = juce::roundToInt (p.wave1), wave2 = juce::roundToInt (p.wave2);
    float* out[] { left, right };

    for (int i = 0; i < numFrames && active; ++i)
    {
        if (age++ % controlInterval == 0)
        {
            moveGlide();
            shift = moveWheels();
            const double lfo = std::sin (2.0 * pi * lfoPhase);
            lfoPhase += instrument->lfoStep * controlInterval;
            lfoPhase -= std::floor (lfoPhase);
            const double base = 440.0 * std::pow (2.0, (pitch - 69 + bend + shift + lfo * (double) p.lfoPitch + (double) pitchLevel) / 12.0);

            if (p.lfoVolume > 0.0f)
            {
                const float target = 1.0f - p.lfoVolume * (0.5f - 0.5f * (float) lfo);
                lfoGain = age == 1 ? target : lfoGain;
                lfoGainStep = (target - lfoGain) / (float) controlInterval;
            }

            extraStep1 = base / rate;
            extraStep2 = extraStep1 * (numExtras > 0 ? std::pow (2.0, (double) p.tune2 / 12.0) : 1.0);

            for (size_t side = 0; side < 2; ++side)
            {
                const double detune = std::pow (2.0, (side == 0 ? 0.5 : -0.5) * (double) p.spread / 1200.0);
                step1[side] = juce::jmin (0.45, base * detune / rate);
                step2[side] = juce::jmin (0.45, base / detune * std::pow (2.0, (double) p.tune2 / 12.0) / rate);
            }

            const double frequency = juce::jlimit (20.0, rate * 0.45, (double) p.cutoff * std::pow (2.0, (double) (p.filterEnv * filterLevel) + velocityShift + lfo * (double) p.lfoFilter));
            g = (float) std::tan (pi * frequency / rate);
            pitchLevel *= pitchFactor;
            filterLevel *= filterFactor;
        }

        if (attacking && ! released)
        {
            if ((level += attackStep) >= 1.0f)
            {
                level = 1.0f;
                attacking = false;
            }
        }
        else if (released)
        {
            level *= releaseFactor;
        }
        else
        {
            level = p.sustain + (level - p.sustain) * decayFactor;
        }

        if (level < silent && (released || ! attacking) && (released || p.sustain <= silent))
        {
            active = false;
            return;
        }

        noiseState = noiseState * 1664525u + 1013904223u;
        const float hiss = p.noise * ((float) (noiseState >> 8) / 8388608.0f - 1.0f);
        const float amount = level * gain * lfoGain * nextChokeGain();
        lfoGain += lfoGainStep;
        float unison[2] {}, deep = 0.0f;

        if (p.sub > 0.0f)
        {
            deep = p.sub * (float) std::sin (2.0 * pi * subPhase);
            subPhase += extraStep1 * 0.5;
            subPhase -= std::floor (subPhase);
        }

        for (int n = 0; n < numExtras; ++n)
        {
            auto& e = extras[(size_t) n];
            const double first = juce::jmin (0.45, extraStep1 * e.detune), other = juce::jmin (0.45, extraStep2 * e.detune);
            const double second = oscillator (wave2, e.phase2, other);
            const double modulation = p.fm > 0.0f ? (double) (p.fm * level) * second / (2.0 * pi) : 0.0;
            const auto sum = (float) (oscillator (wave1, e.phase1 + modulation, first) * (1.0 - (double) p.mix) + second * (double) p.mix);
            unison[0] += sum * e.left;
            unison[1] += sum * e.right;
            e.phase1 += first;
            e.phase2 += other;
            e.phase1 -= std::floor (e.phase1);
            e.phase2 -= std::floor (e.phase2);
        }

        for (size_t side = 0; side < 2; ++side)
        {
            auto& s = sides[side];
            const double second = oscillator (wave2, s.phase2, step2[side]);

            // FM fades with the note, that is what makes it sound struck.
            const double modulation = p.fm > 0.0f ? (double) (p.fm * level) * second / (2.0 * pi) : 0.0;
            const double first = oscillator (wave1, s.phase1 + modulation, step1[side]);
            const float x = ((float) (first * (1.0 - (double) p.mix) + second * (double) p.mix) + unison[side]) * unisonGain + hiss + deep;

            s.phase1 += step1[side];
            s.phase2 += step2[side];
            s.phase1 -= std::floor (s.phase1);
            s.phase2 -= std::floor (s.phase2);

            // State variable low-pass (trapezoidal)
            const float high = (x - (k + g) * s.band - s.low) / (1.0f + g * (g + k));
            const float band = g * high + s.band;
            const float low = g * band + s.low;
            s.band = g * high + band;
            s.low = g * band + low;

            out[side][i] += (p.drive > 0.0f ? std::tanh (low * driveGain) * driveMakeUp : low) * amount;
        }
    }
}
