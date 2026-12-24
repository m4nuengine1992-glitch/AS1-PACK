#pragma once

#include "Notes.h"

#include <functional>

/** A piece of an audio file on a track. All times are seconds on the timeline.

    fileStart is where the first sample of the file would sit. Trimming and splitting never
    touch it, so both halves of a cut stay on exactly the same samples.
*/
struct Clip
{
    juce::int64 id = 0;
    juce::File file;
    double fileStart = 0.0, fileLength = 0.0;
    double start = 0.0, end = 0.0;
    double fadeIn = 0.0, fadeOut = 0.0;

    double getLength() const noexcept       { return end - start; }
    void moveBy (double seconds) noexcept   { fileStart += seconds; start += seconds; end += seconds; }

    /** Keeps the edges inside the file and the fades inside the clip. */
    void constrain() noexcept;

    bool operator== (const Clip&) const = default;
};

struct Track
{
    juce::int64 id = 0;
    juce::String name;
    float volume = 0.0f;    // dB, -60 and below is silent
    float pan = 0.0f;       // -1 left, 0 centre, 1 right
    bool mute = false, solo = false, armed = false;
    int inputLeft = 0, inputRight = -1; // -1: mono input
    std::vector<Clip> clips;            // audio tracks
    Instrument instrument;
    std::vector<NoteClip> noteClips;    // instrument tracks

    bool isInstrument() const noexcept      { return instrument.type != Instrument::Type::none; }

    /** Removes everything in a time range, cutting clips that reach into it. */
    void eraseRange (double from, double to, juce::int64& nextID);
};

/** The whole project as plain data. Copying it is how undo works. */
struct Song
{
    static constexpr float silentDb = -60.0f;
    static constexpr double shortFade = 0.005;

    std::vector<Track> tracks;
    float masterVolume = 0.0f;
    double bpm = 120.0;
    int beatsPerBar = 4;
    bool punch = false, loop = false;
    double punchIn = 0.0, punchOut = 0.0;   // the marked range, used by punch and loop
    juce::int64 nextID = 1;

    Track& addTrack (const juce::String& name);
    Track* findTrack (juce::int64 trackID) noexcept;
    const Track* findTrack (juce::int64 trackID) const noexcept;
    Clip* findClip (juce::int64 clipID, Track** owner = nullptr) noexcept;

    /** Cuts a clip in two. Returns the id of the right half, or 0 if the time is outside. */
    juce::int64 splitClip (juce::int64 clipID, double time);
    void removeClip (juce::int64 clipID);   // audio or notes

    NoteClip* findNoteClip (juce::int64 clipID, Track** owner = nullptr) noexcept;

    /** An empty pattern from one beat to another, made smaller where neighbours are in the way.
        inside is a beat it has to contain. */
    NoteClip& addPattern (Track&, double from, double to, double inside);

    /** Cuts a pattern clip in two at a beat. Returns the id of the right half, or 0. */
    juce::int64 splitNoteClip (juce::int64 clipID, double beat);

    /** Moves note starts onto the grid (in beats). Without ids: all notes. */
    void quantise (NoteClip&, double grid, const std::vector<juce::int64>& noteIDs = {}) const;

    /** Changes the tempo. The marked range keeps its bars, audio clips keep their seconds. */
    void setTempo (double newBpm);

    /** Every audio file the song needs, clips and instruments. */
    void forEachFile (const std::function<void (juce::File&)>&);

    double getLength() const noexcept;
    bool hasLoop() const noexcept           { return loop && punchOut - punchIn > 0.05; }
    double getBeatLength() const noexcept   { return 60.0 / bpm; }
    double getBarLength() const noexcept    { return getBeatLength() * beatsPerBar; }

    /** Final gain of a track per channel, with mute and solo applied. */
    std::pair<float, float> getTrackGains (const Track&) const noexcept;

    /** True if both would play the same audio, whatever the mixer says. */
    bool hasSameClips (const Song&) const noexcept;

    /** Files are stored relative to the project folder where possible. */
    std::unique_ptr<juce::XmlElement> toXml (const juce::File& projectFolder) const;
    static juce::Result fromXml (const juce::XmlElement&, const juce::File& projectFolder, Song& result);
};
