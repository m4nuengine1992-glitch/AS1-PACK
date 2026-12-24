#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <memory>

/** Writes MP3 files with the encoder that Windows brings along. Nothing of it is part of this program.
    Belongs to a single thread. */
class Mp3Writer
{
public:
    /** False on other systems, and on Windows editions without media features. */
    static bool isAvailable();

    /** Null if it does not work. The file has to end in .mp3, the rate has to be 44100 or 48000. */
    static std::unique_ptr<Mp3Writer> open (const juce::File&, double rate, int kbps);

    ~Mp3Writer();

    /** Stereo. */
    bool write (const juce::AudioBuffer<float>&, int numFrames);

    /** The file is only complete after this. */
    bool finish();

private:
    struct Session;
    explicit Mp3Writer (std::unique_ptr<Session>);
    std::unique_ptr<Session> session;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Mp3Writer)
};
