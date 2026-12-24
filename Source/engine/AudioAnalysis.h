#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

/** Looking at recordings. For the message thread, on short stretches of a file. */
namespace AudioAnalysis
{
/** The syllable or hit around a moment: from where the sound rises to where it has died down. Seconds in the file.
    Empty if it is quiet there. */
juce::Range<double> findSound (juce::AudioFormatReader&, double time);
}
