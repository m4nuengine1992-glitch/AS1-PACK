#pragma once

#include <vector>

/** Where the beats lie in time. Between two changes the tempo is constant, so everything can be worked out both ways
    without errors, and a song may have a change on every single beat. Before beat 0 it goes on like the start.
    Reading is safe on the audio thread. */
struct BeatMap
{
    static constexpr double minBpm = 20.0, maxBpm = 400.0;

    struct Tempo
    {
        double beat = 0.0, bpm = 120.0;
        double offset = 0.0;            // seconds after the first change. setTempos() looks after it

        bool operator== (const Tempo&) const = default;
    };

    struct Metre
    {
        double beat = 0.0;              // a new bar starts here, even if the one before is not over
        int beatsPerBar = 4;

        bool operator== (const Metre&) const = default;
    };

    struct Bar
    {
        int number = 0;                 // from 0
        double start = 0.0;             // beat
        int length = 4;                 // beats, if nothing cuts it short
    };

    /** A beat and the second it falls on. */
    struct Anchor
    {
        double beat = 0.0, seconds = 0.0;
    };

    double bpm = 120.0;                 // at the start
    int beatsPerBar = 4;
    std::vector<Tempo> tempos;          // later changes, in order, all after beat 0
    std::vector<Metre> metres;

    double toSeconds (double beat) const noexcept;
    double toBeats (double seconds) const noexcept;
    double getTempoAt (double beat) const noexcept;     // where it changes, the new one
    double getSpeedAt (double beat) const noexcept      { return 60.0 / getTempoAt (beat); }   // seconds for a beat

    Bar getBar (double beat) const noexcept;
    double getBarStart (int number) const noexcept;

    /** The nearest line of a grid that starts anew with each bar. In beats. Grids of a bar and more only know the bars. */
    double snap (double beat, double grid) const noexcept;
    double snapToBar (double beat) const noexcept;

    /** Puts them in order. An entry at beat 0 or before is the tempo at the start. Tidy: without those that change nothing. */
    void setTempos (std::vector<Tempo>, bool tidy = true);
    void setMetres (std::vector<Metre>);

    void setTempoAt (double beat, double newBpm);
    void setMetreAt (double beat, int newBeatsPerBar);

    /** Puts beats on given moments, everything after beat 0 and in order. Between them the tempo is even, behind the last one
        it stays as it was between the last two. Anchors that would need an impossible tempo are left out. */
    void follow (const std::vector<Anchor>&);

    /** Moves one beat to another moment. The tempo gives way between two beats that stay, everything beyond remains as it is. */
    void bend (double beat, double seconds, double fixedBefore, double fixedAfter);

    /** The same, but everything behind it moves along and keeps its tempo. */
    void shift (double beat, double seconds, double fixedBefore);

    /** Room for a new part, with its own tempos and metres (beats from its start on), or the ones just before it. */
    void insert (double atBeat, double beats, std::vector<Tempo> = {}, std::vector<Metre> = {});
    void remove (double fromBeat, double toBeat);

    /** What happens between two beats, counted from the first. Starts with what holds there. */
    std::vector<Tempo> copyTempos (double fromBeat, double toBeat) const;
    std::vector<Metre> copyMetres (double fromBeat, double toBeat) const;

    bool operator== (const BeatMap&) const = default;
};
