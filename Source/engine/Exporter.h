#pragma once

#include "Song.h"

#include <functional>

struct ExportSettings
{
    double sampleRate = 44100.0;
    int bits = 24;              // 16, 24 or 32 (floating point)
};

struct ExportReport
{
    juce::Result result = juce::Result::ok();
    float peak = 0.0f;          // above 1.0 the mix clips in 16 and 24 bit files
    juce::StringArray missingFiles;
};

/** Renders a song to a WAV file, exactly as it plays but without the metronome.
    Runs on any thread. progress gets 0..1 and returns false to cancel. */
ExportReport exportSong (const Song&, const juce::File&, const ExportSettings&, const std::function<bool (double)>& progress);
