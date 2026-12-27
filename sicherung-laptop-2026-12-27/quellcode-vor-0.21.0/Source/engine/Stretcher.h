#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <functional>
#include <memory>
#include <vector>

/** Makes audio longer or shorter without changing its pitch, or the other way round. For the disk thread:
    it allocates. Going on where the last call ended is cheap and seamless, jumping costs a fresh start. */
class Stretcher
{
public:
    /** Reads frames of the original. May be asked for places before the start and behind the end. */
    using Read = std::function<void (float* const* channels, juce::int64 frame, int numFrames)>;

    /** This frame of the result is that frame of the original. */
    struct Anchor
    {
        double output = 0.0, input = 0.0;
    };

    /** At least two anchors, in order, with straight lines between them that go on at both ends.
        pitch in semitones. Always two channels. */
    Stretcher (double sampleRate, std::vector<Anchor>, double pitch);
    ~Stretcher();

    /** frame counts in the stretched audio. */
    void render (juce::int64 frame, float* const* output, int numFrames, const Read&);

private:
    struct Engine;
    std::unique_ptr<Engine> engine;
    const std::vector<Anchor> anchors;
    juce::int64 next = std::numeric_limits<juce::int64>::min();
    juce::AudioBuffer<float> input;

    // Always works in blocks of the same size, so it does not matter in which portions the audio is fetched.
    static constexpr int blockSize = 512;
    juce::AudioBuffer<float> block { 2, blockSize };
    int used = blockSize;

    juce::int64 toInput (juce::int64 frame) const noexcept;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Stretcher)
};
