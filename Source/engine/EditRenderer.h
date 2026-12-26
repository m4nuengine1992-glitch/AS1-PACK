#pragma once

#include "AudioRepair.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>

/** Repairs recordings in the background, in small pieces, so that length does not cost memory. Every result is a new file with
    the length of the old one. Outside the regions each sample stays as it is, at their edges the change comes in within 5 ms.
    The old files are only read. For the message thread. */
class EditRenderer final : private juce::Thread
{
public:
    enum class Kind { clicks, smacks, hum, noise, heal, gain };

    struct Part
    {
        juce::File file;
        std::vector<AudioRepair::Region> regions;       // hum always goes for all of it
    };

    struct Job
    {
        Kind kind = Kind::clicks;
        float decibels = 0.0f;                          // for gain, and how far noise goes down
        std::vector<Part> parts;
        juce::File folder;                              // for the new files
        juce::File room {};                             // a recording of it, for noise
    };

    struct Result
    {
        juce::Result result = juce::Result::ok();
        std::vector<std::pair<juce::File, juce::File>> files;       // old and new. Without the ones where nothing was to be done
        int count = 0;                                  // clicks, smacks or frequencies
        double frequency = 0.0;                         // of the hum
        bool cancelled = false;
        Kind kind = Kind::clicks;
    };

    EditRenderer();

    /** Leaves nothing behind that is not finished. */
    ~EditRenderer() override;

    /** False if it is still busy. */
    bool start (Job);
    void cancel()                                       { signalThreadShouldExit(); }

    /** Until the result has been taken. */
    bool isBusy() const noexcept                        { return busy; }
    double getProgress() const noexcept                 { return progress.load(); }

    /** Empty while there is none. Afterwards the files belong to the caller. */
    std::optional<Result> takeResult();

    static constexpr double longestHeal = 30.0, edge = 0.005;
    static constexpr float furthestOffset = 15.0f;      // dB. If noise is that much louder than the profile, it is another room

private:
    struct Source;
    struct Target;

    void run() override;
    juce::Result render (const Part&);
    juce::Result repairRegions (Source&, Target&, const std::vector<AudioRepair::Region>&);
    juce::Result removeHum (Source&, Target&);
    void advance (double done) noexcept                 { progress = (partIndex + juce::jlimit (0.0, 1.0, done)) / (double) juce::jmax ((size_t) 1, job.parts.size()); }

    juce::AudioFormatManager formats;
    Job job;
    AudioRepair::NoiseProfile profile;
    Result made;
    double partIndex = 0.0;
    bool busy = false;                                  // message thread
    std::atomic<bool> finished { false };
    std::atomic<double> progress { 0.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EditRenderer)
};
