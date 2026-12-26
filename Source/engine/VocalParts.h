#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include "Song.h"

/** What a recording of a voice consists of. Seconds in the file, in order. */
struct VocalParts
{
    std::vector<juce::Range<double>> sounds;        // everything that stands out from the noise, breaths included
    std::vector<juce::Range<double>> breaths;

    /** Goes through the whole file. Takes a short while. */
    static VocalParts find (juce::AudioFormatReader&);

    /** Cuts out what lies between the sounds, if it is at least that long. What remains stays where it is on the timeline.
        within: only there, in seconds on the timeline. Returns how many pauses there were. */
    int removePauses (Song&, juce::int64 clipID, double shortest, juce::Range<double> within) const;

    /** Sets how loud the breaths are compared with the recording. Doing it again replaces the last value. Returns how many it changed. */
    int setBreathLevel (Song&, juce::int64 clipID, float decibels, juce::Range<double> within) const;

    /** How many of them are heard there. */
    int countBreaths (const Clip&, juce::Range<double> within) const;

    static constexpr double before = 0.05, after = 0.15;    // left of the pause around a sound, so no word loses its end
    static constexpr juce::Range<double> everywhere { -1.0e9, 1.0e9 };
};
