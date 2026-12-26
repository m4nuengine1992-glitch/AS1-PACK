#pragma once

#include "LoopInfo.h"
#include "NoteTools.h"

/** The MIDI patterns that come with the program. All of them were written for it, nothing is taken from a pack. */
struct FactoryMidi
{
    juce::String name;
    LoopInfo info;
    MidiFiles::Content content;

    juce::String getKey() const     { return "midi:" + name; }

    /** Built once, on first use. */
    static const std::vector<FactoryMidi>& getAll();
};
