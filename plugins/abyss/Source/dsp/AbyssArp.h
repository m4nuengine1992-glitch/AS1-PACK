#pragma once

#include "../AbyssParams.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace abyss::dsp
{
/** Zero-allocation tempo-synced Dark Arpeggiator (Up / Down / Up-Down / Dark Random). */
class DarkArpeggiator
{
public:
    static constexpr int kMaxHeld = 16;

    void prepare (double newSampleRate) noexcept
    {
        sampleRate = std::max (8000.0, newSampleRate);
        reset();
    }

    void reset() noexcept
    {
        heldCount = 0;
        stepIndex = 0;
        samplesUntilStep = 0;
        samplesUntilGateOff = 0;
        activeArpNote = -1;
        rng = 0x51a7b3c9u;
    }

    void noteOn (int midiNote, float velocity) noexcept
    {
        noteOff (midiNote);
        if (heldCount < kMaxHeld)
        {
            heldNotes[static_cast<size_t> (heldCount)] = midiNote;
            heldVels[static_cast<size_t> (heldCount)] = velocity;
            ++heldCount;
            sortHeld();
        }
    }

    void noteOff (int midiNote) noexcept
    {
        for (int i = 0; i < heldCount; ++i)
        {
            if (heldNotes[static_cast<size_t> (i)] == midiNote)
            {
                for (int j = i; j + 1 < heldCount; ++j)
                {
                    heldNotes[static_cast<size_t> (j)] = heldNotes[static_cast<size_t> (j + 1)];
                    heldVels[static_cast<size_t> (j)] = heldVels[static_cast<size_t> (j + 1)];
                }
                --heldCount;
                return;
            }
        }
    }

    bool hasHeldNotes() const noexcept { return heldCount > 0; }
    int getActiveArpNote() const noexcept { return activeArpNote; }

    template <typename EmitOnFn, typename EmitOffFn>
    void advance (int numSamples, double bpm, const ParamSnapshot& p, EmitOnFn&& emitOn, EmitOffFn&& emitOff) noexcept
    {
        if (p.arpMode == ArpOff)
        {
            if (activeArpNote >= 0)
            {
                emitOff (activeArpNote);
                activeArpNote = -1;
            }
            return;
        }

        if (heldCount == 0)
        {
            if (activeArpNote >= 0)
            {
                emitOff (activeArpNote);
                activeArpNote = -1;
            }
            stepIndex = 0;
            samplesUntilStep = 0;
            return;
        }

        static constexpr double kStepBeats[5] { 1.0, 0.5, 0.25, 1.0 / 3.0, 1.0 / 6.0 };
        const double beats = kStepBeats[std::clamp (p.arpRate, 0, 4)];
        const double stepSec = beats * 60.0 / std::clamp (bpm, 40.0, 260.0);
        const int stepSamples = std::max (64, static_cast<int> (std::round (stepSec * sampleRate)));
        const int gateSamples = std::max (32, static_cast<int> (std::round (static_cast<double> (stepSamples) * std::clamp (static_cast<double> (p.arpGate), 0.15, 0.98))));

        if (activeArpNote >= 0 && samplesUntilGateOff > 0)
        {
            samplesUntilGateOff -= numSamples;
            if (samplesUntilGateOff <= 0)
            {
                emitOff (activeArpNote);
                activeArpNote = -1;
            }
        }

        samplesUntilStep -= numSamples;
        if (samplesUntilStep <= 0)
        {
            if (activeArpNote >= 0)
            {
                emitOff (activeArpNote);
                activeArpNote = -1;
            }

            const int octs = std::clamp (p.arpOctaves + 1, 1, 3);
            const int total = heldCount * octs;
            int idx = 0;

            if (p.arpMode == ArpUp)
                idx = stepIndex % total;
            else if (p.arpMode == ArpDown)
                idx = (total - 1) - (stepIndex % total);
            else if (p.arpMode == ArpUpDown)
            {
                const int cycle = std::max (1, total * 2 - 2);
                const int pos = stepIndex % cycle;
                idx = pos < total ? pos : (cycle - pos);
            }
            else // ArpDarkRnd
            {
                rng = rng * 1664525u + 1013904223u;
                idx = static_cast<int> ((rng >> 16u) % static_cast<uint32_t> (total));
            }

            const int noteIdx = idx % heldCount;
            const int octShift = (idx / heldCount) * 12;
            const int outNote = std::clamp (heldNotes[static_cast<size_t> (noteIdx)] + octShift, 12, 108);
            const float vel = heldVels[static_cast<size_t> (noteIdx)];

            emitOn (outNote, vel);
            activeArpNote = outNote;
            ++stepIndex;
            samplesUntilStep = stepSamples;
            samplesUntilGateOff = gateSamples;
        }
    }

private:
    void sortHeld() noexcept
    {
        for (int i = 1; i < heldCount; ++i)
        {
            const int kn = heldNotes[static_cast<size_t> (i)];
            const float kv = heldVels[static_cast<size_t> (i)];
            int j = i - 1;
            while (j >= 0 && heldNotes[static_cast<size_t> (j)] > kn)
            {
                heldNotes[static_cast<size_t> (j + 1)] = heldNotes[static_cast<size_t> (j)];
                heldVels[static_cast<size_t> (j + 1)] = heldVels[static_cast<size_t> (j)];
                --j;
            }
            heldNotes[static_cast<size_t> (j + 1)] = kn;
            heldVels[static_cast<size_t> (j + 1)] = kv;
        }
    }

    double sampleRate = 44100.0;
    std::array<int, kMaxHeld> heldNotes {};
    std::array<float, kMaxHeld> heldVels {};
    int heldCount = 0;
    int stepIndex = 0;
    int samplesUntilStep = 0;
    int samplesUntilGateOff = 0;
    int activeArpNote = -1;
    uint32_t rng = 0x51a7b3c9u;
};
} // namespace abyss::dsp

