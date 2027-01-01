#pragma once

#include "Song.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <map>
#include <memory>
#include <mutex>
#include <tuple>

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
    /** Reads a file without keeping it. Null if that does not work. */
    static Sample read (const juce::File&, double rate, double maxSeconds);
    static Sample read (std::unique_ptr<juce::AudioFormatReader>, double rate, double maxSeconds);

    Sample getBuiltIn (int index, double rate);

    /** One recorded key of a RecordedInstrument, kept while someone plays it. */
    Sample getRecorded (int instrument, int key, double rate);

private:
    SampleStore() = default;

    std::mutex lock;
    std::map<std::pair<juce::String, double>, std::weak_ptr<const juce::AudioBuffer<float>>> files;
    std::map<std::pair<int, double>, Sample> builtIns;
    std::map<std::tuple<int, int, double>, std::weak_ptr<const juce::AudioBuffer<float>>> recorded;
};

/** An instrument with all its samples loaded. Never changes, so any thread can play it. */
struct PlayableInstrument
{
    struct Zone
    {
        Sample sample;
        int start = 0, end = 0;     // frames
        int loop = -1;              // while held it goes on from here at loopEnd (or end). -1: it does not
        int loopEnd = -1;           // -1: end of zone
        int root = 60;
        float left = 1.0f, right = 1.0f, tune = 0.0f, attack = 0.0f, decay = 0.4f, sustain = 1.0f, release = 0.0f;
        bool oneShot = true;
        bool reverse = false;
        int group = 0;
    };

    PlayableInstrument (const Instrument&, double rate, double bpm = 120.0);

    const Zone* findZone (int pitch) const noexcept;

    /** A note that starts while another is held takes over its voice and slides. */
    bool glides() const noexcept    { return glide > 0.0f; }

    /** Frames a note sounds at most, from its start, when held for the given time. */
    juce::int64 getDuration (int pitch, juce::int64 heldFrames) const noexcept;

    /** Notes of the same group cut each other off. 0: no group. */
    int getGroup (int pitch) const noexcept;

    const Instrument::Type type;
    const double rate;
    std::vector<Zone> zones;        // drums: one per pad. sampler: one, or one per recorded key, from low to high
    SynthPatch patch;
    float glide = 0.0f;             // seconds
    double lfoStep = 0.0;           // turns per frame
    int maxVoices = 16;             // configurable polyphony (1..48)
};

/** One sounding note. No locks, no allocation, and the result never depends on block sizes. */
class Voice
{
public:
    void start (const PlayableInstrument&, int pitch, float velocity) noexcept;
    void release() noexcept     { released = true; numKeys = 0; }

    /** True if a second key can take over this voice. The same key again is a new hit. */
    bool canSlideTo (int newPitch) const noexcept   { return active && ! released && ! choking && numKeys > 0 && keys[(size_t) numKeys - 1] != newPitch; }
    void slideTo (int newPitch) noexcept;

    /** A key goes up. The voice slides back to the key still held, or is released with the last one. */
    void letGo (int key) noexcept;
    void choke() noexcept       { choking = true; }
    void kill() noexcept        { active = false; }

    /** Pitch bend and vibrato, for a note of a song. Its first frame is at a time of the curves, which have to stay. */
    void follow (const WheelCurves* curves, double startSeconds) noexcept   { wheels = curves; wheelStart = startSeconds; }

    /** The same for a note played live. */
    void setWheels (float bend, float vibrato) noexcept;

    static constexpr double bendRange = 2.0, vibratoDepth = 0.5, vibratoRate = 5.5;     // semitones, Hz
    static constexpr double lowest = bendRange + vibratoDepth;                          // semitones below the written note at most

    /** Adds to left/right. */
    void render (float* left, float* right, int numFrames) noexcept;

    bool isActive() const noexcept                              { return active; }
    bool isReleased() const noexcept                            { return released; }
    bool isChoking() const noexcept                             { return choking; }
    int getAge() const noexcept                                 { return age; }
    int getGroup() const noexcept                               { return group; }
    const PlayableInstrument* getInstrument() const noexcept    { return instrument; }

private:
    static constexpr int chokeFrames = 192, controlInterval = 16;

    void renderSample (float* left, float* right, int numFrames) noexcept;
    void renderSynth (float* left, float* right, int numFrames) noexcept;
    float nextChokeGain() noexcept;
    void aim() noexcept;
    bool moveGlide() noexcept;
    double moveWheels() noexcept;

    const PlayableInstrument* instrument = nullptr;
    const PlayableInstrument::Zone* zone = nullptr;
    bool active = false, released = false, choking = false;
    int pitch = 0, group = 0, chokeLeft = 0;
    float gain = 1.0f;

    // Glide, in semitones from the pitch it started with
    std::array<int, 8> keys {};
    int numKeys = 0, glideLeft = 0;
    double bend = 0.0, bendTarget = 0.0, bendStep = 0.0;

    // Wheels
    const WheelCurves* wheels = nullptr;
    double wheelStart = 0.0, vibratoPhase = 0.0, shift = 0.0;   // semitones
    float wantedBend = 0.0f, wantedVibrato = 0.0f, bendNow = 0.0f, vibratoNow = 0.0f;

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

    // Unison: pairs of oscillators on top of the first one, each at its own place in the stereo image
    static constexpr int maxExtra = 6;

    struct Extra
    {
        double phase1 = 0.0, phase2 = 0.0, detune = 1.0;
        float left = 0.0f, right = 0.0f;
    };

    std::array<Extra, maxExtra> extras;
    int numExtras = 0;
    float unisonGain = 1.0f;
    double extraStep1 = 0.0, extraStep2 = 0.0;

    double lfoPhase = 0.0, subPhase = 0.0, velocityShift = 0.0;
    float lfoGain = 1.0f, lfoGainStep = 0.0f;
};
