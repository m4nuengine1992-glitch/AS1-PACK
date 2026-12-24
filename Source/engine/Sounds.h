#pragma once

#include "Notes.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <map>
#include <memory>
#include <mutex>

/** A sample in memory, already at the output rate. Always stereo. */
using Sample = std::shared_ptr<const juce::AudioBuffer<float>>;

/** Loads samples and builds the factory sounds. Any thread except the audio thread. */
class SampleStore
{
public:
    static constexpr double maxSeconds = 300.0;

    static SampleStore& get();

    /** Null if the file is missing or unreadable. */
    Sample load (const juce::File&, double rate);
    Sample getBuiltIn (int index, double rate);

private:
    SampleStore()   { formats.registerBasicFormats(); }

    std::mutex lock;
    juce::AudioFormatManager formats;
    std::map<std::pair<juce::String, double>, std::weak_ptr<const juce::AudioBuffer<float>>> files;
    std::map<std::pair<int, double>, Sample> builtIns;
};

/** An instrument with all its samples loaded. Never changes, so any thread can play it. */
struct PlayableInstrument
{
    struct Zone
    {
        Sample sample;
        int start = 0, end = 0;     // frames
        int root = 60;
        float left = 1.0f, right = 1.0f, tune = 0.0f, attack = 0.0f, release = 0.0f;
        bool oneShot = true;
        int group = 0;
    };

    PlayableInstrument (const Instrument&, double rate);

    const Zone* findZone (int pitch) const noexcept;

    /** Frames a note sounds at most, from its start, when held for the given time. */
    juce::int64 getDuration (int pitch, juce::int64 heldFrames) const noexcept;

    /** Notes of the same group cut each other off. 0: no group. */
    int getGroup (int pitch) const noexcept;

    const Instrument::Type type;
    const double rate;
    std::vector<Zone> zones;        // drums: one per pad. sampler: one
    SynthPatch patch;
};

/** One sounding note. No locks, no allocation, and the result never depends on block sizes. */
class Voice
{
public:
    void start (const PlayableInstrument&, int pitch, float velocity) noexcept;
    void release() noexcept     { released = true; }
    void choke() noexcept       { choking = true; }
    void kill() noexcept        { active = false; }

    /** Adds to left/right. */
    void render (float* left, float* right, int numFrames) noexcept;

    bool isActive() const noexcept                              { return active; }
    bool isReleased() const noexcept                            { return released; }
    int getPitch() const noexcept                               { return pitch; }
    int getGroup() const noexcept                               { return group; }
    const PlayableInstrument* getInstrument() const noexcept    { return instrument; }

private:
    static constexpr int chokeFrames = 192, controlInterval = 16;

    void renderSample (float* left, float* right, int numFrames) noexcept;
    void renderSynth (float* left, float* right, int numFrames) noexcept;
    float nextChokeGain() noexcept;

    const PlayableInstrument* instrument = nullptr;
    const PlayableInstrument::Zone* zone = nullptr;
    bool active = false, released = false, choking = false;
    int pitch = 0, group = 0, chokeLeft = 0;
    float gain = 1.0f;

    // Sample
    double position = 0.0, ratio = 1.0;
    float level = 0.0f, attackStep = 1.0f, releaseFactor = 1.0f;
    bool attacking = false;

    // Synth, one pair of oscillators per side
    struct Side
    {
        double phase1 = 0.0, phase2 = 0.0;
        float low = 0.0f, band = 0.0f;
    };

    std::array<Side, 2> sides;
    int age = 0;
    float decayFactor = 1.0f, pitchLevel = 0.0f, pitchFactor = 1.0f, filterLevel = 0.0f, filterFactor = 1.0f;
    std::array<double, 2> step1 {}, step2 {};
    float g = 0.0f, k = 1.0f, driveGain = 1.0f, driveMakeUp = 1.0f;
    juce::uint32 noiseState = 1;
};
