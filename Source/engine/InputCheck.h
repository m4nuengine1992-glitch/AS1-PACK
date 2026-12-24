#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <deque>

/** Says whether a microphone is set right, from the peaks it delivers. */
class InputCheck
{
public:
    enum class State
    {
        noInput,        // nothing is switched on
        dead,           // not even noise comes in: muted, or Windows keeps it away
        waiting,        // only the room so far
        tooSoft, good, close, clipping
    };

    void reset()        { heard.clear(); began = -1.0; }

    /** peak: the highest since the last call, 1 is full scale. seconds: any clock. */
    void add (float peak, double seconds)
    {
        if (began < 0.0)
            began = seconds;

        now = seconds;
        heard.push_back ({ seconds, peak });

        while (! heard.empty() && heard.front().seconds < seconds - memory)
            heard.pop_front();
    }

    State getState (bool hasInput) const
    {
        if (! hasInput)
            return State::noInput;

        const float dB = getLoudest();

        if (dB < -95.0f)
            return now - began > 1.5 ? State::dead : State::waiting;

        return dB < -42.0f ? State::waiting : dB < -22.0f ? State::tooSoft : dB < -4.0f ? State::good : dB < -0.2f ? State::close : State::clipping;
    }

    /** Of the last seconds, in dB. */
    float getLoudest() const
    {
        float loudest = 0.0f;

        for (const auto& h : heard)
            loudest = juce::jmax (loudest, h.peak);

        return juce::Decibels::gainToDecibels (loudest, -100.0f);
    }

private:
    static constexpr double memory = 6.0;

    struct Heard { double seconds; float peak; };

    std::deque<Heard> heard;
    double began = -1.0, now = 0.0;
};
