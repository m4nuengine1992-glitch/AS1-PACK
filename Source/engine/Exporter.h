#pragma once

#include "PluginHost.h"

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
    Plugins may need up to longestTail seconds to ring out.

    plugins must be a host of its own that has loaded this song and is prepared offline at the target rate.
    That part belongs to the message thread, this function runs on any. progress gets 0..1 and returns false to cancel. */
ExportReport exportSong (const Song&, const juce::File&, const ExportSettings&, PluginHost& plugins,
                         const std::function<bool (double)>& progress);

/** Renders one track alone, up to its fader: with instrument, clips and plugins, but without volume, pan, sends and what follows. */
ExportReport exportTrack (const Song&, juce::int64 trackID, const juce::File&, double sampleRate, PluginHost& plugins,
                          const std::function<bool (double)>& progress);

constexpr double longestTail = 15.0;
