#include "PluginProcessor.h"
#include "EqResponse.h"

#if JUCE_WINDOWS
 #include <float.h>
#endif

namespace
{
using APVTS = juce::AudioProcessorValueTreeState;

std::atomic<float>* value(APVTS& state, juce::StringRef id) noexcept
{
    return state.getRawParameterValue(id);
}

float read(APVTS& state, juce::StringRef id) noexcept
{
    const auto* parameter = value(state, id);
    return parameter != nullptr ? parameter->load(std::memory_order_relaxed) : 0.0f;
}

juce::String bandId(int band, const char* suffix)
{
    return "eq" + juce::String(band + 1) + suffix;
}

std::unique_ptr<juce::RangedAudioParameter> knob(const juce::String& id, const juce::String& name,
    float low, float high, float initial, float interval = 0.01f)
{
    return std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { id, 1 }, name,
        juce::NormalisableRange<float>(low, high, interval), initial);
}

std::unique_ptr<juce::RangedAudioParameter> toggle(const char* id, const char* name, bool initial = true)
{
    return std::make_unique<juce::AudioParameterBool>(juce::ParameterID { id, 1 }, name, initial);
}

float logCosh(float x) noexcept
{
    const float magnitude = std::abs(x);
    return magnitude + std::log1p(std::exp(-2.0f * magnitude)) - std::log(2.0f);
}

float adaaTanh(float x, float bias, float& previous) noexcept
{
    const float shifted = x + bias;
    const float previousShifted = previous + bias;
    const float delta = shifted - previousShifted;
    const float shaped = std::abs(delta) < 1.0e-5f
        ? std::tanh(0.5f * (shifted + previousShifted))
        : (logCosh(shifted) - logCosh(previousShifted)) / delta;
    previous = x;
    return shaped;
}

float adaaAtan(float x, float& previous) noexcept
{
    const auto antiderivative = [](float value)
    {
        return value * std::atan(value) - 0.5f * std::log1p(value * value);
    };
    const float delta = x - previous;
    const float shaped = std::abs(delta) < 1.0e-5f
        ? std::atan(0.5f * (x + previous))
        : (antiderivative(x) - antiderivative(previous)) / delta;
    previous = x;
    return shaped;
}

// First-order ADAA averages neighbouring samples, which costs highs and shifts the wet signal by half a sample.
// This is the part of the input the average drops; adding it back leaves the highs of the voice intact.
float adaaAir(float sample, float drive, float previousDriven) noexcept
{
    return 0.5f * (sample - previousDriven / juce::jmax(1.0e-5f, drive));
}

float saturateTube(float sample, float drive, float& memory) noexcept
{
    constexpr float bias = 0.24f;
    const float slope = drive * (1.0f - std::tanh(bias) * std::tanh(bias));
    const float air = adaaAir(sample, drive, memory);
    const float shaped = adaaTanh(sample * drive, bias, memory) - std::tanh(bias);
    return shaped / juce::jmax(1.0e-5f, slope) + air;
}

float saturateTapeLow(float sample, float drive, float& memory) noexcept
{
    const float air = adaaAir(sample, drive, memory);
    return adaaAtan(sample * drive, memory) / juce::jmax(1.0e-5f, drive) + air;
}

float saturateTapeHigh(float sample, float drive, float& memory) noexcept
{
    const float highDrive = drive * 2.4f;
    const float air = adaaAir(sample, highDrive, memory);
    const float shaped = adaaTanh(sample * highDrive, 0.0f, memory);
    return shaped / juce::jmax(1.0e-5f, highDrive) + air;
}

float saturateTransistor(float sample, float drive) noexcept
{
    const float driven = sample * drive;
    // A smooth, mildly asymmetric transfer keeps the transistor mode audible
    // without excessive harmonic buildup at the upper end of the drive range.
    const float asymmetric = driven + 0.08f * driven * std::abs(driven);
    const float shaped = std::tanh(asymmetric);
    return shaped / juce::jmax(1.0e-5f, drive);
}

float clipCurve(float x, float knee) noexcept
{
    const float sign = x < 0.0f ? -1.0f : 1.0f;
    const float magnitude = std::abs(x);
    const float softness = juce::jlimit(0.0f, 1.0f, knee);
    if (softness <= 0.0001f)
        return sign * juce::jmin(magnitude, 1.0f);

    const float start = 1.0f - softness;
    const float end = 1.0f + softness;
    if (magnitude <= start)
        return x;
    if (magnitude >= end)
        return sign;

    const float width = end - start;
    const float t = (magnitude - start) / width;
    const float t2 = t * t;
    const float t3 = t2 * t;
    const float shaped = (2.0f * t3 - 3.0f * t2 + 1.0f) * start
        + (t3 - 2.0f * t2 + t) * width
        + (-2.0f * t3 + 3.0f * t2);
    return sign * shaped;
}

constexpr float clipKnee = 0.20f;
constexpr float clipTableMaxDb = 3.0f;
constexpr int clipTableSize = 97;

// Peak-to-ceiling ratio at which the soft knee lowers a peak by exactly the requested amount.
const std::array<float, clipTableSize>& clipDriveTable() noexcept
{
    static const auto table = []
    {
        std::array<float, clipTableSize> values {};
        for (int index = 0; index < clipTableSize; ++index)
        {
            const float reductionDb = clipTableMaxDb * (float) index / (float) (clipTableSize - 1);
            const float wanted = juce::Decibels::decibelsToGain(-reductionDb);
            float low = 1.0f - clipKnee, high = 8.0f;
            for (int step = 0; step < 40; ++step)
            {
                const float mid = 0.5f * (low + high);
                if (clipCurve(mid, clipKnee) / mid > wanted)
                    low = mid;
                else
                    high = mid;
            }
            values[(size_t) index] = 0.5f * (low + high);
        }
        return values;
    }();
    return table;
}

float clipDriveForReduction(float reductionDb) noexcept
{
    const auto& table = clipDriveTable();
    const float position = juce::jlimit(0.0f, (float) (clipTableSize - 1),
        reductionDb / clipTableMaxDb * (float) (clipTableSize - 1));
    const int index = juce::jmin(clipTableSize - 2, (int) position);
    const float fraction = position - (float) index;
    return table[(size_t) index] + (table[(size_t) index + 1] - table[(size_t) index]) * fraction;
}

float clipAntiderivative(float x, float knee) noexcept
{
    const float magnitude = std::abs(x);
    const float softness = juce::jlimit(0.0f, 1.0f, knee);
    float integral = 0.0f;
    if (softness <= 0.0001f)
    {
        integral = magnitude <= 1.0f ? 0.5f * magnitude * magnitude : magnitude - 0.5f;
    }
    else
    {
        const float start = 1.0f - softness;
        const float end = 1.0f + softness;
        if (magnitude <= start)
        {
            integral = 0.5f * magnitude * magnitude;
        }
        else
        {
            const float width = end - start;
            const float clipped = juce::jmin(magnitude, end);
            const float t = (clipped - start) / width;
            const float t2 = t * t;
            const float t3 = t2 * t;
            const float t4 = t2 * t2;
            const float hermite = start * (0.5f * t4 - t3 + t)
                + width * (0.25f * t4 - (2.0f / 3.0f) * t3 + 0.5f * t2)
                + (-0.5f * t4 + t3);
            integral = 0.5f * start * start + width * hermite;
            if (magnitude > end)
                integral += magnitude - end;
        }
    }
    return integral;
}

float adaaClip(float x, float knee, float& previous) noexcept
{
    const float delta = x - previous;
    const float shaped = std::abs(delta) < 1.0e-5f
        ? clipCurve(0.5f * (x + previous), knee)
        : (clipAntiderivative(x, knee) - clipAntiderivative(previous, knee)) / delta;
    previous = x;
    return shaped;
}

float saturateSoftClip(float sample, float drive, float& memory) noexcept
{
    const float driven = sample * drive;
    const float air = adaaAir(sample, drive, memory);
    const float shaped = adaaTanh(driven, 0.0f, memory);
    return shaped / juce::jmax(1.0e-5f, drive) + air;
}

float saturateHarmonics(float sample, float drive) noexcept
{
    const float driven = sample * drive;
    const float excited = driven + 0.32f * driven * std::abs(driven);
    const float shaped = excited / (1.0f + 0.55f * std::abs(excited));
    return shaped / juce::jmax(1.0e-5f, drive);
}

float saturateConsole(float sample, float drive) noexcept
{
    const float driven = sample * drive;
    const float odd = driven / (1.0f + 0.42f * std::abs(driven));
    const float even = 0.11f * driven * driven * (driven >= 0.0f ? 1.0f : -0.55f);
    const float shaped = (odd + even) / (1.0f + 0.18f * std::abs(odd + even));
    return shaped / juce::jmax(1.0e-5f, drive);
}

float saturateHardClip(float sample, float drive, float& memory) noexcept
{
    const float driven = sample * drive;
    const float air = adaaAir(sample, drive, memory);
    return adaaClip(driven, 0.04f, memory) / juce::jmax(1.0e-5f, drive) + air;
}

float saturateExciter(float low, float high, float drive) noexcept
{
    const float excited = saturateHarmonics(high, juce::jmax(0.2f, drive * 1.6f));
    return low + excited;
}

float saturateMode(int mode, float low, float high, float drive, float& lowMemory, float& highMemory) noexcept
{
    if (mode == 1)
        return saturateTapeLow(low, drive, lowMemory) + saturateTapeHigh(high, drive, highMemory);
    if (mode == 2)
        return saturateTransistor(low, drive) + saturateTransistor(high, drive * 2.1f);
    if (mode == 3)
        return saturateSoftClip(low, drive, lowMemory) + saturateSoftClip(high, drive * 1.15f, highMemory);
    if (mode == 4)
        return saturateHarmonics(low, drive) + saturateHarmonics(high, drive * 1.35f);
    if (mode == 5)
        return saturateConsole(low, drive) + saturateConsole(high, drive * 0.85f);
    if (mode == 6)
        return saturateHardClip(low, drive, lowMemory) + saturateHardClip(high, drive * 1.05f, highMemory);
    if (mode == 7)
        return saturateExciter(low, high, drive);
    return saturateTube(low, drive, lowMemory) + saturateTube(high, drive * 0.38f, highMemory);
}

float followCorrelation(float& lr, float& ll, float& rr, float left, float right, float coef) noexcept
{
    const float keep = coef;
    const float add = 1.0f - coef;
    lr = keep * lr + add * left * right;
    ll = keep * ll + add * left * left;
    rr = keep * rr + add * right * right;
    const float denominator = std::sqrt(juce::jmax(0.0f, ll * rr));
    if (denominator < 1.0e-8f)
        return 0.0f;
    return juce::jlimit(-1.0f, 1.0f, lr / denominator);
}
}

M4NUVOK4LZAudioProcessor::M4NUVOK4LZAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                     .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, &undoManager, "M4NU_VOK4LZ_STATE", createParameterLayout())
{
    for (auto& level : spectrumDb) level.store(-72.0f, std::memory_order_relaxed);
    for (auto& level : outputSpectrumDb) level.store(-72.0f, std::memory_order_relaxed);
    inputAnalyzer.smooth.fill(-72.0f);
    outputAnalyzer.smooth.fill(-72.0f);
    for (int band = 0; band < 6; ++band)
    {
        eqBandOn[(size_t) band] = parameters.getRawParameterValue(bandId(band, "On"));
        eqBandMode[(size_t) band] = parameters.getRawParameterValue(bandId(band, "Mode"));
        eqBandType[(size_t) band] = parameters.getRawParameterValue(bandId(band, "Type"));
        eqBandFreq[(size_t) band] = parameters.getRawParameterValue(bandId(band, "Freq"));
        eqBandGain[(size_t) band] = parameters.getRawParameterValue(bandId(band, "Gain"));
        eqBandQ[(size_t) band] = parameters.getRawParameterValue(bandId(band, "Q"));
    }
    compareSlotA = parameters.copyState();
    compareSlotB = compareSlotA.createCopy();
    capturePresetOrigin();
    startTimerHz(30);
}

void M4NUVOK4LZAudioProcessor::timerCallback()
{
    const int requested = pendingHostLatency.exchange(-1, std::memory_order_acq_rel);
    if (requested >= 0 && requested != getLatencySamples())
        setLatencySamples(requested);
}


M4NUVOK4LZAudioProcessor::~M4NUVOK4LZAudioProcessor()
{
    stopTimer();
}

juce::AudioProcessorValueTreeState::ParameterLayout M4NUVOK4LZAudioProcessor::createParameterLayout()
{
    APVTS::ParameterLayout layout;
    layout.add(toggle("globalBypass", "Bypass", false));
    layout.add(toggle("compareMatch", "Match Bypass", false));
    layout.add(toggle("compareDelta", "Delta Listen", false));
    layout.add(knob("inputGain", "Input Gain", -24.0f, 12.0f, 0.0f));
    layout.add(knob("inputGainRight", "Input Gain Right", -24.0f, 12.0f, 0.0f));
    layout.add(toggle("inputLink", "Input Link", true));

    layout.add(toggle("gateOn", "Gate", false));
    layout.add(knob("gateThreshold", "Gate Threshold", -80.0f, 0.0f, -48.0f));
    layout.add(knob("gateAttack", "Gate Attack", 0.1f, 100.0f, 8.0f, 0.1f));
    layout.add(knob("gateHold", "Gate Hold", 0.0f, 500.0f, 40.0f, 0.1f));
    layout.add(knob("gateRelease", "Gate Release", 5.0f, 1000.0f, 180.0f, 0.1f));
    layout.add(knob("gateRange", "Gate Range", -80.0f, 0.0f, -24.0f));
    layout.add(knob("gateHysteresis", "Gate Hysteresis", 0.0f, 12.0f, 3.0f, 0.1f));
    layout.add(toggle("gateLink", "Gate Link", true));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "gateScFreq", 1 },
        "Gate Sidechain",
        juce::NormalisableRange<float>(20.0f, 400.0f, 1.0f, 0.4f), 20.0f));
    layout.add(knob("gateLookahead", "Gate Lookahead", 0.0f, 10.0f, 0.0f, 0.1f));
    layout.add(knob("gateKnee", "Gate Knee", 0.0f, 12.0f, 0.0f, 0.1f));
    layout.add(toggle("gateAdaptive", "Gate Adaptive", false));

    layout.add(toggle("compOn", "Compressor"));
    layout.add(knob("compThreshold", "Compressor Threshold", -60.0f, 0.0f, -8.7f));
    layout.add(knob("compAttack", "Compressor Attack", 0.1f, 200.0f, 50.0f, 0.1f));
    layout.add(knob("compRelease", "Compressor Release", 5.0f, 2000.0f, 200.0f, 0.1f));
    layout.add(knob("compRatio", "Compressor Ratio", 1.0f, 20.0f, 1.2f, 0.01f));
    layout.add(knob("compKnee", "Compressor Knee", 0.0f, 18.0f, 6.0f, 0.1f));
    layout.add(knob("compMakeup", "Compressor Makeup", -12.0f, 24.0f, 0.0f));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "compDetect", 1 },
        "Compressor Detection", juce::StringArray { "Peak", "RMS", "Blend" }, 2));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "compScFreq", 1 },
        "Compressor Sidechain",
        juce::NormalisableRange<float>(20.0f, 250.0f, 1.0f, 0.4f), 20.0f));
    layout.add(knob("compTransient", "Compressor Transient", 0.0f, 100.0f, 0.0f, 0.1f));
    layout.add(toggle("deEssOn", "De-Esser", false));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "deEssFreq", 1 },
        "De-Esser Frequency", juce::NormalisableRange<float>(2000.0f, 12000.0f, 1.0f, 0.4f), 6500.0f));
    layout.add(knob("deEssThreshold", "De-Esser Threshold", -60.0f, 0.0f, -28.0f));
    layout.add(knob("deEssRange", "De-Esser Range", 0.0f, 24.0f, 8.0f, 0.1f));
    layout.add(knob("deEssAmount", "De-Esser Amount", 0.0f, 100.0f, 50.0f, 0.1f));
    layout.add(knob("deEssAttack", "De-Esser Attack", 0.1f, 40.0f, 1.2f, 0.1f));
    layout.add(knob("deEssRelease", "De-Esser Release", 5.0f, 400.0f, 60.0f, 0.1f));
    layout.add(toggle("deEssListen", "De-Esser Listen", false));
    layout.add(toggle("deEssWide", "De-Esser Wide", false));
    layout.add(toggle("deEssAdaptive", "De-Esser Adaptive", false));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "deEssHigh", 1 },
        "De-Esser Detect High", juce::NormalisableRange<float>(4000.0f, 16000.0f, 1.0f, 0.4f), 12000.0f));
    layout.add(toggle("eqModuleOn", "Equalizer"));

    const std::array<float, 6> initialFrequencies { 60.0f, 250.0f, 1000.0f, 3500.0f, 8000.0f, 12000.0f };
    const std::array<float, 6> initialGains { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    const std::array<float, 6> initialQs { 0.70f, 1.40f, 1.40f, 1.40f, 1.40f, 0.70f };
    for (int band = 0; band < 6; ++band)
    {
        const auto freqId = bandId(band, "Freq");
        const auto gainId = bandId(band, "Gain");
        const auto qId = bandId(band, "Q");
        const auto bandName = "EQ " + juce::String(band + 1);
        layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { bandId(band, "On"), 1 },
            bandName, true));
        layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { freqId, 1 },
            bandName + " Frequency",
            juce::NormalisableRange<float>(20.0f, 20000.0f, 1.0f, 0.35f), initialFrequencies[(size_t) band]));
        layout.add(knob(gainId, bandName + " Gain",
            -18.0f, 18.0f, initialGains[(size_t) band]));
        layout.add(knob(qId, bandName + " Q",
            0.2f, 10.0f, initialQs[(size_t) band], 0.01f));
        layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { bandId(band, "Mode"), 1 },
            bandName + " Channel", juce::StringArray { "Stereo", "Mid", "Side" }, 0));
        layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { bandId(band, "Type"), 1 },
            bandName + " Type", juce::StringArray { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut" },
            0));
    }
    layout.add(toggle("satOn", "Saturation"));
    layout.add(knob("satDrive", "Saturation Drive", -12.0f, 12.0f, 0.0f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "satTone", 1 }, "HF Emphasis",
        juce::NormalisableRange<float>(100.0f, 10000.0f, 1.0f, 0.4f), 2500.0f));
    layout.add(knob("satMix", "Saturation Mix", 0.0f, 100.0f, 0.0f));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "satType", 1 },
        "Saturation Mode", juce::StringArray { "Tube Warm", "Tape", "Transistor", "Soft Clip", "Harmonics", "Console", "Hard Clip", "Exciter" }, 1));
    layout.add(toggle("imageOn", "Stereo Image"));
    layout.add(knob("imageWidth", "Stereo Width", 0.0f, 200.0f, 100.0f));
    layout.add(knob("imageBass", "Bass Mono", 0.0f, 100.0f, 0.0f));
    layout.add(knob("imageFreq", "Bass Frequency", 40.0f, 250.0f, 120.0f, 1.0f));
    layout.add(knob("imageBalance", "Balance", -6.0f, 6.0f, 0.0f, 0.01f));
    layout.add(toggle("delayOn", "Delay", false));
    layout.add(knob("delayTime", "Delay Time", 1.0f, 1500.0f, 280.0f, 0.1f));
    layout.add(knob("delayFeedback", "Delay Feedback", 0.0f, 85.0f, 25.0f, 0.1f));
    layout.add(knob("delayMix", "Delay Mix", 0.0f, 100.0f, 0.0f, 0.1f));
    layout.add(toggle("delaySync", "Delay Sync", false));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "delayNote", 1 }, "Delay Note",
        juce::StringArray { "1/4", "1/4 D", "1/4 T", "1/8", "1/8 D", "1/8 T", "1/16", "1/16 D", "1/16 T" }, 3));
    layout.add(knob("delayTone", "Delay Tone", 200.0f, 12000.0f, 4500.0f, 1.0f));
    layout.add(knob("delayDuck", "Delay Duck", 0.0f, 100.0f, 35.0f, 0.1f));
    layout.add(toggle("reverbOn", "Reverb", false));
    layout.add(knob("reverbDecay", "Reverb Decay", 0.2f, 6.0f, 1.4f, 0.01f));
    layout.add(knob("reverbMix", "Reverb Mix", 0.0f, 100.0f, 0.0f, 0.1f));
    layout.add(knob("reverbDamp", "Reverb Damping", 0.0f, 100.0f, 40.0f, 0.1f));
    layout.add(knob("reverbPredelay", "Reverb Predelay", 0.0f, 120.0f, 18.0f, 0.1f));
    layout.add(knob("reverbWidth", "Reverb Width", 0.0f, 100.0f, 70.0f, 0.1f));
    layout.add(knob("reverbDiff", "Reverb Diffusion", 0.0f, 100.0f, 60.0f, 0.1f));
    layout.add(toggle("clipOn", "Clipper", true));
    layout.add(knob("clipMaxReduction", "Clip Reduction", 0.5f, 2.0f, 0.5f, 0.01f));
    layout.add(toggle("limiterOn", "Limiter"));
    layout.add(knob("limiterCeiling", "Limiter Ceiling", -12.0f, 0.0f, -1.0f, 0.01f));
    layout.add(knob("limiterAttack", "Limiter Attack", 0.0f, 20.0f, 1.0f, 0.01f));
    layout.add(knob("limiterRelease", "Limiter Release", 10.0f, 500.0f, 100.0f, 0.1f));
    layout.add(toggle("limiterAutoRelease", "Limiter Release Auto", true));
    layout.add(knob("limiterLink", "Limiter Link", 0.0f, 100.0f, 100.0f));
    layout.add(knob("chainMix", "Chain Mix", 0.0f, 100.0f, 100.0f, 0.1f));
    layout.add(knob("outputLevel", "Output Gain", -24.0f, 12.0f, 0.0f));
    layout.add(knob("outputGainRight", "Output Gain Right", -24.0f, 12.0f, 0.0f));
    layout.add(toggle("outputLink", "Output Link", true));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "ditherMode", 1 },
        "Dither", juce::StringArray { "Off", "16-bit", "24-bit", "16-bit NS", "24-bit NS" }, 0));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "monitorMode", 1 },
        "Monitor", juce::StringArray { "Stereo", "Mono", "Side", "Left", "Right" }, 0));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "loudnessTarget", 1 },
        "Loudness Target", juce::StringArray { "Off", "Streaming -14", "Apple -16", "Club -9" }, 0));
    return layout;
}

bool M4NUVOK4LZAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto output = layouts.getMainOutputChannelSet();
    return (output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo())
        && output == layouts.getMainInputChannelSet();
}

void M4NUVOK4LZAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    if (sampleRate <= 0.0)
        return;

    pendingHostLatency.store(-1, std::memory_order_relaxed);
    currentSampleRate = sampleRate;
    analyzerWindow.store(juce::jlimit(2048, 8192, analyzerWindow.load(std::memory_order_relaxed)), std::memory_order_relaxed);
constexpr int oversamplingStages = 2; // 4x oversampling for saturation and inter-sample peak detection.
    // Linear phase: the voice comes out with the timing it went in with, and MIX blends without comb filtering.
    // The half sample these filters leave over is padded in the limiter delay, see oversamplingDelaySamples().
    oversampling = std::make_unique<juce::dsp::Oversampling<float>>(2, oversamplingStages,
        juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, false);
    preparedMaximumBlock = juce::jmax(samplesPerBlock, 8192);
    oversampling->initProcessing((size_t) preparedMaximumBlock);
    oversampling->reset();
    clipOversampling = std::make_unique<juce::dsp::Oversampling<float>>(2, 1,
        juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, false);
    clipOversampling->initProcessing((size_t) preparedMaximumBlock * 4);
    clipOversampling->reset();
    truePeakOversampling = std::make_unique<juce::dsp::Oversampling<float>>(2, 2,
        juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
    truePeakOversampling->initProcessing((size_t) preparedMaximumBlock);
    truePeakOversampling->reset();
    truePeakInputMeterOversampling = std::make_unique<juce::dsp::Oversampling<float>>(2, 2,
        juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
    truePeakInputMeterOversampling->initProcessing((size_t) preparedMaximumBlock);
    truePeakInputMeterOversampling->reset();
    truePeakOutputMeterOversampling = std::make_unique<juce::dsp::Oversampling<float>>(2, 2,
        juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
    truePeakOutputMeterOversampling->initProcessing((size_t) preparedMaximumBlock);
    truePeakOutputMeterOversampling->reset();
    truePeakScratch.setSize(2, preparedMaximumBlock);
    inputMeterBuffer.setSize(2, preparedMaximumBlock);
    integratedHopWrite = 0;
    integratedHopFilled = 0;
    const float initialLookaheadMs = juce::jmax(0.5f, read(parameters, "limiterAttack"));
    compressorLookaheadSamples = juce::jlimit(1, compressorDelayCapacity - 1,
        (int) std::lround(compressorLookaheadMs * 0.001 * sampleRate));
    compressorDelayWrite = 0;
    bypassDelayWrite = 0;
    for (auto& channel : compressorDelay)
        channel.fill(0.0f);
    for (auto& channel : bypassDelay)
        channel.fill(0.0f);
    compareDelay.setSize(2, bypassDelayCapacity);
    compareDelay.clear();
    compareDelayWrite = 0;
    compareScratch.setSize(2, preparedMaximumBlock);
    matchGain = 1.0f;
    matchGainDb.store(0.0f, std::memory_order_relaxed);
    moduleBypassCoef = 1.0f - std::exp(-1.0f / (0.008f * (float) sampleRate));
    eqMix = read(parameters, "eqModuleOn") > 0.5f ? 1.0f : 0.0f;
    satEnable = read(parameters, "satOn") > 0.5f ? 1.0f : 0.0f;
    compEnable = read(parameters, "compOn") > 0.5f ? 1.0f : 0.0f;
    imageEnable = read(parameters, "imageOn") > 0.5f ? 1.0f : 0.0f;

    const double shelfF0 = 1681.974450955533;
    const double shelfG = 3.999843853973347;
    const double shelfQ = 0.7071752369554196;
    const double shelfK = std::tan(juce::MathConstants<double>::pi * shelfF0 / sampleRate);
    const double shelfVh = std::pow(10.0, shelfG / 20.0);
    const double shelfVb = std::pow(shelfVh, 0.4996667741545416);
    const double shelfA0 = 1.0 + shelfK / shelfQ + shelfK * shelfK;
    juce::dsp::IIR::Coefficients<float>::Ptr shelf = new juce::dsp::IIR::Coefficients<float>(
        (float) ((shelfVh + shelfVb * shelfK / shelfQ + shelfK * shelfK) / shelfA0),
        (float) (2.0 * (shelfK * shelfK - shelfVh) / shelfA0),
        (float) ((shelfVh - shelfVb * shelfK / shelfQ + shelfK * shelfK) / shelfA0),
        1.0f,
        (float) (2.0 * (shelfK * shelfK - 1.0) / shelfA0),
        (float) ((1.0 - shelfK / shelfQ + shelfK * shelfK) / shelfA0));
    const double hpF0 = 38.13547087602444;
    const double hpQ = 0.5003270373238773;
    const double hpK = std::tan(juce::MathConstants<double>::pi * hpF0 / sampleRate);
    const double hpA0 = 1.0 + hpK / hpQ + hpK * hpK;
    juce::dsp::IIR::Coefficients<float>::Ptr highpass = new juce::dsp::IIR::Coefficients<float>(
        1.0f, -2.0f, 1.0f, 1.0f,
        (float) (2.0 * (hpK * hpK - 1.0) / hpA0),
        (float) ((1.0 - hpK / hpQ + hpK * hpK) / hpA0));
    for (int c = 0; c < 2; ++c)
    {
        kShelfIn[(size_t) c].coefficients = shelf;
        kHighpassIn[(size_t) c].coefficients = highpass;
        kShelfOut[(size_t) c].coefficients = shelf;
        kHighpassOut[(size_t) c].coefficients = highpass;
        kShelfIn[(size_t) c].reset();
        kHighpassIn[(size_t) c].reset();
        kShelfOut[(size_t) c].reset();
        kHighpassOut[(size_t) c].reset();
    }
    momentarySamples = juce::jmax(1, (int) std::lround(0.400 * sampleRate));
    shortSamples = juce::jmax(momentarySamples, (int) std::lround(3.0 * sampleRate));
    hopSamples = juce::jmax(1, (int) std::lround(0.100 * sampleRate));
    inputLoudnessRing.assign((size_t) shortSamples, 0.0f);
    outputLoudnessRing.assign((size_t) shortSamples, 0.0f);
    inputIntegratedHops.fill(0.0f);
    outputIntegratedHops.fill(0.0f);
    integratedHopWrite = 0;
    integratedHopFilled = 0;
    loudnessWrite = loudnessFilled =     hopCounter = 0;
    integratedHopCount = 0;
    loudnessPublishCounter = 0;
    inputMomentarySum = inputShortSum = outputMomentarySum = outputShortSum = 0.0;
    inputHopEnergy = outputHopEnergy = 0.0;
    truePeakDelayWrite = 0;
    resetTruePeakGain();
    for (auto& channel : truePeakDelay)
        channel.fill(0.0f);
    truePeakWindow.fill(0.0f);
    inputTruePeakDb.store(-60.0f, std::memory_order_relaxed);
    outputTruePeakDb.store(-60.0f, std::memory_order_relaxed);
    inputLufsM.store(-70.0f, std::memory_order_relaxed);
    inputLufsS.store(-70.0f, std::memory_order_relaxed);
    inputLufsI.store(-70.0f, std::memory_order_relaxed);
    outputLufsM.store(-70.0f, std::memory_order_relaxed);
    outputLufsS.store(-70.0f, std::memory_order_relaxed);
    outputLufsI.store(-70.0f, std::memory_order_relaxed);
    lastMonitorMode = -1;

    const auto initialiseSmoother = [this, sampleRate](ControlSmoother& smoother, const juce::String& id)
    {
        smoother.reset(sampleRate, 0.02);
        smoother.setCurrentAndTargetValue(read(parameters, id));
    };
    initialiseSmoother(compThresholdSmoother, "compThreshold");
    initialiseSmoother(compAttackSmoother, "compAttack");
    initialiseSmoother(compReleaseSmoother, "compRelease");
    initialiseSmoother(compRatioSmoother, "compRatio");
    initialiseSmoother(compKneeSmoother, "compKnee");
    initialiseSmoother(compMakeupSmoother, "compMakeup");
    initialiseSmoother(chainMixSmoother, "chainMix");
    satDriveSmoother.reset(sampleRate, 0.02);
    satDriveSmoother.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(read(parameters, "satDrive")));
    initialiseSmoother(satToneSmoother, "satTone");
    satMixSmoother.reset(sampleRate, 0.02);
    satMixSmoother.setCurrentAndTargetValue(read(parameters, "satMix") * 0.01f);
    inputGainSmoother.reset(sampleRate, 0.02);
    inputGainSmoother.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(read(parameters, "inputGain")));
    inputGainRightSmoother.reset(sampleRate, 0.02);
    inputGainRightSmoother.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(read(parameters, "inputGainRight")));
    outputLevelSmoother.reset(sampleRate, 0.02);
    outputLevelSmoother.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(read(parameters, "outputLevel")));
    outputGainRightSmoother.reset(sampleRate, 0.02);
    outputGainRightSmoother.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(read(parameters, "outputGainRight")));
    limiterCeilingSmoother.reset(sampleRate, 0.02);
    limiterCeilingSmoother.setCurrentAndTargetValue(read(parameters, "limiterCeiling"));
    initialiseSmoother(limiterAttackSmoother, "limiterAttack");
    initialiseSmoother(limiterReleaseSmoother, "limiterRelease");
    limiterLinkSmoother.reset(sampleRate, 0.02);
    limiterLinkSmoother.setCurrentAndTargetValue(read(parameters, "limiterLink") * 0.01f);
    initialiseSmoother(imageWidthSmoother, "imageWidth");
    initialiseSmoother(imageBassSmoother, "imageBass");
    initialiseSmoother(imageFreqSmoother, "imageFreq");
    initialiseSmoother(imageBalanceSmoother, "imageBalance");
    initialiseSmoother(gateThresholdSmoother, "gateThreshold");
    initialiseSmoother(gateAttackSmoother, "gateAttack");
    initialiseSmoother(gateHoldSmoother, "gateHold");
    initialiseSmoother(gateReleaseSmoother, "gateRelease");
    initialiseSmoother(gateRangeSmoother, "gateRange");
    initialiseSmoother(gateHysteresisSmoother, "gateHysteresis");
    initialiseSmoother(gateScSmoother, "gateScFreq");
    initialiseSmoother(gateLookaheadSmoother, "gateLookahead");
    initialiseSmoother(gateKneeSmoother, "gateKnee");
    initialiseSmoother(deEssFreqSmoother, "deEssFreq");
    initialiseSmoother(deEssThresholdSmoother, "deEssThreshold");
    initialiseSmoother(deEssRangeSmoother, "deEssRange");
    initialiseSmoother(deEssAmountSmoother, "deEssAmount");
    initialiseSmoother(deEssAttackSmoother, "deEssAttack");
    initialiseSmoother(deEssReleaseSmoother, "deEssRelease");
    initialiseSmoother(deEssHighSmoother, "deEssHigh");
    gate.prepare(sampleRate);
    gate.setParameters(read(parameters, "gateOn") > 0.5f, read(parameters, "gateThreshold"),
        read(parameters, "gateAttack"), read(parameters, "gateHold"), read(parameters, "gateRelease"),
        read(parameters, "gateRange"), read(parameters, "gateHysteresis"), read(parameters, "gateLink") > 0.5f,
        read(parameters, "gateScFreq"), read(parameters, "gateLookahead"), read(parameters, "gateKnee"),
        read(parameters, "gateAdaptive") > 0.5f, true);
    processingLatency = chainLatencySamples(initialLookaheadMs);
    setLatencySamples(processingLatency);
    deEsser.prepare(sampleRate);
    for (auto& filter : hissFilter)
    {
        filter.setCoefficients(juce::IIRCoefficients::makeHighPass(sampleRate, 5000.0));
        filter.reset();
    }
    space.prepare(sampleRate);
    gateGain.store(1.0f, std::memory_order_relaxed);
    deEssReductionDb.store(0.0f, std::memory_order_relaxed);
    outputClipped.store(false, std::memory_order_relaxed);
    inputClipped.store(false, std::memory_order_relaxed);
    imageBassLow = 0.0f;
    imageBassLowL = imageBassLowR = 0.0f;
    imageBassHz = -1.0f;
    imageBassZ1[0] = imageBassZ1[1] = imageBassZ2[0] = imageBassZ2[1] = 0.0f;
    resetClipState();
    clipDriveTable();
    ditherError[0] = ditherError[1] = 0.0f;
    ditherErrorPrev[0] = ditherErrorPrev[1] = 0.0f;
    compSidechain.reset();
    compSidechainHz = -1.0f;
    for (auto& band : eqBands)
        band.prepare(sampleRate);
    std::fill(std::begin(compressorEnvelope), std::end(compressorEnvelope), 0.0f);
    compressorPowerEnvelope = 0.0f;
    compressorPeakEnvelope = 0.0f;
    compressorPeakHold = 0.0f;
    compressorPreviousDetector = 0.0f;
    compressorSustain = 0.0f;
    compressorGain = 1.0f;
    std::fill(std::begin(satToneLowpass), std::end(satToneLowpass), 0.0f);
    saturationInputPower = saturationOutputPower = 0.0f;
    saturationCompLinear = 1.0f;
    satLowMemory[0] = satLowMemory[1] = satHighMemory[0] = satHighMemory[1] = 0.0f;
    resetClipState();
    imageBassLow = 0.0f;
    imageBassLowL = imageBassLowR = 0.0f;
    outputLimiterGain[0] = outputLimiterGain[1] = 1.0f;
    limiterAverageGain[0] = limiterAverageGain[1] = 1.0f;
    limiterSustain[0] = limiterSustain[1] = 0.0f;
    limiterSlowLevel[0] = limiterSlowLevel[1] = 0.0f;
    truePeakSustain = 0.0f;
    limiterDelayWrite = 0;
    limiterSampleIndex = 0;
    limiterWindowSamples = 0;
    for (int c = 0; c < 2; ++c)
    {
        limiterMaxHead[c] = limiterMaxTail[c] = limiterMaxCount[c] = 0;
        limiterDetector[(size_t) c].fill(0.0f);
        limiterMaxIndex[(size_t) c].fill(0);
    }
    for (auto& channel : limiterDelay)
        channel.fill(0.0f);
    dcBlockX[0] = dcBlockX[1] = dcBlockY[0] = dcBlockY[1] = 0.0f;
    inputCorrLR = inputCorrLL = inputCorrRR = 0.0f;
    outputCorrLR = outputCorrLL = outputCorrRR = 0.0f;
    analyzerSampleRate.store(sampleRate, std::memory_order_relaxed);
    inputAnalysisReset.store(true, std::memory_order_release);
    outputAnalysisReset.store(true, std::memory_order_release);
    inputRmsPower[0] = inputRmsPower[1] = 0.0f;
    outputRmsPower[0] = outputRmsPower[1] = 0.0f;
}

void M4NUVOK4LZAudioProcessor::setAnalyzerWindow(int samples) noexcept
{
    const int window = samples >= 8192 ? 8192 : (samples >= 4096 ? 4096 : 2048);
    analyzerWindow.store(window, std::memory_order_relaxed);
}

void M4NUVOK4LZAudioProcessor::publishSpectrum(SpectrumAnalyzer& analyzer,
    std::array<std::atomic<float>, spectrumBandCount>& destination) noexcept
{
    const int windowSize = analyzerWindow.load(std::memory_order_relaxed);
    const double sampleRate = analyzerSampleRate.load(std::memory_order_relaxed);
    constexpr int fftSize = 16384;
    constexpr float minHz = 20.0f, maxHz = 20000.0f;
    const int nyquist = fftSize / 2 - 1;
    if (hannWindowSize != windowSize)
    {
        hannWindowSize = windowSize;
        hannSum = 0.0f;
        for (int n = 0; n < windowSize; ++n)
        {
            hannWindow[(size_t) n] = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * (float) n / (float) windowSize);
            hannSum += hannWindow[(size_t) n];
        }
    }
    std::array<float, spectrumBandCount> leftPeak {}, rightPeak {};
    auto bandForHz = [minHz, maxHz](float hz)
    {
        const float proportion = std::log(juce::jlimit(minHz, maxHz, hz) / minHz) / std::log(maxHz / minHz);
        return juce::jlimit(0, spectrumBandCount - 1, (int) std::floor(proportion * (float) spectrumBandCount));
    };
    // Left and right share one complex FFT (left real, right imaginary) and are separated by conjugate symmetry.
    {
        const int start = (analyzer.write + 8192 - windowSize) & 8191;
        for (int n = 0; n < windowSize; ++n)
        {
            const size_t index = (size_t) ((start + n) & 8191);
            spectrumPacked[(size_t) n] = { analyzer.ring[index] * hannWindow[(size_t) n],
                                           analyzer.ringRight[index] * hannWindow[(size_t) n] };
        }
        std::fill(spectrumPacked.begin() + windowSize, spectrumPacked.end(), juce::dsp::Complex<float> {});
        analyzerFFT.perform(spectrumPacked.data(), spectrumTransformed.data(), false);
        const float scale = 1.0f / juce::jmax(1.0f, hannSum);
        for (int bin = 0; bin <= nyquist; ++bin)
        {
            const auto z = spectrumTransformed[(size_t) bin];
            const auto mirrored = std::conj(spectrumTransformed[(size_t) ((fftSize - bin) & (fftSize - 1))]);
            spectrumMagnitude[(size_t) bin] = std::abs(z + mirrored) * scale;
            spectrumMagnitudeRight[(size_t) bin] = std::abs(z - mirrored) * scale;
        }
    }
    // Low partials are wide on a logarithmic axis. Their flanks are pushed down so they stand as needles,
    // the peaks keep their level. This is for the eye only and fades out towards the highs, which stay untouched.
    for (auto* magnitude : { &spectrumMagnitude, &spectrumMagnitudeRight })
    {
        const auto source = *magnitude;
        constexpr int reach = 8;
        for (int bin = 0; bin <= nyquist; ++bin)
        {
            const float hz = (float) bin * (float) sampleRate / (float) fftSize;
            const float amount = 3.0f * juce::jlimit(0.0f, 1.0f, (4000.0f - hz) / 2500.0f);
            if (amount <= 0.0f)
                break;
            float local = 0.0f;
            for (int k = juce::jmax(0, bin - reach); k <= juce::jmin(nyquist, bin + reach); ++k)
                local = juce::jmax(local, source[(size_t) k]);
            if (local > 0.0f)
                (*magnitude)[(size_t) bin] = source[(size_t) bin] * std::pow(source[(size_t) bin] / local, amount);
        }
    }
    auto analyse = [&, minHz, maxHz, bandForHz, sampleRate](const std::array<float, 8192>& magnitude, std::array<float, spectrumBandCount>& peaks)
    {

        auto magnitudeAt = [&](float binPosition)
        {
            const float clamped = juce::jlimit(1.0f, (float) nyquist, binPosition);
            const int left = (int) std::floor(clamped);
            const int right = juce::jmin(nyquist, left + 1);
            const float fraction = clamped - (float) left;
            return magnitude[(size_t) left] + (magnitude[(size_t) right] - magnitude[(size_t) left]) * fraction;
        };

        for (int band = 0; band < spectrumBandCount; ++band)
        {
            const float centreHz = minHz * std::pow(maxHz / minHz, ((float) band + 0.5f) / (float) spectrumBandCount);
            peaks[(size_t) band] = magnitudeAt(centreHz * (float) fftSize / (float) sampleRate);
        }

        for (int bin = 2; bin < nyquist - 1; ++bin)
        {
            const float y0 = magnitude[(size_t) bin - 1];
            const float y1 = magnitude[(size_t) bin];
            const float y2 = magnitude[(size_t) bin + 1];
            if (y1 < y0 || y1 < y2)
                continue;
            const float denominator = y0 - 2.0f * y1 + y2;
            float delta = 0.0f;
            float amplitude = y1;
            if (denominator < -1.0e-12f)
            {
                delta = juce::jlimit(-0.5f, 0.5f, 0.5f * (y0 - y2) / denominator);
                amplitude = y1 - 0.25f * (y0 - y2) * delta;
            }
            const float hz = ((float) bin + delta) * (float) sampleRate / (float) fftSize;
            if (hz < minHz || hz > maxHz)
                continue;
            const int band = bandForHz(hz);
            peaks[(size_t) band] = juce::jmax(peaks[(size_t) band], amplitude);
        }
    };
    analyse(spectrumMagnitude, leftPeak);
    analyse(spectrumMagnitudeRight, rightPeak);
        // No averaging across bands: every partial and every bit of noise keeps its own spike.
        std::array<float, spectrumBandCount> shaped {};
        for (int band = 0; band < spectrumBandCount; ++band)
            shaped[(size_t) band] = juce::jmax(leftPeak[(size_t) band], rightPeak[(size_t) band]);
        for (int band = 0; band < spectrumBandCount; ++band)
        {
            const float target = juce::jlimit(-72.0f, 0.0f, juce::Decibels::gainToDecibels(shaped[(size_t) band], -72.0f));
            float& shown = analyzer.smooth[(size_t) band];
            const float smooth = juce::jlimit(0.08f, 0.90f, analyzerSmooth.load(std::memory_order_relaxed));
            const float rise = juce::jlimit(0.22f, 0.88f, 0.34f + smooth * 0.55f);
            const float fall = juce::jlimit(0.08f, 0.36f, 0.10f + smooth * 0.22f);
            shown += (target - shown) * (target > shown ? rise : fall);
            destination[(size_t) band].store(shown, std::memory_order_relaxed);
        }
}

void M4NUVOK4LZAudioProcessor::pushSpectrum(SpectrumFeed& feed, float left, float right) noexcept
{
    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    feed.fifo.prepareToWrite(1, start1, size1, start2, size2);
    if (size1 < 1)
        return;
    feed.left[(size_t) start1] = left;
    feed.right[(size_t) start1] = right;
    feed.fifo.finishedWrite(1);
}

void M4NUVOK4LZAudioProcessor::drainSpectrum(SpectrumFeed& feed, SpectrumAnalyzer& analyzer,
    std::array<std::atomic<float>, spectrumBandCount>& destination, std::atomic<bool>& resetPending) noexcept
{
    constexpr int ringSize = 8192;
    if (resetPending.exchange(false, std::memory_order_acq_rel))
    {
        feed.fifo.finishedRead(feed.fifo.getNumReady());
        analyzer = {};
        analyzer.smooth.fill(-72.0f);
        for (auto& band : destination)
            band.store(-72.0f, std::memory_order_relaxed);
        return;
    }
    const int windowSize = analyzerWindow.load(std::memory_order_relaxed);
    const int hop = windowSize / 4;
    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    const int ready = feed.fifo.getNumReady();
    feed.fifo.prepareToRead(ready, start1, size1, start2, size2);
    int remaining = size1 + size2;
    auto consume = [&](int start, int size)
    {
        for (int i = 0; i < size; ++i)
        {
            analyzer.ring[(size_t) analyzer.write] = feed.left[(size_t) (start + i)];
            analyzer.ringRight[(size_t) analyzer.write] = feed.right[(size_t) (start + i)];
            analyzer.write = (analyzer.write + 1) & (ringSize - 1);
            analyzer.filled = juce::jmin(ringSize, analyzer.filled + 1);
            --remaining;
            if (++analyzer.until < hop || analyzer.filled < windowSize)
                continue;
            analyzer.until = 0;
            if (remaining < windowSize)
                publishSpectrum(analyzer, destination);
        }
    };
    consume(start1, size1);
    consume(start2, size2);
    feed.fifo.finishedRead(size1 + size2);
}

void M4NUVOK4LZAudioProcessor::pushVoiceSample(float input, float output, float gateGainNow, float compGainNow,
    float deEssDbNow) noexcept
{
    voiceCurrent.input = juce::jmax(voiceCurrent.input, input);
    voiceCurrent.high = juce::jmax(voiceCurrent.high, output);
    voiceCurrent.low = juce::jmin(voiceCurrent.low, output);
    voiceCurrent.power += output * output;
    const float high = hissFilter[1].processSingleSampleRaw(hissFilter[0].processSingleSampleRaw(output));
    voiceCurrent.hiss += high * high;
    voiceCurrent.gateGain = juce::jmin(voiceCurrent.gateGain, gateGainNow);
    voiceCurrent.compGain = juce::jmin(voiceCurrent.compGain, compGainNow);
    voiceCurrent.deEssDb = juce::jmax(voiceCurrent.deEssDb, deEssDbNow);
    if (++voiceCurrentSamples < (int) (voiceSliceSeconds * currentSampleRate))
        return;
    voiceCurrent.power /= (float) voiceCurrentSamples;
    voiceCurrent.hiss /= (float) voiceCurrentSamples;
    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    voiceFifo.prepareToWrite(1, start1, size1, start2, size2);
    if (size1 > 0)
        voiceSlices[(size_t) start1] = voiceCurrent;
    voiceFifo.finishedWrite(size1);
    voiceCurrent = {};
    voiceCurrentSamples = 0;
}

void M4NUVOK4LZAudioProcessor::updateSpectrum() noexcept
{
    drainSpectrum(inputFeed, inputAnalyzer, spectrumDb, inputAnalysisReset);
    drainSpectrum(outputFeed, outputAnalyzer, outputSpectrumDb, outputAnalysisReset);
}

void M4NUVOK4LZAudioProcessor::releaseResources() {}

float M4NUVOK4LZAudioProcessor::measureTruePeak(juce::dsp::Oversampling<float>& meter, const juce::AudioBuffer<float>& buffer, int channels, int samples)
{
    if (samples <= 0 || samples > truePeakScratch.getNumSamples())
        return 0.0f;
    truePeakScratch.clear();
    for (int c = 0; c < channels; ++c)
        truePeakScratch.copyFrom(c, 0, buffer, c, 0, samples);
    juce::dsp::AudioBlock<float> block(truePeakScratch.getArrayOfWritePointers(), (size_t) channels, (size_t) samples);
    auto up = meter.processSamplesUp(block);
    float peak = 0.0f;
    for (int c = 0; c < channels; ++c)
        for (size_t i = 0; i < up.getNumSamples(); ++i)
            peak = juce::jmax(peak, std::abs(up.getSample((size_t) c, (int) i)));
    juce::ignoreUnused(block);
    return peak;
}

float M4NUVOK4LZAudioProcessor::integratedLufs(const std::array<float, maxIntegratedHops>& hops, int count) const noexcept
{
    // BS.1770 gating: absolute gate at -70 LUFS, relative gate 10 LU below the absolute-gated mean.
    static const double absoluteGate = std::pow(10.0, (-70.0 + 0.691) / 10.0);
    double absoluteEnergy = 0.0;
    int absoluteCount = 0;
    const int used = juce::jlimit(0, maxIntegratedHops, count);
    for (int index = 0; index < used; ++index)
    {
        const double energy = hops[(size_t) index];
        if (energy <= absoluteGate)
            continue;
        absoluteEnergy += energy;
        ++absoluteCount;
    }
    if (absoluteCount == 0)
        return -70.0f;
    const double relativeGate = 0.1 * absoluteEnergy / (double) absoluteCount;
    double gatedEnergy = 0.0;
    int gatedCount = 0;
    for (int index = 0; index < used; ++index)
    {
        const double energy = hops[(size_t) index];
        if (energy <= relativeGate)
            continue;
        gatedEnergy += energy;
        ++gatedCount;
    }
    if (gatedCount == 0)
        return -70.0f;
    return (float) (-0.691 + 10.0 * std::log10(gatedEnergy / (double) gatedCount));
}

void M4NUVOK4LZAudioProcessor::pushLoudness(float leftIn, float rightIn, float leftOut, float rightOut) noexcept
{
    if (shortSamples <= 0 || inputLoudnessRing.empty())
        return;
    const float inPower = leftIn * leftIn + rightIn * rightIn;
    const float outPower = leftOut * leftOut + rightOut * rightOut;
    const int momentaryIndex = (loudnessWrite + shortSamples - momentarySamples) % shortSamples;
    if (loudnessFilled >= momentarySamples)
    {
        inputMomentarySum -= inputLoudnessRing[(size_t) momentaryIndex];
        outputMomentarySum -= outputLoudnessRing[(size_t) momentaryIndex];
    }
    if (loudnessFilled >= shortSamples)
    {
        inputShortSum -= inputLoudnessRing[(size_t) loudnessWrite];
        outputShortSum -= outputLoudnessRing[(size_t) loudnessWrite];
    }
    inputLoudnessRing[(size_t) loudnessWrite] = inPower;
    outputLoudnessRing[(size_t) loudnessWrite] = outPower;
    inputMomentarySum += inPower;
    inputShortSum += inPower;
    outputMomentarySum += outPower;
    outputShortSum += outPower;
    loudnessWrite = (loudnessWrite + 1) % shortSamples;
    loudnessFilled = juce::jmin(shortSamples, loudnessFilled + 1);

    auto toLufs = [](double sum, int count)
    {
        if (count <= 0 || sum <= 1.0e-12)
            return -70.0f;
        return (float) juce::jmax(-70.0, -0.691 + 10.0 * std::log10(sum / (double) count));
    };
    if (++loudnessPublishCounter >= 32)
    {
        loudnessPublishCounter = 0;
        inputLufsM.store(toLufs(inputMomentarySum, juce::jmin(loudnessFilled, momentarySamples)), std::memory_order_relaxed);
        outputLufsM.store(toLufs(outputMomentarySum, juce::jmin(loudnessFilled, momentarySamples)), std::memory_order_relaxed);
        inputLufsS.store(toLufs(inputShortSum, loudnessFilled), std::memory_order_relaxed);
        outputLufsS.store(toLufs(outputShortSum, loudnessFilled), std::memory_order_relaxed);
    }

    if (++hopCounter >= hopSamples)
    {
        hopCounter = 0;
        if (loudnessFilled >= momentarySamples)
        {
            inputIntegratedHops[(size_t) integratedHopWrite] = (float) juce::jmax(0.0, inputMomentarySum / (double) momentarySamples);
            outputIntegratedHops[(size_t) integratedHopWrite] = (float) juce::jmax(0.0, outputMomentarySum / (double) momentarySamples);
            integratedHopWrite = (integratedHopWrite + 1) % maxIntegratedHops;
            integratedHopFilled = juce::jmin(maxIntegratedHops, integratedHopFilled + 1);
            if (++integratedHopCount >= 5)
            {
                integratedHopCount = 0;
                inputLufsI.store(integratedLufs(inputIntegratedHops, integratedHopFilled), std::memory_order_relaxed);
                outputLufsI.store(integratedLufs(outputIntegratedHops, integratedHopFilled), std::memory_order_relaxed);
            }
        }
    }
}

float M4NUVOK4LZAudioProcessor::applyTruePeakLimit(juce::AudioBuffer<float>& buffer, int channels, int samples, float ceiling, bool limit, float releaseMs) noexcept
{
    // Disabled: still delay by the lookahead so latency is the same with the limiter on or off.
    if (! limit)
    {
        for (int i = 0; i < samples; ++i)
        {
            for (int c = 0; c < channels; ++c)
            {
                const float delayed = truePeakDelay[(size_t) c][(size_t) truePeakDelayWrite];
                truePeakDelay[(size_t) c][(size_t) truePeakDelayWrite] = buffer.getSample(c, i);
                buffer.setSample(c, i, delayed);
            }
            truePeakWindow[(size_t) truePeakDelayWrite] = 0.0f;
            truePeakDelayWrite = (truePeakDelayWrite + 1) % truePeakLookahead;
        }
        resetTruePeakGain();
        return 1.0f;
    }
    if (samples <= 0 || truePeakOversampling == nullptr || samples > truePeakScratch.getNumSamples())
        return 1.0f;
    truePeakScratch.clear();
    for (int c = 0; c < channels; ++c)
        truePeakScratch.copyFrom(c, 0, buffer, c, 0, samples);
    juce::dsp::AudioBlock<float> block(truePeakScratch.getArrayOfWritePointers(), (size_t) channels, (size_t) samples);
    auto up = truePeakOversampling->processSamplesUp(block);
    const int factor = (int) (up.getNumSamples() / (size_t) samples);
    const float releaseControl = juce::jmax(10.0f, releaseMs);
    const float sustainAttack = 1.0f - std::exp(-1.0f / (0.090f * (float) currentSampleRate));
    const float sustainRelease = std::exp(-1.0f / (releaseControl * 0.001f * (float) currentSampleRate));
    float blockPeak = 0.0f;
    float lowestGain = 1.0f;
    for (int i = 0; i < samples; ++i)
    {
        float samplePeak = 0.0f;
        for (int c = 0; c < channels; ++c)
            for (int k = 0; k < factor; ++k)
                samplePeak = juce::jmax(samplePeak, std::abs(up.getSample((size_t) c, i * factor + k)));
        blockPeak = juce::jmax(blockPeak, samplePeak);

        float upcoming = samplePeak;
        for (float peak : truePeakWindow)
            upcoming = juce::jmax(upcoming, peak);

        float delayed[2] {};
        for (int c = 0; c < channels; ++c)
        {
            delayed[c] = truePeakDelay[(size_t) c][(size_t) truePeakDelayWrite];
            truePeakDelay[(size_t) c][(size_t) truePeakDelayWrite] = buffer.getSample(c, i);
        }
        truePeakWindow[(size_t) truePeakDelayWrite] = samplePeak;
        truePeakDelayWrite = (truePeakDelayWrite + 1) % truePeakLookahead;
        const float safeCeiling = ceiling * 0.997f;
        const float target = upcoming > safeCeiling && upcoming > 1.0e-8f ? safeCeiling / upcoming : 1.0f;
        if (target < 0.995f) truePeakSustain += (1.0f-truePeakSustain)*sustainAttack;
        else truePeakSustain *= sustainRelease;
        const float fastMs=juce::jmax(8.0f,releaseControl*0.18f);
        const float slowMs=releaseControl*(1.0f+0.35f*(1.0f-target));
        const float releaseNow=fastMs+(slowMs-fastMs)*truePeakSustain;
        const float release=std::exp(-1.0f/(releaseNow*0.001f*(float)currentSampleRate));
        if(target<truePeakGain) truePeakGain=target;
        else truePeakGain=release*truePeakGain+(1.0f-release)*target;
        if(truePeakGain>0.9995f) truePeakGain=1.0f;
        // The held minimum already covers every sample still in the delay, so averaging it over the lookahead
        // reaches full depth in time and turns the gain step into a ramp that adds no click.
        auto& slot = truePeakGainRing[(size_t) truePeakGainWrite];
        truePeakGainSum += (double) truePeakGain - (double) slot;
        slot = truePeakGain;
        truePeakGainWrite = (truePeakGainWrite + 1) % truePeakRamp;
        const float ramped = juce::jmin(1.0f, (float) (truePeakGainSum / (double) truePeakRamp));
        lowestGain=juce::jmin(lowestGain,ramped);
        for(int c=0;c<channels;++c) buffer.setSample(c,i,delayed[c]*ramped);
    }
    truePeakOversampling->processSamplesDown(block);
    juce::ignoreUnused(blockPeak);
    return lowestGain;
}

void M4NUVOK4LZAudioProcessor::resetTruePeakGain() noexcept
{
    truePeakGain = 1.0f;
    truePeakSustain = 0.0f;
    truePeakGainRing.fill(1.0f);
    truePeakGainSum = (double) truePeakRamp;
    truePeakGainWrite = 0;
}

int M4NUVOK4LZAudioProcessor::limiterDelaySamples(float lookaheadMs) const noexcept
{
    return juce::jlimit(1, limiterDelayCapacity - 8,
        (int) std::lround(lookaheadMs * 0.001 * currentSampleRate * 4.0));
}

int M4NUVOK4LZAudioProcessor::oversamplingDelaySamples() const noexcept
{
    if (oversampling == nullptr || clipOversampling == nullptr)
        return 0;
    return (int) std::lround(oversampling->getLatencyInSamples() * 4.0f + clipOversampling->getLatencyInSamples());
}

int M4NUVOK4LZAudioProcessor::limiterAlignmentSamples(int delaySamples) const noexcept
{
    // Oversampling, clipper and limiter delays count in 4x samples. The padding lands their sum on a whole
    // host sample, so the processed voice lines up with the dry one exactly.
    return (4 - (oversamplingDelaySamples() + delaySamples) % 4) % 4;
}

int M4NUVOK4LZAudioProcessor::chainLatencySamples(float lookaheadMs) const noexcept
{
    if (oversampling == nullptr || clipOversampling == nullptr)
        return 1;
    // The true-peak lookahead stays in the path while the limiter is off, so toggling it never shifts timing.
    const int delaySamples = limiterDelaySamples(lookaheadMs);
    const int highRate = oversamplingDelaySamples() + delaySamples + limiterAlignmentSamples(delaySamples);
    return juce::jmax(1, highRate / 4
        + compressorLookaheadSamples + truePeakLookahead + gate.latencySamples());
}

void M4NUVOK4LZAudioProcessor::updateImageBassFilter(float frequencyHz, float sampleRate) noexcept
{
    frequencyHz = juce::jlimit(40.0f, 250.0f, frequencyHz);
    if (sampleRate <= 0.0f || std::abs(frequencyHz - imageBassHz) < 0.5f)
        return;
    imageBassHz = frequencyHz;
    const float w = juce::MathConstants<float>::twoPi * frequencyHz / sampleRate;
    const float cosine = std::cos(w);
    const float sine = std::sin(w);
    const float alpha = sine / (2.0f * 0.70710678f);
    const float a0 = 1.0f + alpha;
    imageBassB0 = ((1.0f + cosine) * 0.5f) / a0;
    imageBassB1 = (-(1.0f + cosine)) / a0;
    imageBassB2 = imageBassB0;
    imageBassA1 = (-2.0f * cosine) / a0;
    imageBassA2 = (1.0f - alpha) / a0;
}

float M4NUVOK4LZAudioProcessor::processImageBass(float input) noexcept
{
    float sample = input;
    for (int stage = 0; stage < 2; ++stage)
    {
        const float output = imageBassB0 * sample + imageBassZ1[stage];
        imageBassZ1[stage] = imageBassB1 * sample - imageBassA1 * output + imageBassZ2[stage];
        imageBassZ2[stage] = imageBassB2 * sample - imageBassA2 * output;
        sample = output;
    }
    return sample;
}

void M4NUVOK4LZAudioProcessor::resetClipState() noexcept
{
    clipPeakEnv = 0.0f;
    clipHoldSamples = 0;
    clipSustain = 0.0f;
    clipBodyPower = 0.0f;
    clipCeiling = 8.0f;
    clipBlockReduction = 0.0f;
}

void M4NUVOK4LZAudioProcessor::clearProcessingState() noexcept
{
    for (auto* stage : { oversampling.get(), clipOversampling.get(), truePeakOversampling.get(),
                         truePeakInputMeterOversampling.get(), truePeakOutputMeterOversampling.get() })
        if (stage != nullptr)
            stage->reset();
    for (int c = 0; c < 2; ++c)
    {
        kShelfIn[(size_t) c].reset();
        kHighpassIn[(size_t) c].reset();
        kShelfOut[(size_t) c].reset();
        kHighpassOut[(size_t) c].reset();
    }
    for (auto& channel : compressorDelay)
        channel.fill(0.0f);
    for (auto& channel : bypassDelay)
        channel.fill(0.0f);
    compareDelay.clear();
    for (auto& channel : truePeakDelay)
        channel.fill(0.0f);
    truePeakWindow.fill(0.0f);
    resetTruePeakGain();
    gate.reset();
    deEsser.reset();
    space.reset();
    compSidechain.reset();
    for (auto& band : eqBands)
        band.reset();
    std::fill(std::begin(compressorEnvelope), std::end(compressorEnvelope), 0.0f);
    compressorPowerEnvelope = 0.0f;
    compressorPeakEnvelope = 0.0f;
    compressorPeakHold = 0.0f;
    compressorPreviousDetector = 0.0f;
    compressorSustain = 0.0f;
    compressorGain = 1.0f;
    std::fill(std::begin(satToneLowpass), std::end(satToneLowpass), 0.0f);
    saturationInputPower = saturationOutputPower = 0.0f;
    saturationCompLinear = 1.0f;
    satLowMemory[0] = satLowMemory[1] = satHighMemory[0] = satHighMemory[1] = 0.0f;
    resetClipState();
    imageBassLow = 0.0f;
    imageBassLowL = imageBassLowR = 0.0f;
    imageBassZ1[0] = imageBassZ1[1] = imageBassZ2[0] = imageBassZ2[1] = 0.0f;
    outputLimiterGain[0] = outputLimiterGain[1] = 1.0f;
    limiterAverageGain[0] = limiterAverageGain[1] = 1.0f;
    limiterSustain[0] = limiterSustain[1] = 0.0f;
    limiterSlowLevel[0] = limiterSlowLevel[1] = 0.0f;
    for (int c = 0; c < 2; ++c)
    {
        limiterMaxHead[c] = limiterMaxTail[c] = limiterMaxCount[c] = 0;
        limiterDetector[(size_t) c].fill(0.0f);
        limiterMaxIndex[(size_t) c].fill(0);
    }
    for (auto& channel : limiterDelay)
        channel.fill(0.0f);
    dcBlockX[0] = dcBlockX[1] = dcBlockY[0] = dcBlockY[1] = 0.0f;
    ditherError[0] = ditherError[1] = 0.0f;
    ditherErrorPrev[0] = ditherErrorPrev[1] = 0.0f;
    inputCorrLR = inputCorrLL = inputCorrRR = 0.0f;
    outputCorrLR = outputCorrLL = outputCorrRR = 0.0f;
    inputRmsPower[0] = inputRmsPower[1] = 0.0f;
    outputRmsPower[0] = outputRmsPower[1] = 0.0f;
    matchGain = 1.0f;
}

void M4NUVOK4LZAudioProcessor::processClipper(juce::dsp::AudioBlock<float>& highRateBlock, int channels,
    float ceilingDb, float maxReductionDb, bool clipOn) noexcept
{
    clipBlockReduction = 0.0f;
    if (clipOversampling == nullptr)
        return;

    auto clipBlock = clipOversampling->processSamplesUp(highRateBlock);
    if (! clipOn)
    {
        clipOversampling->processSamplesDown(highRateBlock);
        return;
    }
    const float clipRate = (float) currentSampleRate * 8.0f;
    const float peakRelease = std::exp(-1.0f / (0.025f * clipRate));
    const float ceilingRelease = 1.0f - std::exp(-1.0f / (0.030f * clipRate));
    const float bodyCoef = std::exp(-1.0f / (0.050f * clipRate));
    const float sustainAttack = 1.0f - std::exp(-1.0f / (0.040f * clipRate));
    const float sustainRelease = std::exp(-1.0f / (0.080f * clipRate));
    const int holdLength = juce::jmax(1, (int) std::lround(0.002 * (double) clipRate));
    constexpr float knee = clipKnee;
    const float ceilingLin = juce::Decibels::decibelsToGain(ceilingDb);
    float clipInPeak = 0.0f;
    float clipOutPeak = 0.0f;

    for (size_t i = 0; i < clipBlock.getNumSamples(); ++i)
    {
        const float inL = clipBlock.getSample(0, (int) i);
        const float inR = channels > 1 ? clipBlock.getSample(1, (int) i) : inL;
        const float linked = juce::jmax(std::abs(inL), std::abs(inR));
        if (linked > clipPeakEnv)
        {
            clipPeakEnv = linked;
            clipHoldSamples = holdLength;
        }
        else if (clipHoldSamples > 0)
        {
            --clipHoldSamples;
        }
        else
        {
            clipPeakEnv = peakRelease * clipPeakEnv + (1.0f - peakRelease) * linked;
        }

        // Peak-to-body crest separates plosives and consonants from held notes; held notes are left to the limiter.
        clipBodyPower = bodyCoef * clipBodyPower + (1.0f - bodyCoef) * linked * linked;
        const float body = std::sqrt(2.0f * clipBodyPower);
        const float crestDb = body > 1.0e-6f ? juce::Decibels::gainToDecibels(clipPeakEnv / body) : 0.0f;
        const float transient = juce::jlimit(0.0f, 1.0f, (crestDb - 2.0f) / 6.0f);

        float targetReduction = 0.0f;
        if (clipPeakEnv > ceilingLin * 1.0058f)
        {
            const float overshootDb = juce::Decibels::gainToDecibels(clipPeakEnv / ceilingLin);
            if (overshootDb > 0.20f && transient < 0.5f)
                clipSustain += (1.0f - clipSustain) * sustainAttack;
            else
                clipSustain *= sustainRelease;
            const float protection = 1.0f - juce::jlimit(0.0f, 1.0f, clipSustain);
            targetReduction = juce::jmin(overshootDb, maxReductionDb) * transient * protection;
        }
        else
        {
            clipSustain *= sustainRelease;
        }

        const float targetCeiling = targetReduction > 0.02f
            ? clipPeakEnv / clipDriveForReduction(targetReduction)
            : 8.0f;
        if (targetCeiling < clipCeiling)
            clipCeiling = targetCeiling;
        else
            clipCeiling += (targetCeiling - clipCeiling) * ceilingRelease;
        clipCeiling = juce::jmax(clipCeiling, clipPeakEnv / clipDriveForReduction(maxReductionDb));

        // The curve is the identity below the knee, so clipping starts and ends without a seam. It runs at 8x and
        // is symmetric: it needs neither ADAA nor a DC filter, whose switching used to tear the waveform.
        float outL = inL;
        float outR = inR;
        if (linked > clipCeiling * (1.0f - knee))
        {
            outL = clipCurve(inL / clipCeiling, knee) * clipCeiling;
            if (channels > 1)
                outR = clipCurve(inR / clipCeiling, knee) * clipCeiling;
            clipInPeak = juce::jmax(clipInPeak, linked);
            clipOutPeak = juce::jmax(clipOutPeak, juce::jmax(std::abs(outL), std::abs(outR)));
        }

        clipBlock.setSample(0, (int) i, outL);
        if (channels > 1)
            clipBlock.setSample(1, (int) i, outR);
    }

    clipOversampling->processSamplesDown(highRateBlock);
    if (clipOn && clipInPeak > 1.0e-6f && clipOutPeak < clipInPeak)
        clipBlockReduction = juce::jmin(0.0f, juce::Decibels::gainToDecibels(clipOutPeak / clipInPeak, -24.0f));
}

void M4NUVOK4LZAudioProcessor::capturePresetOrigin()
{
    presetOrigin.clear();
    for (auto* parameter : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
            presetOrigin[ranged->getParameterID()] = ranged->convertFrom0to1(ranged->getValue());
}

float M4NUVOK4LZAudioProcessor::presetOriginValue(const juce::String& id) const
{
    const auto found = presetOrigin.find(id);
    if (found != presetOrigin.end())
        return found->second;
    if (auto* parameter = parameters.getParameter(id))
        return parameter->convertFrom0to1(parameter->getDefaultValue());
    return 0.0f;
}

juce::File M4NUVOK4LZAudioProcessor::userPresetDirectory() const
{
    auto directory = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("M4NU").getChildFile("VOK4LZ").getChildFile("Presets");
    directory.createDirectory();
    return directory;
}

juce::StringArray M4NUVOK4LZAudioProcessor::listUserPresets() const
{
    juce::StringArray names;
    for (const auto& file : userPresetDirectory().findChildFiles(juce::File::findFiles, false, "*.mnupreset"))
        names.add(file.getFileNameWithoutExtension());
    names.sort(true);
    return names;
}

bool M4NUVOK4LZAudioProcessor::saveUserPreset(const juce::String& name)
{
    const auto trimmed = name.trim();
    if (trimmed.isEmpty())
        return false;
    const auto fileName = juce::File::createLegalFileName(trimmed);
    auto file = userPresetDirectory().getChildFile(fileName + ".mnupreset");
    auto state = parameters.copyState();
    state.setProperty("presetName", trimmed, nullptr);
    state.setProperty("presetKey", "U:" + fileName, nullptr);
    auto xml = state.createXml();
    if (xml == nullptr || ! xml->writeTo(file))
        return false;
    setCurrentPresetKey("U:" + fileName);
    return true;
}

bool M4NUVOK4LZAudioProcessor::loadUserPreset(const juce::String& name)
{
    const auto fileName = juce::File::createLegalFileName(name);
    auto file = userPresetDirectory().getChildFile(fileName + ".mnupreset");
    if (! file.existsAsFile())
        return false;
    auto xml = juce::XmlDocument::parse(file);
    if (xml == nullptr || ! xml->hasTagName(parameters.state.getType()))
        return false;
    auto state = juce::ValueTree::fromXml(*xml);
    state.setProperty("presetKey", "U:" + fileName, nullptr);
    applyStateWithDefaults(state);
    return true;
}

juce::String M4NUVOK4LZAudioProcessor::getCurrentPresetKey() const
{
    return parameters.state.getProperty("presetKey").toString();
}

void M4NUVOK4LZAudioProcessor::setCurrentPresetKey(const juce::String& key)
{
    parameters.state.setProperty("presetKey", key, nullptr);
}

void M4NUVOK4LZAudioProcessor::applyStateWithDefaults(juce::ValueTree state)
{
    // replaceState() keeps the current value for parameters the tree lacks, so older sessions and presets
    // get explicit PARAM entries holding the default before the tree is installed.
    for (auto* raw : getParameters())
    {
        auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(raw);
        if (parameter == nullptr || state.getChildWithProperty("id", parameter->getParameterID()).isValid())
            continue;
        juce::ValueTree child("PARAM");
        child.setProperty("id", parameter->getParameterID(), nullptr);
        child.setProperty("value", parameter->convertFrom0to1(parameter->getDefaultValue()), nullptr);
        state.appendChild(child, nullptr);
    }
    parameters.replaceState(state);
    capturePresetOrigin();
}

bool M4NUVOK4LZAudioProcessor::deleteUserPreset(const juce::String& name)
{
    auto file = userPresetDirectory().getChildFile(juce::File::createLegalFileName(name) + ".mnupreset");
    return file.existsAsFile() && file.deleteFile();
}

void M4NUVOK4LZAudioProcessor::updateCompSidechain(float frequencyHz) noexcept
{
    frequencyHz = juce::jlimit(20.0f, 250.0f, frequencyHz);
    if (std::abs(frequencyHz - compSidechainHz) < 0.5f)
        return;
    compSidechainHz = frequencyHz;
    if (frequencyHz <= 20.5f || currentSampleRate <= 0.0)
    {
        compSidechain.b0 = 1.0f;
        compSidechain.b1 = compSidechain.b2 = compSidechain.a1 = compSidechain.a2 = 0.0f;
        compSidechain.reset();
        return;
    }
    const float w = juce::MathConstants<float>::twoPi * frequencyHz / (float) currentSampleRate;
    const float cosine = std::cos(w);
    const float sine = std::sin(w);
    const float alpha = sine / (2.0f * 0.70710678f);
    const float a0 = 1.0f + alpha;
    compSidechain.b0 = ((1.0f + cosine) * 0.5f) / a0;
    compSidechain.b1 = (-(1.0f + cosine)) / a0;
    compSidechain.b2 = compSidechain.b0;
    compSidechain.a1 = (-2.0f * cosine) / a0;
    compSidechain.a2 = (1.0f - alpha) / a0;
}

void M4NUVOK4LZAudioProcessor::resetOutputAnalysis() noexcept
{
    std::fill(outputLoudnessRing.begin(), outputLoudnessRing.end(), 0.0f);
    outputMomentarySum = 0.0;
    outputShortSum = 0.0;
    outputIntegratedHops.fill(0.0f);
    outputLufsM.store(-70.0f, std::memory_order_relaxed);
    outputLufsS.store(-70.0f, std::memory_order_relaxed);
    outputLufsI.store(-70.0f, std::memory_order_relaxed);
    outputAnalysisReset.store(true, std::memory_order_release);
    for (auto& band : outputSpectrumDb)
        band.store(-72.0f, std::memory_order_relaxed);
    outputCorrLR = outputCorrLL = outputCorrRR = 0.0f;
    outputCorrelation.store(0.0f, std::memory_order_relaxed);
    outputTruePeakDb.store(-60.0f, std::memory_order_relaxed);
    stereoScopeWrite.store(0, std::memory_order_relaxed);
    stereoScopeFilled.store(0, std::memory_order_relaxed);
    outputMidLevel.store(0.0f, std::memory_order_relaxed);
    outputSideLevel.store(0.0f, std::memory_order_relaxed);
    for (int index = 0; index < stereoScopeSize; ++index)
    {
        stereoScopeLeft[(size_t) index].store(0.0f, std::memory_order_relaxed);
        stereoScopeRight[(size_t) index].store(0.0f, std::memory_order_relaxed);
    }
}

void M4NUVOK4LZAudioProcessor::applyMonitor(juce::AudioBuffer<float>& buffer, int channels, int samples) noexcept
{
    if (channels < 2)
        return;
    const int mode = (int) read(parameters, "monitorMode");
    if (mode <= 0)
        return;
    auto* left = buffer.getWritePointer(0);
    auto* right = buffer.getWritePointer(1);
    for (int i = 0; i < samples; ++i)
    {
        const float l = left[i];
        const float r = right[i];
        if (mode == 1)
            left[i] = right[i] = 0.5f * (l + r);
        else if (mode == 2)
            left[i] = right[i] = 0.5f * (l - r);
        else if (mode == 3)
            right[i] = l;
        else if (mode == 4)
            left[i] = r;
    }
}

void M4NUVOK4LZAudioProcessor::applyDither(juce::AudioBuffer<float>& buffer, int channels, int samples) noexcept
{
    const int mode = (int) read(parameters, "ditherMode");
    if (mode <= 0)
    {
        ditherError[0] = ditherError[1] = 0.0f;
        ditherErrorPrev[0] = ditherErrorPrev[1] = 0.0f;
        return;
    }

    const int bits = (mode == 1 || mode == 3) ? 16 : 24;
    const bool shape = mode >= 3;
    const float scale = (float) (1 << (bits - 1));
    const float lsb = 1.0f / scale;
    const float limit = 1.0f - lsb;
    const int ditherChannels = juce::jmin(channels, 2);

    for (int i = 0; i < samples; ++i)
    {
        for (int c = 0; c < ditherChannels; ++c)
        {
            float sample = buffer.getSample(c, i);
            if (shape)
                sample += ditherError[c];
            const float tpdf = (ditherRandom.nextFloat() - ditherRandom.nextFloat()) * lsb;
            const float quantized = juce::jlimit(-1.0f, limit, std::round((sample + tpdf) * scale) / scale);
            if (shape)
            {
                const float error = sample - quantized;
                ditherError[c] = 1.5f * error - 0.5f * ditherErrorPrev[c];
                ditherErrorPrev[c] = error;
            }
            buffer.setSample(c, i, quantized);
        }
    }
}

void M4NUVOK4LZAudioProcessor::restorePresetOrigin(const juce::String& id)
{
    if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(parameters.getParameter(id)))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(parameter->convertTo0to1(presetOriginValue(id)));
        parameter->endChangeGesture();
    }
}

void M4NUVOK4LZAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
   #if JUCE_WINDOWS
    unsigned int floatingPointState = 0;
    _controlfp_s(&floatingPointState, _MCW_EM, _MCW_EM);
   #endif
    juce::ScopedNoDenormals noDenormals;
    const int channels = juce::jmin(2, buffer.getNumChannels());
    const int samples = buffer.getNumSamples();
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear(c, 0, samples);
    if (channels == 0 || samples == 0 || currentSampleRate <= 0.0 || oversampling == nullptr || clipOversampling == nullptr)
        return;
    if (preparedMaximumBlock > 0 && samples > preparedMaximumBlock)
    {
        int offset = 0;
        juce::MidiBuffer emptyMidi;
        while (offset < samples)
        {
            const int count = juce::jmin(preparedMaximumBlock, samples - offset);
            float* sliceChannels[2] {};
            for (int c = 0; c < channels; ++c)
                sliceChannels[c] = buffer.getWritePointer(c) + offset;
            juce::AudioBuffer<float> slice(sliceChannels, channels, count);
            processBlock(slice, emptyMidi);
            offset += count;
        }
        return;
    }
    if (samples > inputMeterBuffer.getNumSamples() || samples > truePeakScratch.getNumSamples())
        return;
    for (int c = 0; c < channels; ++c)
    {
        auto* data = buffer.getWritePointer(c);
        for (int i = 0; i < samples; ++i)
            if (! std::isfinite(data[i]))
                data[i] = 0.0f;
    }

    const float rmsCoef = std::exp(-1.0f / (0.30f * (float) currentSampleRate));
    const bool runAnalysis = ! isNonRealtime() && editorOpen.load(std::memory_order_relaxed);
    std::array<float, 2> inputPeaks {}, outputPeaks {};
    inputClipped.store(false, std::memory_order_relaxed);
    if (compareScratch.getNumSamples() < samples)
        return;
    const int compareDelaySamples = juce::jlimit(1, bypassDelayCapacity - 1, processingLatency);
    for (int i = 0; i < samples; ++i)
    {
        const int readIndex = (compareDelayWrite + bypassDelayCapacity - compareDelaySamples) & (bypassDelayCapacity - 1);
        for (int c = 0; c < channels; ++c)
        {
            compareScratch.setSample(c, i, compareDelay.getSample(c, readIndex));
            compareDelay.setSample(c, compareDelayWrite, buffer.getSample(c, i));
        }
        compareDelayWrite = (compareDelayWrite + 1) & (bypassDelayCapacity - 1);
    }
    const bool deltaListen = read(parameters, "compareDelta") > 0.5f;
    const bool matchBypass = read(parameters, "compareMatch") > 0.5f;
    const bool holdBypass = ! deltaListen && read(parameters, "globalBypass") > 0.5f;
    const int monitorMode = (int) read(parameters, "monitorMode");
    if (monitorMode != lastMonitorMode)
    {
        lastMonitorMode = monitorMode;
        resetOutputAnalysis();
    }
    if (holdBypass)
    {
        const auto* bypassLeft = buffer.getReadPointer(0);
        const auto* bypassRight = channels > 1 ? buffer.getReadPointer(1) : bypassLeft;
        if (runAnalysis)
        {
            for (int i = 0; i < samples; ++i)
            {
                pushSpectrum(inputFeed, bypassLeft[i], bypassRight[i]);
                const float level = juce::jmax(std::abs(bypassLeft[i]), std::abs(bypassRight[i]));
                pushVoiceSample(level, std::abs(bypassLeft[i]) >= std::abs(bypassRight[i]) ? bypassLeft[i] : bypassRight[i], 1.0f, 1.0f, 0.0f);
            }
        }
        for (int c = 0; c < channels; ++c)
        {
            const auto* data = buffer.getReadPointer(c);
            for (int i = 0; i < samples; ++i)
            {
                inputPeaks[(size_t)c] = outputPeaks[(size_t)c] = juce::jmax(inputPeaks[(size_t)c], std::abs(data[i]));
                inputRmsPower[c] = rmsCoef * inputRmsPower[c] + (1.0f - rmsCoef) * data[i] * data[i];
                outputRmsPower[c] = inputRmsPower[c];
            }
            const float db = juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, inputPeaks[(size_t)c]));
            inputPeakDb[(size_t)c].store(db, std::memory_order_relaxed);
            outputPeakDb[(size_t)c].store(db, std::memory_order_relaxed);
            if (inputPeaks[(size_t) c] >= 0.999f)
                inputClipped.store(true, std::memory_order_relaxed);
            const float rmsDb = juce::Decibels::gainToDecibels(std::sqrt(juce::jmax(1.0e-12f, inputRmsPower[c])), -60.0f);
            inputRmsDb[(size_t)c].store(rmsDb, std::memory_order_relaxed);
            outputRmsDb[(size_t)c].store(rmsDb, std::memory_order_relaxed);
        }
        if (channels > 1)
        {
            const float coef = std::exp(-1.0f / (0.30f * (float) currentSampleRate));
            const auto* left = buffer.getReadPointer(0);
            const auto* right = buffer.getReadPointer(1);
            float correlation = 0.0f;
            for (int i = 0; i < samples; ++i)
                correlation = followCorrelation(inputCorrLR, inputCorrLL, inputCorrRR, left[i], right[i], coef);
            inputCorrelation.store(correlation, std::memory_order_relaxed);
            outputCorrLR = inputCorrLR;
            outputCorrLL = inputCorrLL;
            outputCorrRR = inputCorrRR;
            outputCorrelation.store(correlation, std::memory_order_relaxed);
        }
        if (truePeakInputMeterOversampling != nullptr)
            inputTruePeakDb.store(juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, measureTruePeak(*truePeakInputMeterOversampling, buffer, channels, samples))), std::memory_order_relaxed);
    }
    if (holdBypass)
    {
        for (int c = 0; c < channels; ++c)
            buffer.copyFrom(c, 0, compareScratch, c, 0, samples);
        if (matchBypass)
        {
            const float target = juce::Decibels::decibelsToGain(matchGainDb.load(std::memory_order_relaxed));
            for (int i = 0; i < samples; ++i)
            {
                matchGain += (target - matchGain) * 0.002f;
                for (int c = 0; c < channels; ++c)
                    buffer.setSample(c, i, buffer.getSample(c, i) * matchGain);
            }
        }
        applyMonitor(buffer, channels, samples);
        bool clipped = false;
        for (int c = 0; c < channels; ++c)
        {
            const auto* data = buffer.getReadPointer(c);
            outputPeaks[(size_t)c] = 0.0f;
            for (int i = 0; i < samples; ++i)
            {
                const float magnitude = std::abs(data[i]);
                outputPeaks[(size_t)c] = juce::jmax(outputPeaks[(size_t)c], magnitude);
                outputRmsPower[c] = rmsCoef * outputRmsPower[c] + (1.0f-rmsCoef)*data[i]*data[i];
                clipped = clipped || magnitude >= 0.999f;
            }
            outputPeakDb[(size_t)c].store(juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f,outputPeaks[(size_t)c])),std::memory_order_relaxed);
            outputRmsDb[(size_t)c].store(juce::Decibels::gainToDecibels(std::sqrt(juce::jmax(1.0e-12f,outputRmsPower[c])),-60.0f),std::memory_order_relaxed);
            limiterReductionDb[(size_t)c].store(0.0f,std::memory_order_relaxed);
        }
        outputClipped.store(clipped,std::memory_order_relaxed);
        clipReductionDb.store(0.0f,std::memory_order_relaxed);
        reductionDb.store(0.0f,std::memory_order_relaxed);
        outputCorrLR=inputCorrLR; outputCorrLL=inputCorrLL; outputCorrRR=inputCorrRR;
        outputCorrelation.store(inputCorrelation.load(std::memory_order_relaxed),std::memory_order_relaxed);
        if(truePeakOutputMeterOversampling!=nullptr)
            outputTruePeakDb.store(juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f,
                measureTruePeak(*truePeakOutputMeterOversampling,buffer,channels,samples))),std::memory_order_relaxed);
        if(runAnalysis)
        {
            const auto* left=buffer.getReadPointer(0);
            const auto* right=channels>1?buffer.getReadPointer(1):left;
            for(int i=0;i<samples;++i) pushSpectrum(outputFeed,left[i],right[i]);
        }
        return;
    }

    for (int band = 0; band < 6; ++band)
    {
        const bool enabled = eqBandOn[(size_t) band] != nullptr
            && eqBandOn[(size_t) band]->load(std::memory_order_relaxed) > 0.5f;
        const int channelMode = eqBandMode[(size_t) band] != nullptr
            ? juce::jlimit(0, 2, (int) std::lround(eqBandMode[(size_t) band]->load(std::memory_order_relaxed)))
            : 0;
        const int storedType = eqBandType[(size_t) band] != nullptr
            ? (int) std::lround(eqBandType[(size_t) band]->load(std::memory_order_relaxed))
            : 0;
        eqBands[(size_t) band].setTargets(EqResponse::allowedType(band, storedType), channelMode, enabled,
            eqBandFreq[(size_t) band]->load(std::memory_order_relaxed),
            eqBandQ[(size_t) band]->load(std::memory_order_relaxed),
            eqBandGain[(size_t) band]->load(std::memory_order_relaxed));
    }
    updateCompSidechain(read(parameters, "compScFreq"));
    const bool sidechainHighpass = read(parameters, "compScFreq") > 20.5f;

    const bool compOn = read(parameters, "compOn") > 0.5f;
    const float transientAmount = juce::jlimit(0.0f, 1.0f, read(parameters, "compTransient") * 0.01f);
    const float compPeakHoldDecay = std::exp(-1.0f / (0.0283f * (float) currentSampleRate));
    const bool eqOn = read(parameters, "eqModuleOn") > 0.5f;
    const bool satOn = read(parameters, "satOn") > 0.5f;
    const bool limiterOn = read(parameters, "limiterOn") > 0.5f;
    const bool imageOn = read(parameters, "imageOn") > 0.5f;
    const bool clipOn = read(parameters, "clipOn") > 0.5f;
    const bool gateOn = read(parameters, "gateOn") > 0.5f;
    const bool gateLink = read(parameters, "gateLink") > 0.5f;
    const bool deEssOn = read(parameters, "deEssOn") > 0.5f;
    const bool deEssListen = read(parameters, "deEssListen") > 0.5f;
    gateThresholdSmoother.setTargetValue(read(parameters, "gateThreshold"));
    gateAttackSmoother.setTargetValue(read(parameters, "gateAttack"));
    gateHoldSmoother.setTargetValue(read(parameters, "gateHold"));
    gateReleaseSmoother.setTargetValue(read(parameters, "gateRelease"));
    gateRangeSmoother.setTargetValue(read(parameters, "gateRange"));
    gateHysteresisSmoother.setTargetValue(read(parameters, "gateHysteresis"));
    gateScSmoother.setTargetValue(read(parameters, "gateScFreq"));
    gateLookaheadSmoother.setTargetValue(read(parameters, "gateLookahead"));
    gateKneeSmoother.setTargetValue(read(parameters, "gateKnee"));
    const bool gateAdaptive = read(parameters, "gateAdaptive") > 0.5f;
    deEssFreqSmoother.setTargetValue(read(parameters, "deEssFreq"));
    deEssThresholdSmoother.setTargetValue(read(parameters, "deEssThreshold"));
    deEssRangeSmoother.setTargetValue(read(parameters, "deEssRange"));
    deEssAmountSmoother.setTargetValue(read(parameters, "deEssAmount"));
    deEssAttackSmoother.setTargetValue(read(parameters, "deEssAttack"));
    deEssReleaseSmoother.setTargetValue(read(parameters, "deEssRelease"));
    deEssHighSmoother.setTargetValue(read(parameters, "deEssHigh"));
    const bool deEssWide = read(parameters, "deEssWide") > 0.5f;
    const bool deEssAdaptive = read(parameters, "deEssAdaptive") > 0.5f;
    float blockGateGain = 1.0f;
    float blockDeEssReduction = 0.0f;
    const float clipMaxReduction = juce::jlimit(0.5f, 2.0f, read(parameters, "clipMaxReduction"));
    const bool limiterAutoRelease = read(parameters, "limiterAutoRelease") > 0.5f;
    const bool inputLinked = read(parameters, "inputLink") > 0.5f;
    const bool outputLinked = read(parameters, "outputLink") > 0.5f;
    const int satType = (int) read(parameters, "satType");
    compThresholdSmoother.setTargetValue(read(parameters, "compThreshold"));
    compAttackSmoother.setTargetValue(read(parameters, "compAttack"));
    compReleaseSmoother.setTargetValue(read(parameters, "compRelease"));
    compRatioSmoother.setTargetValue(read(parameters, "compRatio"));
    compKneeSmoother.setTargetValue(read(parameters, "compKnee"));
    compMakeupSmoother.setTargetValue(read(parameters, "compMakeup"));
    chainMixSmoother.setTargetValue(read(parameters, "chainMix"));
    const int compDetect = juce::jlimit(0, 2, (int) std::lround(read(parameters, "compDetect")));
    satDriveSmoother.setTargetValue(juce::Decibels::decibelsToGain(read(parameters, "satDrive")));
    satToneSmoother.setTargetValue(read(parameters, "satTone"));
    satMixSmoother.setTargetValue(read(parameters, "satMix") * 0.01f);
    const float inputTargetL = juce::Decibels::decibelsToGain(read(parameters, "inputGain"));
    const float inputTargetR = juce::Decibels::decibelsToGain(read(parameters, "inputGainRight"));
    inputGainSmoother.setTargetValue(inputTargetL);
    inputGainRightSmoother.setTargetValue(inputLinked ? inputTargetL : inputTargetR);
    const float outputTargetL = juce::Decibels::decibelsToGain(read(parameters, "outputLevel"));
    const float outputTargetR = juce::Decibels::decibelsToGain(read(parameters, "outputGainRight"));
    outputLevelSmoother.setTargetValue(outputTargetL);
    outputGainRightSmoother.setTargetValue(outputLinked ? outputTargetL : outputTargetR);
    limiterCeilingSmoother.setTargetValue(read(parameters, "limiterCeiling"));
    limiterAttackSmoother.setTargetValue(read(parameters, "limiterAttack"));
    limiterReleaseSmoother.setTargetValue(read(parameters, "limiterRelease"));
    imageWidthSmoother.setTargetValue(read(parameters, "imageWidth"));
    imageBassSmoother.setTargetValue(read(parameters, "imageBass"));
    imageFreqSmoother.setTargetValue(read(parameters, "imageFreq"));
    imageBalanceSmoother.setTargetValue(read(parameters, "imageBalance"));
    limiterLinkSmoother.setTargetValue(read(parameters, "limiterLink") * 0.01f);

    const float compAttackMs = juce::jmax(0.1f, compAttackSmoother.skip(samples));
    const float compReleaseMs = juce::jmax(5.0f, compReleaseSmoother.skip(samples));
    float maxReduction = 0.0f;
    const float compAttack = std::exp(-1.0f / (compAttackMs * 0.001f * (float) currentSampleRate));
    const float compSustainAttack = 1.0f - std::exp(-1.0f / (0.080f * (float) currentSampleRate));
    const float compSustainRelease = std::exp(-1.0f / (compReleaseMs * 0.001f * (float) currentSampleRate));
    const float rmsAttack = std::exp(-1.0f / (juce::jmax(8.0f, compAttackMs * 1.8f) * 0.001f * (float) currentSampleRate));
    const float rmsRelease = std::exp(-1.0f / (compReleaseMs * 1.35f * 0.001f * (float) currentSampleRate));
    float cachedReleaseMs = -1.0f;
    float cachedReleaseCoef = 0.0f;
    float cachedGainReleaseCoef = 0.0f;
    const float correlationCoef = std::exp(-1.0f / (0.30f * (float) currentSampleRate));
    float blockInputCorrelation = inputCorrelation.load(std::memory_order_relaxed);

    // Input gain, gate, EQ, compressor, de-esser, then saturation, clipper and limiter.
    for (int i = 0; i < samples; ++i)
    {
        std::array<float, 2> frame {};
        gate.setParameters(gateOn, gateThresholdSmoother.getNextValue(), gateAttackSmoother.getNextValue(),
            gateHoldSmoother.getNextValue(), gateReleaseSmoother.getNextValue(), gateRangeSmoother.getNextValue(),
            gateHysteresisSmoother.getNextValue(), gateLink, gateScSmoother.getNextValue(),
            gateLookaheadSmoother.getNextValue(), gateKneeSmoother.getNextValue(), gateAdaptive, true);
        deEsser.setParameters(deEssOn, deEssFreqSmoother.getNextValue(), deEssThresholdSmoother.getNextValue(),
            deEssRangeSmoother.getNextValue(), deEssAmountSmoother.getNextValue(), deEssListen,
            deEssAttackSmoother.getNextValue(), deEssReleaseSmoother.getNextValue(),
            deEssWide, deEssAdaptive, deEssHighSmoother.getNextValue());
        const float compThresholdDb = compThresholdSmoother.getNextValue();
        const float ratio = juce::jmax(1.0f, compRatioSmoother.getNextValue());
        const float compKneeDb = juce::jmax(0.0f, compKneeSmoother.getNextValue());
        const float compMakeup = juce::Decibels::decibelsToGain(compMakeupSmoother.getNextValue());
        compEnable += ((compOn ? 1.0f : 0.0f) - compEnable) * moduleBypassCoef;
        if (! compOn && compEnable < 1.0e-4f)
            compEnable = 0.0f;
        else if (compOn && compEnable > 0.9999f)
            compEnable = 1.0f;
        const float inputGainL = inputGainSmoother.getNextValue();
        const float inputGainR = inputGainRightSmoother.getNextValue();
        for (int c = 0; c < channels; ++c)
        {
            const float inputGain = c == 0 ? inputGainL : inputGainR;
            frame[(size_t)c] = buffer.getReadPointer(c)[i] * inputGain;
            inputMeterBuffer.setSample(c, i, frame[(size_t) c]);
            inputPeaks[(size_t)c] = juce::jmax(inputPeaks[(size_t)c], std::abs(frame[(size_t)c]));
            inputRmsPower[c] = rmsCoef * inputRmsPower[c] + (1.0f - rmsCoef) * frame[(size_t)c] * frame[(size_t)c];
        }
        if (runAnalysis && ! holdBypass)
            pushSpectrum(inputFeed, frame[0], channels > 1 ? frame[1] : frame[0]);
        if (channels > 1)
            blockInputCorrelation = followCorrelation(inputCorrLR, inputCorrLL, inputCorrRR,
                frame[0], frame[1], correlationCoef);

        {
            float gatedLeft = frame[0];
            float gatedRight = channels > 1 ? frame[1] : frame[0];
            gate.process(gatedLeft, gatedRight, channels);
            frame[0] = gatedLeft;
            if (channels > 1)
                frame[1] = gatedRight;
            blockGateGain = juce::jmin(blockGateGain, gate.currentGain());
        }

        {
            const float dryLeft = frame[0];
            const float dryRight = channels > 1 ? frame[1] : frame[0];
            float left = dryLeft;
            float right = dryRight;
            for (auto& band : eqBands)
                band.process(left, right);
            frame[0] = left;
            if (channels > 1)
                frame[1] = right;
            eqMix += ((eqOn ? 1.0f : 0.0f) - eqMix) * moduleBypassCoef;
            frame[0] = dryLeft + (frame[0] - dryLeft) * eqMix;
            if (channels > 1)
                frame[1] = dryRight + (frame[1] - dryRight) * eqMix;
        }

        const float voiceInput = juce::jmax(std::abs(inputMeterBuffer.getSample(0, i)),
            channels > 1 ? std::abs(inputMeterBuffer.getSample(1, i)) : 0.0f);

        float reduction = 0.0f;
        float releaseMsNow = compReleaseMs;
        // The detector keeps running while bypassed, so switching on lands on settled gain reduction.
        {
            float linkedMagnitude = 0.0f;
            float linkedPower = 0.0f;
            for (int c = 0; c < channels; ++c)
            {
                float detectorSample = frame[(size_t) c];
                if (sidechainHighpass)
                    detectorSample = compSidechain.process(detectorSample, c);
                linkedMagnitude = juce::jmax(linkedMagnitude, std::abs(detectorSample));
                linkedPower += detectorSample * detectorSample;
            }
            linkedPower /= (float) juce::jmax(1, channels);
            const float interpolated = 0.5f * (linkedMagnitude + compressorPreviousDetector);
            compressorPreviousDetector = linkedMagnitude;
            const float instantPeak = juce::jmax(linkedMagnitude, interpolated);
            if (instantPeak > compressorPeakHold)
                compressorPeakHold = instantPeak;
            else
                compressorPeakHold *= compPeakHoldDecay;
            linkedMagnitude = juce::jmax(linkedMagnitude, compressorPeakHold);

            const float fastMs = juce::jmax(20.0f, compReleaseMs * 0.32f);
            releaseMsNow = fastMs + (compReleaseMs - fastMs) * compressorSustain;
            if (std::abs(releaseMsNow - cachedReleaseMs) > 0.4f)
            {
                cachedReleaseMs = releaseMsNow;
                cachedReleaseCoef = std::exp(-1.0f / (releaseMsNow * 0.001f * (float) currentSampleRate));
                cachedGainReleaseCoef = std::exp(-1.0f / (juce::jmax(5.0f, releaseMsNow) * 0.001f * (float) currentSampleRate));
            }
            const float releaseCoef = cachedReleaseCoef;
            const float peakCoef = linkedMagnitude > compressorPeakEnvelope ? compAttack : releaseCoef;
            compressorPeakEnvelope = peakCoef * compressorPeakEnvelope + (1.0f - peakCoef) * linkedMagnitude;

            const float rmsFollow = linkedPower > compressorPowerEnvelope ? rmsAttack : rmsRelease;
            compressorPowerEnvelope = rmsFollow * compressorPowerEnvelope + (1.0f - rmsFollow) * linkedPower;
            const float rmsAsPeak = std::sqrt(juce::jmax(0.0f, compressorPowerEnvelope)) * juce::MathConstants<float>::sqrt2;
            float detector = juce::jmax(compressorPeakEnvelope, rmsAsPeak * 0.90f);
            if (compDetect == 0)
                detector = compressorPeakEnvelope;
            else if (compDetect == 1)
                detector = rmsAsPeak;
            compressorEnvelope[0] = detector;

            const float detectorDb = juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, detector));
            const float overThreshold = detectorDb - compThresholdDb;
            const float slope = 1.0f - 1.0f / ratio;
            if (compKneeDb <= 0.05f)
                reduction = overThreshold > 0.0f ? juce::jmax(0.0f, overThreshold * slope) : 0.0f;
            else if (overThreshold >= compKneeDb * 0.5f)
                reduction = juce::jmax(0.0f, overThreshold * slope);
            else if (overThreshold > -compKneeDb * 0.5f)
            {
                const float kneePosition = overThreshold + compKneeDb * 0.5f;
                reduction = slope * kneePosition * kneePosition / (2.0f * compKneeDb);
            }

            if (reduction > 0.4f)
                compressorSustain += (1.0f - compressorSustain) * compSustainAttack;
            else
                compressorSustain *= compSustainRelease;
        }

        const float targetGain = juce::Decibels::decibelsToGain(-reduction);
        if (cachedReleaseMs < 0.0f)
        {
            cachedReleaseMs = releaseMsNow;
            cachedGainReleaseCoef = std::exp(-1.0f / (juce::jmax(5.0f, releaseMsNow) * 0.001f * (float) currentSampleRate));
        }
        float attackCoefNow = compAttack;
        if (transientAmount > 0.001f)
        {
            const float rmsNow = std::sqrt(juce::jmax(1.0e-12f, compressorPowerEnvelope));
            const float crest = compressorPeakEnvelope / juce::jmax(1.0e-6f, rmsNow);
            if (crest > 2.2f)
            {
                const float slowAttack = std::exp(-1.0f / (compAttackMs * (1.0f + 2.4f * transientAmount) * 0.001f * (float) currentSampleRate));
                attackCoefNow = compAttack + (slowAttack - compAttack) * juce::jlimit(0.0f, 1.0f, (crest - 2.2f) / 2.0f);
            }
        }
        const float gainCoef = targetGain < compressorGain ? attackCoefNow : cachedGainReleaseCoef;
        compressorGain = gainCoef * compressorGain + (1.0f - gainCoef) * targetGain;
        if (targetGain >= 0.999999f && compressorGain > 0.9999f)
            compressorGain = 1.0f;
        const float appliedReduction = compressorGain < 0.999999f
            ? -juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, compressorGain)) : 0.0f;
        maxReduction = juce::jmax(maxReduction, appliedReduction * compEnable);
        const float compressorTrim = 1.0f + (compressorGain * compMakeup - 1.0f) * compEnable;

        const int compressorRead = (compressorDelayWrite + compressorDelayCapacity - compressorLookaheadSamples) % compressorDelayCapacity;
        for (int c = 0; c < channels; ++c)
        {
            const float delayed = compressorDelay[(size_t) c][(size_t) compressorRead];
            compressorDelay[(size_t) c][(size_t) compressorDelayWrite] = frame[(size_t) c];
            frame[(size_t) c] = delayed * compressorTrim;
        }
        compressorDelayWrite = (compressorDelayWrite + 1) % compressorDelayCapacity;

        {
            float deEssLeft = frame[0];
            float deEssRight = channels > 1 ? frame[1] : frame[0];
            // The voice display shows the level before the de-esser, so de-essing does not reshape the picture.
            const float voiceSample = std::abs(deEssLeft) >= std::abs(deEssRight) ? deEssLeft : deEssRight;
            deEsser.process(deEssLeft, deEssRight, channels);
            frame[0] = deEssLeft;
            if (channels > 1)
                frame[1] = deEssRight;
            blockDeEssReduction = juce::jmax(blockDeEssReduction, deEsser.currentReductionDb());
            if (runAnalysis)
                pushVoiceSample(voiceInput, voiceSample,
                    gateOn ? gate.currentGain() : 1.0f, 1.0f + (compressorGain - 1.0f) * compEnable,
                    deEssOn ? deEsser.currentReductionDb() : 0.0f);
        }

        for (int c = 0; c < channels; ++c)
            buffer.getWritePointer(c)[i] = frame[(size_t)c];
    }

    float delayMs = read(parameters, "delayTime");
    if (read(parameters, "delaySync") > 0.5f)
    {
        double bpm = 120.0;
        if (auto* hostPlayHead = getPlayHead())
            if (auto position = hostPlayHead->getPosition())
                if (auto hostBpm = position->getBpm())
                    bpm = juce::jlimit(20.0, 300.0, *hostBpm);
        static constexpr double noteBeats[9] { 1.0, 1.5, 2.0 / 3.0, 0.5, 0.75, 1.0 / 3.0, 0.25, 0.375, 1.0 / 6.0 };
        const int note = juce::jlimit(0, 8, (int) std::lround(read(parameters, "delayNote")));
        delayMs = (float) (60000.0 / bpm * noteBeats[note]);
    }
    space.process(buffer, channels, samples,
        read(parameters, "delayOn") > 0.5f, delayMs,
        read(parameters, "delayFeedback") * 0.01f, read(parameters, "delayMix") * 0.01f,
        read(parameters, "delayTone"), read(parameters, "delayDuck") * 0.01f,
        read(parameters, "reverbOn") > 0.5f, read(parameters, "reverbDecay"),
        read(parameters, "reverbMix") * 0.01f, read(parameters, "reverbDamp") * 0.01f,
        read(parameters, "reverbPredelay"), read(parameters, "reverbWidth") * 0.01f,
        read(parameters, "reverbDiff") * 0.01f);

    auto baseBlock = juce::dsp::AudioBlock<float>(buffer.getArrayOfWritePointers(), (size_t) channels, (size_t) samples);
    auto highRateBlock = oversampling->processSamplesUp(baseBlock);
    const float oversampledRate = (float)currentSampleRate * 4.0f;
    float satToneHz = satToneSmoother.getCurrentValue();
    float toneAlpha = std::exp(-juce::MathConstants<float>::twoPi * satToneHz / oversampledRate);
    float ceilingDb = limiterCeilingSmoother.getCurrentValue();
    const float limiterAttackMs = juce::jmax(0.0f, limiterAttackSmoother.skip(samples));
    float limiterReleaseMs = limiterAutoRelease
        ? 80.0f
        : juce::jmax(10.0f, limiterReleaseSmoother.getCurrentValue());
    float limiterLink = juce::jlimit(0.0f, 1.0f, limiterLinkSmoother.getCurrentValue());
    float outputCeiling = juce::Decibels::decibelsToGain(ceilingDb);
    const float lookaheadMs = juce::jlimit(0.5f, 20.0f, juce::jmax(0.5f, limiterAttackMs));
    const int delaySamples = limiterDelaySamples(lookaheadMs);
    const int alignedDelay = delaySamples + limiterAlignmentSamples(delaySamples);
    if (delaySamples != limiterWindowSamples)
    {
        limiterWindowSamples = delaySamples;
        limiterSampleIndex = 0;
        for (int c = 0; c < 2; ++c)
            limiterMaxHead[c] = limiterMaxTail[c] = limiterMaxCount[c] = 0;
    }
    constexpr int limiterMask = limiterDelayCapacity - 1;
    // A peak is held for half a period of an 85 Hz note before the gain may recover. Without it the fast release
    // follows every single swing of a deep voice and bends the waveform instead of turning it down.
    const int holdSamples = juce::jmin(limiterMask - 1 - delaySamples, (int) std::lround(0.006 * (double) oversampledRate));
    auto windowPeak = [&](int channel, float detector)
    {
        const int index = limiterSampleIndex;
        limiterDetector[(size_t) channel][(size_t) (index & limiterMask)] = detector;
        auto& head = limiterMaxHead[channel];
        auto& tail = limiterMaxTail[channel];
        auto& count = limiterMaxCount[channel];
        while (count > 0)
        {
            const int back = (tail - 1) & limiterMask;
            const int backIndex = limiterMaxIndex[(size_t) channel][(size_t) back];
            if (limiterDetector[(size_t) channel][(size_t) (backIndex & limiterMask)] > detector)
                break;
            tail = back;
            --count;
        }
        limiterMaxIndex[(size_t) channel][(size_t) tail] = index;
        tail = (tail + 1) & limiterMask;
        ++count;
        const int oldest = index - delaySamples - holdSamples;
        while (count > 0 && limiterMaxIndex[(size_t) channel][(size_t) head] < oldest)
        {
            head = (head + 1) & limiterMask;
            --count;
        }
        const int peakIndex = limiterMaxIndex[(size_t) channel][(size_t) head];
        return limiterDetector[(size_t) channel][(size_t) (peakIndex & limiterMask)];
    };
    processingLatency = chainLatencySamples(lookaheadMs);
    if (processingLatency != getLatencySamples())
        pendingHostLatency.store(processingLatency, std::memory_order_release);
    const float limiterAttackCoef = std::exp(std::log(0.02f) / (float) delaySamples);
    const float sustainAttack = 1.0f - std::exp(-1.0f / (0.090f * oversampledRate));
    float sustainRelease = std::exp(-1.0f / (limiterReleaseMs * 0.001f * oversampledRate));
    const float slowLevelCoef = std::exp(-1.0f / (0.080f * oversampledRate));
    const float limiterAverageCoef = std::exp(-1.0f / (0.700f * oversampledRate));
    const float dcCoef = std::exp(-juce::MathConstants<float>::twoPi * 15.0f / oversampledRate);
    const float satPowerAttack = std::exp(-1.0f / (0.280f * oversampledRate));
    const float satPowerRelease = std::exp(-1.0f / (0.900f * oversampledRate));
    const float satCompSmoothing = 1.0f - std::exp(-1.0f / (0.450f * oversampledRate));
    float satDrive = satDriveSmoother.getCurrentValue();
    float satMix = satMixSmoother.getCurrentValue();
    float imageWidth = imageWidthSmoother.getCurrentValue();
    float imageBass = imageBassSmoother.getCurrentValue();
    float imageFreq = imageFreqSmoother.getCurrentValue();
    float imageBalance = imageBalanceSmoother.getCurrentValue();
    float imageBalanceGainL = 1.0f;
    float imageBalanceGainR = 1.0f;
    float satPeak = 0.0f;
    float imagePeak = 0.0f;
    const float satMaximumCompensation = juce::Decibels::decibelsToGain(6.0f);
    const float highRateBypassCoef = 1.0f - std::exp(-1.0f / (0.008f * oversampledRate));
    std::array<float, 2> lowestLimiterGain { 1.0f, 1.0f };
    float cachedLimiterReleaseMs[2] { -1.0f, -1.0f };
    float cachedLimiterReleaseCoef[2] { 0.0f, 0.0f };
    float cachedAutoReleaseMs = -1.0f;

    for (size_t i = 0; i < highRateBlock.getNumSamples(); ++i)
    {
        if ((i & 3u) == 0u)
        {
            satDrive = satDriveSmoother.getNextValue();
            satMix = satMixSmoother.getNextValue();
            satToneHz = satToneSmoother.getNextValue();
            toneAlpha = std::exp(-juce::MathConstants<float>::twoPi * satToneHz / oversampledRate);
            ceilingDb = limiterCeilingSmoother.getNextValue();
            outputCeiling = juce::Decibels::decibelsToGain(ceilingDb);
            imageWidth = imageWidthSmoother.getNextValue();
            imageBass = imageBassSmoother.getNextValue();
            imageFreq = imageFreqSmoother.getNextValue();
            imageBalance = imageBalanceSmoother.getNextValue();
            const float balanceDb = juce::jlimit(-6.0f, 6.0f, imageBalance);
            imageBalanceGainL = juce::Decibels::decibelsToGain(balanceDb > 0.0f ? -balanceDb : 0.0f);
            imageBalanceGainR = juce::Decibels::decibelsToGain(balanceDb < 0.0f ? balanceDb : 0.0f);
            updateImageBassFilter(imageFreq, oversampledRate);
        }
        std::array<float, 2> shapedFrame {};
        double saturationInputFramePower = 0.0, saturationOutputFramePower = 0.0;
        satEnable += ((satOn ? 1.0f : 0.0f) - satEnable) * highRateBypassCoef;
        const float satWet = satMix * satEnable;
        for (int c = 0; c < channels; ++c)
        {
            const float input = highRateBlock.getSample((size_t)c, (int)i);
            float shaped = input;
            if (satWet > 0.0001f)
            {
                satToneLowpass[c] = toneAlpha * satToneLowpass[c] + (1.0f - toneAlpha) * input;
                const float bright = input - satToneLowpass[c];
                const float low = satToneLowpass[c];
                const float wet = saturateMode(satType, low, bright, satDrive, satLowMemory[c], satHighMemory[c]);
                const float blocked = wet - dcBlockX[c] + dcCoef * dcBlockY[c];
                dcBlockX[c] = wet;
                dcBlockY[c] = blocked;
                shaped = input * (1.0f - satWet) + blocked * satWet;
                satPeak = juce::jmax(satPeak, std::abs(input));
            }
            shapedFrame[(size_t)c] = shaped;
            saturationInputFramePower += (double)input * (double)input;
            saturationOutputFramePower += (double)shaped * (double)shaped;
        }

        saturationInputFramePower /= (double)channels;
        saturationOutputFramePower /= (double)channels;
        const float satInPower = (float)saturationInputFramePower;
        const float satOutPower = (float)saturationOutputFramePower;
        const float satInCoef = satInPower > saturationInputPower ? satPowerAttack : satPowerRelease;
        const float satOutCoef = satOutPower > saturationOutputPower ? satPowerAttack : satPowerRelease;
        saturationInputPower = satInCoef * saturationInputPower + (1.0f - satInCoef) * satInPower;
        saturationOutputPower = satOutCoef * saturationOutputPower + (1.0f - satOutCoef) * satOutPower;
        const float satCompTarget = satWet > 0.0001f && saturationOutputPower > 1.0e-8f
            ? juce::jlimit(1.0f / satMaximumCompensation, satMaximumCompensation,
                std::sqrt(saturationInputPower / saturationOutputPower))
            : 1.0f;
        saturationCompLinear += (satCompTarget - saturationCompLinear) * satCompSmoothing;

        for (int c = 0; c < channels; ++c)
            shapedFrame[(size_t)c] *= saturationCompLinear;
        imageEnable += ((imageOn ? 1.0f : 0.0f) - imageEnable) * highRateBypassCoef;
        if (! imageOn && imageEnable < 1.0e-4f)
        {
            if (imageEnable > 0.0f)
                imageBassZ1[0] = imageBassZ1[1] = imageBassZ2[0] = imageBassZ2[1] = 0.0f;
            imageEnable = 0.0f;
        }
        else if (imageOn && imageEnable > 0.9999f)
            imageEnable = 1.0f;
        if (imageEnable > 0.0f && channels > 1)
        {
            const float width = juce::jlimit(0.0f, 2.0f, imageWidth * 0.01f);
            const float bassAmount = juce::jlimit(0.0f, 1.0f, imageBass * 0.01f);
            float left = shapedFrame[0];
            float right = shapedFrame[1];
            float mid = 0.5f * (left + right);
            float side = 0.5f * (left - right) * width;
            const float sideHigh = processImageBass(side);
            if (bassAmount > 0.0001f)
                side += (sideHigh - side) * bassAmount;
            left = mid + side;
            right = mid - side;
            left *= imageBalanceGainL;
            right *= imageBalanceGainR;
            left = shapedFrame[0] + (left - shapedFrame[0]) * imageEnable;
            right = shapedFrame[1] + (right - shapedFrame[1]) * imageEnable;
            const float changed = std::abs(left - shapedFrame[0]) + std::abs(right - shapedFrame[1]);
            if (changed > 1.0e-5f)
                imagePeak = juce::jmax(imagePeak, juce::jmax(std::abs(left), std::abs(right)));
            shapedFrame[0] = left;
            shapedFrame[1] = right;
        }
        for (int c = 0; c < channels; ++c)
            highRateBlock.setSample((size_t) c, (int) i, shapedFrame[(size_t) c]);
    }

    processClipper(highRateBlock, channels, ceilingDb, clipMaxReduction, clipOn);

    for (size_t i = 0; i < highRateBlock.getNumSamples(); ++i)
    {
        if (limiterSampleIndex > 1000000000)
        {
            const int shift = limiterSampleIndex - delaySamples - holdSamples - 2;
            limiterSampleIndex -= shift;
            for (int c = 0; c < 2; ++c)
                for (int n = 0; n < limiterMaxCount[c]; ++n)
                {
                    const int slot = (limiterMaxHead[c] + n) & limiterMask;
                    limiterMaxIndex[(size_t) c][(size_t) slot] -= shift;
                }
        }
        ++limiterSampleIndex;
        if ((i & 3u) == 0u)
        {
            ceilingDb = limiterCeilingSmoother.getCurrentValue();
            outputCeiling = juce::Decibels::decibelsToGain(ceilingDb);
            const float manualReleaseMs = juce::jmax(10.0f, limiterReleaseSmoother.getNextValue());
            if (! limiterAutoRelease)
                limiterReleaseMs = manualReleaseMs;
            limiterLink = juce::jlimit(0.0f, 1.0f, limiterLinkSmoother.getNextValue());
            sustainRelease = std::exp(-1.0f / (limiterReleaseMs * 0.001f * oversampledRate));
        }
        if (limiterAutoRelease)
        {
            const float sustainNow = juce::jmax(limiterSustain[0], limiterSustain[1]);
            limiterReleaseMs = 45.0f + 155.0f * sustainNow;
            if (std::abs(limiterReleaseMs - cachedAutoReleaseMs) > 0.5f)
            {
                cachedAutoReleaseMs = limiterReleaseMs;
                sustainRelease = std::exp(-1.0f / (limiterReleaseMs * 0.001f * oversampledRate));
            }
        }
        float linkedPeak = 0.0f;
        std::array<float, 2> channelPeak {};
        std::array<float, 2> shapedFrame {};
        for (int c = 0; c < channels; ++c)
        {
            shapedFrame[(size_t) c] = highRateBlock.getSample((size_t) c, (int) i);
            channelPeak[(size_t)c] = std::abs(shapedFrame[(size_t)c]);
            linkedPeak = juce::jmax(linkedPeak, channelPeak[(size_t)c]);
        }
        const int readIndex = (limiterDelayWrite + limiterDelayCapacity - alignedDelay) & (limiterDelayCapacity - 1);
        for (int c = 0; c < channels; ++c)
        {
            const float delayed = limiterDelay[(size_t)c][(size_t) readIndex];
            limiterDelay[(size_t)c][(size_t) limiterDelayWrite] = shapedFrame[(size_t)c];
            const float detector = linkedPeak * limiterLink + channelPeak[(size_t)c] * (1.0f - limiterLink);
            const float heldPeak = windowPeak(c, detector);
            const float limiterTarget = heldPeak > outputCeiling ? outputCeiling / heldPeak : 1.0f;
            limiterSlowLevel[c] = detector > limiterSlowLevel[c]
                ? detector
                : slowLevelCoef * limiterSlowLevel[c] + (1.0f - slowLevelCoef) * detector;
            if (limiterTarget < 0.995f)
                limiterSustain[c] += (1.0f - limiterSustain[c]) * sustainAttack;
            else
                limiterSustain[c] *= sustainRelease;
            const float transient = limiterSlowLevel[c] > 1.0e-6f
                ? juce::jlimit(0.0f, 1.0f, (detector / limiterSlowLevel[c] - 1.15f) / 1.4f)
                : 0.0f;
            const float sustainBlend = juce::jlimit(0.0f, 1.0f, limiterSustain[c] * (1.0f - 0.7f * transient));
            const float depth = juce::jlimit(0.0f, 1.0f, 1.0f - limiterTarget);
            const float fastMs = juce::jmax(8.0f, limiterReleaseMs * 0.18f);
            const float slowMs = limiterReleaseMs * (1.0f + 0.45f * depth);
            const float releaseMsNow = fastMs + (slowMs - fastMs) * sustainBlend;
            if (std::abs(releaseMsNow - cachedLimiterReleaseMs[c]) > 0.5f)
            {
                cachedLimiterReleaseMs[c] = releaseMsNow;
                cachedLimiterReleaseCoef[c] = std::exp(-1.0f / (releaseMsNow * 0.001f * oversampledRate));
            }
            if (limiterAutoRelease)
            {
                // Reduction deeper than its running average is a transient and releases within tens of ms;
                // reduction near the average is the sustained body and releases slowly, so it does not pump.
                auto& gain = outputLimiterGain[c];
                auto& average = limiterAverageGain[c];
                if ((i & 3u) == 0u)
                {
                    const float excess = juce::jlimit(0.0f, 1.0f, (average - gain) / juce::jmax(1.0e-4f, 0.03f * average));
                    const float transientMs = 15.0f - 7.0f * transient;
                    const float bodyMs = 120.0f + 280.0f * juce::jlimit(0.0f, 1.0f, (1.0f - average) * 4.0f);
                    const float autoMs = bodyMs * std::pow(transientMs / bodyMs, excess);
                    limiterAutoReleaseCoef[c] = std::exp(-1.0f / (autoMs * 0.001f * oversampledRate));
                }
                const float coef = limiterTarget < gain ? limiterAttackCoef : limiterAutoReleaseCoef[c];
                gain = coef * gain + (1.0f - coef) * limiterTarget;
                average = limiterAverageCoef * average + (1.0f - limiterAverageCoef) * gain;
            }
            else
            {
                const float coef = limiterTarget < outputLimiterGain[c] ? limiterAttackCoef : cachedLimiterReleaseCoef[c];
                outputLimiterGain[c] = coef * outputLimiterGain[c] + (1.0f - coef) * limiterTarget;
                limiterAverageGain[c] = outputLimiterGain[c];
            }
            if (outputLimiterGain[c] > 0.9995f)
                outputLimiterGain[c] = 1.0f;
            const float limited = limiterOn ? delayed * outputLimiterGain[c] : delayed;
            if (! limiterOn)
                outputLimiterGain[c] = limiterAverageGain[c] = 1.0f;
            lowestLimiterGain[(size_t) c] = juce::jmin(lowestLimiterGain[(size_t) c], outputLimiterGain[c]);
            highRateBlock.setSample((size_t)c, (int)i, limited);
        }
        limiterDelayWrite = (limiterDelayWrite + 1) & (limiterDelayCapacity - 1);
    }
    oversampling->processSamplesDown(baseBlock);

    if (! limiterOn)
        lowestLimiterGain[0] = lowestLimiterGain[1] = 1.0f;

    // Whatever the limiter lets through is caught by the true-peak stage with a ramp, never by cutting samples.
    const float truePeakGainMin = applyTruePeakLimit(buffer, channels, samples, outputCeiling, limiterOn,
        limiterReleaseSmoother.getCurrentValue());
    if (limiterOn)
    {
        lowestLimiterGain[0] = juce::jmin(lowestLimiterGain[0], truePeakGainMin);
        lowestLimiterGain[1] = juce::jmin(lowestLimiterGain[1], truePeakGainMin);
    }
    for (int c = 0; c < channels; ++c)
    {
        auto* data = buffer.getWritePointer(c);
        outputPeaks[(size_t) c] = 0.0f;
        for (int i = 0; i < samples; ++i)
        {
            if (limiterOn)
            {
                const float magnitude = std::abs(data[i]);
                if (magnitude > outputCeiling && magnitude > 1.0e-8f)
                    data[i] *= outputCeiling / magnitude;
            }
        }
    }
    // Global bypass returned early above. Dry blend comes first, then monitoring and dither as the last
    // steps, so Mono/Side/Left/Right and the quantisation act on what actually leaves the plugin.
    // Output gain is the last level stage: it sets the level behind limiter and dry blend and never drives them.
    if (deltaListen)
    {
        for (int i = 0; i < samples; ++i)
        {
            const float gains[2] { outputLevelSmoother.getNextValue(), outputGainRightSmoother.getNextValue() };
            for (int c = 0; c < channels; ++c)
                buffer.setSample(c, i, buffer.getSample(c, i) * gains[c] - compareScratch.getSample(c, i));
        }
        chainMixSmoother.skip(samples);
    }
    else
    {
        for (int i = 0; i < samples; ++i)
        {
            const float wet = juce::jlimit(0.0f, 1.0f, chainMixSmoother.getNextValue() * 0.01f);
            const float gains[2] { outputLevelSmoother.getNextValue(), outputGainRightSmoother.getNextValue() };
            for (int c = 0; c < channels; ++c)
            {
                const float processed = buffer.getSample(c, i);
                const float dry = compareScratch.getSample(c, i);
                const float blended = wet >= 0.9995f ? processed : dry + (processed - dry) * wet;
                buffer.setSample(c, i, blended * gains[c]);
            }
        }
    }
    applyMonitor(buffer, channels, samples);
    applyDither(buffer, channels, samples);
    bool outputWasBad = false;
    for (int c = 0; c < channels; ++c)
    {
        auto* data = buffer.getWritePointer(c);
        for (int i = 0; i < samples; ++i)
            if (! std::isfinite(data[i]))
            {
                data[i] = 0.0f;
                outputWasBad = true;
            }
    }
    if (outputWasBad)
        clearProcessingState();
    bool clipped = false;
    for (int c = 0; c < channels; ++c)
    {
        auto* data = buffer.getWritePointer(c);
        outputPeaks[(size_t) c] = 0.0f;
        for (int i = 0; i < samples; ++i)
        {
            outputPeaks[(size_t) c] = juce::jmax(outputPeaks[(size_t) c], std::abs(data[i]));
            if (std::abs(data[i]) >= 0.999f)
                clipped = true;
        }
    }
    outputClipped.store(clipped, std::memory_order_relaxed);
    if (truePeakInputMeterOversampling != nullptr)
        inputTruePeakDb.store(juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, measureTruePeak(*truePeakInputMeterOversampling, inputMeterBuffer, channels, samples))), std::memory_order_relaxed);
    if (truePeakOutputMeterOversampling != nullptr)
        outputTruePeakDb.store(juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, measureTruePeak(*truePeakOutputMeterOversampling, buffer, channels, samples))), std::memory_order_relaxed);
    for (int i = 0; i < samples; ++i)
    {
        const float inL = kHighpassIn[0].processSample(kShelfIn[0].processSample(inputMeterBuffer.getSample(0, i)));
        const float inR = channels > 1 ? kHighpassIn[1].processSample(kShelfIn[1].processSample(inputMeterBuffer.getSample(1, i))) : inL;
        const float outL = kHighpassOut[0].processSample(kShelfOut[0].processSample(buffer.getSample(0, i)));
        const float outR = channels > 1 ? kHighpassOut[1].processSample(kShelfOut[1].processSample(buffer.getSample(1, i))) : outL;
        pushLoudness(inL, inR, outL, outR);
    }

    if (runAnalysis)
    {
        const auto* outputLeft = buffer.getReadPointer(0);
        const auto* outputRight = channels > 1 ? buffer.getReadPointer(1) : outputLeft;
        double midEnergy = 0.0;
        double sideEnergy = 0.0;
        int write = stereoScopeWrite.load(std::memory_order_relaxed);
        int filled = stereoScopeFilled.load(std::memory_order_relaxed);
        for (int i = 0; i < samples; ++i)
        {
            const float left = outputLeft[i];
            const float right = outputRight[i];
            pushSpectrum(outputFeed, left, right);
            const float mid = 0.5f * (left + right);
            const float side = 0.5f * (left - right);
            midEnergy += (double) mid * (double) mid;
            sideEnergy += (double) side * (double) side;
            stereoScopeLeft[(size_t) write].store(left, std::memory_order_relaxed);
            stereoScopeRight[(size_t) write].store(right, std::memory_order_relaxed);
            write = (write + 1) % stereoScopeSize;
            filled = juce::jmin(stereoScopeSize, filled + 1);
        }
        stereoScopeWrite.store(write, std::memory_order_release);
        stereoScopeFilled.store(filled, std::memory_order_relaxed);
        const float midRms = samples > 0 ? (float) std::sqrt(midEnergy / (double) samples) : 0.0f;
        const float sideRms = samples > 0 ? (float) std::sqrt(sideEnergy / (double) samples) : 0.0f;
        const float midShown = outputMidLevel.load(std::memory_order_relaxed);
        const float sideShown = outputSideLevel.load(std::memory_order_relaxed);
        outputMidLevel.store(midShown + (midRms - midShown) * 0.35f, std::memory_order_relaxed);
        outputSideLevel.store(sideShown + (sideRms - sideShown) * 0.35f, std::memory_order_relaxed);
    }

    for (int c = 0; c < channels; ++c)
    {
        const auto* data = buffer.getReadPointer(c);
        for (int i = 0; i < samples; ++i)
            outputRmsPower[c] = rmsCoef * outputRmsPower[c] + (1.0f - rmsCoef) * data[i] * data[i];
        inputPeakDb[(size_t)c].store(juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, inputPeaks[(size_t)c])), std::memory_order_relaxed);
        outputPeakDb[(size_t)c].store(juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, outputPeaks[(size_t)c])), std::memory_order_relaxed);
        if (inputPeaks[(size_t) c] >= 0.999f)
            inputClipped.store(true, std::memory_order_relaxed);
        inputRmsDb[(size_t)c].store(juce::Decibels::gainToDecibels(std::sqrt(juce::jmax(1.0e-12f, inputRmsPower[c])), -60.0f), std::memory_order_relaxed);
        outputRmsDb[(size_t)c].store(juce::Decibels::gainToDecibels(std::sqrt(juce::jmax(1.0e-12f, outputRmsPower[c])), -60.0f), std::memory_order_relaxed);
        const float silent = outputPeaks[(size_t) c] < 1.0e-4f ? 0.0f
            : juce::jmin(0.0f, juce::Decibels::gainToDecibels(lowestLimiterGain[(size_t) c]));
        limiterReductionDb[(size_t)c].store(silent, std::memory_order_relaxed);
    }
    clipReductionDb.store(clipBlockReduction, std::memory_order_relaxed);
    satActivity.store(satOn && satPeak > 0.002f ? juce::jlimit(0.0f, 1.0f, satPeak * 2.4f) : 0.0f, std::memory_order_relaxed);
    clipActivity.store(clipOn && clipBlockReduction < -0.05f
        ? juce::jlimit(0.0f, 1.0f, -clipBlockReduction / 1.5f) : 0.0f, std::memory_order_relaxed);
    imageActivity.store(imageOn && imagePeak > 0.002f ? juce::jlimit(0.0f, 1.0f, imagePeak * 2.4f) : 0.0f, std::memory_order_relaxed);
    gateGain.store(gateOn ? blockGateGain : 1.0f, std::memory_order_relaxed);
    deEssReductionDb.store(deEssOn ? blockDeEssReduction : 0.0f, std::memory_order_relaxed);
    if (channels < 2)
    {
        inputPeakDb[1].store(inputPeakDb[0].load(std::memory_order_relaxed), std::memory_order_relaxed);
        outputPeakDb[1].store(outputPeakDb[0].load(std::memory_order_relaxed), std::memory_order_relaxed);
        inputRmsDb[1].store(inputRmsDb[0].load(std::memory_order_relaxed), std::memory_order_relaxed);
        outputRmsDb[1].store(outputRmsDb[0].load(std::memory_order_relaxed), std::memory_order_relaxed);
        limiterReductionDb[1].store(limiterReductionDb[0].load(std::memory_order_relaxed), std::memory_order_relaxed);
    }
    inputCorrelation.store(channels > 1 ? blockInputCorrelation : 1.0f, std::memory_order_relaxed);
    if (channels > 1)
    {
        const auto* left = buffer.getReadPointer(0);
        const auto* right = buffer.getReadPointer(1);
        float correlation = outputCorrelation.load(std::memory_order_relaxed);
        for (int i = 0; i < samples; ++i)
            correlation = followCorrelation(outputCorrLR, outputCorrLL, outputCorrRR, left[i], right[i], correlationCoef);
        outputCorrelation.store(correlation, std::memory_order_relaxed);
    }
    else
        outputCorrelation.store(1.0f, std::memory_order_relaxed);
    reductionDb.store(maxReduction, std::memory_order_relaxed);

    if (! deltaListen && ! holdBypass)
    {
        const float inLufs = inputLufsS.load(std::memory_order_relaxed);
        const float outLufs = outputLufsS.load(std::memory_order_relaxed);
        if (inLufs > -60.0f && outLufs > -60.0f)
        {
            const float targetDb = juce::jlimit(-12.0f, 12.0f, outLufs - inLufs);
            const float currentDb = matchGainDb.load(std::memory_order_relaxed);
            matchGainDb.store(currentDb + (targetDb - currentDb) * 0.08f, std::memory_order_relaxed);
        }
    }
}

void M4NUVOK4LZAudioProcessor::switchCompareSlot(int slot)
{
    slot = juce::jlimit(0, 1, slot);
    if (slot == compareSlot)
        return;
    auto& current = compareSlot == 0 ? compareSlotA : compareSlotB;
    auto& next = slot == 0 ? compareSlotA : compareSlotB;
    current = parameters.copyState();
    if (! next.isValid())
        next = current.createCopy();

    for (const auto& child : next)
    {
        if (! child.hasType("PARAM"))
            continue;
        auto live = parameters.state.getChildWithProperty("id", child.getProperty("id"));
        if (live.isValid())
            live.setProperty("value", child.getProperty("value"), nullptr);
    }
    compareSlot = slot;
}

void M4NUVOK4LZAudioProcessor::getStateInformation(juce::MemoryBlock& destination)
{
    // Hosts may call this off the message thread, so the stored compare slots are only read here.
    auto state = parameters.copyState();
    state.setProperty("compareSlot", compareSlot, nullptr);
    const auto slotA = compareSlot == 0 ? state.createCopy() : compareSlotA;
    const auto slotB = compareSlot == 1 ? state.createCopy() : compareSlotB;
    if (slotA.isValid())
    {
        auto slot = slotA.createCopy();
        slot.setProperty("compareBank", "A", nullptr);
        state.appendChild(slot, nullptr);
    }
    if (slotB.isValid())
    {
        auto slot = slotB.createCopy();
        slot.setProperty("compareBank", "B", nullptr);
        state.appendChild(slot, nullptr);
    }
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destination);
}

void M4NUVOK4LZAudioProcessor::setStateInformation(const void* data, int size)
{
    if (auto xml = getXmlFromBinary(data, size); xml != nullptr && xml->hasTagName(parameters.state.getType()))
    {
        auto state = juce::ValueTree::fromXml(*xml);
        compareSlotA = {};
        compareSlotB = {};
        for (int i = state.getNumChildren(); --i >= 0;)
        {
            auto child = state.getChild(i);
            const auto bank = child.getProperty("compareBank").toString();
            if (bank == "A" || bank == "B")
            {
                child.removeProperty("compareBank", nullptr);
                if (bank == "A")
                    compareSlotA = child.createCopy();
                else
                    compareSlotB = child.createCopy();
                state.removeChild(i, nullptr);
            }
        }
        compareSlot = juce::jlimit(0, 1, (int) state.getProperty("compareSlot", 0));
        state.removeProperty("compareSlot", nullptr);
        applyStateWithDefaults(state);
        if (! compareSlotA.isValid())
            compareSlotA = parameters.copyState();
        if (! compareSlotB.isValid())
            compareSlotB = parameters.copyState();
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new M4NUVOK4LZAudioProcessor();
}
