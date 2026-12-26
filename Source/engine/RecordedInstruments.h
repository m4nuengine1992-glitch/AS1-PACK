#pragma once

#include "Notes.h"

#include <juce_core/juce_core.h>

/** The real instruments that come with the program: recordings in assets/instruments, one file for every few keys,
    cut by tools/recorded_instruments.py. In a project they are a sampler with a built-in number from
    Instrument::firstRecorded on, so new ones only go at the end. */
struct RecordedInstrument
{
    const char* name;           // the files are called "<name> <key>.flac"
    const char* group;
    float release;              // seconds
    bool isLooped;              // held as long as the key: from loopStart to the end, over and over
    int middle;                 // a key in its best range, for the preview

    static constexpr double loopStart = 2.0;    // seconds

    static const std::vector<RecordedInstrument>& getAll();

    /** Null if the number belongs to something else. */
    static const RecordedInstrument* find (int builtIn);

    static Instrument make (int index);

    /** The recorded keys, from low to high. */
    static const std::vector<int>& getKeys (int index);

    static std::unique_ptr<juce::InputStream> open (int index, int key);
};
