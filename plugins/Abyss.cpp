// ABYSS — Flagship dark / gritty synthesizer for AS1 PAC.
// Dual PolyBLEP oscillators, FM, sub, noise, up to 7-voice stereo unison with analog drift,
// 24 dB/oct nonlinear ladder filter with dedicated ADSR, multi-mode dirt (tube/fold/crush),
// stereo chorus, mono-legato glide, 2x oversampling, and 12 dark factory presets.

#include <JuceHeader.h>
#include "BuiltInPlugins.h"

#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace abyss
{
constexpr double twoPi = juce::MathConstants<double>::twoPi;
constexpr int maxVoices = 12;
constexpr int maxUnison = 7;

enum OscWave { Saw = 0, Square = 1, Pulse = 2, Tri = 3, Sine = 4 };
enum DirtMode { Tube = 0, Fold = 1, Hard = 2, Crush = 3 };

struct Preset
{
    const char* name;
    int wave1, wave2;
    float oscMix, osc2Semi, osc2Detune, sub, noise, fm;
    int unison;
    float uniDetune, uniSpread, drift;
    float cutoff, res, fEnv, fAtk, fDec, fSus, fRel, keyTrack;
    float aAtk, aDec, aSus, aRel;
    float pEnv, pDec;
    int dirtMode;
    float drive, chorus, lfoRate, lfoFilter, lfoPitch;
    int mono;
    float glide, gainDb;
};

static const std::array<Preset, 12> presets { {
    // name               w1  w2  mix   t2    det   sub   noi   fm    uni  udet  usp   drf    cut    res   fenv  fA     fD     fS     fR     kTrk   aA     aD     aS     aR     pEnv  pD     dm    drv    cho    lfoR   lfoF   lfoP   mono  glide  gain
    { "Evil Reese",      Saw, Saw, 0.55f, -12,  9,    0.85f,0.03f,0.0f,  7,  36,   0.92f,0.22f, 480,   0.38f,2.8f, 0.01f, 0.75f, 0.52f, 0.35f, 0.45f, 0.008f,0.6f,  0.88f, 0.28f, 0,    0.04f, Tube, 0.72f, 0.48f, 0.35f, 0.55f, 0.08f, 1,    0.08f, -5.0f },
    { "Hell Brass",      Saw, Saw, 0.65f, -12,  6,    0.70f,0.04f,0.0f,  7,  28,   0.88f,0.18f, 920,   0.26f,3.6f, 0.025f,0.65f, 0.45f, 0.35f, 0.55f, 0.022f,0.5f,  0.85f, 0.36f, 0,    0.05f, Tube, 0.68f, 0.42f, 0.45f, 0.15f, 0.05f, 0,    0.0f,  -6.5f },
    { "Drill Glide 808", Sine,Tri, 0.18f, -12,  0,    0.95f,0.01f,0.35f, 1,  0,    0.0f, 0.04f, 820,   0.18f,1.4f, 0.001f,0.24f, 0.10f, 0.18f, 0.20f, 0.002f,3.5f,  0.0f,  0.22f, 24,   0.042f,Tube, 0.80f, 0.0f,  0.0f,  0.0f,  0.0f,  1,    0.13f, -2.5f },
    { "Dread Drone",     Square,Saw,0.58f,-12, 11,    0.75f,0.10f,0.25f, 5,  42,   1.0f, 0.45f, 380,   0.32f,1.8f, 0.85f, 2.2f,  0.60f, 2.4f,  0.30f, 0.70f, 1.8f,  0.90f, 2.6f,  0,    0.05f, Tube, 0.58f, 0.75f, 0.22f, 0.85f, 0.28f, 0,    0.0f,  -7.0f },
    { "Acid Filth",      Saw, Square,0.40f,0,   4,    0.45f,0.02f,0.20f, 3,  16,   0.55f,0.12f, 310,   0.82f,4.4f, 0.002f,0.26f, 0.18f, 0.14f, 0.65f, 0.002f,0.45f, 0.76f, 0.14f, 0,    0.03f, Fold, 0.78f, 0.24f, 3.2f,  0.45f, 0.0f,  1,    0.055f,-5.5f },
    { "Screaming FM",    Saw, Sine,0.35f,  7,   3,    0.30f,0.05f,3.4f,  3,  22,   0.78f,0.20f, 2200,  0.46f,2.6f, 0.003f,0.32f, 0.22f, 0.20f, 0.50f, 0.003f,0.65f, 0.70f, 0.22f, 12,   0.04f, Hard, 0.82f, 0.35f, 5.2f,  0.35f, 0.22f, 1,    0.04f, -6.5f },
    { "Dark Choir",      Pulse,Saw,0.50f, 12,   8,    0.40f,0.06f,0.0f,  7,  30,   0.95f,0.35f, 1150,  0.22f,1.2f, 0.35f, 1.1f,  0.65f, 1.2f,  0.50f, 0.28f, 1.2f,  0.88f, 1.3f,  0,    0.05f, Tube, 0.35f, 0.82f, 0.55f, 0.30f, 0.15f, 0,    0.0f,  -6.5f },
    { "Sub Terror",      Sine,Square,0.32f,-12, 5,    1.0f, 0.04f,0.65f, 3,  14,   0.40f,0.10f, 260,   0.25f,2.4f, 0.002f,0.38f, 0.15f, 0.20f, 0.25f, 0.002f,1.6f,  0.65f, 0.25f, 18,   0.055f,Fold, 0.76f, 0.15f, 0.0f,  0.0f,  0.0f,  1,    0.09f, -3.5f },
    { "Grime Lead",      Square,Pulse,0.52f,0,  7,    0.55f,0.03f,0.15f, 5,  24,   0.72f,0.18f, 1650,  0.40f,2.2f, 0.004f,0.28f, 0.35f, 0.18f, 0.60f, 0.004f,0.40f, 0.82f, 0.18f, 0,    0.03f, Hard, 0.70f, 0.36f, 4.5f,  0.22f, 0.16f, 1,    0.045f,-5.5f },
    { "Haunted Bell",    Sine,Tri, 0.42f, 19,   4,    0.20f,0.03f,2.2f,  3,  18,   0.85f,0.28f, 3400,  0.18f,1.6f, 0.001f,1.2f,  0.05f, 1.8f,  0.45f, 0.001f,2.4f,  0.0f,  2.2f,  0,    0.04f, Tube, 0.42f, 0.65f, 0.40f, 0.25f, 0.18f, 0,    0.0f,  -6.0f },
    { "Razor Bass",      Saw, Pulse,0.48f,-12, 12,    0.80f,0.02f,0.30f, 5,  26,   0.65f,0.14f, 680,   0.52f,3.4f, 0.002f,0.22f, 0.38f, 0.16f, 0.50f, 0.002f,0.55f, 0.84f, 0.18f, 7,    0.028f,Crush,0.62f, 0.28f, 0.0f,  0.0f,  0.0f,  1,    0.06f, -5.0f },
    { "Industrial Stomp",Square,Saw,0.60f,-12,  8,    0.90f,0.16f,1.2f,  5,  32,   0.80f,0.25f, 780,   0.48f,3.8f, 0.001f,0.18f, 0.08f, 0.20f, 0.35f, 0.001f,0.65f, 0.20f, 0.28f, 24,   0.048f,Crush,0.84f, 0.32f, 0.0f,  0.0f,  0.0f,  0,    0.0f,  -4.0f }
} };

static inline float polyBlep (double phase, double dt) noexcept
{
    if (phase < dt)
    {
        const double t = phase / dt;
        return (float) (t + t - t * t - 1.0);
    }
    if (phase > 1.0 - dt)
    {
        const double t = (phase - 1.0) / dt;
        return (float) (t * t + t + t + 1.0);
    }
    return 0.0f;
}

static inline float renderOsc (int wave, double phase, double dt) noexcept
{
    phase -= std::floor (phase);
    switch (wave)
    {
        case Saw:    return (float) (2.0 * phase - 1.0) - polyBlep (phase, dt);
        case Square: return (phase < 0.5 ? 1.0f : -1.0f) + polyBlep (phase, dt) - polyBlep (std::fmod (phase + 0.5, 1.0), dt);
        case Pulse:  return (phase < 0.32 ? 1.0f : -1.0f) + polyBlep (phase, dt) - polyBlep (std::fmod (phase + 0.68, 1.0), dt);
        case Tri:    return (float) (1.0 - 4.0 * std::abs (phase - 0.5));
        default:     return (float) std::sin (twoPi * phase);
    }
}

static inline float applyDirt (float x, int mode, float drive, float& hold, int& holdCount) noexcept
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
            const float y = juce::jlimit (-1.0f, 1.0f, x * g * 0.7f);
            return y / (1.0f + drive * 0.45f);
        }
        case Crush:
        {
            const int skip = 1 + (int) (drive * 14.0f);
            if (++holdCount >= skip)
            {
                holdCount = 0;
                const float steps = juce::jmax (3.0f, 24.0f - drive * 18.0f);
                hold = std::round (x * steps) / steps;
            }
            return std::tanh (hold * (1.0f + drive * 2.5f));
        }
        default: // Tube
            return std::tanh (x * g) / std::tanh (1.0f + drive * 2.2f);
    }
}

// Nonlinear 4-pole (24 dB/oct) Ladder Filter with in-loop saturation (zero vuvuzela!)
struct LadderFilter
{
    float s[4] {};

    void reset() noexcept { s[0] = s[1] = s[2] = s[3] = 0.0f; }

    float process (float input, float cutoffHz, float res, double rate) noexcept
    {
        const float fc = juce::jlimit (22.0f, (float) (rate * 0.44), cutoffHz);
        const float f = std::min (0.98f, 2.0f * std::sin (juce::MathConstants<float>::pi * fc / (float) rate));
        const float k = juce::jlimit (0.0f, 3.85f, res * 3.85f);
        const float fb = k * (s[3] - 0.12f * input);
        float x = std::tanh (input - fb);

        for (int i = 0; i < 4; ++i)
        {
            s[i] += f * (x - s[i]);
            s[i] = std::tanh (s[i] * 1.15f) / 1.15f;
            x = s[i];
        }
        return s[3];
    }
};

struct Adsr
{
    enum Stage { Idle, Attack, Decay, Sustain, Release };
    Stage stage = Idle;
    float value = 0.0f;

    void noteOn() noexcept  { stage = Attack; }
    void noteOff() noexcept { if (stage != Idle) stage = Release; }
    bool active() const noexcept { return stage != Idle; }
    void reset() noexcept   { stage = Idle; value = 0.0f; }

    float next (float a, float d, float s, float r, double rate) noexcept
    {
        switch (stage)
        {
            case Attack:
            {
                const float step = 1.0f / juce::jmax (1.0f, a * (float) rate);
                value += step;
                if (value >= 1.0f) { value = 1.0f; stage = Decay; }
                break;
            }
            case Decay:
            {
                const float coef = std::exp (-5.0f / juce::jmax (1.0f, d * (float) rate));
                value = s + (value - s) * coef;
                if (std::abs (value - s) < 1.0e-4f) { value = s; stage = Sustain; }
                break;
            }
            case Sustain:
                value = s;
                break;
            case Release:
            {
                const float coef = std::exp (-5.0f / juce::jmax (1.0f, r * (float) rate));
                value *= coef;
                if (value < 1.0e-4f) { value = 0.0f; stage = Idle; }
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

struct StereoChorus
{
    std::vector<float> bufL, bufR;
    int write = 0;
    double phase = 0.0;

    void prepare (double rate)
    {
        const int size = juce::jmax (64, (int) (0.045 * rate));
        bufL.assign ((size_t) size, 0.0f);
        bufR.assign ((size_t) size, 0.0f);
        write = 0;
        phase = 0.0;
    }

    void process (float& l, float& r, float amount, double rate) noexcept
    {
        if (bufL.empty() || amount <= 0.001f)
            return;

        const int len = (int) bufL.size();
        bufL[(size_t) write] = l;
        bufR[(size_t) write] = r;

        phase += 0.55 / rate;
        if (phase >= 1.0) phase -= 1.0;

        const float mod = (float) std::sin (twoPi * phase);
        const float dL = (float) ((0.012 + 0.004 * mod) * rate);
        const float dR = (float) ((0.016 - 0.004 * mod) * rate);

        auto read = [&] (const std::vector<float>& b, float delay)
        {
            float pos = (float) write - delay;
            while (pos < 0.0f) pos += (float) len;
            const int i = (int) pos;
            const int j = (i + 1 < len) ? i + 1 : 0;
            const float f = pos - (float) i;
            return b[(size_t) i] + (b[(size_t) j] - b[(size_t) i]) * f;
        };

        const float wL = read (bufL, dL);
        const float wR = read (bufR, dR);
        l = l * (1.0f - amount * 0.45f) + wR * amount * 0.55f;
        r = r * (1.0f - amount * 0.45f) + wL * amount * 0.55f;

        if (++write >= len) write = 0;
    }
};

struct Voice
{
    bool active = false;
    int note = -1;
    float vel = 1.0f;
    double curPitch = 60.0, targetPitch = 60.0;
    double p1[maxUnison] {}, p2[maxUnison] {}, subP = 0.0, driftP = 0.0;
    float pitchEnv = 0.0f;
    uint32_t rng = 12345u;
    float holdL = 0.0f, holdR = 0.0f;
    int holdCountL = 0, holdCountR = 0;
    Adsr ampEnv, filtEnv;
    LadderFilter fltL, fltR;

    void start (int midiNote, float velocity, bool legato, float startPitch) noexcept
    {
        note = midiNote;
        vel = velocity;
        targetPitch = (double) midiNote;
        if (! legato)
        {
            curPitch = startPitch;
            pitchEnv = 1.0f;
            ampEnv.noteOn();
            filtEnv.noteOn();
            fltL.reset();
            fltR.reset();
            for (int u = 0; u < maxUnison; ++u)
            {
                p1[u] = (double) u / (double) maxUnison;
                p2[u] = std::fmod (p1[u] + 0.37, 1.0);
            }
            subP = 0.0;
        }
        else
        {
            ampEnv.noteOn();
        }
        active = true;
    }
};

//==============================================================================
class AbyssProcessor final : public juce::AudioProcessor
{
public:
    AbyssProcessor()
        : AudioProcessor (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo(), true)),
          apvts (*this, nullptr, "ABYSS", createLayout()),
          oversampling (2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true)
    {
        applyPreset (0);
    }

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        using F = juce::AudioParameterFloat;
        using C = juce::AudioParameterChoice;
        std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

        p.push_back (std::make_unique<C> ("wave1", "Osc 1 Wave", juce::StringArray { "Saw", "Square", "Pulse", "Tri", "Sine" }, 0));
        p.push_back (std::make_unique<C> ("wave2", "Osc 2 Wave", juce::StringArray { "Saw", "Square", "Pulse", "Tri", "Sine" }, 0));
        p.push_back (std::make_unique<F> ("oscMix", "Osc Mix", 0.0f, 1.0f, 0.55f));
        p.push_back (std::make_unique<F> ("osc2Semi", "Osc 2 Semi", -24.0f, 24.0f, -12.0f));
        p.push_back (std::make_unique<F> ("osc2Detune", "Osc 2 Detune", -50.0f, 50.0f, 9.0f));
        p.push_back (std::make_unique<F> ("sub", "Sub", 0.0f, 1.0f, 0.85f));
        p.push_back (std::make_unique<F> ("noise", "Noise", 0.0f, 1.0f, 0.03f));
        p.push_back (std::make_unique<F> ("fm", "FM", 0.0f, 5.0f, 0.0f));
        p.push_back (std::make_unique<F> ("unison", "Unison", 1.0f, 7.0f, 7.0f));
        p.push_back (std::make_unique<F> ("uniDetune", "Detune", 0.0f, 60.0f, 36.0f));
        p.push_back (std::make_unique<F> ("uniSpread", "Spread", 0.0f, 1.0f, 0.92f));
        p.push_back (std::make_unique<F> ("drift", "Drift", 0.0f, 1.0f, 0.22f));

        juce::NormalisableRange<float> cutRange (30.0f, 16000.0f);
        cutRange.setSkewForCentre (650.0f);
        p.push_back (std::make_unique<F> ("cutoff", "Cutoff", cutRange, 480.0f));
        p.push_back (std::make_unique<F> ("res", "Resonance", 0.0f, 0.98f, 0.38f));
        p.push_back (std::make_unique<F> ("fEnv", "Filter Env", -4.0f, 6.0f, 2.8f));
        p.push_back (std::make_unique<F> ("fAtk", "F Attack", 0.001f, 2.0f, 0.01f));
        p.push_back (std::make_unique<F> ("fDec", "F Decay", 0.01f, 4.0f, 0.75f));
        p.push_back (std::make_unique<F> ("fSus", "F Sustain", 0.0f, 1.0f, 0.52f));
        p.push_back (std::make_unique<F> ("fRel", "F Release", 0.01f, 4.0f, 0.35f));
        p.push_back (std::make_unique<F> ("keyTrack", "Key Track", 0.0f, 1.0f, 0.45f));

        p.push_back (std::make_unique<F> ("aAtk", "Attack", 0.001f, 2.0f, 0.008f));
        p.push_back (std::make_unique<F> ("aDec", "Decay", 0.01f, 6.0f, 0.6f));
        p.push_back (std::make_unique<F> ("aSus", "Sustain", 0.0f, 1.0f, 0.88f));
        p.push_back (std::make_unique<F> ("aRel", "Release", 0.01f, 5.0f, 0.28f));

        p.push_back (std::make_unique<F> ("pEnv", "Pitch Punch", -24.0f, 36.0f, 0.0f));
        p.push_back (std::make_unique<F> ("pDec", "Pitch Decay", 0.005f, 0.5f, 0.04f));

        p.push_back (std::make_unique<C> ("dirtMode", "Dirt Mode", juce::StringArray { "Tube", "Fold", "Hard", "Crush" }, 0));
        p.push_back (std::make_unique<F> ("drive", "Drive", 0.0f, 1.0f, 0.72f));
        p.push_back (std::make_unique<F> ("chorus", "Chorus", 0.0f, 1.0f, 0.48f));
        p.push_back (std::make_unique<F> ("lfoRate", "LFO Rate", 0.0f, 16.0f, 0.35f));
        p.push_back (std::make_unique<F> ("lfoFilter", "LFO Filter", 0.0f, 3.0f, 0.55f));
        p.push_back (std::make_unique<F> ("lfoPitch", "LFO Pitch", 0.0f, 2.0f, 0.08f));

        p.push_back (std::make_unique<juce::AudioParameterBool> ("mono", "Mono", true));
        p.push_back (std::make_unique<F> ("glide", "Glide", 0.0f, 0.5f, 0.08f));
        p.push_back (std::make_unique<F> ("gainDb", "Output", -24.0f, 12.0f, -5.0f));

        return { p.begin(), p.end() };
    }

    void applyPreset (int index)
    {
        if (! juce::isPositiveAndBelow (index, (int) presets.size()))
            return;
        currentPreset = index;
        const auto& pr = presets[(size_t) index];
        auto set = [&] (const char* id, float val)
        {
            if (auto* param = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
                param->setValueNotifyingHost (param->convertTo0to1 (val));
        };
        set ("wave1", (float) pr.wave1); set ("wave2", (float) pr.wave2);
        set ("oscMix", pr.oscMix); set ("osc2Semi", pr.osc2Semi); set ("osc2Detune", pr.osc2Detune);
        set ("sub", pr.sub); set ("noise", pr.noise); set ("fm", pr.fm);
        set ("unison", (float) pr.unison); set ("uniDetune", pr.uniDetune); set ("uniSpread", pr.uniSpread); set ("drift", pr.drift);
        set ("cutoff", pr.cutoff); set ("res", pr.res); set ("fEnv", pr.fEnv);
        set ("fAtk", pr.fAtk); set ("fDec", pr.fDec); set ("fSus", pr.fSus); set ("fRel", pr.fRel); set ("keyTrack", pr.keyTrack);
        set ("aAtk", pr.aAtk); set ("aDec", pr.aDec); set ("aSus", pr.aSus); set ("aRel", pr.aRel);
        set ("pEnv", pr.pEnv); set ("pDec", pr.pDec);
        set ("dirtMode", (float) pr.dirtMode); set ("drive", pr.drive); set ("chorus", pr.chorus);
        set ("lfoRate", pr.lfoRate); set ("lfoFilter", pr.lfoFilter); set ("lfoPitch", pr.lfoPitch);
        set ("mono", (float) pr.mono); set ("glide", pr.glide); set ("gainDb", pr.gainDb);
    }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override
    {
        sr = sampleRate > 1.0 ? sampleRate : 44100.0;
        oversampling.reset();
        oversampling.initProcessing ((size_t) juce::jmax (1, samplesPerBlock));
        osRate = sr * 2.0;
        setLatencySamples (juce::roundToInt (oversampling.getLatencyInSamples()));
        chorus.prepare (sr);
        for (auto& v : voices) v = {};
        heldNotes.clear();
        lfoPhase = 0.0;
    }

    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals noDenormals;
        buffer.clear();

        const bool mono = val ("mono") > 0.5f;
        for (const auto msg : midi)
        {
            const auto m = msg.getMessage();
            if (m.isNoteOn())
            {
                heldNotes.push_back (m.getNoteNumber());
                triggerNote (m.getNoteNumber(), m.getFloatVelocity(), mono);
            }
            else if (m.isNoteOff())
            {
                std::erase (heldNotes, m.getNoteNumber());
                releaseNote (m.getNoteNumber(), mono);
            }
            else if (m.isAllNotesOff() || m.isAllSoundOff())
            {
                heldNotes.clear();
                for (auto& v : voices) { v.active = false; v.ampEnv.reset(); v.filtEnv.reset(); }
            }
        }

        const int wave1 = juce::roundToInt (val ("wave1"));
        const int wave2 = juce::roundToInt (val ("wave2"));
        const float oscMix = val ("oscMix"), osc2Semi = val ("osc2Semi"), osc2Detune = val ("osc2Detune");
        const float sub = val ("sub"), noise = val ("noise"), fm = val ("fm");
        const int unison = juce::jlimit (1, maxUnison, juce::roundToInt (val ("unison")));
        const float uniDetune = val ("uniDetune"), uniSpread = val ("uniSpread"), drift = val ("drift");
        const float cutoff = val ("cutoff"), res = val ("res"), fEnv = val ("fEnv");
        const float fAtk = val ("fAtk"), fDec = val ("fDec"), fSus = val ("fSus"), fRel = val ("fRel"), keyTrack = val ("keyTrack");
        const float aAtk = val ("aAtk"), aDec = val ("aDec"), aSus = val ("aSus"), aRel = val ("aRel");
        const float pEnv = val ("pEnv"), pDec = val ("pDec");
        const int dirtMode = juce::roundToInt (val ("dirtMode"));
        const float drive = val ("drive"), chorusAmt = val ("chorus");
        const float lfoRate = val ("lfoRate"), lfoFilter = val ("lfoFilter"), lfoPitch = val ("lfoPitch");
        const float glide = val ("glide");
        const float outGain = juce::Decibels::decibelsToGain (val ("gainDb"));

        juce::dsp::AudioBlock<float> baseBlock (buffer);
        auto osBlock = oversampling.processSamplesUp (baseBlock);
        auto* outL = osBlock.getChannelPointer (0);
        auto* outR = osBlock.getChannelPointer (1);
        const int count = (int) osBlock.getNumSamples();
        const float uniNorm = 1.0f / std::sqrt ((float) unison);
        const float glideCoef = glide > 0.001f ? (float) std::exp (-1.0 / (glide * osRate * 0.25)) : 0.0f;
        const float pEnvCoef = (float) std::exp (-4.0 / juce::jmax (1.0, (double) pDec * osRate));

        for (int i = 0; i < count; ++i)
        {
            lfoPhase += (double) lfoRate / osRate;
            if (lfoPhase >= 1.0) lfoPhase -= 1.0;
            const float lfo = (float) std::sin (twoPi * lfoPhase);

            float sumL = 0.0f, sumR = 0.0f;
            for (auto& v : voices)
            {
                if (! v.active) continue;

                v.curPitch = v.targetPitch + (v.curPitch - v.targetPitch) * glideCoef;
                v.pitchEnv *= pEnvCoef;
                v.driftP += 0.31 / osRate;
                if (v.driftP >= 1.0) v.driftP -= 1.0;
                const float driftSemi = drift * 0.14f * (float) std::sin (twoPi * v.driftP);

                const double midiPitch = v.curPitch + (double) (pEnv * v.pitchEnv + lfo * lfoPitch + driftSemi);
                const double baseHz = 440.0 * std::pow (2.0, (midiPitch - 69.0) / 12.0);
                const double osc2Ratio = std::pow (2.0, ((double) osc2Semi + (double) osc2Detune * 0.01) / 12.0);

                const float amp = v.ampEnv.next (aAtk, aDec, aSus, aRel, osRate);
                const float fe = v.filtEnv.next (fAtk, fDec, fSus, fRel, osRate);
                if (! v.ampEnv.active()) { v.active = false; continue; }

                float vL = 0.0f, vR = 0.0f;
                for (int u = 0; u < unison; ++u)
                {
                    const float normU = unison > 1 ? ((float) u / (float) (unison - 1)) * 2.0f - 1.0f : 0.0f;
                    const double det = std::pow (2.0, (double) (normU * uniDetune) / 1200.0);
                    const double dt1 = juce::jmin (0.45, baseHz * det / osRate);
                    const double dt2 = juce::jmin (0.45, baseHz * det * osc2Ratio / osRate);

                    const float o2 = renderOsc (wave2, v.p2[u], dt2);
                    const double fmOff = fm > 0.001f ? (double) (fm * (0.25f + 0.75f * amp) * o2 / (float) twoPi) : 0.0;
                    const float o1 = renderOsc (wave1, v.p1[u] + fmOff, dt1);
                    const float mixed = o1 * (1.0f - oscMix) + o2 * oscMix;

                    const float pan = normU * uniSpread;
                    const float gL = 0.5f * (1.0f - pan * 0.8f);
                    const float gR = 0.5f * (1.0f + pan * 0.8f);
                    vL += mixed * gL;
                    vR += mixed * gR;

                    v.p1[u] += dt1; v.p1[u] -= std::floor (v.p1[u]);
                    v.p2[u] += dt2; v.p2[u] -= std::floor (v.p2[u]);
                }

                vL *= uniNorm * 1.4f;
                vR *= uniNorm * 1.4f;

                if (sub > 0.001f)
                {
                    const double dtS = juce::jmin (0.45, baseHz * 0.5 / osRate);
                    const float subSig = sub * (float) std::sin (twoPi * v.subP);
                    vL += subSig; vR += subSig;
                    v.subP += dtS; v.subP -= std::floor (v.subP);
                }

                if (noise > 0.001f)
                {
                    v.rng = v.rng * 1664525u + 1013904223u;
                    const float n = noise * 0.6f * ((float) (v.rng >> 8) / 8388608.0f - 1.0f);
                    vL += n; vR += n;
                }

                const float trackOct = keyTrack * (float) (v.curPitch - 60.0) / 12.0f;
                const float cutHz = cutoff * std::pow (2.0f, fEnv * fe + lfo * lfoFilter + trackOct);
                vL = v.fltL.process (vL, cutHz, res, osRate);
                vR = v.fltR.process (vR, cutHz, res, osRate);

                vL = applyDirt (vL, dirtMode, drive, v.holdL, v.holdCountL);
                vR = applyDirt (vR, dirtMode, drive, v.holdR, v.holdCountR);

                const float g = amp * v.vel;
                sumL += vL * g;
                sumR += vR * g;
            }

            outL[i] = sumL * 0.48f;
            outR[i] = sumR * 0.48f;
        }

        oversampling.processSamplesDown (baseBlock);

        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            chorus.process (l[i], r[i], chorusAmt, sr);
            l[i] = std::tanh (l[i] * outGain);
            r[i] = std::tanh (r[i] * outGain);
            const int idx = scopeWrite.load (std::memory_order_relaxed);
            scope[(size_t) idx].store (0.5f * (l[i] + r[i]), std::memory_order_relaxed);
            scopeWrite.store ((idx + 1) % scopeSize, std::memory_order_relaxed);
        }
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "ABYSS"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.5; }
    int getNumPrograms() override { return (int) presets.size(); }
    int getCurrentProgram() override { return currentPreset; }
    void setCurrentProgram (int i) override { applyPreset (i); }
    const juce::String getProgramName (int i) override { return juce::isPositiveAndBelow (i, (int) presets.size()) ? presets[(size_t) i].name : juce::String(); }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        if (auto xml = apvts.copyState().createXml())
        {
            xml->setAttribute ("preset", currentPreset);
            copyXmlToBinary (*xml, dest);
        }
    }

    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName (apvts.state.getType()))
        {
            currentPreset = xml->getIntAttribute ("preset", 0);
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
        }
    }

    static constexpr int scopeSize = 256;
    std::array<std::atomic<float>, scopeSize> scope {};
    std::atomic<int> scopeWrite { 0 };
    juce::AudioProcessorValueTreeState apvts;
    int currentPreset = 0;

private:
    float val (const char* id) const noexcept
    {
        if (auto* p = apvts.getRawParameterValue (id))
            return p->load (std::memory_order_relaxed);
        return 0.0f;
    }

    void triggerNote (int note, float vel, bool mono) noexcept
    {
        if (mono)
        {
            auto& v = voices[0];
            const bool legato = v.active && heldNotes.size() > 1;
            const float start = v.active ? (float) v.curPitch : (float) note;
            v.start (note, vel, legato, start);
            return;
        }
        Voice* chosen = &voices[0];
        for (auto& v : voices)
            if (! v.active) { chosen = &v; break; }
        chosen->start (note, vel, false, (float) note);
    }

    void releaseNote (int note, bool mono) noexcept
    {
        if (mono)
        {
            auto& v = voices[0];
            if (! heldNotes.empty())
                v.targetPitch = (double) heldNotes.back();
            else
            {
                v.ampEnv.noteOff();
                v.filtEnv.noteOff();
            }
            return;
        }
        for (auto& v : voices)
            if (v.active && v.note == note)
            {
                v.ampEnv.noteOff();
                v.filtEnv.noteOff();
            }
    }

    double sr = 44100.0, osRate = 88200.0, lfoPhase = 0.0;
    juce::dsp::Oversampling<float> oversampling;
    std::array<Voice, maxVoices> voices {};
    std::vector<int> heldNotes;
    StereoChorus chorus;
};

//==============================================================================
// Custom dark anthracite hardware UI matching Auto EQ / Master Channel aesthetic
const juce::Colour bgCol     { 0xff22262E };
const juce::Colour panelCol  { 0xff2F3541 };
const juce::Colour wellCol   { 0xff181C24 };
const juce::Colour lineCol   { 0xff5E687C };
const juce::Colour textCol   { 0xffF0F2F6 };
const juce::Colour dimCol    { 0xffB0B8C7 };
const juce::Colour accentCol { 0xffE07A2F };

class AbyssLook final : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override
    {
        const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
        const auto c = area.getCentre();
        const float r = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 3.0f;
        const float ang = a0 + pos * (a1 - a0);
        juce::Path track, arc;
        track.addCentredArc (c.x, c.y, r, r, 0.0f, a0, a1, true);
        arc.addCentredArc (c.x, c.y, r, r, 0.0f, a0, ang, true);
        g.setColour (wellCol);
        g.strokePath (track, { 3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
        g.setColour (accentCol);
        g.strokePath (arc, { 3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
        const auto disc = juce::Rectangle<float> (r * 1.48f, r * 1.48f).withCentre (c);
        g.setColour (s.isMouseOverOrDragging() ? panelCol.brighter (0.28f) : panelCol.brighter (0.12f));
        g.fillEllipse (disc);
        g.setColour (lineCol);
        g.drawEllipse (disc, 1.0f);
        g.setColour (textCol);
        g.drawLine ({ c.getPointOnCircumference (r * 0.25f, ang), c.getPointOnCircumference (r * 0.65f, ang) }, 2.2f);
    }
};

class AbyssEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit AbyssEditor (AbyssProcessor& p) : AudioProcessorEditor (p), proc (p)
    {
        setLookAndFeel (&look);

        presetBox.onChange = [this] { proc.applyPreset (presetBox.getSelectedItemIndex()); };
        for (size_t i = 0; i < presets.size(); ++i)
            presetBox.addItem (presets[i].name, (int) i + 1);
        presetBox.setSelectedItemIndex (proc.currentPreset, juce::dontSendNotification);
        addAndMakeVisible (presetBox);

        auto addBox = [&] (const char* id, juce::ComboBox& box, const juce::StringArray& items)
        {
            box.addItemList (items, 1);
            addAndMakeVisible (box);
            boxAtts.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, id, box));
        };
        addBox ("wave1", wave1Box, { "Saw", "Square", "Pulse", "Tri", "Sine" });
        addBox ("wave2", wave2Box, { "Saw", "Square", "Pulse", "Tri", "Sine" });
        addBox ("dirtMode", dirtBox, { "Tube", "Fold", "Hard", "Crush" });

        auto addKnob = [&] (const char* id, const char* label)
        {
            auto k = std::make_unique<Knob>();
            k->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 16);
            k->slider.setColour (juce::Slider::textBoxTextColourId, textCol);
            k->slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            k->label.setText (label, juce::dontSendNotification);
            k->label.setJustificationType (juce::Justification::centred);
            k->label.setColour (juce::Label::textColourId, dimCol);
            k->label.setFont (juce::FontOptions (11.5f));
            addAndMakeVisible (k->slider);
            addAndMakeVisible (k->label);
            k->att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k->slider);
            knobs.push_back (std::move (k));
        };

        // 0..10 OSC + UNISON
        addKnob ("oscMix", "Mix"); addKnob ("osc2Semi", "Semi 2"); addKnob ("sub", "Sub");
        addKnob ("noise", "Noise"); addKnob ("fm", "FM"); addKnob ("unison", "Unison");
        addKnob ("uniDetune", "Detune"); addKnob ("uniSpread", "Spread"); addKnob ("drift", "Drift");
        // 9..16 FILTER
        addKnob ("cutoff", "Cutoff"); addKnob ("res", "Reso"); addKnob ("fEnv", "F Env");
        addKnob ("fAtk", "F Atk"); addKnob ("fDec", "F Dec"); addKnob ("fSus", "F Sus"); addKnob ("fRel", "F Rel");
        addKnob ("keyTrack", "KeyTrk");
        // 17..20 AMP ENV
        addKnob ("aAtk", "Attack"); addKnob ("aDec", "Decay"); addKnob ("aSus", "Sustain"); addKnob ("aRel", "Release");
        // 21..28 DIRT / PITCH / LFO / OUT
        addKnob ("drive", "Drive"); addKnob ("chorus", "Chorus"); addKnob ("pEnv", "Punch"); addKnob ("pDec", "P Dec");
        addKnob ("lfoRate", "LFO Hz"); addKnob ("lfoFilter", "LFO Flt"); addKnob ("lfoPitch", "LFO Pit");
        addKnob ("glide", "Glide"); addKnob ("gainDb", "Output");

        monoBtn.setButtonText ("MONO");
        monoBtn.setColour (juce::ToggleButton::textColourId, textCol);
        addAndMakeVisible (monoBtn);
        monoAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "mono", monoBtn);

        startTimerHz (30);
        setSize (920, 560);
    }

    ~AbyssEditor() override { setLookAndFeel (nullptr); }

    void timerCallback() override { repaint (scopeArea); }

    void resized() override
    {
        auto b = getLocalBounds().reduced (14);
        auto top = b.removeFromTop (44);
        presetBox.setBounds (top.removeFromRight (220).reduced (0, 6));
        scopeArea = top.removeFromRight (210).reduced (12, 4);
        b.removeFromTop (10);

        auto row1 = b.removeFromTop (240);
        auto row2 = b.withTrimmedTop (10);

        oscPanel = row1.removeFromLeft (448);
        row1.removeFromLeft (10);
        fltPanel = row1;

        ampPanel = row2.removeFromLeft (310);
        row2.removeFromLeft (10);
        fxPanel = row2;

        // Place OSC boxes & knobs
        auto o = oscPanel.reduced (12);
        auto oHead = o.removeFromTop (28);
        oHead.removeFromLeft (90);
        wave1Box.setBounds (oHead.removeFromLeft (105).reduced (0, 2));
        oHead.removeFromLeft (10);
        wave2Box.setBounds (oHead.removeFromLeft (105).reduced (0, 2));
        o.removeFromTop (8);
        placeGrid (o, 0, 9, 5);

        // Place Filter knobs
        auto f = fltPanel.reduced (12);
        f.removeFromTop (36);
        placeGrid (f, 9, 8, 4);

        // Place Amp knobs
        auto a = ampPanel.reduced (12);
        a.removeFromTop (36);
        placeGrid (a, 17, 4, 2);

        // Place FX/Dirt/LFO/Out
        auto x = fxPanel.reduced (12);
        auto xHead = x.removeFromTop (28);
        xHead.removeFromLeft (115);
        dirtBox.setBounds (xHead.removeFromLeft (105).reduced (0, 2));
        xHead.removeFromLeft (14);
        monoBtn.setBounds (xHead.removeFromLeft (80));
        x.removeFromTop (8);
        placeGrid (x, 21, 9, 5);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bgCol);
        g.setColour (textCol);
        g.setFont (juce::FontOptions (24.0f, juce::Font::bold));
        g.drawText ("ABYSS", 16, 12, 140, 32, juce::Justification::centredLeft);
        g.setColour (accentCol);
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawText ("DARK SYNTH ENGINE", 110, 20, 180, 20, juce::Justification::centredLeft);

        // Live scope
        g.setColour (wellCol);
        g.fillRoundedRectangle (scopeArea.toFloat(), 5.0f);
        g.setColour (lineCol);
        g.drawRoundedRectangle (scopeArea.toFloat().reduced (0.5f), 5.0f, 1.0f);
        juce::Path wave;
        const int readStart = proc.scopeWrite.load (std::memory_order_relaxed);
        for (int i = 0; i < AbyssProcessor::scopeSize; ++i)
        {
            const float s = proc.scope[(size_t) ((readStart + i) % AbyssProcessor::scopeSize)].load (std::memory_order_relaxed);
            const float px = (float) scopeArea.getX() + 4.0f + (float) i / (float) (AbyssProcessor::scopeSize - 1) * ((float) scopeArea.getWidth() - 8.0f);
            const float py = (float) scopeArea.getCentreY() - juce::jlimit (-1.0f, 1.0f, s) * ((float) scopeArea.getHeight() * 0.42f);
            if (i == 0) wave.startNewSubPath (px, py);
            else wave.lineTo (px, py);
        }
        g.setColour (accentCol);
        g.strokePath (wave, juce::PathStrokeType (1.6f));

        auto drawPanel = [&] (juce::Rectangle<int> r, const char* title)
        {
            const auto rf = r.toFloat().reduced (0.5f);
            g.setColour (panelCol);
            g.fillRoundedRectangle (rf, 7.0f);
            g.setColour (lineCol);
            g.drawRoundedRectangle (rf, 7.0f, 1.0f);
            g.setColour (accentCol);
            g.fillRect (r.getX() + 12, r.getY() + 10, 3, 14);
            g.setColour (textCol);
            g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
            g.drawText (title, r.getX() + 22, r.getY() + 8, 160, 18, juce::Justification::centredLeft);
        };

        drawPanel (oscPanel, "OSCILLATORS");
        drawPanel (fltPanel, "LADDER FILTER");
        drawPanel (ampPanel, "AMP ENV");
        drawPanel (fxPanel,  "DIRT / LFO / OUT");
    }

private:
    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };

    void placeGrid (juce::Rectangle<int> area, int start, int count, int cols)
    {
        const int rows = (count + cols - 1) / cols;
        const int cw = area.getWidth() / cols;
        const int ch = area.getHeight() / juce::jmax (1, rows);
        for (int i = 0; i < count; ++i)
        {
            const int r = i / cols, c = i % cols;
            auto cell = juce::Rectangle<int> (area.getX() + c * cw, area.getY() + r * ch, cw, ch).reduced (3);
            knobs[(size_t) (start + i)]->label.setBounds (cell.removeFromTop (15));
            knobs[(size_t) (start + i)]->slider.setBounds (cell);
        }
    }

    AbyssProcessor& proc;
    AbyssLook look;
    juce::ComboBox presetBox, wave1Box, wave2Box, dirtBox;
    juce::ToggleButton monoBtn;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> monoAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> boxAtts;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::Rectangle<int> scopeArea, oscPanel, fltPanel, ampPanel, fxPanel;
};

juce::AudioProcessorEditor* AbyssProcessor::createEditor() { return new AbyssEditor (*this); }
} // namespace abyss

std::unique_ptr<juce::AudioProcessor> createAbyss()
{
    return std::make_unique<abyss::AbyssProcessor>();
}
