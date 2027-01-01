#pragma once

#include "ReverbParams.h"
#include <functional>
#include <vector>

namespace finsta_reverb
{
struct Preset
{
    juce::String name;
    juce::String category;
    ParamSnapshot snap;
};

inline const std::vector<Preset>& getFactoryPresets()
{
    static const auto list = []
    {
        std::vector<Preset> out;
        auto add = [&] (const char* name, const char* cat, std::function<void (ParamSnapshot&)> fn)
        {
            ParamSnapshot s;
            fn (s);
            out.push_back ({ name, cat, s });
        };

        add ("Vocal Hall",        "Vocal",   [] (auto& s) { s.mode = Hall; s.decay = 2.6f; s.size = 1.05f; s.predelay = 28.0f; s.diffusion = 0.80f; s.erLevel = 0.42f; s.damp = 0.46f; s.lowCut = 180.0f; s.highCut = 8200.0f; s.modDepth = 0.38f; s.duck = 0.32f; s.width = 1.25f; s.mix = 0.32f; });
        add ("EMT Studio Plate",  "Vocal",   [] (auto& s) { s.mode = Plate; s.decay = 1.9f; s.size = 0.92f; s.predelay = 16.0f; s.diffusion = 0.92f; s.erLevel = 0.25f; s.damp = 0.30f; s.lowCut = 220.0f; s.highCut = 12000.0f; s.modDepth = 0.32f; s.duck = 0.20f; s.width = 1.30f; s.mix = 0.30f; });
        add ("Tight Drum Room",   "Drums",   [] (auto& s) { s.mode = Room; s.decay = 0.65f; s.size = 0.72f; s.predelay = 6.0f; s.diffusion = 0.65f; s.erLevel = 0.85f; s.damp = 0.50f; s.lowCut = 90.0f; s.highCut = 7500.0f; s.modDepth = 0.15f; s.width = 1.10f; s.mix = 0.28f; });
        add ("Cathedral Bloom",   "Epic",    [] (auto& s) { s.mode = Cathedral; s.decay = 6.4f; s.size = 1.45f; s.predelay = 48.0f; s.diffusion = 0.88f; s.erLevel = 0.50f; s.damp = 0.36f; s.lowCut = 140.0f; s.highCut = 10500.0f; s.modDepth = 0.52f; s.width = 1.45f; s.mix = 0.42f; });
        add ("Dark Trap Void",    "Dark",    [] (auto& s) { s.mode = DarkVoid; s.decay = 3.8f; s.size = 1.30f; s.predelay = 32.0f; s.diffusion = 0.86f; s.erLevel = 0.35f; s.damp = 0.72f; s.lowCut = 160.0f; s.highCut = 4200.0f; s.modDepth = 0.45f; s.duck = 0.28f; s.width = 1.35f; s.mix = 0.38f; });
        add ("Celestial Shimmer", "Shimmer", [] (auto& s) { s.mode = Shimmer; s.decay = 7.2f; s.size = 1.35f; s.predelay = 40.0f; s.diffusion = 0.90f; s.erLevel = 0.30f; s.damp = 0.28f; s.lowCut = 200.0f; s.highCut = 13500.0f; s.modDepth = 0.58f; s.shimmer = 0.62f; s.width = 1.55f; s.mix = 0.44f; });
        add ("Ducked Lead Hall",  "Vocal",   [] (auto& s) { s.mode = Hall; s.decay = 3.4f; s.size = 1.15f; s.predelay = 35.0f; s.diffusion = 0.82f; s.erLevel = 0.38f; s.damp = 0.44f; s.lowCut = 240.0f; s.highCut = 7800.0f; s.modDepth = 0.40f; s.duck = 0.68f; s.width = 1.30f; s.mix = 0.40f; });
        add ("Snare Abbey Plate", "Drums",   [] (auto& s) { s.mode = Plate; s.decay = 1.4f; s.size = 0.88f; s.predelay = 12.0f; s.diffusion = 0.94f; s.erLevel = 0.35f; s.damp = 0.24f; s.lowCut = 180.0f; s.highCut = 14000.0f; s.modDepth = 0.22f; s.width = 1.20f; s.mix = 0.36f; });
        add ("Wide Synth Wash",   "Synth",   [] (auto& s) { s.mode = Cathedral; s.decay = 5.2f; s.size = 1.28f; s.predelay = 24.0f; s.diffusion = 0.88f; s.erLevel = 0.40f; s.damp = 0.35f; s.lowCut = 130.0f; s.highCut = 11500.0f; s.modDepth = 0.65f; s.shimmer = 0.22f; s.width = 1.65f; s.mix = 0.45f; });
        add ("Subtle Glue Room",  "Room",    [] (auto& s) { s.mode = Room; s.decay = 0.45f; s.size = 0.62f; s.predelay = 4.0f; s.diffusion = 0.70f; s.erLevel = 0.78f; s.damp = 0.55f; s.lowCut = 120.0f; s.highCut = 6800.0f; s.modDepth = 0.12f; s.width = 1.05f; s.mix = 0.20f; });
        add ("Send 100% Hall",    "Send",    [] (auto& s) { s.mode = Hall; s.decay = 2.8f; s.size = 1.05f; s.predelay = 24.0f; s.diffusion = 0.80f; s.erLevel = 0.45f; s.damp = 0.45f; s.lowCut = 150.0f; s.highCut = 9000.0f; s.modDepth = 0.35f; s.width = 1.20f; s.mix = 1.0f; });
        add ("Infinite Freeze",   "Ambient", [] (auto& s) { s.mode = Shimmer; s.decay = 12.0f; s.size = 1.40f; s.predelay = 30.0f; s.diffusion = 0.92f; s.erLevel = 0.25f; s.damp = 0.32f; s.lowCut = 180.0f; s.highCut = 11000.0f; s.modDepth = 0.62f; s.shimmer = 0.38f; s.width = 1.60f; s.mix = 0.52f; });

        return out;
    }();
    return list;
}
} // namespace finsta_reverb

