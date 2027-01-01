#pragma once

#include "../AbyssParams.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace abyss::dsp
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 6.28318530717958647692;
constexpr int kMaxVoices = 16;
constexpr int kMaxUnison = 7;

inline float clampf (float v, float lo, float hi) noexcept { return std::max (lo, std::min (hi, v)); }
inline double clampd (double v, double lo, double hi) noexcept { return std::max (lo, std::min (hi, v)); }
inline float flushDenormal (float x) noexcept { return std::abs (x) < 1.0e-20f ? 0.0f : x; }

/** Precomputed band-limited dark wavetables (Dark Reese Table, Haunted Choir Formant, Metallic Bell). */
class DarkTables
{
public:
    static constexpr int kTables = 3;
    static constexpr int kFrames = 4;
    static constexpr int kSize = 1024;

    DarkTables()
    {
        for (int t = 0; t < kTables; ++t)
        {
            for (int f = 0; f < kFrames; ++f)
            {
                auto& dst = data[t][f];
                dst.fill (0.0f);
                const double mf = static_cast<double> (f) / static_cast<double> (kFrames - 1);
                for (int n = 1; n <= 36; ++n)
                {
                    double a = 0.0;
                    if (t == 0) // Dark Reese/Growl Table: odd+even harmonic shift with dark notch
                    {
                        const double notch = 1.0 - 0.7 * std::exp (-std::pow ((n - (3.0 + mf * 8.0)) / 2.2, 2.0));
                        a = (1.0 / std::pow (static_cast<double> (n), 0.85 - 0.25 * mf)) * notch;
                    }
                    else if (t == 1) // Dark Choir Formants: vocal peaks moving from "Oo" to "Ah" to "Ee"
                    {
                        const double f1 = 2.5 + mf * 3.5;
                        const double f2 = 6.5 + mf * 9.0;
                        const double g1 = std::exp (-std::pow ((n - f1) / 1.8, 2.0));
                        const double g2 = 0.75 * std::exp (-std::pow ((n - f2) / 2.6, 2.0));
                        a = (n == 1 ? 0.8 : 0.0) + (g1 + g2) / std::sqrt (static_cast<double> (n));
                    }
                    else // Metal Bell: eerie metallic overtones
                    {
                        if (n == 1 || n == 2 || n == 3 || n == 5 || n == 7 || n == 11 || n == 13 || n == 17 || n == 23)
                            a = (1.0 / std::pow (static_cast<double> (n), 0.65 - 0.3 * mf));
                    }
                    if (a == 0.0)
                        continue;
                    for (int i = 0; i < kSize; ++i)
                    {
                        const double ph = static_cast<double> (i) / static_cast<double> (kSize);
                        dst[static_cast<size_t> (i)] += static_cast<float> (a * std::sin (kTwoPi * n * ph));
                    }
                }
                float peak = 0.0f;
                for (float s : dst) peak = std::max (peak, std::abs (s));
                if (peak > 1.0e-5f)
                    for (float& s : dst) s /= peak;
            }
        }
    }

    static const DarkTables& instance()
    {
        static const DarkTables tbl;
        return tbl;
    }

    float lookup (int tableIdx, double phase, float morph01) const noexcept
    {
        const int t = std::clamp (tableIdx, 0, kTables - 1);
        const float mf = clampf (morph01, 0.0f, 1.0f) * static_cast<float> (kFrames - 1);
        const int f0 = std::min (static_cast<int> (mf), kFrames - 2);
        const float fracF = mf - static_cast<float> (f0);

        const double idx = (phase - std::floor (phase)) * static_cast<double> (kSize);
        const int i0 = static_cast<int> (idx) & (kSize - 1);
        const int i1 = (i0 + 1) & (kSize - 1);
        const float frac = static_cast<float> (idx - std::floor (idx));

        const auto& a = data[t][f0];
        const auto& b = data[t][f0 + 1];
        const float s0 = a[static_cast<size_t> (i0)] + frac * (a[static_cast<size_t> (i1)] - a[static_cast<size_t> (i0)]);
        const float s1 = b[static_cast<size_t> (i0)] + frac * (b[static_cast<size_t> (i1)] - b[static_cast<size_t> (i0)]);
        return s0 + fracF * (s1 - s0);
    }

private:
    std::array<std::array<std::array<float, kSize>, kFrames>, kTables> data {};
};

inline float polyBlep (double phase, double dt) noexcept
{
    if (dt <= 0.0) return 0.0f;
    if (phase < dt)
    {
        const double t = phase / dt;
        return static_cast<float> (t + t - t * t - 1.0);
    }
    if (phase > 1.0 - dt)
    {
        const double t = (phase - 1.0) / dt;
        return static_cast<float> (t * t + t + t + 1.0);
    }
    return 0.0f;
}

inline float renderOsc (int wave, double phase, double dt, float morph01) noexcept
{
    phase -= std::floor (phase);
    switch (wave)
    {
        case Saw:
            return static_cast<float> (2.0 * phase - 1.0) - polyBlep (phase, dt);
        case Square:
        {
            const double p2 = phase + 0.5 >= 1.0 ? phase - 0.5 : phase + 0.5;
            return (phase < 0.5 ? 1.0f : -1.0f) + polyBlep (phase, dt) - polyBlep (p2, dt);
        }
        case Pulse:
        {
            const double pw = clampd (static_cast<double> (morph01), 0.08, 0.92);
            double p2 = phase + (1.0 - pw);
            if (p2 >= 1.0) p2 -= 1.0;
            return (phase < pw ? 1.0f : -1.0f) + polyBlep (phase, dt) - polyBlep (p2, dt);
        }
        case Tri:
            return static_cast<float> (1.0 - 4.0 * std::abs (phase - 0.5));
        case Sine:
            return std::sin (static_cast<float> (kTwoPi * phase));
        case DarkTable:
            return DarkTables::instance().lookup (0, phase, morph01);
        case ChoirTable:
            return DarkTables::instance().lookup (1, phase, morph01);
        default: // MetalBell
            return DarkTables::instance().lookup (2, phase, morph01);
    }
}

inline float applyDirt (float x, int mode, float drive, float& hold, int& holdCount) noexcept
{
    if (drive <= 0.001f)
        return x;

    const float g = 1.0f + drive * 9.0f;
    switch (mode)
    {
        case Fold:
        {
            const float y = std::sin (x * g * 0.85f);
            return x + (y - x) * drive;
        }
        case Hard:
        {
            const float y = clampf (x * g * 0.7f, -1.0f, 1.0f);
            return y / (1.0f + drive * 0.45f);
        }
        case Crush:
        {
            const int skip = 1 + static_cast<int> (drive * 14.0f);
            if (++holdCount >= skip)
            {
                holdCount = 0;
                const float steps = std::max (3.0f, 24.0f - drive * 18.0f);
                hold = std::round (x * steps) / steps;
            }
            return std::tanh (hold * (1.0f + drive * 2.5f));
        }
        default: // Tube
            return std::tanh (x * g) / std::tanh (1.0f + drive * 2.2f);
    }
}

/** Multi-mode Zero-Delay-Feedback Filter (24 dB nonlinear Ladder + 12 dB SVF LP/BP/HP). */
struct MultiFilter
{
    double s[4] {};
    double ic1 = 0.0, ic2 = 0.0;

    void reset() noexcept
    {
        s[0] = s[1] = s[2] = s[3] = 0.0;
        ic1 = ic2 = 0.0;
    }

    float process (float input, int mode, float cutoffHz, float res01, float drive01, double rate) noexcept
    {
        const double fc = clampd (static_cast<double> (cutoffHz), 22.0, rate * 0.44);
        const double drv = 1.0 + static_cast<double> (drive01) * 2.4;

        if (mode == Ladder24)
        {
            const double wc = std::tan (kPi * fc / rate);
            const double g = wc / (1.0 + wc);
            const double G = g * g * g * g;
            const double k = clampd (static_cast<double> (res01), 0.0, 0.96) * 3.85;
            const double x = std::tanh (static_cast<double> (input) * drv);
            const double S = g * g * g * s[0] + g * g * s[1] + g * s[2] + s[3];
            const double u = (x - k * S) / (1.0 + k * G);
            double v = u;
            for (int i = 0; i < 4; ++i)
            {
                const double vn = (v - s[i]) * g;
                const double out = vn + s[i];
                s[i] = out + vn;
                v = std::tanh (out);
            }
            return static_cast<float> (v * (1.0 + k * 0.18));
        }

        // 12 dB TPT SVF (Acid LP / BP / HP)
        const double g = std::tan (kPi * fc / rate);
        const double q = 0.65 + clampd (static_cast<double> (res01), 0.0, 0.96) * 11.5;
        const double k = 1.0 / q;
        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1;
        const double a3 = g * a2;
        const double v0 = std::tanh (static_cast<double> (input) * drv);
        const double v3 = v0 - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;

        if (mode == AcidLp12)   return static_cast<float> (v2);
        if (mode == BandPass12) return static_cast<float> (v1);
        return static_cast<float> (v0 - k * v1 - v2); // HighPass12
    }
};

struct Adsr
{
    enum Stage { Idle, Attack, Decay, Sustain, Release, Killing };
    Stage stage = Idle;
    float value = 0.0f;

    void noteOn() noexcept       { stage = Attack; }
    void noteOff() noexcept      { if (stage != Idle && stage != Killing) stage = Release; }
    void kill() noexcept         { if (stage != Idle) stage = Killing; }
    bool active() const noexcept { return stage != Idle; }
    void reset() noexcept        { stage = Idle; value = 0.0f; }

    float next (float a, float d, float s, float r, double rate) noexcept
    {
        switch (stage)
        {
            case Attack:
            {
                const float step = 1.0f / std::max (1.0f, a * static_cast<float> (rate));
                value += step;
                if (value >= 1.0f) { value = 1.0f; stage = Decay; }
                break;
            }
            case Decay:
            {
                const float coef = std::exp (-5.0f / std::max (1.0f, d * static_cast<float> (rate)));
                value = s + (value - s) * coef;
                if (std::abs (value - s) < 1.0e-4f) { value = s; stage = Sustain; }
                break;
            }
            case Sustain:
                value = s;
                break;
            case Release:
            {
                const float coef = std::exp (-6.5f / std::max (1.0f, r * static_cast<float> (rate)));
                value *= coef;
                if (value < 1.0e-4f) { value = 0.0f; stage = Idle; }
                break;
            }
            case Killing:
            {
                const float step = 1.0f / std::max (1.0f, 0.005f * static_cast<float> (rate));
                value -= step;
                if (value <= 0.0f) { value = 0.0f; stage = Idle; }
                break;
            }
            case Idle:
            default:
                value = 0.0f;
                break;
        }
        return value;
    }
};

struct Voice
{
    bool active = false;
    bool released = false;
    bool sustainedByPedal = false;
    int note = -1;
    float vel = 1.0f;
    uint64_t age = 0;
    double curPitch = 60.0, targetPitch = 60.0;
    double p1[kMaxUnison] {}, p2[kMaxUnison] {}, subP = 0.0, driftP = 0.0;
    float pitchEnv = 0.0f;
    uint32_t rng = 12345u;
    float holdL = 0.0f, holdR = 0.0f;
    int holdCountL = 0, holdCountR = 0;
    Adsr ampEnv, filtEnv;
    MultiFilter fltL, fltR;

    void reset() noexcept
    {
        active = released = sustainedByPedal = false;
        note = -1;
        ampEnv.reset();
        filtEnv.reset();
        fltL.reset();
        fltR.reset();
    }

    void start (int midiNote, float velocity, bool legato, double startPitch, uint64_t newAge) noexcept
    {
        note = midiNote;
        vel = clampf (velocity, 0.01f, 1.0f);
        age = newAge;
        released = false;
        sustainedByPedal = false;
        targetPitch = static_cast<double> (midiNote);

        if (! legato)
        {
            curPitch = startPitch;
            pitchEnv = 1.0f;
            ampEnv.noteOn();
            filtEnv.noteOn();
            fltL.reset();
            fltR.reset();
            rng = static_cast<uint32_t> (newAge * 1664525u + static_cast<uint32_t> (midiNote) * 1013904223u);
            for (int u = 0; u < kMaxUnison; ++u)
            {
                p1[u] = static_cast<double> (u) / static_cast<double> (kMaxUnison);
                p2[u] = std::fmod (p1[u] + 0.37, 1.0);
            }
            subP = 0.0;
            holdL = holdR = 0.0f;
            holdCountL = holdCountR = 0;
        }
        else
        {
            ampEnv.noteOn();
        }
        active = true;
    }
};
} // namespace abyss::dsp

