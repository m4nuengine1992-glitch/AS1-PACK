#pragma once

#include "PluginHost.h"

#include <functional>

struct ExportSettings
{
    enum class Format { wav, flac, mp3 };
    enum class Quality { medium, high, mastering };

    double sampleRate = 44100.0;
    int bits = 24;              // WAV: 16, 24 or 32 (floating point), FLAC: 16 or 24
    Format format = Format::wav;
    int kbps = 320;             // MP3
    double from = 0.0, to = 0.0; // seconds. to 0: until everything has rung out

    bool levelled = false;      // turned to where streaming services leave it alone, see Loudness. Not for stems
    Quality quality = Quality::medium;
    float headroomDb = 0.0f;    // extra true-peak reserve in dB (only for levelled exports)

    const char* getExtension() const noexcept   { return format == Format::mp3 ? "mp3" : format == Format::flac ? "flac" : "wav"; }
};

struct ExportReport
{
    juce::Result result = juce::Result::ok();
    float peak = 0.0f;          // above 1.0 the mix clips, except in 32 bit files
    juce::StringArray missingFiles;
    double loudness = -100.0;   // LUFS of the finished file, -100: too short or silent. Not for stems
    double truePeak = -100.0;   // dB, between the samples too
    double gain = 0.0;          // dB, what levelling has added
};

/** Renders a song to a file, exactly as it plays but without the metronome.
    Plugins may need up to longestTail seconds to ring out.

    plugins must be a host of its own that has loaded this song and is prepared offline at the target rate.
    That part belongs to the message thread, this function runs on any. progress gets 0..1 and returns false to cancel. */
ExportReport exportSong (const Song&, const juce::File&, const ExportSettings&, PluginHost& plugins,
                         const std::function<bool (double)>& progress);

/** Only listens how loud the song would become. */
ExportReport measureSong (const Song&, const ExportSettings&, PluginHost& plugins, const std::function<bool (double)>& progress);

/** Renders one track alone, up to its fader: with instrument, clips and plugins, but without volume, pan, sends and what follows. */
ExportReport exportTrack (const Song&, juce::int64 trackID, const juce::File&, double sampleRate, PluginHost& plugins,
                          const std::function<bool (double)>& progress);

/** The song as stems are made from it. Without the master's plugins and fader, so that all of them together are the mix.
    raw: only clips and instruments, for somebody who mixes on their own. */
Song makeStemSong (const Song&, bool raw);

/** The tracks that get a stem: those with something on them that can be heard. */
std::vector<juce::int64> getStemTracks (const Song&);

/** Renders every track into a file of its own in this folder, all with the same start. The song comes from makeStemSong(). */
ExportReport exportStems (const Song&, const juce::File& folder, const ExportSettings&, PluginHost& plugins,
                          const std::function<bool (double)>& progress);

constexpr double longestTail = 15.0;
