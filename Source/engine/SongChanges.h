#pragma once

#include "Song.h"

/** What was done between two states of the song, in a few words like "Drums: Pegel -3,0 dB". Works it out by comparing them,
    so no edit has to give itself a name. */
juce::String describeChange (const Song& before, const Song& after);
