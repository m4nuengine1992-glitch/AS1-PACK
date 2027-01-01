#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>

/** A note inside a pattern. Times are beats from the start of the pattern. */
struct Note
{
    juce::int64 id = 0;
    double start = 0.0, length = 0.25;
    int pitch = 60;
    float velocity = 0.8f;      // 0..1
    int rolls = 1;              // hits within the length of the note
    float chance = 1.0f;        // 0..1: how often it plays at all

    static constexpr int maxRolls = 16;

    bool operator== (const Note&) const = default;
};

/** A pattern on an instrument track. All times are beats, so it follows the tempo.

    The pattern repeats for as long as the clip is. contentStart is where its first pass
    begins on the timeline, so trimming the front does not shift the groove.
*/
struct NoteClip
{
    juce::int64 id = 0;
    double start = 0.0, end = 4.0;
    double contentStart = 0.0, patternLength = 4.0;
    float swing = 0.0f;         // 0..0.5: how much of a 16th every second 16th comes late
    std::vector<Note> notes;
    bool muted = false;
    int variant = 0;            // the pattern of the track it plays, from 1. 0: one of its own

    double getLength() const noexcept   { return end - start; }
    void moveBy (double beats) noexcept { start += beats; end += beats; contentStart += beats; }

    bool operator== (const NoteClip&) const = default;
};

/** One of the patterns of a track that several clips can share. */
struct Variant
{
    bool used = false;
    double patternLength = 4.0;
    float swing = 0.0f;
    std::vector<Note> notes;

    bool operator== (const Variant&) const = default;
};

//==============================================================================
/** One slot of a drum kit. */
struct Pad
{
    juce::String name;
    int builtIn = -1;           // a factory sound, or -1 for the file
    juce::File file;
    double start = 0.0, end = 0.0; // seconds in the file, end 0: up to its end
    float volume = 0.0f, pan = 0.0f, tune = 0.0f;
    int chokeGroup = 0;         // pads of the same group cut each other off. 0: none
    bool mute = false, solo = false;

    bool operator== (const Pad&) const = default;
};

/** One sample played across the keyboard. */
struct SamplerSettings
{
    juce::File file;
    int builtIn = -1;           // a factory sound instead of the file, numbered like those of the pads. -1: none
    double start = 0.0, end = 0.0;
    int root = 60;
    float volume = 0.0f, tune = 0.0f, attack = 0.001f, decay = 0.4f, sustain = 1.0f, release = 0.1f;
    float glide = 0.0f;         // seconds from one pitch to the next while keys overlap. 0: off
    bool oneShot = false, mono = false, reverse = false, loop = false;
    double loopStart = 0.0, loopEnd = 0.0;
    int polyphony = 16;
    juce::String studioInstrument;

    /** Estimates the fundamental MIDI note (24..96) of a tonal sample; falls back to 60 (C4). */
    static int detectRootNote (const juce::AudioBuffer<float>& buffer, double sampleRate) noexcept;

    bool operator== (const SamplerSettings&) const = default;
};

struct SynthPatch
{
    float wave1 = 2, wave2 = 2, mix = 0.5f, tune2 = 0, fm = 0, spread = 8, noise = 0;
    float cutoff = 4000, resonance = 0.2f, filterEnv = 0, filterDecay = 0.3f;
    float attack = 0.005f, decay = 0.4f, sustain = 0.7f, release = 0.2f;
    float pitchEnv = 0, pitchDecay = 0.05f, drive = 0, mono = 0, volume = -6;
    float glide = 0;            // seconds from one pitch to the next while notes overlap. Above 0 the synth plays one note at a time
    float unison = 1, detune = 20;
    float lfoRate = 5, lfoSync = 0, lfoPitch = 0, lfoFilter = 0, lfoVolume = 0;
    float sub = 0;              // a sine an octave below, in the middle
    float filterVelocity = 0;   // octaves the filter closes for soft notes
    float polyphony = 16.0f;    // max simultaneous voices (1..48)

    /** Beats per turn of the LFO for each value of lfoSync. 0: lfoRate counts. */
    static constexpr std::array<double, 9> lfoBeats { 0.0, 4.0, 2.0, 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };

    bool operator== (const SynthPatch&) const = default;

    struct Parameter
    {
        const char* key;
        const char* label;
        float SynthPatch::* value;
        float low, high, middle, step;
    };

    /** Everything there is to set, for saving and for the editor. */
    static const std::vector<Parameter>& getParameters();
    static const std::vector<std::pair<const char*, SynthPatch>>& getPresets();
};

struct Instrument
{
    enum class Type { none, drums, sampler, synth, plugin, empty }; // none: an audio track. empty: an instrument track without a sound. plugin: the first insert plays the notes

    static constexpr int numPads = 16, firstPadNote = 36, numKits = 4;

    /** Kits up to 0.55, which old projects keep. They come after those to choose from and are in no menu. */
    static constexpr int numOldKits = 3, firstOneShot = (numKits + numOldKits) * numPads;

    /** OneShots, numbered behind the kits. */
    static constexpr int numOneShots = 30, numBuiltIns = firstOneShot + numOneShots;

    /** RecordedInstruments, for a sampler only. Far behind the others, so both lists can grow. */
    static constexpr int firstRecorded = 1000;

    Type type = Type::none;
    std::vector<Pad> pads;
    SamplerSettings sampler;
    SynthPatch synth;

    static Instrument makeDrums (int kit);
    static const char* getKitName (int kit);

    /** One sound of a kit across the keyboard. Pitched ones play in tune. */
    static Instrument makeSampler (const Pad&);

    /** The preset, the kit, or the sample. Empty for a plugin. */
    juce::String getSoundName() const;

    /** What a built-in sound is called since 0.57.1, for projects and favourites that know it by its old name. */
    static juce::String getCurrentName (const juce::String& oldName);

    /** Which pad sits where on screen, top left first: kicks and effects, snares, hats, toms, four of each.
        Notes and files keep the numbers of the pads. A chopped sample stays in its own order. */
    std::array<int, numPads> getPadOrder() const;
    /** False if the pad is muted, or another one of the kit is on solo. */
    bool isPadHeard (int pad) const noexcept;

    bool isChopped() const;     // all pads are slices of one file

    /** The kit all pads come from, or -1 if some of them were changed. */
    int getKit() const;

    bool operator== (const Instrument&) const = default;
};
