#pragma once

#include "Notes.h"

#include <juce_core/juce_core.h>

/** The recorded sounds that come with the program: wave files in assets/one-shots, drawn by tools/one_shots.py.
    Their numbers go on behind those of the kits. Projects store them, so new ones only go at the end. */
struct OneShot
{
    const char* name;           // also that of the file
    const char* group;
    int root;                   // the key it plays at its own pitch
    bool isTonal;               // held as long as the note. Otherwise it plays to its end

    static const std::vector<OneShot>& getAll();

    /** Null if the number belongs to a kit. */
    static const OneShot* find (int builtIn);

    static Pad makePad (int index);

    static std::unique_ptr<juce::InputStream> open (int index);
};
