#pragma once

#include <JuceHeader.h>
#include <vector>

namespace finsta_reverb
{
enum SpaceMode : int
{
    Hall = 0,
    Plate = 1,
    Room = 2,
    Cathedral = 3,
    DarkVoid = 4,
    Shimmer = 5
};

enum PreSync : int
{
    SyncFree = 0,
    Sync1_64 = 1,
    Sync1_32 = 2,
    Sync1_16 = 3,
    Sync1_8T = 4,
    Sync1_8  = 5
};

namespace ParamIDs
{
    inline constexpr const char* mode      = "mode";
    inline constexpr const char* decay     = "decay";
    inline constexpr const char* size      = "size";
    inline constexpr const char* predelay  = "predelay";
    inline constexpr const char* preSync   = "preSync";
    inline constexpr const char* diffusion = "diffusion";
    inline constexpr const char* erLevel   = "erLevel";
    inline constexpr const char* damp      = "damp";
    inline constexpr const char* lowCut    = "lowCut";
    inline constexpr const char* highCut   = "highCut";
    inline constexpr const char* modDepth  = "modDepth";
    inline constexpr const char* modRate   = "modRate";
    inline constexpr const char* shimmer   = "shimmer";
    inline constexpr const char* duck      = "duck";
    inline constexpr const char* width     = "width";
    inline constexpr const char* mix       = "mix";
    inline constexpr const char* outDb     = "outDb";
    inline constexpr const char* freeze    = "freeze";
}

struct ParamSnapshot
{
    int   mode      = Hall;
    int   preSync   = SyncFree;
    float decay     = 2.6f;     // seconds (0.15 .. 16.0)
    float size      = 1.0f;     // scale (0.4 .. 1.8)
    float predelay  = 22.0f;    // ms (0 .. 250)
    float diffusion = 0.78f;    // 0 .. 1
    float erLevel   = 0.45f;    // 0 .. 1
    float damp      = 0.42f;    // 0 .. 1
    float lowCut    = 110.0f;   // Hz (20 .. 1200)
    float highCut   = 9500.0f;  // Hz (1000 .. 20000)
    float modDepth  = 0.35f;    // 0 .. 1
    float modRate   = 0.45f;    // Hz (0.05 .. 4.0)
    float shimmer   = 0.0f;     // 0 .. 1
    float duck      = 0.0f;     // 0 .. 1
    float width     = 1.15f;    // 0 .. 2.0 (0..200%)
    float mix       = 0.35f;    // 0 .. 1
    float outDb     = 0.0f;     // -18 .. +12 dB
    bool  freeze    = false;
};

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

    addC (mode,      "Algorithm",  { "Hall", "Plate", "Room", "Cathedral", "Dark Void", "Shimmer" }, Hall);
    addF (decay,     "Decay",      skewedRange (0.15f, 16.0f, 2.5f), 2.6f, "s");
    addF (size,      "Size",       { 0.40f, 1.80f, 0.01f }, 1.0f);
    addF (predelay,  "Pre-Delay",  skewedRange (0.0f, 250.0f, 35.0f), 22.0f, "ms");
    addC (preSync,   "Pre-Sync",   { "Free", "1/64", "1/32", "1/16", "1/8 T", "1/8" }, SyncFree);
    addF (diffusion, "Diffusion",  { 0.0f, 1.0f, 0.005f }, 0.78f, "%");
    addF (erLevel,   "Early Refl", { 0.0f, 1.0f, 0.005f }, 0.45f, "%");
    addF (damp,      "Damping",    { 0.0f, 1.0f, 0.005f }, 0.42f, "%");
    addF (lowCut,    "Low Cut",    skewedRange (20.0f, 1200.0f, 160.0f), 110.0f, "Hz");
    addF (highCut,   "High Cut",   skewedRange (1000.0f, 20000.0f, 5500.0f), 9500.0f, "Hz");
    addF (modDepth,  "Mod Depth",  { 0.0f, 1.0f, 0.005f }, 0.35f, "%");
    addF (modRate,   "Mod Rate",   skewedRange (0.05f, 4.0f, 0.55f), 0.45f, "Hz");
    addF (shimmer,   "Shimmer",    { 0.0f, 1.0f, 0.005f }, 0.0f, "%");
    addF (duck,      "Ducking",    { 0.0f, 1.0f, 0.005f }, 0.0f, "%");
    addF (width,     "Width",      { 0.0f, 2.0f, 0.01f }, 1.15f, "%");
    addF (mix,       "Mix",        { 0.0f, 1.0f, 0.005f }, 0.35f, "%");
    addF (outDb,     "Output",     { -18.0f, 12.0f, 0.1f }, 0.0f, "dB");
    p.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID (freeze, 1), "Freeze", false));

    return { p.begin(), p.end() };
}
} // namespace finsta_reverb

