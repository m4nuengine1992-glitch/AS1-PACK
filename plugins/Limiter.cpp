// Nothing gets past the ceiling, not even between the samples. It looks ahead, so it need not cut anything off.

#include "BuiltInBase.h"
#include "BuiltInPlugins.h"
#include "PlainEditor.h"
#include "engine/TruePeak.h"

#include <atomic>
#include <cmath>

namespace
{
juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }

class Limiter final : public BuiltInBase
{
public:
    Limiter()  : BuiltInBase ("Limiter")
    {
        const auto dB = [] (float v) { return juce::String (v, 1) + " dB"; };
        louder  = add ("louder", "Lauter", 0.0f, 24.0f, 8.0f, 0.0f, dB);
        ceiling = add ("ceiling", "Decke", -12.0f, 0.0f, -4.0f, -1.0f, dB);
        release = add ("release", "Release", 10.0f, 1000.0f, 150.0f, 120.0f, [] (float v) { return juce::String (v, 0) + " ms"; });
    }

    /** dB it takes away right now, the most since the last call. */
    float readReduction() noexcept      { return shown.exchange (0.0f); }

    void prepareToPlay (double rate, int) override
    {
        length = juce::jmax (8, juce::roundToInt (rate * 0.002));
        setLatencySamples (length - 1 + TruePeak::delay);

        for (auto& line : waiting)
            line.assign ((size_t) (length - 1 + TruePeak::delay), 0.0f);

        lowest.assign ((size_t) length + 1, {});
        average.assign ((size_t) length, 1.0f);
        averageSum = length;
        detectors = {};
        now = place = averagePlace = 0;
        oldest = newest = 0;
        held = 1.0f;
        drive = juce::Decibels::decibelsToGain (louder->get());
    }

    using AudioProcessor::processBlock;

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        const int numFrames = audio.getNumSamples();
        const float top = juce::Decibels::decibelsToGain (ceiling->get()), aim = juce::Decibels::decibelsToGain (louder->get());
        const float up = 1.0f - std::exp (-1000.0f / (release->get() * (float) getSampleRate())), glide = 1.0f - std::exp (-1.0f / (0.01f * (float) getSampleRate()));
        float least = 1.0f;

        for (int i = 0; i < numFrames; ++i)
        {
            drive += glide * (aim - drive);
            float peak = 0.0f;
            std::array<float, 2> late;

            for (size_t c = 0; c < 2; ++c)
            {
                const float sample = audio.getSample ((int) c, i) * drive;
                peak = juce::jmax (peak, detectors[c].process (sample));
                late[c] = std::exchange (waiting[c][(size_t) place], sample);
            }

            if (++place == (int) waiting[0].size())
                place = 0;

            // The lowest gain wanted lately. The queue holds only what can still become the lowest.
            const float wanted = peak > top * 0.985f ? top * 0.985f / peak : 1.0f; // a little less: turning down moves the peaks between the samples
            const int slots = (int) lowest.size();

            while (oldest != newest && lowest[(size_t) ((newest + slots - 1) % slots)].gain >= wanted)
                newest = (newest + slots - 1) % slots;

            lowest[(size_t) newest] = { now, wanted };
            newest = (newest + 1) % slots;

            if (now - lowest[(size_t) oldest].time >= length)
                oldest = (oldest + 1) % slots;

            ++now;

            // Down at once, back up slowly, and then smoothed over the time it looks ahead
            const float floor = lowest[(size_t) oldest].gain;
            held = floor < held ? floor : juce::jmin (floor, held + up * (floor - held));
            averageSum += (double) held - std::exchange (average[(size_t) averagePlace], held);

            if (++averagePlace == length)
                averagePlace = 0;

            const float gain = juce::jmin (1.0f, (float) (averageSum / length));
            least = juce::jmin (least, gain);

            for (size_t c = 0; c < 2; ++c)
                audio.setSample ((int) c, i, juce::jlimit (-top, top, late[c] * gain));
        }

        if (const float most = -juce::Decibels::gainToDecibels (least); most > shown.load (std::memory_order_relaxed))
            shown.store (most, std::memory_order_relaxed);
    }

    juce::AudioProcessorEditor* createEditor() override     { return new MeteredEditor (*this, "Limiter", utf8 ("für den Master, ganz am Ende"), 12.0f, [this] { return readReduction(); }); }

private:
    struct Slot { juce::int64 time = 0; float gain = 1.0f; };

    juce::AudioParameterFloat *louder, *ceiling, *release;
    std::array<TruePeak, 2> detectors;
    std::array<std::vector<float>, 2> waiting;
    std::vector<Slot> lowest;
    std::vector<float> average;
    double averageSum = 0.0;
    juce::int64 now = 0;
    int length = 0, place = 0, averagePlace = 0, oldest = 0, newest = 0;
    float held = 1.0f, drive = 1.0f;
    std::atomic<float> shown { 0.0f };
};
}

std::unique_ptr<juce::AudioProcessor> createLimiter()       { return std::make_unique<Limiter>(); }
