#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include "Song.h"

/** Looking at recordings. For the message thread. */
namespace AudioAnalysis
{
/** The syllable or hit around a moment: from where the sound rises to where it has died down. Seconds in the file.
    Empty if it is quiet there. */
juce::Range<double> findSound (juce::AudioFormatReader&, double time);

/** Where a syllable, a word or a hit begins. */
struct Onset
{
    double time = 0.0;          // seconds in the file
    double end = 0.0;           // where its sound has died down, or where the next one begins
    float strength = 0.0f;      // 0 to 1, compared with the others in the file
};

/** All of them, in order. Goes through the whole file. */
std::vector<Onset> findOnsets (juce::AudioFormatReader&);

/** Lets the pauses give way instead of the words, as far as there are any. Call it whenever the clip's warp points have changed. */
void keepLengths (Clip&, const std::vector<Onset>&);

/** Puts the onsets of a clip on the grid. amount 1 is exactly there, 0.5 half the way. Only those that are heard. */
void quantise (Clip&, const std::vector<Onset>&, const BeatMap&, double grid, double amount);

/** Moves the words of a clip to where the same words are in the lead. Returns how many it found, 0 leaves the clip as it is.
    Nothing moves further than maxShift seconds. */
int alignTo (Clip&, const std::vector<Clip>& lead, juce::AudioFormatManager&, double maxShift = 0.35);

/** The same for these clips of a song, wherever they are. Returns the new warp points of those that were aligned. */
std::map<juce::int64, std::vector<Clip::WarpPoint>> alignTo (const Song&, const std::set<juce::int64>& clipIDs, juce::int64 leadTrackID, juce::AudioFormatManager&);

/** The tracks the clips could be aligned to: audio at the same time, best of all with a name like Lead. If the clips are on every
    one of them, the lead may be among these. */
std::vector<juce::int64> findLeads (const Song&, const std::set<juce::int64>& clipIDs);

/** The even tempo of a finished beat. */
struct Pulse
{
    double bpm = 0.0;           // 0: nothing steady found
    double firstBeat = 0.0;     // seconds in the file, less than one beat
};

/** Listens to the first minutes. Between 75 and 160, or half or twice as fast as somebody would count. */
Pulse findPulse (juce::AudioFormatReader&);

struct Phase
{
    double delay = 0.0;         // seconds the clip comes later than the others
    bool inverted = false;
    float match = 0.0f;         // 1: the same sound, near 0: two different recordings
};

/** Compares a clip with what lies at the same time on another track. */
Phase comparePhase (const Clip&, const std::vector<Clip>& others, juce::AudioFormatManager&, double maxDelay = 0.02);
}
