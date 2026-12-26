#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <functional>
#include <optional>
#include <vector>

/** Repairs of a recording. They work in memory, on a piece or on all of it, and leave everything they do not mean exactly as
    it is. EditRenderer runs them over whole files. */
namespace AudioRepair
{
/** A rectangle in the spectrum. Seconds and Hz. */
struct Region
{
    double from = 0.0, to = 0.0, low = 0.0, high = 1.0e6;

    bool isEmpty() const noexcept       { return to <= from || high <= low; }
};

/** Single jumps of up to 3 ms: digital clicks, dropouts, a bad cable. Draws the wave through again. Returns how many there were,
    and where if wanted. */
int removeClicks (juce::AudioBuffer<float>&, double sampleRate, juce::Range<double> seconds, std::vector<double>* places = nullptr);

/** Finds out how loud the voice is, for removeSmacks. Takes the recording piece by piece. */
class VoiceLevel
{
public:
    explicit VoiceLevel (double sampleRate);

    void add (const juce::AudioBuffer<float>&, int numSamples);
    float getDecibels() const;

private:
    const int step;
    int filled = 0;
    std::array<float, 2> sums {};
    std::vector<float> levels;
};

/** The short smacking of lips and tongue in the pauses. Returns how many there were. voice is the loudness of the whole
    recording if this is only a piece of it. */
int removeSmacks (juce::AudioBuffer<float>&, double sampleRate, juce::Range<double> seconds, std::optional<float> voice = {}, std::vector<double>* places = nullptr);

/** Fills a buffer with what comes from a frame on. */
using Read = std::function<void (juce::AudioBuffer<float>&, juce::int64 start)>;

/** The frequencies of mains hum with its overtones, none if there is no hum. */
std::vector<double> findHum (const Read&, int numChannels, juce::int64 length, double sampleRate);

/** Takes one of them out. It has to run over the sound in both directions, backwards first, so that nothing is shifted.
    So far down in the pitch, single precision would add a noise of its own. */
class HumFilter
{
public:
    HumFilter (double sampleRate, double frequency);

    void process (float* samples, int count) noexcept;

private:
    double b0, b1, b2, a1, a2, z1 = 0.0, z2 = 0.0;
};

/** Does it for a whole recording. Returns what it took out. */
std::vector<double> removeHum (juce::AudioBuffer<float>&, double sampleRate);

/** What a room sounds like while nobody speaks: power for each Hz, so it fits recordings of any sample rate. */
struct NoiseProfile
{
    NoiseProfile() = default;
    NoiseProfile (const juce::AudioBuffer<float>& silence, double sampleRate);

    bool isEmpty() const noexcept                       { return density.empty(); }
    float getDensity (double frequency) const noexcept;

    double binWidth = 1.0;
    std::vector<float> density;
};

/** Finds out how loud that noise is in a recording. The gain of the microphone may have been different. Takes the recording
    piece by piece. */
class NoiseLevel
{
public:
    NoiseLevel (const NoiseProfile&, double sampleRate);

    void add (const juce::AudioBuffer<float>&, int numSamples);

    /** What to add to the profile, in dB. Nothing if there is only digital silence. */
    std::optional<float> getOffset() const;

private:
    static constexpr int order = 11;
    void measure();

    juce::dsp::FFT fft { order };
    std::vector<float> expected, window, work, ratios, frames, offsets;
    int filled = 0, firstBin = 0, endBin = 0;
};

/** Takes the noise down by up to that many dB. Where the voice covers it, everything stays. offset comes from NoiseLevel. */
void removeNoise (juce::AudioBuffer<float>&, double sampleRate, const Region&, const NoiseProfile&, float offset, float decibels);

/** How far around a region change() and heal() look. */
int getReach (double sampleRate) noexcept;

/** Makes a region louder or softer. */
void change (juce::AudioBuffer<float>&, double sampleRate, const Region&, float decibels);

/** Brings a region down to what is to be heard before and after it. For a cough, a bump or a squeak. */
void heal (juce::AudioBuffer<float>&, double sampleRate, const Region&);
}
