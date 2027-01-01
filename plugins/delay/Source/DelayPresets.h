#pragma once

#include "DelayParams.h"
#include <functional>
#include <vector>

namespace finsta_delay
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

        add ("Vocal 1/8D Ping-Pong", "Vocal",   [] (auto& s) { s.engine = Tape; s.routing = PingPong; s.sync = true; s.divL = 5; s.feedback = 0.40f; s.drive = 0.28f; s.lowCut = 240.0f; s.highCut = 4200.0f; s.modDepth = 0.24f; s.duck = 0.45f; s.width = 1.30f; s.mix = 0.34f; });
        add ("Space Echo Tape",      "Tape",    [] (auto& s) { s.engine = Tape; s.routing = Stereo; s.sync = true; s.divL = 7; s.lrOffset = 6.0f; s.feedback = 0.56f; s.drive = 0.58f; s.lowCut = 180.0f; s.highCut = 3600.0f; s.modDepth = 0.48f; s.modRate = 0.55f; s.duck = 0.18f; s.width = 1.25f; s.mix = 0.38f; });
        add ("Dark BBD Dub",         "Analog",  [] (auto& s) { s.engine = AnalogBbd; s.routing = PingPong; s.sync = true; s.divL = 7; s.feedback = 0.64f; s.drive = 0.46f; s.lowCut = 160.0f; s.highCut = 2600.0f; s.modDepth = 0.35f; s.duck = 0.25f; s.width = 1.35f; s.mix = 0.40f; });
        add ("Slapback Studio",      "Vocal",   [] (auto& s) { s.engine = Tape; s.routing = Stereo; s.sync = false; s.timeMs = 98.0f; s.lrOffset = 12.0f; s.feedback = 0.14f; s.drive = 0.35f; s.lowCut = 220.0f; s.highCut = 5200.0f; s.modDepth = 0.18f; s.duck = 0.0f; s.width = 1.20f; s.mix = 0.30f; });
        add ("Ducked Trap Throw",    "Vocal",   [] (auto& s) { s.engine = Digital; s.routing = PingPong; s.sync = true; s.divL = 7; s.feedback = 0.52f; s.drive = 0.18f; s.lowCut = 300.0f; s.highCut = 4800.0f; s.modDepth = 0.15f; s.duck = 0.78f; s.width = 1.40f; s.mix = 0.44f; });
        add ("Dual 1/8 + 1/4",       "Rhythm",  [] (auto& s) { s.engine = Digital; s.routing = DualTap; s.sync = true; s.divL = 4; s.divR = 7; s.feedback = 0.46f; s.drive = 0.15f; s.lowCut = 180.0f; s.highCut = 7500.0f; s.modDepth = 0.16f; s.duck = 0.25f; s.width = 1.30f; s.mix = 0.36f; });
        add ("Lo-Fi Radio Echo",     "Lo-Fi",   [] (auto& s) { s.engine = LoFi; s.routing = PingPong; s.sync = true; s.divL = 5; s.feedback = 0.54f; s.drive = 0.65f; s.lowCut = 420.0f; s.highCut = 2800.0f; s.modDepth = 0.52f; s.modRate = 1.2f; s.duck = 0.22f; s.width = 1.20f; s.mix = 0.38f; });
        add ("Cloud Diffusion Tail", "Ambient", [] (auto& s) { s.engine = Diffuse; s.routing = WideMs; s.sync = true; s.divL = 8; s.feedback = 0.66f; s.drive = 0.22f; s.lowCut = 160.0f; s.highCut = 6200.0f; s.modDepth = 0.45f; s.diffusion = 0.78f; s.duck = 0.20f; s.width = 1.60f; s.mix = 0.42f; });
        add ("Wide Haas Doubler",    "Width",   [] (auto& s) { s.engine = Digital; s.routing = Stereo; s.sync = false; s.timeMs = 18.0f; s.lrOffset = 42.0f; s.feedback = 0.04f; s.drive = 0.10f; s.lowCut = 180.0f; s.highCut = 12000.0f; s.modDepth = 0.20f; s.duck = 0.0f; s.width = 1.50f; s.mix = 0.32f; });
        add ("Triplet Bounce",       "Rhythm",  [] (auto& s) { s.engine = Tape; s.routing = PingPong; s.sync = true; s.divL = 3; s.feedback = 0.44f; s.drive = 0.30f; s.lowCut = 200.0f; s.highCut = 5000.0f; s.modDepth = 0.20f; s.duck = 0.32f; s.width = 1.25f; s.mix = 0.34f; });
        add ("Send 100% 1/4 Echo",   "Send",    [] (auto& s) { s.engine = Tape; s.routing = PingPong; s.sync = true; s.divL = 7; s.feedback = 0.44f; s.drive = 0.25f; s.lowCut = 200.0f; s.highCut = 4800.0f; s.modDepth = 0.20f; s.duck = 0.0f; s.width = 1.20f; s.mix = 1.0f; });
        add ("Dub Self-Oscillator",  "FX",      [] (auto& s) { s.engine = Tape; s.routing = PingPong; s.sync = true; s.divL = 5; s.feedback = 0.94f; s.drive = 0.72f; s.lowCut = 260.0f; s.highCut = 3200.0f; s.modDepth = 0.55f; s.diffusion = 0.28f; s.duck = 0.35f; s.width = 1.40f; s.mix = 0.45f; });

        return out;
    }();
    return list;
}
} // namespace finsta_delay

