#pragma once

#include "Song.h"

/** A note as it is heard: repeats, swing, rolls and chance are worked out. Times are beats on the timeline. */
struct PlayedBeat
{
    double start = 0.0, end = 0.0;
    int pitch = 60;
    float velocity = 0.8f;
    double late = 0.0;          // how much of the start is swing
};

/** Everything a pattern plays from its start to its end, in no particular order. */
void addPlayedBeats (const NoteClip&, std::vector<PlayedBeat>&);

/** What the piano roll can do with notes. An empty list of ids always means all notes. */
namespace NoteTools
{
struct Scale
{
    const char* key;                // in project files
    const char* name;
    std::vector<int> steps;         // semitones above the root
};

struct Chord
{
    const char* name;
    std::vector<int> steps;         // empty: a triad out of the scale
};

const std::vector<Scale>& getScales();      // the first one is all twelve notes
const std::vector<Chord>& getChords();

bool isInScale (int pitch, int root, int scale) noexcept;

/** The nearest note of the scale. The lower one if two are as near. */
int toScale (int pitch, int root, int scale) noexcept;

/** Moves by notes of the scale, or by semitones if there is none. Stops at the ends of the keyboard. */
int moveInScale (int pitch, int steps, int root, int scale) noexcept;

/** The pitches of a chord on top of the given note. */
std::vector<int> getChordPitches (int pitch, int chord, int root, int scale);

using IDs = std::vector<juce::int64>;

void pullIntoScale (NoteClip&, const IDs&, int root, int scale);

enum class Arpeggio { up, down, upAndDown, random };

/** Turns notes that sound together into a run, one note per grid step. Every chord becomes a run of its own.
    Returns the new notes. */
IDs arpeggiate (NoteClip&, const IDs&, Arpeggio, double grid, juce::int64& nextID, juce::Random&);

/** Shifts notes by up to so many beats and changes how hard they are hit, by chance. */
void humanise (NoteClip&, const IDs&, double beats, float velocity, juce::Random&);
}

/** Notes from and to Standard MIDI Files. */
namespace MidiFiles
{
struct Part
{
    juce::String name;
    bool drums = false;             // on channel 10
    std::vector<Note> notes;        // beats from the start of the file, without ids
    double length = 0.0;            // up to the end of the last note
};

struct Content
{
    double bpm = 0.0;               // 0: the file does not say
    int beatsPerBar = 0;            // 0: the file does not say, or it is not in quarters
    std::vector<BeatMap::Tempo> tempos;     // changes after the start
    std::vector<BeatMap::Metre> metres;
    std::vector<Part> parts;
};

juce::Result read (const juce::File&, Content&);

/** One pass of a pattern, as heard. */
juce::Result writePattern (const juce::File&, const Song&, const Track&, const NoteClip&);

/** All tracks with notes, as heard. */
juce::Result writeSong (const juce::File&, const Song&);

/** Puts the parts into the song, from a bar line on. A single part goes onto the given track if there is
    room, everything else gets tracks of its own. Returns the first new pattern. */
juce::int64 insert (Song&, const Content&, double atBeat, juce::int64 trackID);
}
