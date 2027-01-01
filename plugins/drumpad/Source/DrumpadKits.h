#pragma once

#include "DrumpadParams.h"
#include "DrumpadDsp.h"
#include <array>
#include <vector>

namespace finsta_drumpad
{
struct KitPreset
{
    juce::String name;
    juce::String category;
    std::array<int, kNumPads> sounds;
    MasterSnapshot master;
};

enum class MidiLayout : int { MpcC1 = 0, GmDrums = 1, MpcC2 = 2 };

inline std::array<int, kNumPads> getMidiLayoutNotes (MidiLayout layout)
{
    if (layout == MidiLayout::GmDrums)
        return { 36, 35, 38, 40, 39, 37, 42, 44, 46, 49, 41, 45, 48, 56, 51, 52 };
    if (layout == MidiLayout::MpcC2)
        return { 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63 };
    // Default MPC C1..D#2 (36..51)
    return { 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51 };
}

inline const std::vector<KitPreset>& getFactoryKits()
{
    static const auto kits = []
    {
        std::vector<KitPreset> out;
        auto add = [&] (const char* name, const char* cat, std::array<int, kNumPads> snd,
                        float punch, float clip, float verb, float dly)
        {
            MasterSnapshot m;
            m.busPunch = punch; m.busClip = clip; m.verbMix = verb; m.dlyMix = dly;
            out.push_back ({ name, cat, snd, m });
        };

        // Indices: 0-4 Kicks, 5-8 Snares, 9-10 Claps, 11-15 CH, 16-17 OH, 18-21 808, 22-29 Dusty Synths, 30-41 Analog
        add ("Trap 808",        "Hip-Hop", {  0,  1,  5,  9, 11, 14, 16, 17, 18, 19,  7, 10, 22, 28, 24, 41 }, 0.32f, 0.28f, 0.24f, 0.22f);
        add ("Boom Bap Dusty",  "Hip-Hop", {  4,  3,  6,  8,  7, 10, 15, 12, 17, 20, 24, 22, 28, 27, 39, 40 }, 0.42f, 0.35f, 0.30f, 0.20f);
        add ("UK Drill Dark",   "Drill",   {  2,  0,  5,  7,  9, 11, 12, 13, 16, 19, 21, 26, 29, 23, 34, 41 }, 0.36f, 0.34f, 0.26f, 0.28f);
        add ("Hard Punch",      "Urban",   { 31,  1,  5,  6,  9, 10, 11, 14, 16, 17, 30, 39, 40,  7, 28, 22 }, 0.48f, 0.40f, 0.22f, 0.16f);
        add ("Dirty Grit",      "Dark",    {  4,  3,  8,  6, 10, 21, 19, 15, 13, 17, 26, 25, 23, 27, 37, 38 }, 0.40f, 0.48f, 0.28f, 0.26f);
        add ("Lo-Fi Vinyl",     "Chill",   {  3, 32,  6,  7,  9, 12, 15, 38, 24, 27, 29, 25, 20, 39, 40, 35 }, 0.26f, 0.22f, 0.36f, 0.30f);
        add ("Club 909",        "Club",    { 31, 30, 34, 36,  9, 37, 14, 38, 16, 39, 40, 41, 35, 22, 28, 20 }, 0.38f, 0.30f, 0.24f, 0.22f);
        add ("Analog Synth 808","Analog",  { 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 18, 19, 20, 21 }, 0.34f, 0.26f, 0.22f, 0.20f);

        return out;
    }();
    return kits;
}
} // namespace finsta_drumpad

