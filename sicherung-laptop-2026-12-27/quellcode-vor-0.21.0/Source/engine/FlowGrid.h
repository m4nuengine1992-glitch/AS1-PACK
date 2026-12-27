#pragma once

#include "AudioAnalysis.h"

/** Lays the beat under a voice that was recorded without one. The voice stays as it is, only the grid moves. */
namespace FlowGrid
{
/** Something the ear takes for a beat. */
struct Accent
{
    double time = 0.0;          // seconds in the song
    float strength = 0.0f;      // 0 to 1
};

/** The syllables of these clips, in order. */
std::vector<Accent> findAccents (const std::vector<Clip>&, const std::function<const std::vector<AudioAnalysis::Onset>& (const juce::File&)>& getOnsets);

struct Beats
{
    std::vector<double> times;  // seconds
    int first = 0;              // which one of a bar times[0] is, from 0
};

/** What it could be. The tempo may sway. Nothing if there are too few accents. expectedBpm 0: whatever fits. */
Beats suggest (const std::vector<Accent>&, int beatsPerBar, double expectedBpm = 0.0);

/** From somebody tapping along: hands are always a little early or late, and miss one now and then. The first one is the one. */
Beats fromTaps (std::vector<double> taps, const std::vector<Accent>&);

/** The whole beats of a map in a stretch of time. */
Beats fromMap (const BeatMap&, double from, double to);

/** Twice as many beats, or half as many. */
Beats twice (const Beats&, int beatsPerBar);
Beats half (const Beats&, int beatsPerBar);

/** follow 1: every beat lies on the syllable next to it, 0: an even tempo. */
BeatMap makeMap (const Beats&, const std::vector<Accent>&, double follow, int beatsPerBar);
}
