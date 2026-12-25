#pragma once

#include "AudioAnalysis.h"

/** Which word lies where in a recording, and moving or levelling a single one. For the message thread. */
namespace VocalWords
{
struct Word
{
    juce::String text;              // empty: something is sung, but nothing is written down
    juce::int64 clipID = 0;
    double from = 0.0, to = 0.0;    // seconds in the file
};

/** The sounds of one clip. */
struct Voice
{
    const Clip* clip = nullptr;
    const std::vector<AudioAnalysis::Onset>* onsets = nullptr;
};

/** At least 1. Every run of vowels counts. */
int countSyllables (const juce::String& word);

/** Shares the words out among the sounds between two moments on the timeline, in order. Long words get more room, clear
    beginnings are preferred. Without words every sound stands for itself. Moving a word does not change the result. */
std::vector<Word> place (const juce::String& line, const std::vector<Voice>&, double start, double end);

/** Where a word would begin if nothing had been moved, and how far it was moved, in seconds on the timeline. */
double getShift (const Clip&, const Word&);

/** Moves one word to so many seconds from its original place. The pauses around it give way, or its neighbours if there are none.
    before and after may be null. */
void setShift (Clip&, const Word&, const Word* before, const Word* after, double seconds);

/** The step in the volume line on a word, in dB. */
float getGain (const Clip&, const Word&);
void setGain (Clip&, const Word&, float decibels);
}
