#pragma once

#include <JuceHeader.h>
#include <vector>

namespace finsta_delay
{
enum DelayEngineMode : int
{
    Digital = 0,
    Tape = 1,
    AnalogBbd = 2,
    LoFi = 3,
    Diffuse = 4
};

enum RoutingMode : int
{
    Stereo = 0,
    PingPong = 1,
    DualTap = 2,
    WideMs = 3
};

namespace ParamIDs
{
    inline constexpr const char* engine    = "engine";
    inline constexpr const char* routing   = "routing";
    inline constexpr const char* sync      = "sync";
    inline constexpr const char* hold      = "hold";
    inline constexpr const char* divL      = "divL";
    inline constexpr const char* divR      = "divR";
    inline constexpr const char* timeMs    = "timeMs";
    inline constexpr const char* lrOffset  = "lrOffset";
    inline constexpr const char* feedback  = "feedback";
    inline constexpr const char* drive     = "drive";
    inline constexpr const char* lowCut    = "lowCut";
    inline constexpr const char* highCut   = "highCut";
    inline constexpr const char* modDepth  = "modDepth";
    inline constexpr const char* modRate   = "modRate";
    inline constexpr const char* diffusion = "diffusion";
    inline constexpr const char* duck      = "duck";
    inline constexpr const char* width     = "width";
    inline constexpr const char* mix       = "mix";
    inline constexpr const char* outDb     = "outDb";
}

struct ParamSnapshot
{
    int   engine    = Tape;
    int   routing   = PingPong;
    bool  sync      = true;
    bool  hold      = false;
    int   divL      = 5;       // 1/8 D
    int   divR      = 5;       // 1/8 D
    float timeMs    = 375.0f;  // 1 .. 2500 ms
    float lrOffset  = 0.0f;    // -50 .. +50 %
    float feedback  = 0.42f;   // 0 .. 1.08 (self-oscillation protected)
    float drive     = 0.25f;   // 0 .. 1
    float lowCut    = 150.0f;  // 20 .. 1500 Hz
    float highCut   = 4800.0f; // 600 .. 18000 Hz
    float modDepth  = 0.22f;   // 0 .. 1
    float modRate   = 0.65f;   // 0.05 .. 6.0 Hz
    float diffusion = 0.0f;    // 0 .. 1
    float duck      = 0.20f;   // 0 .. 1
    float width     = 1.15f;   // 0 .. 2.0
    float mix       = 0.34f;   // 0 .. 1
    float outDb     = 0.0f;    // -18 .. +12 dB
};

inline juce::StringArray getDivisions()
{
    return { "1/32", "1/16", "1/16 D", "1/8 T", "1/8", "1/8 D", "1/4 T", "1/4", "1/4 D", "1/2", "1/1" };
}

inline double divisionToBeats (int idx) noexcept
{
    static constexpr double kBeats[11] {
        0.125, 0.25, 0.375, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0, 4.0
    };
    return kBeats[juce::jlimit (0, 10, idx)];
}

inline juce::NormalisableRange<float> skewedRange (float lo, float hi, float mid)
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

    addC (engine,    "Character", { "Digital", "Tape", "BBD Analog", "Lo-Fi", "Diffuse" }, Tape);
    addC (routing,   "Routing",   { "Stereo", "Ping-Pong", "Dual Tap", "Wide M/S" }, PingPong);
    p.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID (sync, 1), "Tempo Sync", true));
    p.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID (hold, 1), "Freeze Hold", false));
    addC (divL,      "Time L",    getDivisions(), 5);
    addC (divR,      "Time R",    getDivisions(), 5);
    addF (timeMs,    "Free ms",   skewedRange (1.0f, 2500.0f, 320.0f), 375.0f, "ms");
    addF (lrOffset,  "L/R Swing", { -50.0f, 50.0f, 0.5f }, 0.0f, "%");
    addF (feedback,  "Feedback",  { 0.0f, 1.08f, 0.005f }, 0.42f, "%");
    addF (drive,     "Saturation",{ 0.0f, 1.0f, 0.005f }, 0.25f, "%");
    addF (lowCut,    "Low Cut",   skewedRange (20.0f, 1500.0f, 180.0f), 150.0f, "Hz");
    addF (highCut,   "High Cut",  skewedRange (600.0f, 18000.0f, 3800.0f), 4800.0f, "Hz");
    addF (modDepth,  "Wow / Mod", { 0.0f, 1.0f, 0.005f }, 0.22f, "%");
    addF (modRate,   "Mod Rate",  skewedRange (0.05f, 6.0f, 0.8f), 0.65f, "Hz");
    addF (diffusion, "Diffusion", { 0.0f, 1.0f, 0.005f }, 0.0f, "%");
    addF (duck,      "Ducking",   { 0.0f, 1.0f, 0.005f }, 0.20f, "%");
    addF (width,     "Width",     { 0.0f, 2.0f, 0.01f }, 1.15f, "%");
    addF (mix,       "Mix",       { 0.0f, 1.0f, 0.005f }, 0.34f, "%");
    addF (outDb,     "Output",    { -18.0f, 12.0f, 0.1f }, 0.0f, "dB");

    return { p.begin(), p.end() };
}
} // namespace finsta_delay

