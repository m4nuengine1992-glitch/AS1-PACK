#include "PluginProcessor.h"
#include "EqResponse.h"

#if JUCE_WINDOWS
 #include <float.h>
#endif

namespace
{
using APVTS = juce::AudioProcessorValueTreeState;

std::atomic<float>* value(APVTS& state, const juce::String& id)
{
    return state.getRawParameterValue(id);
}

float read(APVTS& state, const juce::String& id)
{
    return value(state, id)->load(std::memory_order_relaxed);
}

using EqResponse::bandParameterId;

// Second-order Butterworth section as { b0, b1, b2, a1, a2 }.
std::array<float, 5> butterworthCut(double sampleRate, float frequencyHz, bool highpass) noexcept
{
    const auto c = EqResponse::makeCut(sampleRate, frequencyHz, juce::MathConstants<double>::sqrt2 * 0.5, highpass);
    return { (float) c.b0, (float) c.b1, (float) c.b2, (float) c.a1, (float) c.a2 };
}

#if JUCE_WINDOWS
// Masks FP exceptions for the callback and restores the host thread's control word afterwards.
struct ScopedFloatingPointExceptionMask
{
    ScopedFloatingPointExceptionMask() noexcept
    {
        _controlfp_s(&previous, 0, 0);
        unsigned int ignored = 0;
        _controlfp_s(&ignored, _MCW_EM, _MCW_EM);
    }
    ~ScopedFloatingPointExceptionMask() noexcept
    {
        unsigned int ignored = 0;
        _controlfp_s(&ignored, previous & _MCW_EM, _MCW_EM);
    }
    unsigned int previous = 0;
};
#endif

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

constexpr double adaaMinimumStep = 1.0e-4;

double logCosh(double x) noexcept
{
    const double magnitude = std::abs(x);
    return magnitude + std::log1p(std::exp(-2.0 * magnitude)) - std::log(2.0);
}

float adaaTanh(float x, float bias, float& previous) noexcept
{
    // Double precision and the midpoint curve for small steps: dividing two nearly equal
    // antiderivatives otherwise turns rounding error into audible noise.
    const double shifted = (double) x + (double) bias;
    const double previousShifted = (double) previous + (double) bias;
    const double delta = shifted - previousShifted;
    const double shaped = std::abs(delta) < adaaMinimumStep
        ? std::tanh(0.5 * (shifted + previousShifted))
        : (logCosh(shifted) - logCosh(previousShifted)) / delta;
    previous = x;
    return (float) shaped;
}

float adaaAtan(float x, float& previous) noexcept
{
    const auto antiderivative = [](double value)
    {
        return value * std::atan(value) - 0.5 * std::log1p(value * value);
    };
    const double delta = (double) x - (double) previous;
    const double shaped = std::abs(delta) < adaaMinimumStep
        ? std::atan(0.5 * ((double) x + (double) previous))
        : (antiderivative(x) - antiderivative(previous)) / delta;
    previous = x;
    return (float) shaped;
}

float saturateTube(float sample, float drive, float& memory) noexcept
{
    constexpr float bias = 0.24f;
    const float slope = drive * (1.0f - std::tanh(bias) * std::tanh(bias));
    const float shaped = adaaTanh(sample * drive, bias, memory) - std::tanh(bias);
    return shaped / juce::jmax(1.0e-5f, slope);
}

float saturateTapeLow(float sample, float drive, float& memory) noexcept
{
    return adaaAtan(sample * drive, memory) / juce::jmax(1.0e-5f, drive);
}

float saturateTapeHigh(float sample, float drive, float& memory) noexcept
{
    const float highDrive = drive * 2.4f;
    const float shaped = adaaTanh(sample * highDrive, 0.0f, memory);
    const float loss = 1.0f / (1.0f + 0.12f * juce::jmax(0.0f, drive - 0.7f));
    return shaped * loss / juce::jmax(1.0e-5f, highDrive);
}

double transistorCurve(double x) noexcept
{
    return x / (1.0 + std::abs(x) + 0.34 * x * x);
}

double transistorAntiderivative(double x) noexcept
{
    constexpr double a = 0.34;
    constexpr double k = 1.0 / (2.0 * a);
    constexpr double root = 0.6;
    constexpr double atanScale = 2.0 / root;
    const double offset = k * atanScale * std::atan(1.0 / root);
    if (x >= 0.0)
    {
        const double denom = a * x * x + x + 1.0;
        return k * std::log(denom) - k * atanScale * std::atan((2.0 * a * x + 1.0) / root) + offset;
    }
    const double denom = a * x * x - x + 1.0;
    return k * std::log(denom) + k * atanScale * std::atan((2.0 * a * x - 1.0) / root) + offset;
}

void fillSpectrumBands(const float* magnitude, int nyquist, int fftSize, double sampleRate,
    float* peaks, int bandCount) noexcept
{
    constexpr float minHz = 20.0f, maxHz = 20000.0f;
    auto magnitudeAt = [&](float binPosition)
    {
        const float clamped = juce::jlimit(1.0f, (float) nyquist, binPosition);
        const int left = (int) std::floor(clamped);
        const int right = juce::jmin(nyquist, left + 1);
        const float fraction = clamped - (float) left;
        return magnitude[left] + (magnitude[right] - magnitude[left]) * fraction;
    };
    auto bandForHz = [bandCount, minHz, maxHz](float hz)
    {
        const float proportion = std::log(juce::jlimit(minHz, maxHz, hz) / minHz) / std::log(maxHz / minHz);
        return juce::jlimit(0, bandCount - 1, (int) std::floor(proportion * (float) bandCount));
    };

    for (int band = 0; band < bandCount; ++band)
    {
        const float edge0 = minHz * std::pow(maxHz / minHz, (float) band / (float) bandCount);
        const float edge1 = minHz * std::pow(maxHz / minHz, (float) (band + 1) / (float) bandCount);
        const float centreHz = std::sqrt(edge0 * edge1);
        const float bin0 = edge0 * (float) fftSize / (float) sampleRate;
        const float bin1 = edge1 * (float) fftSize / (float) sampleRate;
        float peak = magnitudeAt(centreHz * (float) fftSize / (float) sampleRate);
        if (bin1 - bin0 >= 1.0f)
        {
            const int first = juce::jlimit(1, nyquist, (int) std::ceil(bin0));
            const int last = juce::jlimit(1, nyquist, (int) std::floor(bin1));
            for (int bin = first; bin <= last; ++bin)
                peak = juce::jmax(peak, magnitude[bin]);
            peak = juce::jmax(peak, magnitudeAt(bin0));
            peak = juce::jmax(peak, magnitudeAt(bin1));
        }
        peaks[band] = peak;
    }

    for (int bin = 2; bin < nyquist - 1; ++bin)
    {
        const float y0 = magnitude[bin - 1];
        const float y1 = magnitude[bin];
        const float y2 = magnitude[bin + 1];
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
        peaks[band] = juce::jmax(peaks[band], amplitude);
    }
}

constexpr int spectrumLongWindow = 16384;
constexpr int spectrumShortWindow = 8192;
constexpr int spectrumFftSize = 32768;

struct HannWindow
{
    explicit HannWindow(int size) : values((size_t) size)
    {
        for (int n = 0; n < size; ++n)
        {
            values[(size_t) n] = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * (float) n / (float) size);
            sum += values[(size_t) n];
        }
    }
    std::vector<float> values;
    float sum = 0.0f;
};

const HannWindow& spectrumWindow(bool longWindow)
{
    static const HannWindow longHann(spectrumLongWindow), shortHann(spectrumShortWindow);
    return longWindow ? longHann : shortHann;
}

// Band peaks, louder channel, of one frame of spectrumLongWindow samples. Bass uses the whole
// frame, so single notes separate; above 500 Hz only the newest half is used, so the display
// follows transients. Both channels share one complex FFT: left as real, right as imaginary part.
template <int bandCount>
void analyseSpectrumFrame(const float* left, const float* right, double sampleRate, SpectrumScratch& scratch,
    std::array<float, (size_t) bandCount>& peaks) noexcept
{
    constexpr int nyquist = spectrumFftSize / 2 - 1;
    auto analyse = [&](bool longWindow, std::array<float, (size_t) bandCount>& result)
    {
        const auto& hann = spectrumWindow(longWindow);
        const int size = (int) hann.values.size();
        const int first = spectrumLongWindow - size;
        for (int n = 0; n < size; ++n)
            scratch.time[(size_t) n] = { left[first + n] * hann.values[(size_t) n], right[first + n] * hann.values[(size_t) n] };
        std::fill(scratch.time.begin() + size, scratch.time.end(), juce::dsp::Complex<float>());
        scratch.fft.perform(scratch.time.data(), scratch.bins.data(), false);
        for (int bin = 0; bin <= nyquist; ++bin)
        {
            const auto z = scratch.bins[(size_t) bin];
            const auto mirrored = scratch.bins[(size_t) ((spectrumFftSize - bin) & (spectrumFftSize - 1))];
            const float sumRe = z.real() + mirrored.real(), sumIm = z.imag() - mirrored.imag();
            const float diffRe = z.real() - mirrored.real(), diffIm = z.imag() + mirrored.imag();
            const float power = juce::jmax(sumRe * sumRe + sumIm * sumIm, diffRe * diffRe + diffIm * diffIm);
            scratch.magnitude[(size_t) bin] = std::sqrt(power) / hann.sum;
        }
        fillSpectrumBands(scratch.magnitude.data(), nyquist, spectrumFftSize, sampleRate, result.data(), bandCount);
    };
    std::array<float, (size_t) bandCount> bass {};
    analyse(true, bass);
    analyse(false, peaks);
    for (int band = 0; band < bandCount; ++band)
    {
        const float hz = 20.0f * std::pow(1000.0f, ((float) band + 0.5f) / (float) bandCount);
        const float shortShare = juce::jlimit(0.0f, 1.0f, std::log2(hz / 250.0f));
        peaks[(size_t) band] = bass[(size_t) band] + (peaks[(size_t) band] - bass[(size_t) band]) * shortShare;
    }
}

float saturateTransistor(float sample, float drive, float& memory) noexcept
{
    const float driven = sample * drive;
    const double delta = (double) driven - (double) memory;
    const double shaped = std::abs(delta) < adaaMinimumStep
        ? transistorCurve(0.5 * ((double) driven + (double) memory))
        : (transistorAntiderivative(driven) - transistorAntiderivative(memory)) / delta;
    memory = driven;
    return (float) (shaped / juce::jmax(1.0e-5, (double) drive));
}

double dilogNeg(double z) noexcept
{
    if (z < -0.5)
    {
        const double mapped = z / (z - 1.0);
        return -dilogNeg(mapped) - 0.5 * std::log(1.0 - z) * std::log(1.0 - z);
    }
    double sum = 0.0;
    double term = 1.0;
    for (int k = 1; k <= 36; ++k)
    {
        term *= z;
        sum += term / (double) (k * k);
    }
    return sum;
}

double tanhSecondAntiderivative(double x) noexcept
{
    const double ax = std::abs(x);
    const double value = 0.5 * ax * ax - ax * std::log(2.0)
        + 0.5 * dilogNeg(-std::exp(-2.0 * ax))
        + juce::MathConstants<double>::pi * juce::MathConstants<double>::pi / 24.0;
    return x >= 0.0 ? value : -value;
}

double atanSecondAntiderivative(double x) noexcept
{
    return 0.5 * x * x * std::atan(x) + 0.5 * x - 0.5 * std::atan(x) - 0.5 * x * std::log1p(x * x);
}

double transistorSecondAntiderivative(double x) noexcept
{
    constexpr double a = 0.34;
    constexpr double k = 1.0 / (2.0 * a);
    constexpr double root = 0.6;
    constexpr double atanScale = 2.0 / root;
    constexpr double quad = 2.0 - k;
    const double offset = k * atanScale * std::atan(1.0 / root);
    const bool positive = x >= 0.0;
    const double denom = positive ? a * x * x + x + 1.0 : a * x * x - x + 1.0;
    const double w = positive ? (2.0 * a * x + 1.0) / root : (2.0 * a * x - 1.0) / root;
    const double logIntegral = x * std::log(denom) - 2.0 * x
        + (positive ? k : -k) * std::log(denom)
        + quad * atanScale * std::atan(w);
    const double atanIntegral = (root / (2.0 * a)) * (w * std::atan(w) - 0.5 * std::log(1.0 + w * w));
    const double raw = k * logIntegral + (positive ? -1.0 : 1.0) * k * atanScale * atanIntegral + offset * x;
    const double zeroW = positive ? 1.0 / root : -1.0 / root;
    const double zeroAtan = (root / (2.0 * a)) * (zeroW * std::atan(zeroW) - 0.5 * std::log(1.0 + zeroW * zeroW));
    const double zeroLog = quad * atanScale * std::atan(zeroW);
    const double zero = k * zeroLog + (positive ? -1.0 : 1.0) * k * atanScale * zeroAtan;
    return raw - zero;
}

double secondOrderAdaa(double x, double& previous, double& previous2, AdaaHistory& history,
    double (*curve)(double), double (*first)(double), double (*second)(double)) noexcept
{
    const double delta = x - previous;
    const double deltaPrev = previous - previous2;
    double shaped = 0.0;
    // Every quotient below loses precision as its step shrinks, so small steps use the
    // equivalent midpoint value instead. The delay of one sample is the same in both branches.
    if (std::abs(x - previous2) < 1.0e-3)
    {
        shaped = curve(0.25 * (x + 2.0 * previous + previous2));
    }
    else
    {
        // The second antiderivative is by far the most expensive part, so known values are reused.
        const bool smallStep = std::abs(delta) < adaaMinimumStep;
        const bool smallStepPrev = std::abs(deltaPrev) < adaaMinimumStep;
        const double atPrevious = smallStep && smallStepPrev ? 0.0 : history.lookUp(second, previous);
        const double older = smallStepPrev
            ? first(0.5 * (previous + previous2)) : (atPrevious - history.lookUp(second, previous2)) / deltaPrev;
        double newer = 0.0;
        if (smallStep)
        {
            newer = first(0.5 * (x + previous));
        }
        else
        {
            const double atCurrent = second(x);
            newer = (atCurrent - atPrevious) / delta;
            history.push(second, previous, atPrevious);
            history.push(second, x, atCurrent);
        }
        shaped = 2.0 * (newer - older) / (x - previous2);
    }
    previous2 = previous;
    previous = x;
    return shaped;
}

double tanhCurveD(double x) noexcept { return std::tanh(x); }
double tanhFirstD(double x) noexcept
{
    const double ax = std::abs(x);
    return ax + std::log1p(std::exp(-2.0 * ax)) - std::log(2.0);
}
double atanCurveD(double x) noexcept { return std::atan(x); }
double atanFirstD(double x) noexcept { return x * std::atan(x) - 0.5 * std::log1p(x * x); }
double transistorCurveD(double x) noexcept { return transistorCurve(x); }
double transistorFirstD(double x) noexcept { return transistorAntiderivative(x); }

float saturateTapeLowV3(float sample, float drive, float& memory, float& memoryPrev, AdaaHistory& history) noexcept
{
    double previous = memory;
    double previous2 = memoryPrev;
    const double shaped = secondOrderAdaa(sample * drive, previous, previous2, history, atanCurveD, atanFirstD, atanSecondAntiderivative);
    memory = (float) previous;
    memoryPrev = (float) previous2;
    return (float) (shaped / juce::jmax(1.0e-5, (double) drive));
}

float saturateTapeHighV3(float sample, float drive, float& memory, float& memoryPrev, AdaaHistory& history) noexcept
{
    const float highDrive = drive * 2.4f;
    double previous = memory;
    double previous2 = memoryPrev;
    const double shaped = secondOrderAdaa(sample * highDrive, previous, previous2, history, tanhCurveD, tanhFirstD, tanhSecondAntiderivative);
    memory = (float) previous;
    memoryPrev = (float) previous2;
    const float loss = 1.0f / (1.0f + 0.12f * juce::jmax(0.0f, drive - 0.7f));
    return (float) (shaped * loss / juce::jmax(1.0e-5, (double) highDrive));
}

float saturateTransistorV3(float sample, float drive, float& memory, float& memoryPrev, AdaaHistory& history) noexcept
{
    double previous = memory;
    double previous2 = memoryPrev;
    const double shaped = secondOrderAdaa(sample * drive, previous, previous2, history,
        transistorCurveD, transistorFirstD, transistorSecondAntiderivative);
    memory = (float) previous;
    memoryPrev = (float) previous2;
    return (float) (shaped / juce::jmax(1.0e-5, (double) drive));
}

double clipCurve(double x, double knee) noexcept
{
    const double sign = x < 0.0 ? -1.0 : 1.0;
    const double magnitude = std::abs(x);
    const double softness = juce::jlimit(0.0, 1.0, knee);
    if (softness <= 0.0001)
        return sign * juce::jmin(magnitude, 1.0);

    const double start = 1.0 - softness;
    const double end = 1.0 + softness;
    if (magnitude <= start)
        return x;
    if (magnitude >= end)
        return sign;

    const double width = end - start;
    const double t = (magnitude - start) / width;
    const double t2 = t * t;
    const double t3 = t2 * t;
    const double shaped = (2.0 * t3 - 3.0 * t2 + 1.0) * start
        + (t3 - 2.0 * t2 + t) * width
        + (-2.0 * t3 + 3.0 * t2);
    return sign * shaped;
}

double clipAntiderivative(double x, double knee) noexcept
{
    const double magnitude = std::abs(x);
    const double softness = juce::jlimit(0.0, 1.0, knee);
    double integral = 0.0;
    if (softness <= 0.0001)
    {
        integral = magnitude <= 1.0 ? 0.5 * magnitude * magnitude : magnitude - 0.5;
    }
    else
    {
        const double start = 1.0 - softness;
        const double end = 1.0 + softness;
        if (magnitude <= start)
        {
            integral = 0.5 * magnitude * magnitude;
        }
        else
        {
            const double width = end - start;
            const double clipped = juce::jmin(magnitude, end);
            const double t = (clipped - start) / width;
            const double t2 = t * t;
            const double t3 = t2 * t;
            const double t4 = t2 * t2;
            const double hermite = start * (0.5 * t4 - t3 + t)
                + width * (0.25 * t4 - (2.0 / 3.0) * t3 + 0.5 * t2)
                + (-0.5 * t4 + t3);
            integral = 0.5 * start * start + width * hermite;
            if (magnitude > end)
                integral += magnitude - end;
        }
    }
    return integral;
}

double adaaClip(double x, double knee, double& previous) noexcept
{
    const double delta = x - previous;
    const double shaped = std::abs(delta) < adaaMinimumStep
        ? clipCurve(0.5 * (x + previous), knee)
        : (clipAntiderivative(x, knee) - clipAntiderivative(previous, knee)) / delta;
    previous = x;
    return shaped;
}

float saturateMode(int mode, float low, float high, float drive, float& lowMemory, float& highMemory,
    float& lowMemoryPrev, float& highMemoryPrev, AdaaHistory& lowHistory, AdaaHistory& highHistory, int engineVersion) noexcept
{
    if (engineVersion >= 3)
    {
        if (mode == 1)
            return saturateTapeLowV3(low, drive, lowMemory, lowMemoryPrev, lowHistory)
                + saturateTapeHighV3(high, drive, highMemory, highMemoryPrev, highHistory);
        if (mode == 2)
            return saturateTransistorV3(low, drive, lowMemory, lowMemoryPrev, lowHistory)
                + saturateTransistorV3(high, drive * 2.1f, highMemory, highMemoryPrev, highHistory);
    }
    else
    {
        if (mode == 1)
            return saturateTapeLow(low, drive, lowMemory) + saturateTapeHigh(high, drive, highMemory);
        if (mode == 2)
            return saturateTransistor(low, drive, lowMemory) + saturateTransistor(high, drive * 2.1f, highMemory);
    }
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

M4NUMasterChannelAudioProcessor::M4NUMasterChannelAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                     .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, &undoManager, "M4NU_STATE", createParameterLayout())
{
    for (auto& level : spectrumDb) level.store(-72.0f, std::memory_order_relaxed);
    for (auto& level : outputSpectrumDb) level.store(-72.0f, std::memory_order_relaxed);
    for (auto& level : referenceSpectrumDb) level.store(-72.0f, std::memory_order_relaxed);
    for (int index = 0; index < historyCount; ++index)
    {
        compHistory[(size_t) index].store(0.0f, std::memory_order_relaxed);
        limiterHistory[(size_t) index].store(0.0f, std::memory_order_relaxed);
        loudnessHistory[(size_t) index].store(-70.0f, std::memory_order_relaxed);
        truePeakHistory[(size_t) index].store(-60.0f, std::memory_order_relaxed);
    }
    inputAnalyzer.smooth.fill(-72.0f);
    outputAnalyzer.smooth.fill(-72.0f);
    for (int band = 0; band < EqResponse::bandCount; ++band)
    {
        eqBandOn[(size_t) band] = parameters.getRawParameterValue(bandParameterId(band, "On"));
        eqBandMode[(size_t) band] = parameters.getRawParameterValue(bandParameterId(band, "Mode"));
        eqBandType[(size_t) band] = parameters.getRawParameterValue(bandParameterId(band, "Type"));
        eqBandFreq[(size_t) band] = parameters.getRawParameterValue(bandParameterId(band, "Freq"));
        eqBandGain[(size_t) band] = parameters.getRawParameterValue(bandParameterId(band, "Gain"));
        eqBandQ[(size_t) band] = parameters.getRawParameterValue(bandParameterId(band, "Q"));
    }
    const std::array<const char*, (size_t) Live::count> liveIds {
        "compareDelta", "compareMatch", "globalBypass", "monitorMode", "ditherMode", "compScFreq",
        "compOn", "eqModuleOn", "satOn", "limiterOn", "imageOn", "limiterAutoRelease", "inputLink", "outputLink", "satType",
        "compThreshold", "compAttack", "compRelease", "compRatio", "compKnee", "compParallel", "compRmsBlend", "compMakeup", "compAutoMakeup", "clipMaxReduction", "clipDrive", "clipTransient", "clipSustain", "clipMix", "clipKnee", "clipOn", "satDrive", "satTone", "satMix",
        "inputGain", "inputGainRight", "outputLevel", "outputGainRight",
        "limiterCeiling", "limiterAttack", "limiterRelease", "limiterLink",
        "imageWidth", "imageBass", "imageFreq", "imageBalance", "imageLowWidth", "imageMidWidth", "imageHighWidth",
        "imageLowXover", "imageHighXover", "imageCorrProtect", "clipDelta"
    };
    for (size_t index = 0; index < liveIds.size(); ++index)
    {
        liveParameters[index] = parameters.getRawParameterValue(liveIds[index]);
        jassert(liveParameters[index] != nullptr);
    }
    compareSlotA = parameters.copyState();
    compareSlotB = compareSlotA.createCopy();
    capturePresetOrigin();
    referenceLoader = std::make_unique<ReferenceLoader>(*this);
    startTimerHz(30);
}

M4NUMasterChannelAudioProcessor::~M4NUMasterChannelAudioProcessor()
{
    stopTimer();
    referenceLoader.reset();
}

juce::AudioProcessorValueTreeState::ParameterLayout M4NUMasterChannelAudioProcessor::createParameterLayout()
{
    APVTS::ParameterLayout layout;
    layout.add(toggle("globalBypass", "Bypass", false));
    layout.add(toggle("compareMatch", "Match Bypass", false));
    layout.add(toggle("compareDelta", "Delta Listen", false));
    layout.add(knob("inputGain", "Input Gain", -24.0f, 12.0f, 0.0f));
    layout.add(knob("inputGainRight", "Input Gain Right", -24.0f, 12.0f, 0.0f));
    layout.add(toggle("inputLink", "Input Link", true));

    layout.add(toggle("compOn", "Compressor"));
    layout.add(knob("compThreshold", "Compressor Threshold", -60.0f, 0.0f, -8.7f));
    layout.add(knob("compAttack", "Compressor Attack", 0.1f, 200.0f, 50.0f, 0.1f));
    layout.add(knob("compRelease", "Compressor Release", 5.0f, 2000.0f, 200.0f, 0.1f));
    layout.add(knob("compRatio", "Compressor Ratio", 1.0f, 20.0f, 1.2f, 0.01f));
    layout.add(knob("compKnee", "Compressor Knee", 0.0f, 18.0f, 6.0f, 0.1f));
    layout.add(knob("compParallel", "Compressor Parallel", 0.0f, 100.0f, 100.0f, 0.1f));
    layout.add(knob("compRmsBlend", "Compressor RMS Blend", 0.0f, 100.0f, 0.0f, 0.1f));
    layout.add(knob("compMakeup", "Compressor Makeup", 0.0f, 18.0f, 0.0f, 0.1f));
    layout.add(knob("compAutoMakeup", "Compressor Auto Makeup", 0.0f, 100.0f, 0.0f, 0.1f));
    layout.add(knob("clipTransient", "Clipper Transient", 0.0f, 200.0f, 100.0f, 0.1f));
    layout.add(knob("clipSustain", "Clipper Sustain", 0.0f, 200.0f, 100.0f, 0.1f));
    layout.add(knob("clipMix", "Clipper Mix", 0.0f, 100.0f, 100.0f, 0.1f));
    layout.add(knob("clipKnee", "Clipper Knee", 0.02f, 0.80f, 0.20f, 0.01f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "compScFreq", 1 },
        "Compressor Sidechain",
        juce::NormalisableRange<float>(20.0f, 250.0f, 1.0f, 0.4f), 20.0f));
    layout.add(toggle("eqModuleOn", "Equalizer"));

    const std::array<float, 6> initialFrequencies { 60.0f, 250.0f, 1000.0f, 3500.0f, 8000.0f, 12000.0f };
    const std::array<float, 6> initialGains { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    const std::array<float, 6> initialQs { 0.70f, 0.70f, 0.70f, 0.70f, 0.70f, 0.70f };
    for (int band = 0; band < EqResponse::bandCount; ++band)
    {
        const auto freqId = bandParameterId(band, "Freq");
        const auto gainId = bandParameterId(band, "Gain");
        const auto qId = bandParameterId(band, "Q");
        const auto bandName = "EQ " + juce::String(band + 1);
        layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { bandParameterId(band, "On"), 1 },
            bandName, true));
        layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { freqId, 1 },
            bandName + " Frequency",
            juce::NormalisableRange<float>(20.0f, 20000.0f, 0.1f, 0.35f), initialFrequencies[(size_t) band]));
        layout.add(knob(gainId, bandName + " Gain",
            -18.0f, 18.0f, initialGains[(size_t) band]));
        layout.add(knob(qId, bandName + " Q",
            0.2f, 10.0f, initialQs[(size_t) band], 0.01f));
        layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { bandParameterId(band, "Mode"), 1 },
            bandName + " Channel", juce::StringArray { "Stereo", "Mid", "Side" }, 0));
        layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { bandParameterId(band, "Type"), 1 },
            bandName + " Type", juce::StringArray { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut" },
            0));
    }
    // Off by default but fully wet, so switching it on or turning a knob afterwards is audible.
    layout.add(toggle("satOn", "Saturation", false));
    layout.add(knob("satDrive", "Saturation Drive", -12.0f, 12.0f, 0.0f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "satTone", 1 }, "HF Emphasis",
        juce::NormalisableRange<float>(100.0f, 10000.0f, 1.0f, 0.4f), 2500.0f));
    layout.add(knob("satMix", "Saturation Mix", 0.0f, 100.0f, 100.0f));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "satType", 1 },
        "Saturation Mode", juce::StringArray { "Tube Warm", "Tape", "Transistor" }, 1));
    layout.add(toggle("imageOn", "Stereo Image"));
    layout.add(knob("imageWidth", "Stereo Width", 0.0f, 200.0f, 100.0f));
    layout.add(knob("imageBass", "Bass Mono", 0.0f, 100.0f, 0.0f));
    layout.add(knob("imageFreq", "Bass Frequency", 40.0f, 250.0f, 120.0f, 1.0f));
    layout.add(knob("imageBalance", "Balance", -6.0f, 6.0f, 0.0f, 0.01f));
    layout.add(knob("imageLowWidth", "Low Band Width", 0.0f, 200.0f, 100.0f));
    layout.add(knob("imageMidWidth", "Mid Band Width", 0.0f, 200.0f, 100.0f));
    layout.add(knob("imageHighWidth", "High Band Width", 0.0f, 200.0f, 100.0f));
    layout.add(knob("imageLowXover", "Image Low Crossover", 60.0f, 600.0f, 180.0f, 1.0f));
    layout.add(knob("imageHighXover", "Image High Crossover", 800.0f, 10000.0f, 2500.0f, 1.0f));
    layout.add(toggle("imageCorrProtect", "Correlation Protect", false));
    layout.add(toggle("clipDelta", "Clipper Delta", false));
    layout.add(toggle("clipOn", "Clipper", true));
    layout.add(knob("clipMaxReduction", "Clip Reduction", 0.5f, 2.0f, 1.5f, 0.01f));
    layout.add(knob("clipDrive", "Clip Drive", 0.0f, 12.0f, 0.0f, 0.1f));
    layout.add(toggle("limiterOn", "Limiter"));
    layout.add(knob("limiterCeiling", "Limiter Ceiling", -12.0f, 0.0f, -1.0f, 0.01f));
    layout.add(knob("limiterAttack", "Limiter Attack", 0.0f, 20.0f, 4.0f, 0.01f));
    layout.add(knob("limiterRelease", "Limiter Release", 10.0f, 500.0f, 100.0f, 0.1f));
    layout.add(toggle("limiterAutoRelease", "Limiter Release Auto", true));
    layout.add(knob("limiterLink", "Limiter Link", 0.0f, 100.0f, 100.0f));
    layout.add(knob("outputLevel", "Output Gain", -24.0f, 12.0f, 0.0f));
    layout.add(knob("outputGainRight", "Output Gain Right", -24.0f, 12.0f, 0.0f));
    layout.add(toggle("outputLink", "Output Link", true));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "ditherMode", 1 },
        "Dither", juce::StringArray { "Off", "16-bit", "24-bit", "16-bit NS", "24-bit NS" }, 0));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "monitorMode", 1 },
        "Monitor", juce::StringArray { "Stereo", "Mono", "Side", "Left", "Right", "Mid" }, 0));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "loudnessTarget", 1 },
        "Loudness Target", juce::StringArray { "Off", "Streaming -14", "Apple -16", "Club -9" }, 0));
    return layout;
}

bool M4NUMasterChannelAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto output = layouts.getMainOutputChannelSet();
    return (output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo())
        && output == layouts.getMainInputChannelSet();
}

void M4NUMasterChannelAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    if (sampleRate <= 0.0)
        return;

    pendingHostLatency.store(-1, std::memory_order_relaxed);
    currentSampleRate = sampleRate;
    for (int channel = 0; channel < 2; ++channel)
    {
        limiterDelay[(size_t) channel].assign((size_t) limiterDelayCapacity, 0.0f);
        limiterDetector[(size_t) channel].assign((size_t) limiterDelayCapacity, 0.0f);
        limiterMaxIndex[(size_t) channel].assign((size_t) limiterDelayCapacity, 0);
    }
    // Saturation, stereo image and the sample limiter run at chainOversamplingFactor. The filters are
    // linear phase: without processing the chain is a pure delay, so delta is silent.
    oversampling = std::make_unique<juce::dsp::Oversampling<float>>(2, chainOversamplingStages,
        juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true);
    preparedMaximumBlock = juce::jmax(samplesPerBlock, 8192);
    oversampling->initProcessing((size_t) preparedMaximumBlock);
    oversampling->reset();
    clipOversampling = std::make_unique<juce::dsp::Oversampling<float>>(2, 1,
        juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true);
    clipOversampling->initProcessing((size_t) preparedMaximumBlock * chainOversamplingFactor);
    clipDryScratch.setSize(2, preparedMaximumBlock * clipOversamplingFactor, false, false, true);
    clipDryScratch.clear();
    clipOversampling->reset();
    // True peak is only correct with linear phase: a phase-shifting filter sees different peaks
    // than the converter reconstructs.
    truePeakOversampling = std::make_unique<juce::dsp::Oversampling<float>>(2, 4,
        juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true);
    truePeakOversampling->initProcessing((size_t) preparedMaximumBlock);
    truePeakOversampling->reset();
    // The reported latency covers up and down; the detector only runs the up half.
    jassert(truePeakOversampling->getLatencyInSamples() * 0.5f <= (float) (truePeakLookahead - truePeakRampLength));
    truePeakInputMeterOversampling = std::make_unique<juce::dsp::Oversampling<float>>(2, 4,
        juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true);
    truePeakInputMeterOversampling->initProcessing((size_t) preparedMaximumBlock);
    truePeakInputMeterOversampling->reset();
    truePeakOutputMeterOversampling = std::make_unique<juce::dsp::Oversampling<float>>(2, 4,
        juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true);
    truePeakOutputMeterOversampling->initProcessing((size_t) preparedMaximumBlock);
    truePeakOutputMeterOversampling->reset();
    truePeakScratch.setSize(2, preparedMaximumBlock);
    ceilingTrace.assign((size_t) preparedMaximumBlock, 1.0f);
    inputMeterBuffer.setSize(2, preparedMaximumBlock);
    // Compressor lookahead is a fixed DSP delay; it must not inherit the limiter attack setting.
    compressorLookaheadSamples = juce::jlimit(1, compressorDelayCapacity - 1,
        (int) std::lround(compressorLookaheadMs * 0.001 * sampleRate));
    compareDelay.setSize(2, bypassDelayCapacity);
    compareDelay.clear();
    compareDelayWrite = 0;
    compareScratch.setSize(2, preparedMaximumBlock);
    matchGain = 1.0f;
    matchGainDb.store(0.0f, std::memory_order_relaxed);
    setLatencySamples(chainLatencySamples());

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
    rawLoudnessRing.assign((size_t) shortSamples, 0.0f);
    rawShortSum = 0.0;
    matchHoldSamples = 0;
    inputIntegrated.reset();
    outputIntegrated.reset();
    resetLoudnessRange();
    loudnessWrite = loudnessFilled =     hopCounter = 0;
    integratedHopCount = 0;
    loudnessPublishCounter = 0;
    inputMomentarySum = inputShortSum = outputMomentarySum = outputShortSum = 0.0;
    inputHopEnergy = outputHopEnergy = 0.0;
    inputTruePeakDb.store(-60.0f, std::memory_order_relaxed);
    outputTruePeakDb.store(-60.0f, std::memory_order_relaxed);
    inputLufsM.store(-70.0f, std::memory_order_relaxed);
    inputLufsS.store(-70.0f, std::memory_order_relaxed);
    inputLufsI.store(-70.0f, std::memory_order_relaxed);
    outputLufsM.store(-70.0f, std::memory_order_relaxed);
    outputLufsS.store(-70.0f, std::memory_order_relaxed);
    outputLufsI.store(-70.0f, std::memory_order_relaxed);
    outputLra.store(0.0f, std::memory_order_relaxed);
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
    compParallelSmoother.reset(sampleRate, 0.02);
    compParallelSmoother.setCurrentAndTargetValue(live(Live::compParallel) * 0.01f);
    compRmsBlendSmoother.reset(sampleRate, 0.02);
    compRmsBlendSmoother.setCurrentAndTargetValue(live(Live::compRmsBlend) * 0.01f);
    initialiseSmoother(compMakeupSmoother, "compMakeup");
    compAutoMakeupSmoother.reset(sampleRate, 0.02);
    compAutoMakeupSmoother.setCurrentAndTargetValue(live(Live::compAutoMakeup) * 0.01f);
    satDriveSmoother.reset(sampleRate, 0.02);
    satDriveSmoother.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(live(Live::satDrive)));
    initialiseSmoother(satToneSmoother, "satTone");
    satMixSmoother.reset(sampleRate, 0.02);
    satMixSmoother.setCurrentAndTargetValue(live(Live::satMix) * 0.01f);
    inputGainSmoother.reset(sampleRate, 0.02);
    inputGainSmoother.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(live(Live::inputGain)));
    inputGainRightSmoother.reset(sampleRate, 0.02);
    inputGainRightSmoother.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(live(Live::inputGainRight)));
    outputLevelSmoother.reset(sampleRate, 0.02);
    outputLevelSmoother.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(live(Live::outputLevel)));
    outputGainRightSmoother.reset(sampleRate, 0.02);
    outputGainRightSmoother.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(live(Live::outputGainRight)));
    limiterCeilingSmoother.reset(sampleRate, 0.02);
    limiterCeilingSmoother.setCurrentAndTargetValue(live(Live::limiterCeiling));
    initialiseSmoother(limiterAttackSmoother, "limiterAttack");
    initialiseSmoother(limiterReleaseSmoother, "limiterRelease");
    limiterLinkSmoother.reset(sampleRate, 0.02);
    limiterLinkSmoother.setCurrentAndTargetValue(live(Live::limiterLink) * 0.01f);
    clipDriveSmoother.reset(sampleRate, 0.02);
    clipDriveSmoother.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(live(Live::clipDrive)));
    clipTransientSmoother.reset(sampleRate, 0.02);
    clipTransientSmoother.setCurrentAndTargetValue(live(Live::clipTransient) * 0.01f);
    clipSustainSmoother.reset(sampleRate, 0.02);
    clipSustainSmoother.setCurrentAndTargetValue(live(Live::clipSustain) * 0.01f);
    clipMixSmoother.reset(sampleRate, 0.02);
    clipMixSmoother.setCurrentAndTargetValue(live(Live::clipMix) * 0.01f);
    clipKneeSmoother.reset(sampleRate, 0.02);
    clipKneeSmoother.setCurrentAndTargetValue(live(Live::clipKnee));
    initialiseSmoother(imageWidthSmoother, "imageWidth");
    initialiseSmoother(imageBassSmoother, "imageBass");
    initialiseSmoother(imageFreqSmoother, "imageFreq");
    initialiseSmoother(imageBalanceSmoother, "imageBalance");
    initialiseSmoother(imageLowWidthSmoother, "imageLowWidth");
    initialiseSmoother(imageMidWidthSmoother, "imageMidWidth");
    initialiseSmoother(imageHighWidthSmoother, "imageHighWidth");
    imageLowXoverSmoother.reset(sampleRate, 0.050);
    imageLowXoverSmoother.setCurrentAndTargetValue(live(Live::imageLowXover));
    imageHighXoverSmoother.reset(sampleRate, 0.050);
    imageHighXoverSmoother.setCurrentAndTargetValue(live(Live::imageHighXover));
    imageCorrMidPower = imageCorrSidePower = 0.0f;
    imageCorrGain = 1.0f;
    imageBassHz = -1.0f;
    imageLowXoverHz = -1.0f;
    imageHighXoverHz = -1.0f;
    compSidechainHz = -1.0f;
    compressorAverageReductionDb = 0.0f;
    limiterWindowSamples = 0;
    for (auto& band : eqBands)
        band = {};
    eqPrimed = false;
    eqLastFrequency.fill(-1.0f);
    eqLastGain.fill(0.0f);
    eqLastQ.fill(-1.0f);
    eqLastType.fill(-1);
    inputSpectrumResetRequested.store(true, std::memory_order_release);
    outputSpectrumResetRequested.store(true, std::memory_order_release);
    clearProcessingState();
}

void M4NUMasterChannelAudioProcessor::publishSpectrum(SpectrumAnalyzer& analyzer,
    std::array<std::atomic<float>, spectrumBandCount>& destination) noexcept
{
    // The write position is the oldest sample.
    auto unroll = [&](const std::vector<float>& ring, std::vector<float>& frame)
    {
        std::rotate_copy(ring.begin(), ring.begin() + analyzer.write, ring.end(), frame.begin());
    };
    unroll(analyzer.ring, spectrumFrameLeft);
    unroll(analyzer.ringRight, spectrumFrameRight);
    std::array<float, spectrumBandCount> peaks {};
    analyseSpectrumFrame<spectrumBandCount>(spectrumFrameLeft.data(), spectrumFrameRight.data(), currentSampleRate, spectrumScratch, peaks);
    for (int band = 0; band < spectrumBandCount; ++band)
    {
        const float magnitude = peaks[(size_t) band];
        const float target = juce::jlimit(-72.0f, 0.0f, juce::Decibels::gainToDecibels(magnitude, -72.0f));
        float& shown = analyzer.smooth[(size_t) band];
        shown += (target - shown) * (target > shown ? 0.78f : 0.22f);
        destination[(size_t) band].store(shown, std::memory_order_relaxed);
    }
}

void M4NUMasterChannelAudioProcessor::pushSpectrum(SpectrumAnalyzer& analyzer,
    std::array<std::atomic<float>, spectrumBandCount>&, float left, float right) noexcept
{
    constexpr uint32_t mask = SpectrumAnalyzer::queueCapacity - 1;
    const uint32_t write = analyzer.queueWrite.load(std::memory_order_relaxed);
    const uint32_t next = (write + 1u) & mask;
    if (next == analyzer.queueRead.load(std::memory_order_acquire))
        return; // Drop analysis samples rather than ever blocking the audio thread.
    analyzer.queueLeft[write] = left;
    analyzer.queueRight[write] = right;
    analyzer.queueWrite.store(next, std::memory_order_release);
}

void M4NUMasterChannelAudioProcessor::serviceSpectrumQueue(SpectrumAnalyzer& analyzer,
    std::array<std::atomic<float>, spectrumBandCount>& destination) noexcept
{
    constexpr uint32_t mask = SpectrumAnalyzer::queueCapacity - 1;
    uint32_t read = analyzer.queueRead.load(std::memory_order_relaxed);
    const uint32_t write = analyzer.queueWrite.load(std::memory_order_acquire);
    while (read != write)
    {
        const float left = analyzer.queueLeft[read];
        const float right = analyzer.queueRight[read];
        analyzer.ring[(size_t) analyzer.write] = left;
        analyzer.ringRight[(size_t) analyzer.write] = right;
        analyzer.write = (analyzer.write + 1) & (spectrumLongWindow - 1);
        analyzer.filled = juce::jmin(spectrumShortWindow, analyzer.filled + 1);
        if (++analyzer.until >= 2048 && analyzer.filled >= spectrumShortWindow)
        {
            analyzer.until = 0;
            publishSpectrum(analyzer, destination);
        }
        read = (read + 1u) & mask;
    }
    analyzer.queueRead.store(read, std::memory_order_release);
}

void M4NUMasterChannelAudioProcessor::timerCallback()
{
    const int requestedLatency = pendingHostLatency.exchange(-1, std::memory_order_acq_rel);
    if (requestedLatency >= 0 && requestedLatency != getLatencySamples())
        setLatencySamples(requestedLatency);

    auto resetSpectrum = [](SpectrumAnalyzer& analyzer)
    {
        const auto write = analyzer.queueWrite.load(std::memory_order_acquire);
        analyzer.queueRead.store(write, std::memory_order_release);
        std::fill(analyzer.ring.begin(), analyzer.ring.end(), 0.0f);
        std::fill(analyzer.ringRight.begin(), analyzer.ringRight.end(), 0.0f);
        analyzer.smooth.fill(-72.0f);
        analyzer.write = analyzer.filled = analyzer.until = 0;
    };
    if (inputSpectrumResetRequested.exchange(false, std::memory_order_acq_rel))
        resetSpectrum(inputAnalyzer);
    if (outputSpectrumResetRequested.exchange(false, std::memory_order_acq_rel))
        resetSpectrum(outputAnalyzer);

    if (! editorOpen.load(std::memory_order_relaxed))
        return;
    serviceSpectrumQueue(inputAnalyzer, spectrumDb);
    serviceSpectrumQueue(outputAnalyzer, outputSpectrumDb);
}

float M4NUMasterChannelAudioProcessor::historyComp(int index) const noexcept
{
    return compHistory[(size_t) juce::jlimit(0, historyCount - 1, index)].load(std::memory_order_relaxed);
}

float M4NUMasterChannelAudioProcessor::historyLimiter(int index) const noexcept
{
    return limiterHistory[(size_t) juce::jlimit(0, historyCount - 1, index)].load(std::memory_order_relaxed);
}

float M4NUMasterChannelAudioProcessor::historyLoudness(int index) const noexcept
{
    return loudnessHistory[(size_t) juce::jlimit(0, historyCount - 1, index)].load(std::memory_order_relaxed);
}

float M4NUMasterChannelAudioProcessor::historyTruePeak(int index) const noexcept
{
    return truePeakHistory[(size_t) juce::jlimit(0, historyCount - 1, index)].load(std::memory_order_relaxed);
}

juce::String M4NUMasterChannelAudioProcessor::getReferenceName() const
{
    const juce::ScopedLock lock(referenceLock);
    return referenceName;
}

class M4NUMasterChannelAudioProcessor::ReferenceLoader final : private juce::Thread
{
public:
    explicit ReferenceLoader(M4NUMasterChannelAudioProcessor& ownerToUse)
        : juce::Thread("M4NU reference loader"), owner(ownerToUse) {}

    ~ReferenceLoader() override { stopThread(5000); }

    void request(const juce::File& file, bool resetOnFailure)
    {
        {
            const juce::ScopedLock lock(pendingLock);
            pendingFile = file;
            pendingResetOnFailure = resetOnFailure;
            ++requestedTicket;
        }
        if (! isThreadRunning())
            startThread(juce::Thread::Priority::low);
        notify();
    }

    void cancel()
    {
        const juce::ScopedLock lock(pendingLock);
        pendingFile = juce::File();
        ++requestedTicket;
    }

private:
    void run() override
    {
        int handledTicket = 0;
        while (! threadShouldExit())
        {
            juce::File file;
            bool resetOnFailure = false;
            int ticket = 0;
            {
                const juce::ScopedLock lock(pendingLock);
                file = pendingFile;
                resetOnFailure = pendingResetOnFailure;
                ticket = requestedTicket;
            }
            if (ticket == handledTicket || file == juce::File())
            {
                handledTicket = ticket;
                wait(-1);
                continue;
            }

            ReferenceAnalysis analysis;
            const auto superseded = [this, ticket]
            {
                const juce::ScopedLock lock(pendingLock);
                return threadShouldExit() || ticket != requestedTicket;
            };
            const bool loaded = analyseReference(file, analysis, superseded);

            const juce::ScopedLock lock(pendingLock);
            if (threadShouldExit() || ticket != requestedTicket)
                continue;
            handledTicket = ticket;
            if (loaded)
                owner.publishReference(file, analysis);
            else if (resetOnFailure)
                owner.resetReferenceSpectrum();
        }
    }

    M4NUMasterChannelAudioProcessor& owner;
    juce::CriticalSection pendingLock;
    juce::File pendingFile;
    bool pendingResetOnFailure = false;
    int requestedTicket = 0;
};

void M4NUMasterChannelAudioProcessor::resetReferenceSpectrum()
{
    for (auto& level : referenceSpectrumDb)
        level.store(-72.0f, std::memory_order_relaxed);
    referenceLevelDb.store(-70.0f, std::memory_order_relaxed);
    referenceLoaded.store(false, std::memory_order_relaxed);
    referenceVersion.fetch_add(1, std::memory_order_relaxed);
}

void M4NUMasterChannelAudioProcessor::clearReference()
{
    if (referenceLoader != nullptr)
        referenceLoader->cancel();
    resetReferenceSpectrum();
    const juce::ScopedLock lock(referenceLock);
    referenceName.clear();
    referencePath.clear();
}

bool M4NUMasterChannelAudioProcessor::analyseReference(const juce::File& file, ReferenceAnalysis& result,
    const std::function<bool()>& shouldAbort)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples < 64 || reader->sampleRate < 1.0)
        return false;

    constexpr int windowSize = spectrumLongWindow;
    constexpr int hop = spectrumShortWindow / 2;
    constexpr double maximumSeconds = 8.0 * 60.0;
    const int channels = juce::jlimit(1, 2, (int) reader->numChannels);
    const juce::int64 available = std::min<juce::int64>(reader->lengthInSamples,
        (juce::int64) (reader->sampleRate * maximumSeconds));

    SpectrumScratch scratch;
    juce::AudioBuffer<float> window(channels, windowSize);
    std::array<double, spectrumBandCount> bandSum {};
    int frames = 0;
    double energy = 0.0;
    juce::int64 energyCount = 0;
    const double fileRate = reader->sampleRate;

    for (juce::int64 start = 0; start + windowSize <= available; start += hop)
    {
        if (shouldAbort != nullptr && shouldAbort())
            return false;
        if (! reader->read(&window, 0, windowSize, start, true, channels > 1))
            return false;
        std::array<float, spectrumBandCount> framePeak {};
        for (int channel = 0; channel < channels; ++channel)
        {
            const auto* data = window.getReadPointer(channel);
            for (int n = 0; n < windowSize; ++n)
            {
                const float sample = data[n];
                energy += (double) sample * (double) sample;
                ++energyCount;
            }
        }
        analyseSpectrumFrame<spectrumBandCount>(window.getReadPointer(0), window.getReadPointer(channels - 1), fileRate, scratch, framePeak);
        for (int band = 0; band < spectrumBandCount; ++band)
            bandSum[(size_t) band] += (double) framePeak[(size_t) band];
        ++frames;
    }

    if (frames <= 0)
        return false;

    for (int band = 0; band < spectrumBandCount; ++band)
    {
        const float bandMagnitude = (float) (bandSum[(size_t) band] / (double) frames);
        result.bandsDb[(size_t) band] = juce::jlimit(-72.0f, 0.0f, juce::Decibels::gainToDecibels(bandMagnitude, -72.0f));
    }
    const float rms = energyCount > 0 ? (float) std::sqrt(energy / (double) energyCount) : 0.0f;
    result.levelDb = juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, rms), -70.0f);
    return true;
}

void M4NUMasterChannelAudioProcessor::publishReference(const juce::File& file, const ReferenceAnalysis& analysis)
{
    for (int band = 0; band < spectrumBandCount; ++band)
        referenceSpectrumDb[(size_t) band].store(analysis.bandsDb[(size_t) band], std::memory_order_relaxed);
    referenceLevelDb.store(analysis.levelDb, std::memory_order_relaxed);
    {
        const juce::ScopedLock lock(referenceLock);
        referenceName = file.getFileNameWithoutExtension();
        referencePath = file.getFullPathName();
    }
    referenceLoaded.store(true, std::memory_order_relaxed);
    referenceVersion.fetch_add(1, std::memory_order_relaxed);
}

bool M4NUMasterChannelAudioProcessor::loadReferenceFile(const juce::File& file)
{
    if (referenceLoader != nullptr)
        referenceLoader->cancel();
    ReferenceAnalysis analysis;
    if (! analyseReference(file, analysis, nullptr))
        return false;
    publishReference(file, analysis);
    return true;
}

void M4NUMasterChannelAudioProcessor::requestReferenceLoad(const juce::File& file)
{
    if (referenceLoader != nullptr)
        referenceLoader->request(file, false);
}

void M4NUMasterChannelAudioProcessor::pushHistory(int samples, float compReduction, float limiterReduction) noexcept
{
    historyCompPeak = juce::jmax(historyCompPeak, compReduction);
    historyLimiterPeak = juce::jmax(historyLimiterPeak, limiterReduction);
    historyHoldSamples += samples;
    const int interval = juce::jmax(1, (int) std::lround(currentSampleRate / 30.0));
    if (historyHoldSamples < interval)
        return;
    historyHoldSamples = 0;
    const int index = historyWrite.load(std::memory_order_relaxed);
    compHistory[(size_t) index].store(historyCompPeak, std::memory_order_relaxed);
    limiterHistory[(size_t) index].store(historyLimiterPeak, std::memory_order_relaxed);
    loudnessHistory[(size_t) index].store(outputLufsS.load(std::memory_order_relaxed), std::memory_order_relaxed);
    truePeakHistory[(size_t) index].store(outputTruePeakDb.load(std::memory_order_relaxed), std::memory_order_relaxed);
    historyWrite.store((index + 1) % historyCount, std::memory_order_relaxed);
    historyFilledCount.store(juce::jmin(historyCount, historyFilledCount.load(std::memory_order_relaxed) + 1), std::memory_order_relaxed);
    historyCompPeak = 0.0f;
    historyLimiterPeak = 0.0f;
}

void M4NUMasterChannelAudioProcessor::releaseResources() {}

float M4NUMasterChannelAudioProcessor::Biquad::process(float input, int channel) noexcept
{
    const double output = b0 * input + z1[channel];
    z1[channel] = b1 * input - a1 * output + z2[channel];
    z2[channel] = b2 * input - a2 * output;
    return (float) output;
}

void M4NUMasterChannelAudioProcessor::Biquad::setTargets(const EqResponse::Coeffs& coeffs) noexcept
{
    tb0 = coeffs.b0; tb1 = coeffs.b1; tb2 = coeffs.b2; ta1 = coeffs.a1; ta2 = coeffs.a2;
}

void M4NUMasterChannelAudioProcessor::Biquad::snap() noexcept
{
    b0 = tb0; b1 = tb1; b2 = tb2; a1 = ta1; a2 = ta2;
}

void M4NUMasterChannelAudioProcessor::Biquad::approach(double amount) noexcept
{
    b0 += (tb0 - b0) * amount;
    b1 += (tb1 - b1) * amount;
    b2 += (tb2 - b2) * amount;
    a1 += (ta1 - a1) * amount;
    a2 += (ta2 - a2) * amount;
}

bool M4NUMasterChannelAudioProcessor::Biquad::settled() const noexcept
{
    return std::abs(tb0 - b0) + std::abs(tb1 - b1) + std::abs(tb2 - b2)
        + std::abs(ta1 - a1) + std::abs(ta2 - a2) < 1.0e-7;
}

float M4NUMasterChannelAudioProcessor::measureTruePeak(juce::dsp::Oversampling<float>& meter, const juce::AudioBuffer<float>& buffer, int channels, int samples)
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
    return peak;
}

void M4NUMasterChannelAudioProcessor::IntegratedLoudness::reset() noexcept
{
    energy.fill(0.0);
    count.fill(0);
    totalEnergy = 0.0;
    totalCount = 0;
}

void M4NUMasterChannelAudioProcessor::IntegratedLoudness::add(float hopLufs) noexcept
{
    if (hopLufs <= -70.0f)
        return;
    const double hopEnergy = std::pow(10.0, (hopLufs + 0.691) / 10.0);
    const int bin = juce::jlimit(0, binCount - 1, (int) std::lround(((double) hopLufs + 70.0) * 100.0));
    energy[(size_t) bin] += hopEnergy;
    ++count[(size_t) bin];
    totalEnergy += hopEnergy;
    ++totalCount;
}

float M4NUMasterChannelAudioProcessor::IntegratedLoudness::value() const noexcept
{
    if (totalCount == 0)
        return -70.0f;
    const double relativeGate = -0.691 + 10.0 * std::log10(totalEnergy / (double) totalCount) - 10.0;
    const int firstBin = juce::jlimit(0, binCount, (int) std::floor((relativeGate + 70.0) * 100.0 + 0.5) + 1);
    double gatedEnergy = 0.0;
    int gatedCount = 0;
    for (int bin = firstBin; bin < binCount; ++bin)
    {
        gatedEnergy += energy[(size_t) bin];
        gatedCount += count[(size_t) bin];
    }
    if (gatedCount == 0)
        return -70.0f;
    return (float) (-0.691 + 10.0 * std::log10(gatedEnergy / (double) gatedCount));
}

void M4NUMasterChannelAudioProcessor::resetLoudnessRange() noexcept
{
    outputLraBins.fill(0);
    outputLraCount = 0;
    outputLraPublish = 0;
    outputLra.store(0.0f, std::memory_order_relaxed);
}

void M4NUMasterChannelAudioProcessor::noteLoudnessRange(float shortTermLufs) noexcept
{
    if (shortTermLufs <= -70.0f)
        return;
    const int bin = juce::jlimit(0, lraBinCount - 1, (int) std::lround((shortTermLufs + 70.0f) * 10.0f));
    ++outputLraBins[(size_t) bin];
    ++outputLraCount;
    if (++outputLraPublish >= 5)
    {
        outputLraPublish = 0;
        outputLra.store(loudnessRange(), std::memory_order_relaxed);
    }
}

float M4NUMasterChannelAudioProcessor::loudnessRange() const noexcept
{
    if (outputLraCount < 2)
        return 0.0f;

    double absoluteEnergy = 0.0;
    int absoluteCount = 0;
    for (int bin = 0; bin < lraBinCount; ++bin)
    {
        const int count = outputLraBins[(size_t) bin];
        if (count <= 0)
            continue;
        const float lufs = -70.0f + 0.1f * (float) bin;
        absoluteEnergy += (double) count * std::pow(10.0, (lufs + 0.691) / 10.0);
        absoluteCount += count;
    }
    if (absoluteCount < 2)
        return 0.0f;

    const float relativeGate = (float) (-0.691 + 10.0 * std::log10(absoluteEnergy / (double) absoluteCount) - 20.0);
    int gatedCount = 0;
    for (int bin = 0; bin < lraBinCount; ++bin)
    {
        const float lufs = -70.0f + 0.1f * (float) bin;
        if (lufs > -70.0f && lufs >= relativeGate)
            gatedCount += outputLraBins[(size_t) bin];
    }
    if (gatedCount < 2)
        return 0.0f;

    const int lowTarget = juce::jmax(1, (int) std::ceil(0.10 * (double) gatedCount));
    const int highTarget = juce::jmax(1, (int) std::ceil(0.95 * (double) gatedCount));
    int seen = 0;
    float low = -70.0f;
    float high = -70.0f;
    bool haveLow = false;
    for (int bin = 0; bin < lraBinCount; ++bin)
    {
        const float lufs = -70.0f + 0.1f * (float) bin;
        if (! (lufs > -70.0f && lufs >= relativeGate))
            continue;
        seen += outputLraBins[(size_t) bin];
        if (! haveLow && seen >= lowTarget)
        {
            low = lufs;
            haveLow = true;
        }
        if (seen >= highTarget)
        {
            high = lufs;
            break;
        }
    }
    return juce::jmax(0.0f, high - low);
}

void M4NUMasterChannelAudioProcessor::pushLoudness(float leftIn, float rightIn, float leftOut, float rightOut, float leftRaw, float rightRaw, int channels) noexcept
{
    if (shortSamples <= 0 || inputLoudnessRing.empty())
        return;
    const float inPower = channels > 1 ? leftIn * leftIn + rightIn * rightIn : leftIn * leftIn;
    const float outPower = channels > 1 ? leftOut * leftOut + rightOut * rightOut : leftOut * leftOut;
    const float rawPower = channels > 1 ? leftRaw * leftRaw + rightRaw * rightRaw : leftRaw * leftRaw;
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
        rawShortSum -= rawLoudnessRing[(size_t) loudnessWrite];
    }
    inputMomentarySum = juce::jmax(0.0, inputMomentarySum);
    outputMomentarySum = juce::jmax(0.0, outputMomentarySum);
    inputShortSum = juce::jmax(0.0, inputShortSum);
    outputShortSum = juce::jmax(0.0, outputShortSum);
    rawShortSum = juce::jmax(0.0, rawShortSum);
    inputLoudnessRing[(size_t) loudnessWrite] = inPower;
    outputLoudnessRing[(size_t) loudnessWrite] = outPower;
    rawLoudnessRing[(size_t) loudnessWrite] = rawPower;
    rawShortSum += rawPower;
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
            inputIntegrated.add(toLufs(inputMomentarySum, momentarySamples));
            outputIntegrated.add(toLufs(outputMomentarySum, momentarySamples));
            if (loudnessFilled >= shortSamples)
                noteLoudnessRange(toLufs(outputShortSum, shortSamples));
            if (++integratedHopCount >= 5)
            {
                integratedHopCount = 0;
                inputLufsI.store(inputIntegrated.value(), std::memory_order_relaxed);
                outputLufsI.store(outputIntegrated.value(), std::memory_order_relaxed);
            }
        }
    }
}

void M4NUMasterChannelAudioProcessor::resetTruePeakRamp() noexcept
{
    truePeakRamp.fill(1.0f);
    truePeakRampWrite = 0;
    truePeakRampSum = (double) truePeakRampLength;
    truePeakAppliedGain = 1.0f;
}

float M4NUMasterChannelAudioProcessor::applyTruePeakLimit(juce::AudioBuffer<float>& buffer, int channels, int samples,
    float ceiling, bool limit, float releaseMs, bool autoRelease) noexcept
{
    if (samples <= 0 || truePeakOversampling == nullptr || samples > truePeakScratch.getNumSamples())
        return 1.0f;
    truePeakScratch.clear();
    for (int c = 0; c < channels; ++c)
        truePeakScratch.copyFrom(c, 0, buffer, c, 0, samples);
    juce::dsp::AudioBlock<float> block(truePeakScratch.getArrayOfWritePointers(), (size_t) channels, (size_t) samples);
    auto up = truePeakOversampling->processSamplesUp(block);
    const int factor = (int) (up.getNumSamples() / (size_t) samples);
    const float manualReleaseMs = juce::jmax(10.0f, releaseMs);
    const float sustainAttack = 1.0f - std::exp(-1.0f / (0.090f * (float) currentSampleRate));
    float lowestGain = 1.0f;
    for (int i = 0; i < samples; ++i)
    {
        float samplePeak = 0.0f;
        for (int c = 0; c < channels; ++c)
            for (int k = 0; k < factor; ++k)
                samplePeak = juce::jmax(samplePeak, std::abs(up.getSample((size_t) c, i * factor + k)));

        // Window maximum over this sample and the previous truePeakLookahead samples.
        const int now = truePeakSampleIndex++;
        while (truePeakQueueCount > 0
               && truePeakQueueValue[(size_t) ((truePeakQueueHead + truePeakQueueCount - 1) & (truePeakQueueSize - 1))] <= samplePeak)
            --truePeakQueueCount;
        const int tail = (truePeakQueueHead + truePeakQueueCount) & (truePeakQueueSize - 1);
        truePeakQueueValue[(size_t) tail] = samplePeak;
        truePeakQueueIndex[(size_t) tail] = now;
        ++truePeakQueueCount;
        while (now - truePeakQueueIndex[(size_t) truePeakQueueHead] > truePeakLookahead)
        {
            truePeakQueueHead = (truePeakQueueHead + 1) & (truePeakQueueSize - 1);
            --truePeakQueueCount;
        }
        const float upcoming = truePeakQueueValue[(size_t) truePeakQueueHead];
        if (truePeakSampleIndex >= (1 << 30))
        {
            for (int q = 0; q < truePeakQueueCount; ++q)
                truePeakQueueIndex[(size_t) ((truePeakQueueHead + q) & (truePeakQueueSize - 1))] -= truePeakSampleIndex;
            truePeakSampleIndex = 0;
        }

        float delayed[2] {};
        for (int c = 0; c < channels; ++c)
        {
            delayed[c] = truePeakDelay[(size_t) c][(size_t) truePeakDelayWrite];
            truePeakDelay[(size_t) c][(size_t) truePeakDelayWrite] = buffer.getSample(c, i);
        }
        truePeakDelayWrite = (truePeakDelayWrite + 1) % truePeakLookahead;
        if (limit)
        {
            const float safeCeiling = ceiling * 0.997f;
            const float target = upcoming > safeCeiling && upcoming > 1.0e-8f ? safeCeiling / upcoming : 1.0f;
            if (target < 0.995f)
                truePeakSustain += (1.0f - truePeakSustain) * sustainAttack;
            else
            {
                const float sustainReleaseMs = autoRelease ? autoReleaseBaseMs() + autoReleaseRangeMs() * truePeakSustain : manualReleaseMs;
                const float sustainRelease = std::exp(-1.0f / (sustainReleaseMs * 0.001f * (float) currentSampleRate));
                truePeakSustain *= sustainRelease;
            }
            const float releaseControl = autoRelease ? autoReleaseBaseMs() + autoReleaseRangeMs() * truePeakSustain : manualReleaseMs;
            const float fastMs = juce::jmax(8.0f, releaseControl * 0.18f);
            const float slowMs = releaseControl * (1.0f + 0.35f * (1.0f - target));
            const float releaseNow = fastMs + (slowMs - fastMs) * truePeakSustain;
            if (target < truePeakGain)
                truePeakGain = target;
            else if (truePeakGain < 1.0f || target < 1.0f)
            {
                const float release = std::exp(-1.0f / (releaseNow * 0.001f * (float) currentSampleRate));
                truePeakGain = release * truePeakGain + (1.0f - release) * target;
            }
            if (truePeakGain > 0.9995f)
                truePeakGain = 1.0f;
            // The held gain is reached before the peak leaves the delay, so averaging it
            // gives a smooth ramp that still arrives in time.
            truePeakRampSum += (double) truePeakGain - (double) truePeakRamp[(size_t) truePeakRampWrite];
            truePeakRamp[(size_t) truePeakRampWrite] = truePeakGain;
            if (++truePeakRampWrite >= truePeakRampLength)
            {
                truePeakRampWrite = 0;
                truePeakRampSum = 0.0;
                for (const float gain : truePeakRamp)
                    truePeakRampSum += (double) gain;
            }
            truePeakAppliedGain = (float) (truePeakRampSum / (double) truePeakRampLength);
            lowestGain = juce::jmin(lowestGain, truePeakAppliedGain);
            for (int c = 0; c < channels; ++c)
                buffer.setSample(c, i, delayed[c] * truePeakAppliedGain);
        }
        else
        {
            for (int c = 0; c < channels; ++c)
                buffer.setSample(c, i, delayed[c]);
        }
    }
    return lowestGain;
}

float M4NUMasterChannelAudioProcessor::clipLatencyBaseSamples() const noexcept
{
    if (clipOversampling == nullptr)
        return 0.0f;
    return (float) clipOversampling->getLatencyInSamples() / (float) chainOversamplingFactor;
}

int M4NUMasterChannelAudioProcessor::clipLookaheadSamples() const noexcept
{
    return juce::jlimit(1, (clipDelayCapacity - 1) / clipOversamplingFactor - 1,
        (int) std::lround(clipLookaheadMs * 0.001 * currentSampleRate));
}

int M4NUMasterChannelAudioProcessor::chainLatencySamples() const noexcept
{
    if (oversampling == nullptr)
        return 1;
    // Rounded up; latencyPaddingSamples() fills the audio path up to this whole sample.
    const int formula = (int) std::ceil(fractionalLatencySamples() - 1.0e-3) + compressorLookaheadSamples
        + clipLookaheadSamples() + truePeakLookahead;
    return juce::jmax(1, formula);
}

double M4NUMasterChannelAudioProcessor::fractionalLatencySamples() const noexcept
{
    return (double) oversampling->getLatencyInSamples() + (double) clipLatencyBaseSamples()
        + (double) limiterLookaheadMs * 0.001 * currentSampleRate;
}

// Bypass, match and delta compare against a dry signal delayed by whole samples. The missing
// fraction of a sample is added here, counted at the clipper rate.
int M4NUMasterChannelAudioProcessor::latencyPaddingSamples() const noexcept
{
    const double exact = fractionalLatencySamples();
    return juce::jlimit(0, clipOversamplingFactor, (int) std::lround((std::ceil(exact - 1.0e-3) - exact) * clipOversamplingFactor));
}

void M4NUMasterChannelAudioProcessor::configureLr4Split(float frequencyHz, float sampleRate,
    Lr4Biquad& lp, Lr4Biquad& hp, AllpassBiquad* ap) noexcept
{
    if (sampleRate <= 0.0f)
        return;
    const double frequency = juce::jlimit(20.0, (double) sampleRate * 0.45, (double) frequencyHz);
    const double w = juce::MathConstants<double>::twoPi * frequency / sampleRate;
    const double cosine = std::cos(w);
    const double alpha = std::sin(w) / (2.0 * 0.70710678118654752);
    const double a0 = 1.0 + alpha;
    const double a1 = -2.0 * cosine / a0;
    const double a2 = (1.0 - alpha) / a0;
    lp.b0 = (1.0 - cosine) * 0.5 / a0;
    lp.b1 = (1.0 - cosine) / a0;
    lp.b2 = lp.b0;
    lp.a1 = a1;
    lp.a2 = a2;
    hp.b0 = (1.0 + cosine) * 0.5 / a0;
    hp.b1 = -(1.0 + cosine) / a0;
    hp.b2 = hp.b0;
    hp.a1 = a1;
    hp.a2 = a2;
    if (ap != nullptr)
    {
        ap->b0 = a2;
        ap->b1 = a1;
        ap->b2 = 1.0;
        ap->a1 = a1;
        ap->a2 = a2;
    }
}

void M4NUMasterChannelAudioProcessor::updateImageBassFilter(float frequencyHz, float sampleRate) noexcept
{
    frequencyHz = juce::jlimit(40.0f, 250.0f, frequencyHz);
    if (sampleRate <= 0.0f || std::abs(frequencyHz - imageBassHz) < 0.5f)
        return;
    imageBassHz = frequencyHz;
    configureLr4Split(frequencyHz, sampleRate, imageBassLowFilter, imageBassHighFilter, &imageMidBassAllpass);
}

void M4NUMasterChannelAudioProcessor::resetLimiterBass() noexcept
{
    limiterBassDetector[0] = limiterBassDetector[1] = 0.0f;
    limiterBassLow[0] = limiterBassLow[1] = 0.0f;
    limiterBassHeld = limiterBassCut = 0.0f;
    limiterBassHold = 0;
}

void M4NUMasterChannelAudioProcessor::resetClipState() noexcept
{
    clipMemory[0] = clipMemory[1] = 0.0;
    clipPeakEnv = 0.0f;
    clipHoldSamples = 0;
    clipSustain = 0.0f;
    clipSlowPower = 0.0f;
    clipCeiling = 1.0f;
    clipCeilingRatio = -1.0f;
    clipBlockReduction = 0.0f;
}

void M4NUMasterChannelAudioProcessor::clearProcessingState() noexcept
{
    if (oversampling != nullptr)
        oversampling->reset();
    if (clipOversampling != nullptr)
        clipOversampling->reset();
    if (truePeakOversampling != nullptr)
        truePeakOversampling->reset();
    if (truePeakInputMeterOversampling != nullptr)
        truePeakInputMeterOversampling->reset();
    if (truePeakOutputMeterOversampling != nullptr)
        truePeakOutputMeterOversampling->reset();

    for (auto& band : eqBands)
    {
        band.z1[0] = band.z1[1] = 0.0;
        band.z2[0] = band.z2[1] = 0.0;
    }
    compSidechain.reset();
    for (int c = 0; c < 2; ++c)
    {
        kShelfIn[(size_t) c].reset();
        kHighpassIn[(size_t) c].reset();
        kShelfOut[(size_t) c].reset();
        kHighpassOut[(size_t) c].reset();
        compressorDelay[(size_t) c].fill(0.0f);
        std::fill(limiterDelay[(size_t) c].begin(), limiterDelay[(size_t) c].end(), 0.0f);
        std::fill(limiterDetector[(size_t) c].begin(), limiterDetector[(size_t) c].end(), 0.0f);
        std::fill(limiterMaxIndex[(size_t) c].begin(), limiterMaxIndex[(size_t) c].end(), 0);
        limiterMaxHead[c] = limiterMaxTail[c] = limiterMaxCount[c] = 0;
        truePeakDelay[(size_t) c].fill(0.0f);
        satToneLowpass[c] = 0.0f;
        satLowMemory[c] = satHighMemory[c] = 0.0f;
        satLowMemoryPrev[c] = satHighMemoryPrev[c] = 0.0f;
        satLowHistory[c].reset();
        satHighHistory[c].reset();
        dcBlockX[c] = dcBlockY[c] = 0.0f;
        outputLimiterGain[c] = 1.0f;
        limiterSustain[c] = 0.0f;
        limiterSlowLevel[c] = 0.0f;
        ditherError[c] = ditherErrorPrev[c] = 0.0f;
        inputRmsPower[c] = outputRmsPower[c] = 0.0f;
    }
    compressorPowerEnvelope = 0.0f;
    compressorPeakEnvelope = 0.0f;
    compressorSustain = 0.0f;
    compressorGain = 1.0f;
    compressorDelayWrite = 0;
    compareDelay.clear();
    compareDelayWrite = 0;
    saturationInputPower = saturationOutputPower = 0.0f;
    saturationCompLinear = 1.0f;
    truePeakDelayWrite = 0;
    truePeakGain = 1.0f;
    resetTruePeakRamp();
    truePeakSustain = 0.0f;
    truePeakQueueHead = truePeakQueueCount = truePeakSampleIndex = 0;
    limiterDelayWrite = 0;
    limiterSampleIndex = 0;
    imageBassLowFilter.reset();
    imageBassHighFilter.reset();
    imageSplitLowLp.reset();
    imageSplitLowHp.reset();
    imageSplitHighLp.reset();
    imageSplitHighHp.reset();
    imageSplitLowAllpass.reset();
    imageMidBassAllpass.reset();
    imageMidLowAllpass.reset();
    imageMidHighAllpass.reset();
    imageSplitBlend = 0.0f;
    imageSideBass[0] = imageSideBass[1] = imageSideLow = imageSideHigh = 0.0;
    for (auto& channelDelay : clipDelay)
        channelDelay.fill(0.0f);
    clipDelayWrite = 0;
    inputCorrLR = inputCorrLL = inputCorrRR = 0.0f;
    outputCorrLR = outputCorrLL = outputCorrRR = 0.0f;
    resetClipState();
    resetLimiterBass();
}

void M4NUMasterChannelAudioProcessor::processClipper(juce::dsp::AudioBlock<float>& highRateBlock, int channels,
    float ceilingDb, float maxReductionDb, bool clipOn, float transientAmount, float sustainAmount, float drive, float wetMix, float knee, bool deltaMode) noexcept
{
    clipBlockReduction = 0.0f;
    if (clipOversampling == nullptr)
        return;

    auto clipBlock = clipOversampling->processSamplesUp(highRateBlock);
    const int clipSamples = (int) clipBlock.getNumSamples();
    if (clipDryScratch.getNumChannels() < channels || clipDryScratch.getNumSamples() < clipSamples)
    {
        clipOversampling->processSamplesDown(highRateBlock);
        return;
    }
    for (int channel = 0; channel < channels; ++channel)
        clipDryScratch.copyFrom(channel, 0, clipBlock.getChannelPointer((size_t) channel), clipSamples);
    // From here on clipBlock holds the delayed audio and clipDryScratch the early detector signal.
    // The delay also runs while the clipper is off, so switching it keeps the latency.
    constexpr int clipDelayMask = clipDelayCapacity - 1;
    const int clipDelaySamples = clipLookaheadSamples() * clipOversamplingFactor + latencyPaddingSamples();
    for (int channel = 0; channel < channels; ++channel)
    {
        auto* data = clipBlock.getChannelPointer((size_t) channel);
        auto& delay = clipDelay[(size_t) channel];
        for (int n = 0; n < clipSamples; ++n)
        {
            const int write = (clipDelayWrite + n) & clipDelayMask;
            delay[(size_t) write] = data[n];
            data[n] = delay[(size_t) ((write - clipDelaySamples) & clipDelayMask)];
        }
    }
    clipDelayWrite = (clipDelayWrite + clipSamples) & clipDelayMask;
    if (! clipOn)
    {
        if (deltaMode)
            clipBlock.clear();
        clipOversampling->processSamplesDown(highRateBlock);
        return;
    }
    const float clipRate = (float) currentSampleRate * (float) clipOversamplingFactor;
    const float peakRelease = std::exp(-1.0f / (0.025f * clipRate));
    const float ceilingRelease = 1.0f - std::exp(-1.0f / (0.020f * clipRate));
    const float slowPowerCoef = std::exp(-1.0f / (0.060f * clipRate));
    const float sustainAttack = 1.0f - std::exp(-1.0f / (0.040f * clipRate));
    const float sustainRelease = std::exp(-1.0f / (0.080f * clipRate));
    // At this ceiling the driven peak stays on the straight part of the curve: no shaping at all.
    const float neutralRatio = drive / juce::jmax(0.05f, 1.0f - knee);
    // Engaging takes longer the further drive and knee push the ceiling down, but always
    // finishes inside the lookahead.
    const float attackSeconds = juce::jlimit(0.00015f, 0.0005f, 0.00015f * (neutralRatio - 0.94f) / 0.31f);
    const float ceilingAttack = 1.0f - std::exp(-1.0f / (attackSeconds * clipRate));
    const int holdLength = juce::jmax(1, (int) std::lround((0.002 + clipLookaheadMs * 0.001) * (double) clipRate));
    const float ceilingLin = juce::Decibels::decibelsToGain(ceilingDb);
    float clipInPeak = 0.0f;
    float clipOutPeak = 0.0f;

    for (size_t i = 0; i < clipBlock.getNumSamples(); ++i)
    {
        const float inL = clipBlock.getSample(0, (int) i);
        const float inR = channels > 1 ? clipBlock.getSample(1, (int) i) : inL;
        const float earlyL = clipDryScratch.getSample(0, (int) i);
        const float earlyR = channels > 1 ? clipDryScratch.getSample(1, (int) i) : earlyL;
        const float linked = juce::jmax(std::abs(earlyL), std::abs(earlyR));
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

        clipSlowPower = slowPowerCoef * clipSlowPower + (1.0f - slowPowerCoef) * linked * linked;
        const float sineEquivalent = std::sqrt(2.0f * clipSlowPower);
        const float crestDb = sineEquivalent > 1.0e-6f
            ? juce::Decibels::gainToDecibels(clipPeakEnv / sineEquivalent) : 0.0f;
        const float transient = juce::jlimit(0.0f, 1.0f, (crestDb - 2.0f) / 6.0f * transientAmount);

        float targetReduction = 0.0f;
        if (clipPeakEnv > ceilingLin * 1.0058f)
        {
            const float overshootDb = juce::Decibels::gainToDecibels(clipPeakEnv / ceilingLin);
            if (overshootDb > 0.20f && transient < 0.5f)
                clipSustain += (1.0f - clipSustain) * sustainAttack;
            else
                clipSustain *= sustainRelease;
            const float protection = 1.0f - juce::jlimit(0.0f, 1.0f, clipSustain * sustainAmount);
            targetReduction = juce::jmin(overshootDb, maxReductionDb) * transient * protection;
        }
        else
        {
            clipSustain *= sustainRelease;
        }

        // The ceiling is tracked relative to the peak envelope and glides between neutral and
        // the target, so shaping fades in and out instead of switching mid-waveform.
        const float targetRatio = targetReduction > 0.02f
            ? juce::Decibels::decibelsToGain(-targetReduction) : neutralRatio;
        if (clipCeilingRatio < 0.0f)
            clipCeilingRatio = neutralRatio;
        clipCeilingRatio += (targetRatio - clipCeilingRatio)
            * (targetRatio < clipCeilingRatio ? ceilingAttack : ceilingRelease);
        clipCeilingRatio = juce::jmin(clipCeilingRatio, neutralRatio);
        const float previousCeiling = clipCeiling;
        clipCeiling = juce::jmax(1.0e-4f, clipPeakEnv * clipCeilingRatio);
        if (clipCeiling != previousCeiling)
        {
            const double rescale = (double) previousCeiling / (double) clipCeiling;
            clipMemory[0] *= rescale;
            clipMemory[1] *= rescale;
        }

        float outL = inL;
        float outR = inR;
        const bool shaping = clipCeilingRatio < neutralRatio * 0.9999f;
        if (shaping)
        {
            auto clipChannel = [&](float sample, int channel)
            {
                const double driven = (double) sample * (double) drive;
                return (float) (adaaClip(driven / (double) clipCeiling, knee, clipMemory[channel])
                    * (double) clipCeiling / (double) drive);
            };
            outL = clipChannel(inL, 0);
            if (channels > 1)
                outR = clipChannel(inR, 1);
            const float outPeak = juce::jmax(std::abs(outL), std::abs(outR));
            clipInPeak = juce::jmax(clipInPeak, juce::jmax(std::abs(inL), std::abs(inR)));
            clipOutPeak = juce::jmax(clipOutPeak, outPeak);
        }
        else
        {
            clipMemory[0] = (double) inL * (double) drive / (double) clipCeiling;
            clipMemory[1] = (double) inR * (double) drive / (double) clipCeiling;
        }

        const float mix = juce::jlimit(0.0f, 1.0f, wetMix);
        clipBlock.setSample(0, (int) i, deltaMode ? (outL - inL) * mix : inL + (outL - inL) * mix);
        if (channels > 1)
            clipBlock.setSample(1, (int) i, deltaMode ? (outR - inR) * mix : inR + (outR - inR) * mix);
    }

    clipOversampling->processSamplesDown(highRateBlock);
    if (clipOn && clipInPeak > 1.0e-6f && clipOutPeak < clipInPeak)
        clipBlockReduction = juce::jmin(0.0f, juce::Decibels::gainToDecibels(clipOutPeak / clipInPeak, -24.0f));
}

void M4NUMasterChannelAudioProcessor::capturePresetOrigin()
{
    presetOrigin.clear();
    for (auto* parameter : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
            presetOrigin[ranged->getParameterID()] = ranged->convertFrom0to1(ranged->getValue());
}

float M4NUMasterChannelAudioProcessor::presetOriginValue(const juce::String& id) const
{
    const auto found = presetOrigin.find(id);
    if (found != presetOrigin.end())
        return found->second;
    if (auto* parameter = parameters.getParameter(id))
        return parameter->convertFrom0to1(parameter->getDefaultValue());
    return 0.0f;
}

const juce::StringArray& M4NUMasterChannelAudioProcessor::factoryPresetNames()
{
    static const juce::StringArray names {
        "Glass Reference", "Sub Anchor", "Punch Contour", "Vocal Forward", "Wide Air",
        "Warm Tube Glue", "Mud Cleaner", "Hard Clip Density", "Dark Smooth", "Loud Rap Max"
    };
    return names;
}

void M4NUMasterChannelAudioProcessor::applyFactoryPreset(int index)
{
    struct MasterPreset
    {
        // 80 Hz low shelf, 250 Hz, 1 kHz, 3.5 kHz, 8 kHz, 10 kHz high shelf
        std::array<float, 6> eqGain;
        float compThreshold, compRatio, compAttack, compRelease, compScFreq, compParallel, compMakeup;
        int satType; // 0 Tube Warm, 1 Tape, 2 Transistor
        float satDrive, satMix; // a mix of zero switches the module off
        float width, lowWidth, midWidth, highWidth, bassMono;
        float clipDrive, clipTransient;
        float limiterAttack, output;
    };

    // Tuned for mixes peaking around -6 dBFS. The output gain drives the clipper and limiter,
    // so a hotter mix gets louder and denser; lower the input gain in that case.
    static constexpr MasterPreset presets[] {
        // Glass Reference: near-linear with a faint air lift, the starting point for A/B work
        { { 0.5f, -0.5f, 0.0f, 0.5f, 0.5f, 1.0f }, -12.0f, 1.5f, 50.0f, 150.0f, 250.0f, 100.0f, 0.0f,
          1, 0.0f, 0.0f, 100.0f, 100.0f, 100.0f, 100.0f, 0.0f, 0.0f, 100.0f, 4.0f, 4.6f },
        // Sub Anchor: low shelf, mono sub, parallel glue and light tape so the 808 stays solid
        { { 4.0f, -1.5f, -0.5f, 0.5f, 0.0f, -0.5f }, -16.0f, 2.2f, 45.0f, 140.0f, 250.0f, 75.0f, 0.0f,
          1, 3.0f, 30.0f, 100.0f, 80.0f, 100.0f, 100.0f, 100.0f, 1.0f, 110.0f, 6.0f, 2.0f },
        // Punch Contour: slow attack lets the snare and kick through, 3.5 kHz bite, clip transient up
        { { 1.0f, -2.0f, -1.5f, 2.5f, 1.5f, 0.0f }, -16.0f, 3.5f, 80.0f, 60.0f, 200.0f, 50.0f, 0.0f,
          1, 1.0f, 15.0f, 100.0f, 100.0f, 100.0f, 105.0f, 60.0f, 0.5f, 170.0f, 8.0f, 4.2f },
        // Vocal Forward: presence lift, centre kept, fast-ish parallel compression, light transistor edge
        { { -1.5f, -2.0f, 1.5f, 3.0f, 0.5f, 0.0f }, -16.0f, 2.0f, 30.0f, 110.0f, 250.0f, 85.0f, 0.0f,
          2, 1.5f, 20.0f, 100.0f, 100.0f, 95.0f, 105.0f, 80.0f, 0.5f, 100.0f, 4.0f, 4.9f },
        // Wide Air: high shelf, wider highs, bass kept narrower so the width stays mono-safe
        { { -0.5f, -1.0f, -1.0f, 0.0f, 2.0f, 4.0f }, -14.0f, 1.5f, 40.0f, 180.0f, 250.0f, 100.0f, 0.0f,
          1, 1.0f, 25.0f, 108.0f, 95.0f, 105.0f, 125.0f, 60.0f, 0.0f, 100.0f, 5.0f, 5.1f },
        // Warm Tube Glue: low-mid weight, soft top, tube drive for harmonic density
        { { 2.0f, 1.5f, 0.5f, -1.0f, -1.0f, -1.5f }, -18.0f, 2.5f, 35.0f, 160.0f, 180.0f, 65.0f, 0.0f,
          0, 6.0f, 80.0f, 100.0f, 100.0f, 100.0f, 100.0f, 60.0f, 1.5f, 100.0f, 5.0f, 1.9f },
        // Mud Cleaner: 250 Hz cut and a touch of presence, no colouring
        { { 0.0f, -3.5f, 0.5f, 1.5f, 0.0f, 0.5f }, -15.0f, 2.0f, 40.0f, 120.0f, 250.0f, 100.0f, 0.0f,
          1, 0.0f, 0.0f, 100.0f, 100.0f, 100.0f, 100.0f, 40.0f, 0.0f, 100.0f, 4.0f, 5.3f },
        // Hard Clip Density: strong clipper drive, transistor saturation, short limiter attack
        { { 3.0f, -1.0f, 0.5f, 2.0f, 0.0f, -1.0f }, -22.0f, 3.5f, 25.0f, 90.0f, 250.0f, 60.0f, 1.0f,
          2, 5.0f, 45.0f, 100.0f, 90.0f, 100.0f, 100.0f, 100.0f, 3.0f, 120.0f, 3.0f, -0.1f },
        // Dark Smooth: tames a harsh mix, high shelf down, narrower highs, tape
        { { 1.5f, 0.5f, 0.0f, -1.5f, -3.0f, -4.0f }, -14.0f, 1.8f, 40.0f, 150.0f, 250.0f, 100.0f, 0.0f,
          1, 3.0f, 40.0f, 95.0f, 100.0f, 100.0f, 85.0f, 60.0f, 0.0f, 100.0f, 5.0f, 4.0f },
        // Loud Rap Max: loudness first, bass mono, firm clipper, transistor density
        { { 3.0f, -1.5f, 1.0f, 2.0f, 0.5f, 0.0f }, -24.0f, 4.0f, 20.0f, 100.0f, 250.0f, 60.0f, 2.0f,
          2, 6.0f, 50.0f, 100.0f, 100.0f, 100.0f, 108.0f, 70.0f, 4.5f, 115.0f, 2.0f, 3.0f }
    };
    static_assert(std::size(presets) == 10);

    index = juce::jlimit(0, (int) std::size(presets) - 1, index);
    const auto& preset = presets[index];

    // Every parameter starts from its default so a preset always yields the same sound;
    // only the loudness target is a user preference and is kept.
    std::unordered_map<juce::String, float> targets;
    for (auto* raw : getParameters())
        if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(raw))
            if (parameter->getParameterID() != "loudnessTarget")
                targets[parameter->getParameterID()] = parameter->convertFrom0to1(parameter->getDefaultValue());

    for (int band = 0; band < EqResponse::bandCount; ++band)
        targets[bandParameterId(band, "Gain")] = preset.eqGain[(size_t) band];
    targets[bandParameterId(0, "Type")] = 1.0f; // low shelf
    targets[bandParameterId(0, "Freq")] = 80.0f;
    targets[bandParameterId(5, "Type")] = 2.0f; // high shelf
    targets[bandParameterId(5, "Freq")] = 10000.0f;
    targets["compThreshold"] = preset.compThreshold;
    targets["compRatio"] = preset.compRatio;
    targets["compAttack"] = preset.compAttack;
    targets["compRelease"] = preset.compRelease;
    targets["compScFreq"] = preset.compScFreq;
    targets["compParallel"] = preset.compParallel;
    targets["compMakeup"] = preset.compMakeup;
    targets["satOn"] = preset.satMix > 0.0f ? 1.0f : 0.0f;
    targets["satType"] = (float) preset.satType;
    targets["satDrive"] = preset.satDrive;
    targets["satMix"] = preset.satMix > 0.0f ? preset.satMix : 100.0f;
    targets["imageWidth"] = preset.width;
    targets["imageLowWidth"] = preset.lowWidth;
    targets["imageMidWidth"] = preset.midWidth;
    targets["imageHighWidth"] = preset.highWidth;
    targets["imageBass"] = preset.bassMono;
    targets["clipDrive"] = preset.clipDrive;
    targets["clipTransient"] = preset.clipTransient;
    targets["limiterAttack"] = preset.limiterAttack;
    // Both channels, so unlinking the output keeps the stereo balance.
    targets["outputLevel"] = preset.output;
    targets["outputGainRight"] = preset.output;

    undoManager.beginNewTransaction("Load preset");
    for (const auto& [id, value] : targets)
    {
        if (auto* parameter = parameters.getParameter(id))
        {
            const float normalised = parameter->convertTo0to1(value);
            if (std::abs(parameter->getValue() - normalised) > 1.0e-6f)
                parameter->setValueNotifyingHost(normalised);
        }
    }
    parameters.state.setProperty("activePreset", factoryPresetNames()[index], nullptr);
    capturePresetOrigin();
}

juce::File M4NUMasterChannelAudioProcessor::userPresetDirectory() const
{
    auto directory = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("M4NU").getChildFile("Master Channel").getChildFile("Presets");
    directory.createDirectory();
    return directory;
}

juce::StringArray M4NUMasterChannelAudioProcessor::listUserPresets() const
{
    juce::StringArray names;
    for (const auto& file : userPresetDirectory().findChildFiles(juce::File::findFiles, false, "*.mnupreset"))
        names.add(file.getFileNameWithoutExtension());
    names.sort(true);
    return names;
}

bool M4NUMasterChannelAudioProcessor::saveUserPreset(const juce::String& name)
{
    const auto trimmed = name.trim();
    if (trimmed.isEmpty())
        return false;
    // The file name is the preset's identity in the list, so store it in its legal form.
    const auto presetName = juce::File::createLegalFileName(trimmed);
    if (presetName.isEmpty() || factoryPresetNames().contains(presetName, true))
        return false;
    auto file = userPresetDirectory().getChildFile(presetName + ".mnupreset");
    auto state = parameters.copyState();
    state.setProperty("presetName", presetName, nullptr);
    state.setProperty("activePreset", presetName, nullptr);
    if (auto xml = state.createXml())
    {
        if (! xml->writeTo(file))
            return false;
        parameters.state.setProperty("activePreset", presetName, nullptr);
        return true;
    }
    return false;
}

bool M4NUMasterChannelAudioProcessor::loadUserPreset(const juce::String& name)
{
    auto file = userPresetDirectory().getChildFile(juce::File::createLegalFileName(name) + ".mnupreset");
    if (! file.existsAsFile())
        return false;
    auto xml = juce::XmlDocument::parse(file);
    if (xml == nullptr || ! xml->hasTagName(parameters.state.getType()))
        return false;
    auto state = juce::ValueTree::fromXml(*xml);
    undoManager.beginNewTransaction("Load preset");
    juce::StringArray storedIds;
    for (const auto& child : state)
        if (child.hasType("PARAM"))
            storedIds.add(child.getProperty("id").toString());
    for (auto* raw : getParameters())
        if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(raw))
            if (! storedIds.contains(parameter->getParameterID()))
                parameter->setValueNotifyingHost(parameter->getDefaultValue());
    for (const auto& child : state)
    {
        if (! child.hasType("PARAM"))
            continue;
        const auto id = child.getProperty("id").toString();
        if (auto* parameter = parameters.getParameter(id))
        {
            const float restored = child.getProperty("value").toString().getFloatValue();
            parameter->setValueNotifyingHost(parameter->convertTo0to1(restored));
        }
    }
    parameters.state.setProperty("activePreset", name, nullptr);
    capturePresetOrigin();
    return true;
}

bool M4NUMasterChannelAudioProcessor::deleteUserPreset(const juce::String& name)
{
    auto file = userPresetDirectory().getChildFile(juce::File::createLegalFileName(name) + ".mnupreset");
    return file.existsAsFile() && file.deleteFile();
}

void M4NUMasterChannelAudioProcessor::updateCompSidechain(float frequencyHz) noexcept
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
    const auto k = butterworthCut(currentSampleRate, frequencyHz, true);
    compSidechain.b0 = k[0];
    compSidechain.b1 = k[1];
    compSidechain.b2 = k[2];
    compSidechain.a1 = k[3];
    compSidechain.a2 = k[4];
}

void M4NUMasterChannelAudioProcessor::resetOutputAnalysis() noexcept
{
    std::fill(outputLoudnessRing.begin(), outputLoudnessRing.end(), 0.0f);
    outputMomentarySum = 0.0;
    outputShortSum = 0.0;
    outputIntegrated.reset();
    resetLoudnessRange();
    outputLufsM.store(-70.0f, std::memory_order_relaxed);
    outputLufsS.store(-70.0f, std::memory_order_relaxed);
    outputLufsI.store(-70.0f, std::memory_order_relaxed);
    outputSpectrumResetRequested.store(true, std::memory_order_release);
    for (auto& band : outputSpectrumDb)
        band.store(-72.0f, std::memory_order_relaxed);
    outputCorrLR = outputCorrLL = outputCorrRR = 0.0f;
    outputCorrelation.store(0.0f, std::memory_order_relaxed);
    outputTruePeakDb.store(-60.0f, std::memory_order_relaxed);
}

void M4NUMasterChannelAudioProcessor::applyMonitor(juce::AudioBuffer<float>& buffer, int channels, int samples) noexcept
{
    if (channels < 2)
        return;
    const int mode = (int) live(Live::monitorMode);
    if (mode <= 0)
        return;
    auto* left = buffer.getWritePointer(0);
    auto* right = buffer.getWritePointer(1);
    for (int i = 0; i < samples; ++i)
    {
        const float l = left[i];
        const float r = right[i];
        // "Mono" (1) and "Mid" (5) are both (L + R) / 2; both choices stay for automation compatibility.
        if (mode == 1 || mode == 5)
            left[i] = right[i] = 0.5f * (l + r);
        else if (mode == 2)
            left[i] = right[i] = 0.5f * (l - r);
        else if (mode == 3)
            right[i] = l;
        else if (mode == 4)
            left[i] = r;
    }
}

float M4NUMasterChannelAudioProcessor::holdDeliveryCeiling(juce::AudioBuffer<float>& buffer, int channels, int samples, float ceiling) noexcept
{
    float lowest = 1.0f;
    for (int i = 0; i < samples; ++i)
    {
        float peak = 0.0f;
        for (int c = 0; c < channels; ++c)
            peak = juce::jmax(peak, std::abs(buffer.getSample(c, i)));
        if (peak <= ceiling || peak <= 1.0e-8f)
            continue;
        const float gain = ceiling / peak;
        for (int c = 0; c < channels; ++c)
            buffer.setSample(c, i, buffer.getSample(c, i) * gain);
        lowest = juce::jmin(lowest, gain);
    }
    return lowest;
}

void M4NUMasterChannelAudioProcessor::applyDither(juce::AudioBuffer<float>& buffer, int channels, int samples, float ceiling, bool holdCeiling) noexcept
{
    const int mode = (int) live(Live::ditherMode);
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
    float low = -1.0f;
    float high = 1.0f - lsb;
    if (holdCeiling)
    {
        const float grid = std::floor(ceiling * scale + 1.0e-4f) / scale;
        low = -grid;
        high = grid;
    }
    const int ditherChannels = juce::jmin(channels, 2);

    for (int i = 0; i < samples; ++i)
    {
        for (int c = 0; c < ditherChannels; ++c)
        {
            float sample = buffer.getSample(c, i);
            if (shape)
                sample += ditherError[c];
            const float tpdf = (ditherRandom.nextFloat() - ditherRandom.nextFloat()) * lsb;
            const float rounded = std::round((sample + tpdf) * scale) / scale;
            if (shape)
            {
                // Clamping at the ceiling is not quantisation noise; feeding it back would accumulate.
                const float error = juce::jlimit(-2.0f * lsb, 2.0f * lsb, sample - rounded);
                ditherError[c] = 1.5f * error - 0.5f * ditherErrorPrev[c];
                ditherErrorPrev[c] = error;
            }
            buffer.setSample(c, i, juce::jlimit(low, high, rounded));
        }
    }
}

void M4NUMasterChannelAudioProcessor::restorePresetOrigin(const juce::String& id)
{
    if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(parameters.getParameter(id)))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(parameter->convertTo0to1(presetOriginValue(id)));
        parameter->endChangeGesture();
    }
}

juce::AudioProcessorParameter* M4NUMasterChannelAudioProcessor::getBypassParameter() const
{
    return parameters.getParameter("globalBypass");
}

void M4NUMasterChannelAudioProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // The default implementation would drop the reported latency and shift the audio in time.
    hostBypassCall = true;
    processBlock(buffer, midi);
    hostBypassCall = false;
}

void M4NUMasterChannelAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
   #if JUCE_WINDOWS
    const ScopedFloatingPointExceptionMask floatingPointMask;
   #endif
    juce::ScopedNoDenormals noDenormals;
    const int channels = juce::jmin(2, buffer.getNumChannels());
    const int samples = buffer.getNumSamples();
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear(c, 0, samples);
    if (channels == 0 || samples == 0 || currentSampleRate <= 0.0 || oversampling == nullptr || clipOversampling == nullptr)
        return;
    for (int c = 0; c < channels; ++c)
    {
        auto* data = buffer.getWritePointer(c);
        for (int i = 0; i < samples; ++i)
            if (! std::isfinite(data[i]))
                data[i] = 0.0f;
    }
    if (preparedMaximumBlock > 0 && samples > preparedMaximumBlock)
    {
        int offset = 0;
        while (offset < samples)
        {
            const int chunk = juce::jmin(preparedMaximumBlock, samples - offset);
            float* pointers[2] {
                buffer.getWritePointer(0) + offset,
                buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) + offset : buffer.getWritePointer(0) + offset
            };
            juce::AudioBuffer<float> slice(pointers, channels, chunk);
            processBlock(slice, midi);
            offset += chunk;
        }
        return;
    }
    if (samples > inputMeterBuffer.getNumSamples() || samples > truePeakScratch.getNumSamples()
        || samples > compareScratch.getNumSamples())
        return;

    const float rmsCoef = std::exp(-1.0f / (0.30f * (float) currentSampleRate));
    const bool runAnalysis = ! isNonRealtime() && editorOpen.load(std::memory_order_relaxed);
    std::array<float, 2> inputPeaks {}, outputPeaks {};
    const int compareDelaySamples = juce::jlimit(1, bypassDelayCapacity - 1, juce::jmax(1, getLatencySamples()));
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
    const bool clipDeltaActive = live(Live::clipDelta) > 0.5f;
    const bool holdBypass = hostBypassCall || live(Live::globalBypass) > 0.5f;
    const bool deltaListen = ! holdBypass && live(Live::compareDelta) > 0.5f && ! clipDeltaActive;
    const bool matchBypass = live(Live::compareMatch) > 0.5f;
    const int monitorMode = (int) live(Live::monitorMode);
    if (monitorMode != lastMonitorMode)
    {
        lastMonitorMode = monitorMode;
        resetOutputAnalysis();
    }
    // Bypass keeps the chain and its meters running; only the input analyzer shows the untouched input.
    if (holdBypass && runAnalysis)
    {
        const auto* bypassLeft = buffer.getReadPointer(0);
        const auto* bypassRight = channels > 1 ? buffer.getReadPointer(1) : bypassLeft;
        for (int i = 0; i < samples; ++i)
            pushSpectrum(inputAnalyzer, spectrumDb, bypassLeft[i], bypassRight[i]);
    }

    // Coefficient targets follow the parameters once per block; Biquad::approach glides
    // toward them over about 8 ms, so no separate parameter smoothing is needed.
    bool eqBandEnabled[EqResponse::bandCount] {};
    int eqBandChannel[EqResponse::bandCount] {};
    for (int band = 0; band < EqResponse::bandCount; ++band)
    {
        eqBandEnabled[band] = eqBandOn[(size_t) band]->load(std::memory_order_relaxed) > 0.5f;
        eqBandChannel[band] = juce::jlimit(0, 2, (int) std::lround(eqBandMode[(size_t) band]->load(std::memory_order_relaxed)));
        const float frequency = eqBandFreq[(size_t) band]->load(std::memory_order_relaxed);
        const float gain = eqBandGain[(size_t) band]->load(std::memory_order_relaxed);
        const float q = eqBandQ[(size_t) band]->load(std::memory_order_relaxed);
        const int type = EqResponse::allowedType((int) std::lround(eqBandType[(size_t) band]->load(std::memory_order_relaxed)));
        if (type != eqLastType[(size_t) band]
            || frequency != eqLastFrequency[(size_t) band]
            || gain != eqLastGain[(size_t) band]
            || q != eqLastQ[(size_t) band])
        {
            eqBands[(size_t) band].setTargets(EqResponse::makeBand(type, currentSampleRate, frequency, q, gain));
            eqLastFrequency[(size_t) band] = frequency;
            eqLastGain[(size_t) band] = gain;
            eqLastQ[(size_t) band] = q;
            eqLastType[(size_t) band] = type;
        }
    }
    if (! eqPrimed)
    {
        for (auto& band : eqBands)
            band.snap();
        eqPrimed = true;
    }
    updateCompSidechain(live(Live::compScFreq));
    const bool sidechainHighpass = live(Live::compScFreq) > 20.5f;
    const double eqCoeffBlend = 1.0 - std::exp(-1.0 / (0.008 * currentSampleRate));

    const bool compOn = live(Live::compOn) > 0.5f;
    if (! compOn)
        compSidechain.reset();
    const bool eqOn = live(Live::eqModuleOn) > 0.5f;
    const bool satOn = live(Live::satOn) > 0.5f;
    const bool limiterOn = live(Live::limiterOn) > 0.5f;
    const bool imageOn = live(Live::imageOn) > 0.5f;
    const bool clipOn = live(Live::clipOn) > 0.5f;
    const float clipMaxReduction = juce::jlimit(0.5f, 2.0f, live(Live::clipMaxReduction));
    clipDriveSmoother.setTargetValue(juce::Decibels::decibelsToGain(live(Live::clipDrive)));
    clipMixSmoother.setTargetValue(live(Live::clipMix) * 0.01f);
    clipKneeSmoother.setTargetValue(live(Live::clipKnee));
    const bool limiterAutoRelease = live(Live::limiterAutoRelease) > 0.5f;
    const bool inputLinked = live(Live::inputLink) > 0.5f;
    const bool outputLinked = live(Live::outputLink) > 0.5f;
    const int satType = (int) live(Live::satType);
    compThresholdSmoother.setTargetValue(live(Live::compThreshold));
    compAttackSmoother.setTargetValue(live(Live::compAttack));
    compReleaseSmoother.setTargetValue(live(Live::compRelease));
    compRatioSmoother.setTargetValue(live(Live::compRatio));
    compKneeSmoother.setTargetValue(live(Live::compKnee));
    compParallelSmoother.setTargetValue(live(Live::compParallel) * 0.01f);
    compRmsBlendSmoother.setTargetValue(live(Live::compRmsBlend) * 0.01f);
    compMakeupSmoother.setTargetValue(live(Live::compMakeup));
    compAutoMakeupSmoother.setTargetValue(live(Live::compAutoMakeup) * 0.01f);
    satDriveSmoother.setTargetValue(juce::Decibels::decibelsToGain(live(Live::satDrive)));
    satToneSmoother.setTargetValue(live(Live::satTone));
    satMixSmoother.setTargetValue(live(Live::satMix) * 0.01f);
    const float inputTargetL = juce::Decibels::decibelsToGain(live(Live::inputGain));
    const float inputTargetR = juce::Decibels::decibelsToGain(live(Live::inputGainRight));
    inputGainSmoother.setTargetValue(inputTargetL);
    inputGainRightSmoother.setTargetValue(inputLinked ? inputTargetL : inputTargetR);
    const float outputTargetL = juce::Decibels::decibelsToGain(live(Live::outputLevel));
    const float outputTargetR = juce::Decibels::decibelsToGain(live(Live::outputGainRight));
    outputLevelSmoother.setTargetValue(outputTargetL);
    outputGainRightSmoother.setTargetValue(outputLinked ? outputTargetL : outputTargetR);
    limiterCeilingSmoother.setTargetValue(live(Live::limiterCeiling));
    limiterAttackSmoother.setTargetValue(live(Live::limiterAttack));
    limiterReleaseSmoother.setTargetValue(live(Live::limiterRelease));
    imageWidthSmoother.setTargetValue(live(Live::imageWidth));
    imageBassSmoother.setTargetValue(live(Live::imageBass));
    imageFreqSmoother.setTargetValue(live(Live::imageFreq));
    imageBalanceSmoother.setTargetValue(live(Live::imageBalance));
    imageLowWidthSmoother.setTargetValue(live(Live::imageLowWidth));
    imageMidWidthSmoother.setTargetValue(live(Live::imageMidWidth));
    imageHighWidthSmoother.setTargetValue(live(Live::imageHighWidth));
    imageLowXoverSmoother.setTargetValue(live(Live::imageLowXover));
    imageHighXoverSmoother.setTargetValue(live(Live::imageHighXover));
    limiterLinkSmoother.setTargetValue(live(Live::limiterLink) * 0.01f);
    clipTransientSmoother.setTargetValue(live(Live::clipTransient) * 0.01f);
    clipSustainSmoother.setTargetValue(live(Live::clipSustain) * 0.01f);

    const float compAttackMs = juce::jmax(0.1f, compAttackSmoother.skip(samples));
    const float compReleaseMs = juce::jmax(5.0f, compReleaseSmoother.skip(samples));
    float maxReduction = 0.0f;
    // Detector and gain are each smoothed with the attack. Scaling both stages makes the reduction
    // reach 63 % after the time shown on the dial.
    constexpr float compAttackStageScale = 0.44f;
    const float compAttack = std::exp(-1.0f / (compAttackMs * compAttackStageScale * 0.001f * (float) currentSampleRate));
    const float compSustainAttack = 1.0f - std::exp(-1.0f / (0.080f * (float) currentSampleRate));
    const float compSustainRelease = std::exp(-1.0f / (compReleaseMs * 0.001f * (float) currentSampleRate));
    const float rmsAttack = std::exp(-1.0f / (juce::jmax(8.0f, compAttackMs * compAttackStageScale * 1.8f) * 0.001f * (float) currentSampleRate));
    const float rmsRelease = std::exp(-1.0f / (compReleaseMs * 1.35f * 0.001f * (float) currentSampleRate));
    const float autoMakeupAttackCoef = std::exp(-1.0f / (0.20f * (float) currentSampleRate));
    const float autoMakeupReleaseCoef = std::exp(-1.0f / (2.0f * (float) currentSampleRate));
    float cachedReleaseMs = -1.0f;
    float cachedReleaseCoef = 0.0f;
    float cachedGainReleaseCoef = 0.0f;
    const float correlationCoef = std::exp(-1.0f / (0.30f * (float) currentSampleRate));
    float blockInputCorrelation = inputCorrelation.load(std::memory_order_relaxed);

    // Input gain, then the mastering chain: EQ, compressor, saturation, stereo image, clipper, limiter.
    for (int i = 0; i < samples; ++i)
    {
        std::array<float, 2> frame {};
        const float compThresholdDb = compThresholdSmoother.getNextValue();
        const float ratio = juce::jmax(1.0f, compRatioSmoother.getNextValue());
        const float compKneeDb = juce::jlimit(0.0f, 18.0f, compKneeSmoother.getNextValue());
        const float compParallel = juce::jlimit(0.0f, 1.0f, compParallelSmoother.getNextValue());
        const float compRmsBlend = juce::jlimit(0.0f, 1.0f, compRmsBlendSmoother.getNextValue());
        const float manualMakeupDb = juce::jlimit(0.0f, 18.0f, compMakeupSmoother.getNextValue());
        const float autoMakeupAmount = juce::jlimit(0.0f, 1.0f, compAutoMakeupSmoother.getNextValue());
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
            pushSpectrum(inputAnalyzer, spectrumDb, frame[0], channels > 1 ? frame[1] : frame[0]);
        if (channels > 1)
            blockInputCorrelation = followCorrelation(inputCorrLR, inputCorrLL, inputCorrRR,
                frame[0], frame[1], correlationCoef);

        for (auto& band : eqBands)
            if (! band.settled())
                band.approach(eqCoeffBlend);
        if (eqOn)
        {
            if (channels < 2)
            {
                for (int band = 0; band < EqResponse::bandCount; ++band)
                    if (eqBandEnabled[band] && eqBandChannel[band] != 2)
                        frame[0] = eqBands[(size_t) band].process(frame[0], 0);
            }
            else
            {
                float left = frame[0];
                float right = frame[1];
                for (int band = 0; band < EqResponse::bandCount; ++band)
                {
                    if (! eqBandEnabled[band])
                        continue;
                    auto& filter = eqBands[(size_t) band];
                    if (eqBandChannel[band] == 0)
                    {
                        left = filter.process(left, 0);
                        right = filter.process(right, 1);
                    }
                    else
                    {
                        float mid = 0.5f * (left + right);
                        float side = 0.5f * (left - right);
                        if (eqBandChannel[band] == 1)
                            mid = filter.process(mid, 0);
                        else
                            side = filter.process(side, 1);
                        left = mid + side;
                        right = mid - side;
                    }
                }
                frame[0] = left;
                frame[1] = right;
            }
        }

        float reduction = 0.0f;
        float releaseMsNow = compReleaseMs;
        if (compOn)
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
            const float peakDetector = juce::jmax(compressorPeakEnvelope, rmsAsPeak * 0.90f);
            const float detector = peakDetector + (rmsAsPeak - peakDetector) * compRmsBlend;

            const float detectorDb = juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, detector));
            const float overThreshold = detectorDb - compThresholdDb;
            const float slope = 1.0f - 1.0f / ratio;
            if (compKneeDb <= 1.0e-4f)
                reduction = overThreshold > 0.0f ? overThreshold * slope : 0.0f;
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
        else
        {
            compressorSustain *= 0.995f;
        }

        const float reductionFollow = reduction > compressorAverageReductionDb ? autoMakeupAttackCoef : autoMakeupReleaseCoef;
        compressorAverageReductionDb = reductionFollow * compressorAverageReductionDb + (1.0f - reductionFollow) * reduction;
        const float autoMakeupDb = juce::jlimit(0.0f, 9.0f, compressorAverageReductionDb * 0.75f) * autoMakeupAmount;
        const float makeupGain = compOn ? juce::Decibels::decibelsToGain(manualMakeupDb + autoMakeupDb) : 1.0f;
        const float targetGain = compOn ? juce::Decibels::decibelsToGain(-reduction) : 1.0f;
        if (cachedReleaseMs < 0.0f)
        {
            cachedReleaseMs = releaseMsNow;
            cachedGainReleaseCoef = std::exp(-1.0f / (juce::jmax(5.0f, releaseMsNow) * 0.001f * (float) currentSampleRate));
        }
        const float gainCoef = targetGain < compressorGain ? compAttack : cachedGainReleaseCoef;
        compressorGain = gainCoef * compressorGain + (1.0f - gainCoef) * targetGain;
        if (targetGain >= 0.999999f && compressorGain > 0.9999f)
            compressorGain = 1.0f;
        const float appliedReduction = compressorGain < 0.999999f
            ? -juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, compressorGain)) : 0.0f;
        maxReduction = juce::jmax(maxReduction, appliedReduction);

        const int compressorRead = (compressorDelayWrite + compressorDelayCapacity - compressorLookaheadSamples) % compressorDelayCapacity;
        for (int c = 0; c < channels; ++c)
        {
            const float delayed = compressorDelay[(size_t) c][(size_t) compressorRead];
            compressorDelay[(size_t) c][(size_t) compressorDelayWrite] = frame[(size_t) c];
            const float wetGain = compressorGain * makeupGain;
            frame[(size_t) c] = delayed * (1.0f + (wetGain - 1.0f) * compParallel);
        }
        compressorDelayWrite = (compressorDelayWrite + 1) % compressorDelayCapacity;

        for (int c = 0; c < channels; ++c)
            buffer.getWritePointer(c)[i] = frame[(size_t)c];
    }

    auto baseBlock = juce::dsp::AudioBlock<float>(buffer.getArrayOfWritePointers(), (size_t) channels, (size_t) samples);
    auto highRateBlock = oversampling->processSamplesUp(baseBlock);
    const float oversampledRate = (float) currentSampleRate * (float) chainOversamplingFactor;
    // Update LR4 coefficients once per host block from 50 ms-smoothed crossover values.
    // The upper crossover is constrained to remain at least 1.5x above the lower one.
    const float lowXover = juce::jlimit(60.0f, 600.0f, imageLowXoverSmoother.skip(samples));
    const float highXover = juce::jlimit(juce::jmax(800.0f, lowXover * 1.5f),
        juce::jmin(10000.0f, (float) currentSampleRate * 3.8f), imageHighXoverSmoother.skip(samples));
    if (std::abs(lowXover - imageLowXoverHz) >= 0.5f)
    {
        imageLowXoverHz = lowXover;
        configureLr4Split(lowXover, oversampledRate, imageSplitLowLp, imageSplitLowHp, &imageMidLowAllpass);
    }
    if (std::abs(highXover - imageHighXoverHz) >= 0.5f)
    {
        imageHighXoverHz = highXover;
        configureLr4Split(highXover, oversampledRate, imageSplitHighLp, imageSplitHighHp, &imageSplitLowAllpass);
        configureLr4Split(highXover, oversampledRate, imageSplitHighLp, imageSplitHighHp, &imageMidHighAllpass);
    }
    const bool keepsMidPhase = dspEngineVersion() >= 4;
    const auto onePole = [oversampledRate](float hz)
        { return 1.0 - std::exp(-juce::MathConstants<double>::twoPi * hz / oversampledRate); };
    const double sideLowAlpha = onePole(lowXover), sideHighAlpha = onePole(highXover);
    const double sideG = std::tan(juce::MathConstants<double>::pi
        * juce::jlimit(40.0f, 250.0f, imageFreqSmoother.getCurrentValue()) / oversampledRate);
    const double sideK = juce::MathConstants<double>::sqrt2;
    const double sideA1 = 1.0 / (1.0 + sideG * (sideG + sideK)), sideA2 = sideG * sideA1, sideA3 = sideG * sideA2;
    const bool imageCorrProtect = live(Live::imageCorrProtect) > 0.5f;
    // Width and balance need no filters. The splits, and the phase rotation they bring to the
    // whole signal, only fade in when bass mono or a band width is actually used.
    const auto awayFromUnity = [](float percent) { return std::abs(percent - 100.0f) > 0.05f; };
    const float imageSplitTarget = live(Live::imageBass) > 0.05f || awayFromUnity(live(Live::imageLowWidth))
        || awayFromUnity(live(Live::imageMidWidth)) || awayFromUnity(live(Live::imageHighWidth)) ? 1.0f : 0.0f;
    const float imageSplitStep = 1.0f / (0.030f * oversampledRate);
    const float imageCorrPowerCoef = std::exp(-1.0f / (0.050f * oversampledRate));
    const float imageCorrAttack = 1.0f - std::exp(-1.0f / (0.010f * oversampledRate));
    const float imageCorrRelease = 1.0f - std::exp(-1.0f / (0.100f * oversampledRate));
    float satToneHz = satToneSmoother.getCurrentValue();
    float toneAlpha = std::exp(-juce::MathConstants<float>::twoPi * satToneHz / oversampledRate);
    float ceilingDb = limiterCeilingSmoother.getCurrentValue();
    const float limiterAttackMs = juce::jmax(0.0f, limiterAttackSmoother.skip(samples));
    float limiterReleaseMs = limiterAutoRelease
        ? 80.0f
        : juce::jmax(10.0f, limiterReleaseSmoother.getCurrentValue());
    float limiterLink = juce::jlimit(0.0f, 1.0f, limiterLinkSmoother.getCurrentValue());
    float outputCeiling = juce::Decibels::decibelsToGain(ceilingDb);
    // Audio always leaves after limiterDelaySamples. The detector reads the same delay line
    // delaySamples earlier, so the attack only moves the start of the reduction.
    const int limiterDelaySamples = juce::jlimit(1, limiterDelayCapacity - 2,
        (int) std::lround(limiterLookaheadMs * 0.001 * (double) oversampledRate));
    // The bass stage works on the first few milliseconds of the same delay line, so it adds no
    // latency. The peak detector has to stay behind it. Sessions from older engines skip it.
    const bool bassStage = limiterOn && dspEngineVersion() >= 4;
    const int bassLookahead = bassStage ? (int) std::lround(limiterBassLookaheadMs * 0.001 * (double) oversampledRate) : 0;
    const int delaySamples = juce::jlimit(1, limiterDelaySamples - bassLookahead,
        (int) std::lround(juce::jmax(0.5f, limiterAttackMs) * 0.001 * (double) oversampledRate));
    constexpr int limiterMask = limiterDelayCapacity - 1;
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
        const int oldest = index - delaySamples;
        while (count > 0 && limiterMaxIndex[(size_t) channel][(size_t) head] < oldest)
        {
            head = (head + 1) & limiterMask;
            --count;
        }
        const int peakIndex = limiterMaxIndex[(size_t) channel][(size_t) head];
        return limiterDetector[(size_t) channel][(size_t) (peakIndex & limiterMask)];
    };
    if (delaySamples != limiterWindowSamples)
    {
        // Refill the peak window from the delay line so no peak is missed while the attack moves.
        limiterWindowSamples = delaySamples;
        limiterSampleIndex = 0;
        for (int c = 0; c < 2; ++c)
            limiterMaxHead[c] = limiterMaxTail[c] = limiterMaxCount[c] = 0;
        for (int n = 0; n < delaySamples; ++n)
        {
            ++limiterSampleIndex;
            const int slot = (limiterDelayWrite - limiterDelaySamples + n) & limiterMask;
            float peaks[2] {};
            for (int c = 0; c < channels; ++c)
                peaks[c] = std::abs(limiterDelay[(size_t) c][(size_t) slot]);
            const float linked = juce::jmax(peaks[0], peaks[1]);
            for (int c = 0; c < channels; ++c)
                windowPeak(c, linked * limiterLink + peaks[c] * (1.0f - limiterLink));
        }
    }
    const int reportedLatency = chainLatencySamples();
    if (reportedLatency != getLatencySamples())
        pendingHostLatency.store(reportedLatency, std::memory_order_release);
    const float limiterAttackCoef = std::exp(std::log(0.02f) / (float) delaySamples);
    const float sustainAttack = 1.0f - std::exp(-1.0f / (0.090f * oversampledRate));
    float sustainRelease = std::exp(-1.0f / (limiterReleaseMs * 0.001f * oversampledRate));
    const float slowLevelCoef = std::exp(-1.0f / (0.080f * oversampledRate));
    constexpr float bassStageHz = 200.0f;
    const float bassAlpha = 1.0f - std::exp(-juce::MathConstants<float>::twoPi * bassStageHz / oversampledRate);
    const float bassAttack = 1.0f - std::exp(std::log(0.02f) / (float) juce::jmax(1, bassLookahead));
    const float bassRelease = std::exp(-1.0f / (0.120f * oversampledRate));
    const int bassHoldSamples = bassLookahead + (int) std::lround(0.012 * (double) oversampledRate);
    // A full split would free the highs completely but thin out the kick.
    constexpr float bassAmount = 0.4f;
    if (! bassStage)
        resetLimiterBass();
    // Engine 4 no longer slows down with depth, so pushing harder does not get quieter.
    const float limiterDepthStretch = dspEngineVersion() >= 4 ? 0.0f : 0.45f;
    const float dcCoef = std::exp(-juce::MathConstants<float>::twoPi * 15.0f / oversampledRate);
    const float satPowerAttack = std::exp(-1.0f / (0.280f * oversampledRate));
    const float satPowerRelease = std::exp(-1.0f / (0.900f * oversampledRate));
    const float satCompSmoothing = 1.0f - std::exp(-1.0f / (0.450f * oversampledRate));
    float satDrive = satDriveSmoother.getCurrentValue();
    float satMix = satMixSmoother.getCurrentValue();
    float outputGainL = outputLevelSmoother.getCurrentValue();
    float outputGainR = outputGainRightSmoother.getCurrentValue();
    float imageWidth = imageWidthSmoother.getCurrentValue();
    float imageBass = imageBassSmoother.getCurrentValue();
    float imageFreq = imageFreqSmoother.getCurrentValue();
    float imageBalance = imageBalanceSmoother.getCurrentValue();
    float imageLowWidth = imageLowWidthSmoother.getCurrentValue();
    float imageMidWidth = imageMidWidthSmoother.getCurrentValue();
    float imageHighWidth = imageHighWidthSmoother.getCurrentValue();
    float imageBalanceGainL = 1.0f;
    float imageBalanceGainR = 1.0f;
    float satPeak = 0.0f;
    float imagePeak = 0.0f;
    const float satMaximumCompensation = juce::Decibels::decibelsToGain(6.0f);
    std::array<float, 2> lowestLimiterGain { 1.0f, 1.0f };
    float cachedLimiterReleaseMs[2] { -1.0f, -1.0f };
    float cachedLimiterReleaseCoef[2] { 0.0f, 0.0f };
    float cachedAutoReleaseMs = -1.0f;

    // Host-rate smoothers advance once per host sample, i.e. every chainOversamplingFactor high-rate samples.
    constexpr size_t hostSampleMask = (size_t) chainOversamplingFactor - 1;
    for (size_t i = 0; i < highRateBlock.getNumSamples(); ++i)
    {
        if ((i & hostSampleMask) == 0u)
        {
            satDrive = satDriveSmoother.getNextValue();
            satMix = satMixSmoother.getNextValue();
            satToneHz = satToneSmoother.getNextValue();
            toneAlpha = std::exp(-juce::MathConstants<float>::twoPi * satToneHz / oversampledRate);
            outputGainL = outputLevelSmoother.getNextValue();
            outputGainR = outputGainRightSmoother.getNextValue();
            ceilingDb = limiterCeilingSmoother.getNextValue();
            outputCeiling = juce::Decibels::decibelsToGain(ceilingDb);
            const size_t ceilingIndex = i / (size_t) chainOversamplingFactor;
            if (ceilingIndex < ceilingTrace.size())
                ceilingTrace[ceilingIndex] = outputCeiling;
            imageWidth = imageWidthSmoother.getNextValue();
            imageBass = imageBassSmoother.getNextValue();
            imageFreq = imageFreqSmoother.getNextValue();
            imageBalance = imageBalanceSmoother.getNextValue();
            imageLowWidth = imageLowWidthSmoother.getNextValue();
            imageMidWidth = imageMidWidthSmoother.getNextValue();
            imageHighWidth = imageHighWidthSmoother.getNextValue();
            const float balanceDb = juce::jlimit(-6.0f, 6.0f, imageBalance);
            imageBalanceGainL = juce::Decibels::decibelsToGain(balanceDb > 0.0f ? -balanceDb : 0.0f);
            imageBalanceGainR = juce::Decibels::decibelsToGain(balanceDb < 0.0f ? balanceDb : 0.0f);
        }
        std::array<float, 2> shapedFrame {};
        double saturationInputFramePower = 0.0, saturationOutputFramePower = 0.0;
        for (int c = 0; c < channels; ++c)
        {
            const float input = highRateBlock.getSample((size_t)c, (int)i);
            float shaped = input;
            if (satOn && satMix > 0.0001f)
            {
                satToneLowpass[c] = toneAlpha * satToneLowpass[c] + (1.0f - toneAlpha) * input;
                const float bright = input - satToneLowpass[c];
                const float low = satToneLowpass[c];
                const float wet = saturateMode(satType, low, bright, satDrive, satLowMemory[c], satHighMemory[c],
                    satLowMemoryPrev[c], satHighMemoryPrev[c], satLowHistory[c], satHighHistory[c], dspEngineVersion());
                const float blocked = wet - dcBlockX[c] + dcCoef * dcBlockY[c];
                dcBlockX[c] = wet;
                dcBlockY[c] = blocked;
                shaped = input * (1.0f - satMix) + blocked * satMix;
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
        const float satCompTarget = satOn && satMix > 0.0001f && saturationOutputPower > 1.0e-8f
            ? juce::jlimit(1.0f / satMaximumCompensation, satMaximumCompensation,
                std::sqrt(saturationInputPower / saturationOutputPower))
            : 1.0f;
        saturationCompLinear += (satCompTarget - saturationCompLinear) * satCompSmoothing;

        for (int c = 0; c < channels; ++c)
            shapedFrame[(size_t)c] *= saturationCompLinear * (c == 0 ? outputGainL : outputGainR);
        if (imageOn && channels > 1)
        {
            const float width = juce::jlimit(0.0f, 2.0f, imageWidth * 0.01f);
            const float bassAmount = juce::jlimit(0.0f, 1.0f, imageBass * 0.01f);
            float left = shapedFrame[0];
            float right = shapedFrame[1];
            float mid = 0.5f * (left + right);
            const float inputSide = 0.5f * (left - right);
            if (! keepsMidPhase)
                updateImageBassFilter(imageFreq, oversampledRate);
            float side;
            if (keepsMidPhase)
            {
                // The mid stays untouched, so kick and snare keep their shape. The width bands add
                // up to the exact side signal, and bass mono is a plain high-pass on the side.
                const double v3 = inputSide - imageSideBass[1];
                const double v1 = sideA1 * imageSideBass[0] + sideA2 * v3;
                const double v2 = imageSideBass[1] + sideA2 * imageSideBass[0] + sideA3 * v3;
                imageSideBass[0] = 2.0 * v1 - imageSideBass[0];
                imageSideBass[1] = 2.0 * v2 - imageSideBass[1];
                const double baseSide = inputSide - (sideK * v1 + v2) * (double) bassAmount;
                imageSideLow += (baseSide - imageSideLow) * sideLowAlpha;
                imageSideHigh += (baseSide - imageSideHigh) * sideHighAlpha;
                const double lowGain = imageLowWidth * 0.01 - 1.0, midGain = imageMidWidth * 0.01 - 1.0,
                    highGain = imageHighWidth * 0.01 - 1.0;
                side = (float) (baseSide + imageSideLow * lowGain + (imageSideHigh - imageSideLow) * midGain
                    + (baseSide - imageSideHigh) * highGain) * width;
            }
            else
            {
                const double bassLow = imageBassLowFilter.process(inputSide);
                const double bassHigh = imageBassHighFilter.process(inputSide);
                const double baseSide = bassHigh + bassLow * (1.0 - (double) bassAmount);

                // Complementary LR4 splits form three phase-coherent width bands.
                // The low branch receives the upper-crossover all-pass to match the
                // additional phase rotation on the cascaded mid/high branches.
                const double lowRaw = imageSplitLowLp.process(baseSide);
                const double highPassedLow = imageSplitLowHp.process(baseSide);
                const double midBand = imageSplitHighLp.process(highPassedLow);
                const double highBand = imageSplitHighHp.process(highPassedLow);
                const double lowBand = imageSplitLowAllpass.process(lowRaw);
                const float splitSide = (float) (lowBand * (imageLowWidth * 0.01f)
                    + midBand * (imageMidWidth * 0.01f) + highBand * (imageHighWidth * 0.01f));
                // Side is rotated by all three crossovers, so mid must be too: otherwise L/R do
                // not recombine and hard-panned sounds move to the other channel.
                const float splitMid = (float) imageMidHighAllpass.process(
                    imageMidLowAllpass.process(imageMidBassAllpass.process(mid)));
                imageSplitBlend = imageSplitTarget > imageSplitBlend
                    ? juce::jmin(imageSplitTarget, imageSplitBlend + imageSplitStep)
                    : juce::jmax(imageSplitTarget, imageSplitBlend - imageSplitStep);
                mid += (splitMid - mid) * imageSplitBlend;
                side = (inputSide + (splitSide - inputSide) * imageSplitBlend) * width;
            }
            if (imageCorrProtect)
            {
                imageCorrMidPower = imageCorrPowerCoef * imageCorrMidPower + (1.0f - imageCorrPowerCoef) * mid * mid;
                imageCorrSidePower = imageCorrPowerCoef * imageCorrSidePower + (1.0f - imageCorrPowerCoef) * side * side;
                const float safeSide = std::sqrt(juce::jmax(0.0f, imageCorrMidPower));
                const float target = imageCorrSidePower > imageCorrMidPower && imageCorrSidePower > 1.0e-10f
                    ? juce::jlimit(0.0f, 1.0f, safeSide / std::sqrt(imageCorrSidePower)) : 1.0f;
                const float gainCoef = target < imageCorrGain ? imageCorrAttack : imageCorrRelease;
                imageCorrGain += (target - imageCorrGain) * gainCoef;
                side *= imageCorrGain;
            }
            else
            {
                imageCorrMidPower *= 0.999f;
                imageCorrSidePower *= 0.999f;
                imageCorrGain += (1.0f - imageCorrGain) * 0.001f;
            }
            left = mid + side;
            right = mid - side;
            left *= imageBalanceGainL;
            right *= imageBalanceGainR;
            const float changed = std::abs(left - shapedFrame[0]) + std::abs(right - shapedFrame[1]);
            if (changed > 1.0e-5f)
                imagePeak = juce::jmax(imagePeak, juce::jmax(std::abs(left), std::abs(right)));
            shapedFrame[0] = left;
            shapedFrame[1] = right;
        }
        for (int c = 0; c < channels; ++c)
            highRateBlock.setSample((size_t) c, (int) i, shapedFrame[(size_t) c]);
    }

    const float clipTransientAmount = juce::jlimit(0.0f, 2.0f, clipTransientSmoother.skip(samples));
    const float clipSustainAmount = juce::jlimit(0.0f, 2.0f, clipSustainSmoother.skip(samples));
    const float clipDrive = juce::jlimit(1.0f, 3.9811f, clipDriveSmoother.skip(samples));
    const float clipMix = juce::jlimit(0.0f, 1.0f, clipMixSmoother.skip(samples));
    const float clipKnee = juce::jlimit(0.02f, 0.80f, clipKneeSmoother.skip(samples));
    const bool clipDelta = live(Live::clipDelta) > 0.5f;
    if (dspEngineVersion() >= 4)
    {
        // Drive is real gain into the clipper, and the clipper may take part of it off each peak.
        // The limiter only gets what is left.
        const float driveTarget = clipOn ? clipDrive : 1.0f;
        const int highRateSamples = (int) highRateBlock.getNumSamples();
        if (clipInputGain != 1.0f || driveTarget != 1.0f)
        {
            const float step = (driveTarget - clipInputGain) / (float) highRateSamples;
            for (int c = 0; c < channels; ++c)
            {
                auto* data = highRateBlock.getChannelPointer((size_t) c);
                for (int n = 0; n < highRateSamples; ++n)
                    data[n] *= clipInputGain + step * (float) (n + 1);
            }
            clipInputGain = driveTarget;
        }
        const float clipDepth = juce::jmin(6.0f, clipMaxReduction + 0.4f * juce::Decibels::gainToDecibels(clipDrive));
        processClipper(highRateBlock, channels, ceilingDb, clipDepth, clipOn, clipTransientAmount, clipSustainAmount, 1.0f, clipMix, clipKnee, clipDelta);
    }
    else
        processClipper(highRateBlock, channels, ceilingDb, clipMaxReduction, clipOn, clipTransientAmount, clipSustainAmount, clipDrive, clipMix, clipKnee, clipDelta);

    for (size_t i = 0; i < highRateBlock.getNumSamples(); ++i)
    {
        if (limiterSampleIndex > 1000000000)
        {
            const int shift = limiterSampleIndex - delaySamples - 2;
            limiterSampleIndex -= shift;
            for (int c = 0; c < 2; ++c)
                for (int n = 0; n < limiterMaxCount[c]; ++n)
                {
                    const int slot = (limiterMaxHead[c] + n) & limiterMask;
                    limiterMaxIndex[(size_t) c][(size_t) slot] -= shift;
                }
        }
        ++limiterSampleIndex;
        if ((i & hostSampleMask) == 0u)
        {
            const size_t ceilingIndex = i / (size_t) chainOversamplingFactor;
            if (ceilingIndex < ceilingTrace.size())
                outputCeiling = ceilingTrace[ceilingIndex];
            ceilingDb = juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, outputCeiling));
            const float manualReleaseMs = juce::jmax(10.0f, limiterReleaseSmoother.getNextValue());
            if (! limiterAutoRelease)
                limiterReleaseMs = manualReleaseMs;
            limiterLink = juce::jlimit(0.0f, 1.0f, limiterLinkSmoother.getNextValue());
            sustainRelease = std::exp(-1.0f / (limiterReleaseMs * 0.001f * oversampledRate));
        }
        if (limiterAutoRelease)
        {
            const float sustainNow = juce::jmax(limiterSustain[0], limiterSustain[1]);
            limiterReleaseMs = autoReleaseBaseMs() + autoReleaseRangeMs() * sustainNow;
            if (std::abs(limiterReleaseMs - cachedAutoReleaseMs) > 0.5f)
            {
                cachedAutoReleaseMs = limiterReleaseMs;
                sustainRelease = std::exp(-1.0f / (limiterReleaseMs * 0.001f * oversampledRate));
            }
        }
        float linkedPeak = 0.0f;
        std::array<float, 2> channelPeak {};
        const int detectorIndex = (limiterDelayWrite - limiterDelaySamples + delaySamples) & limiterMask;
        for (int c = 0; c < channels; ++c)
            limiterDelay[(size_t) c][(size_t) limiterDelayWrite] = highRateBlock.getSample((size_t) c, (int) i);
        if (bassStage)
        {
            // How much of the low band has to go for this sample to meet the ceiling. Peaks that
            // are not mainly bass are left to the limiter.
            float needed = 0.0f;
            for (int c = 0; c < channels; ++c)
            {
                const float input = limiterDelay[(size_t) c][(size_t) limiterDelayWrite];
                limiterBassDetector[c] += (input - limiterBassDetector[c]) * bassAlpha;
                const float magnitude = std::abs(input);
                const float low = input >= 0.0f ? limiterBassDetector[c] : -limiterBassDetector[c];
                if (magnitude > outputCeiling && low > 0.3f * magnitude)
                {
                    const float dominance = juce::jmin(1.0f, (low / magnitude - 0.3f) / 0.3f);
                    needed = juce::jmax(needed, juce::jmin(0.9f, (magnitude - outputCeiling) / low) * dominance);
                }
            }
            needed *= bassAmount;
            if (needed >= limiterBassHeld)
            {
                limiterBassHeld = needed;
                limiterBassHold = bassHoldSamples;
            }
            else if (limiterBassHold > 0)
                --limiterBassHold;
            else
                limiterBassHeld = needed + (limiterBassHeld - needed) * bassRelease;
            limiterBassCut += (limiterBassHeld - limiterBassCut) * bassAttack;
            if (limiterBassCut < 1.0e-5f)
                limiterBassCut = 0.0f;
            const int slot = (limiterDelayWrite - bassLookahead) & limiterMask;
            for (int c = 0; c < channels; ++c)
            {
                auto& sample = limiterDelay[(size_t) c][(size_t) slot];
                limiterBassLow[c] += (sample - limiterBassLow[c]) * bassAlpha;
                sample -= limiterBassCut * limiterBassLow[c];
            }
        }
        for (int c = 0; c < channels; ++c)
        {
            channelPeak[(size_t)c] = std::abs(limiterDelay[(size_t) c][(size_t) detectorIndex]);
            linkedPeak = juce::jmax(linkedPeak, channelPeak[(size_t)c]);
        }
        const int readIndex = (limiterDelayWrite - limiterDelaySamples) & limiterMask;
        for (int c = 0; c < channels; ++c)
        {
            const float delayed = limiterDelay[(size_t)c][(size_t) readIndex];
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
            const float slowMs = limiterReleaseMs * (1.0f + limiterDepthStretch * depth);
            const float releaseMsNow = fastMs + (slowMs - fastMs) * sustainBlend;
            if (std::abs(releaseMsNow - cachedLimiterReleaseMs[c]) > 0.5f)
            {
                cachedLimiterReleaseMs[c] = releaseMsNow;
                cachedLimiterReleaseCoef[c] = std::exp(-1.0f / (releaseMsNow * 0.001f * oversampledRate));
            }
            const float coef = limiterTarget < outputLimiterGain[c] ? limiterAttackCoef : cachedLimiterReleaseCoef[c];
            outputLimiterGain[c] = coef * outputLimiterGain[c] + (1.0f - coef) * limiterTarget;
            if (outputLimiterGain[c] > 0.9995f)
                outputLimiterGain[c] = 1.0f;
            const float limited = limiterOn ? delayed * outputLimiterGain[c] : delayed;
            if (! limiterOn)
                outputLimiterGain[c] = 1.0f;
            lowestLimiterGain[(size_t) c] = juce::jmin(lowestLimiterGain[(size_t) c], outputLimiterGain[c]);
            highRateBlock.setSample((size_t)c, (int)i, limited);
        }
        limiterDelayWrite = (limiterDelayWrite + 1) & (limiterDelayCapacity - 1);
    }
    oversampling->processSamplesDown(baseBlock);

    if (! limiterOn)
    {
        lowestLimiterGain[0] = lowestLimiterGain[1] = 1.0f;
        truePeakGain = 1.0f;
        resetTruePeakRamp();
        truePeakSustain = 0.0f;
    }

    const float truePeakGainMin = applyTruePeakLimit(buffer, channels, samples, outputCeiling, limiterOn,
        limiterReleaseMs, limiterAutoRelease);
    if (limiterOn)
    {
        lowestLimiterGain[0] = juce::jmin(lowestLimiterGain[0], truePeakGainMin);
        lowestLimiterGain[1] = juce::jmin(lowestLimiterGain[1], truePeakGainMin);
        const float holdGain = holdDeliveryCeiling(buffer, channels, samples, outputCeiling);
        lowestLimiterGain[0] = juce::jmin(lowestLimiterGain[0], holdGain);
        lowestLimiterGain[1] = juce::jmin(lowestLimiterGain[1], holdGain);
    }
    applyDither(buffer, channels, samples, outputCeiling, limiterOn);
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
    }
    else if (deltaListen)
    {
        // The dry signal gets the same input and output gain, so delta plays what the
        // processing changed and not the plain level difference.
        const float dryTarget[2] {
            inputGainSmoother.getCurrentValue() * outputLevelSmoother.getCurrentValue() * clipInputGain,
            inputGainRightSmoother.getCurrentValue() * outputGainRightSmoother.getCurrentValue() * clipInputGain
        };
        for (int c = 0; c < channels; ++c)
        {
            auto* data = buffer.getWritePointer(c);
            const float step = (dryTarget[c] - deltaDryGain[c]) / (float) samples;
            for (int i = 0; i < samples; ++i)
                data[i] -= compareScratch.getSample(c, i) * (deltaDryGain[c] + step * (float) (i + 1));
        }
    }
    deltaDryGain[0] = inputGainSmoother.getCurrentValue() * outputLevelSmoother.getCurrentValue() * clipInputGain;
    deltaDryGain[1] = inputGainRightSmoother.getCurrentValue() * outputGainRightSmoother.getCurrentValue() * clipInputGain;
    applyMonitor(buffer, channels, samples);
    bool outputWasBad = false;
    for (int c = 0; c < channels; ++c)
    {
        auto* data = buffer.getWritePointer(c);
        for (int i = 0; i < samples; ++i)
        {
            if (! std::isfinite(data[i]))
            {
                data[i] = 0.0f;
                outputWasBad = true;
            }
        }
    }
    if (outputWasBad)
        clearProcessingState();
    for (int c = 0; c < channels; ++c)
    {
        auto* data = buffer.getWritePointer(c);
        outputPeaks[(size_t) c] = 0.0f;
        for (int i = 0; i < samples; ++i)
            outputPeaks[(size_t) c] = juce::jmax(outputPeaks[(size_t) c], std::abs(data[i]));
    }
    if (runAnalysis && truePeakInputMeterOversampling != nullptr)
        inputTruePeakDb.store(juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, measureTruePeak(*truePeakInputMeterOversampling, inputMeterBuffer, channels, samples))), std::memory_order_relaxed);
    if (truePeakOutputMeterOversampling != nullptr)
        outputTruePeakDb.store(juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, measureTruePeak(*truePeakOutputMeterOversampling, buffer, channels, samples))), std::memory_order_relaxed);
    const float rawScaleL = 1.0f / juce::jmax(1.0e-3f, inputGainSmoother.getCurrentValue());
    const float rawScaleR = 1.0f / juce::jmax(1.0e-3f, inputGainRightSmoother.getCurrentValue());
    for (int i = 0; i < samples; ++i)
    {
        const float inL = kHighpassIn[0].processSample(kShelfIn[0].processSample(inputMeterBuffer.getSample(0, i)));
        const float inR = channels > 1 ? kHighpassIn[1].processSample(kShelfIn[1].processSample(inputMeterBuffer.getSample(1, i))) : inL;
        const float outL = kHighpassOut[0].processSample(kShelfOut[0].processSample(buffer.getSample(0, i)));
        const float outR = channels > 1 ? kHighpassOut[1].processSample(kShelfOut[1].processSample(buffer.getSample(1, i))) : outL;
        // K-weighting is linear, so dividing by the input gain yields the loudness before it.
        pushLoudness(inL, inR, outL, outR, inL * rawScaleL, inR * rawScaleR, channels);
    }

    if (runAnalysis)
    {
        const auto* outputLeft = buffer.getReadPointer(0);
        const auto* outputRight = channels > 1 ? buffer.getReadPointer(1) : outputLeft;
        for (int i = 0; i < samples; ++i)
            pushSpectrum(outputAnalyzer, outputSpectrumDb, outputLeft[i], outputRight[i]);
    }

    for (int c = 0; c < channels; ++c)
    {
        const auto* data = buffer.getReadPointer(c);
        for (int i = 0; i < samples; ++i)
            outputRmsPower[c] = rmsCoef * outputRmsPower[c] + (1.0f - rmsCoef) * data[i] * data[i];
        inputPeakDb[(size_t)c].store(juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, inputPeaks[(size_t)c])), std::memory_order_relaxed);
        outputPeakDb[(size_t)c].store(juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, outputPeaks[(size_t)c])), std::memory_order_relaxed);
        inputPeakHeld[(size_t) c].push(inputPeakDb[(size_t) c].load(std::memory_order_relaxed));
        outputPeakHeld[(size_t) c].push(outputPeakDb[(size_t) c].load(std::memory_order_relaxed));
        inputRmsDb[(size_t)c].store(juce::Decibels::gainToDecibels(std::sqrt(juce::jmax(1.0e-12f, inputRmsPower[c])), -60.0f), std::memory_order_relaxed);
        outputRmsDb[(size_t)c].store(juce::Decibels::gainToDecibels(std::sqrt(juce::jmax(1.0e-12f, outputRmsPower[c])), -60.0f), std::memory_order_relaxed);
        const float silent = holdBypass || outputPeaks[(size_t) c] < 1.0e-4f ? 0.0f
            : juce::jmin(0.0f, juce::Decibels::gainToDecibels(lowestLimiterGain[(size_t) c]));
        limiterReductionDb[(size_t)c].store(silent, std::memory_order_relaxed);
        limiterReductionHeld.push(-silent);
    }
    clipReductionDb.store(holdBypass ? 0.0f : clipBlockReduction, std::memory_order_relaxed);
    satActivity.store(satOn && satPeak > 0.002f ? juce::jlimit(0.0f, 1.0f, satPeak * 2.4f) : 0.0f, std::memory_order_relaxed);
    clipActivity.store(clipOn && clipBlockReduction < -0.05f
        ? juce::jlimit(0.0f, 1.0f, -clipBlockReduction / 1.5f) : 0.0f, std::memory_order_relaxed);
    imageActivity.store(imageOn && imagePeak > 0.002f ? juce::jlimit(0.0f, 1.0f, imagePeak * 2.4f) : 0.0f, std::memory_order_relaxed);
    inputTruePeakHeld.push(inputTruePeakDb.load(std::memory_order_relaxed));
    outputTruePeakHeld.push(outputTruePeakDb.load(std::memory_order_relaxed));
    if (channels < 2)
    {
        inputPeakHeld[1].push(inputPeakDb[0].load(std::memory_order_relaxed));
        outputPeakHeld[1].push(outputPeakDb[0].load(std::memory_order_relaxed));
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
    reductionDb.store(holdBypass ? 0.0f : maxReduction, std::memory_order_relaxed);
    compReductionHeld.push(holdBypass ? 0.0f : maxReduction);
    const float limiterHistoryPeak = juce::jmax(0.0f, -juce::jmin(
        limiterReductionDb[0].load(std::memory_order_relaxed),
        limiterReductionDb[1].load(std::memory_order_relaxed)));
    pushHistory(samples, holdBypass ? 0.0f : maxReduction, limiterHistoryPeak);

    // Only processed stereo output may steer Match. Bypass, delta and solo monitoring leave
    // their own signal in the 3 s window, so wait until it has been replaced.
    if (deltaListen || clipDeltaActive || holdBypass || monitorMode > 0)
        matchHoldSamples = shortSamples;
    else if (matchHoldSamples > 0)
        matchHoldSamples = juce::jmax(0, matchHoldSamples - samples);
    else if (loudnessFilled > 0)
    {
        const double rawMean = rawShortSum / (double) loudnessFilled;
        const double outMean = outputShortSum / (double) loudnessFilled;
        if (rawMean > 1.0e-6 && outMean > 1.0e-6)
        {
            const float targetDb = (float) juce::jlimit(-24.0, 24.0, 10.0 * std::log10(outMean / rawMean));
            const float currentDb = matchGainDb.load(std::memory_order_relaxed);
            const float follow = 1.0f - std::exp(-(float) samples / (0.128f * (float) currentSampleRate));
            matchGainDb.store(currentDb + (targetDb - currentDb) * follow, std::memory_order_relaxed);
        }
    }
}

void M4NUMasterChannelAudioProcessor::switchCompareSlot(int slot)
{
    slot = juce::jlimit(0, 1, slot);
    const juce::ScopedLock lock(compareLock);
    const int active = compareSlot.load();
    if (slot == active)
        return;
    auto& current = active == 0 ? compareSlotA : compareSlotB;
    auto& next = slot == 0 ? compareSlotA : compareSlotB;

    // Snapshot the complete active state (including activePreset) before switching.
    current = parameters.copyState();
    if (! next.isValid())
        next = current.createCopy();

    // replaceState updates APVTS parameters through its supported state restore path.
    // Mutating child properties one by one left the UI/host parameter values out of sync.
    parameters.replaceState(next.createCopy());
    compareSlot.store(slot);
}

void M4NUMasterChannelAudioProcessor::getStateInformation(juce::MemoryBlock& destination)
{
    // Hosts may call this from a non-message thread, so the stored banks are only read here.
    auto state = parameters.copyState();
    juce::ValueTree bankA, bankB;
    {
        const juce::ScopedLock lock(compareLock);
        const int active = compareSlot.load();
        state.setProperty("compareSlot", active, nullptr);
        bankA = active == 0 ? state.createCopy() : compareSlotA.createCopy();
        bankB = active == 1 ? state.createCopy() : compareSlotB.createCopy();
    }
    {
        const juce::ScopedLock lock(referenceLock);
        if (referencePath.isNotEmpty())
            state.setProperty("referencePath", referencePath, nullptr);
    }
    state.setProperty("engineVersion", dspEngineVersion(), nullptr);
    if (const int width = editorWidth.load(); width > 0)
        state.setProperty("editorWidth", width, nullptr);
    if (bankA.isValid())
    {
        bankA.setProperty("compareBank", "A", nullptr);
        state.appendChild(bankA, nullptr);
    }
    if (bankB.isValid())
    {
        bankB.setProperty("compareBank", "B", nullptr);
        state.appendChild(bankB, nullptr);
    }
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destination);
}

void M4NUMasterChannelAudioProcessor::setStateInformation(const void* data, int size)
{
    if (auto xml = getXmlFromBinary(data, size); xml != nullptr && xml->hasTagName(parameters.state.getType()))
    {
        auto state = juce::ValueTree::fromXml(*xml);
        juce::ValueTree bankA, bankB;
        for (int i = state.getNumChildren(); --i >= 0;)
        {
            auto child = state.getChild(i);
            const auto bank = child.getProperty("compareBank").toString();
            if (bank == "A" || bank == "B")
            {
                child.removeProperty("compareBank", nullptr);
                if (bank == "A")
                    bankA = child.createCopy();
                else
                    bankB = child.createCopy();
                state.removeChild(i, nullptr);
            }
        }
        const int storedSlot = juce::jlimit(0, 1, (int) state.getProperty("compareSlot", 0));
        state.removeProperty("compareSlot", nullptr);
        const auto storedReference = state.getProperty("referencePath").toString();
        state.removeProperty("referencePath", nullptr);
        sessionEngineVersion = state.hasProperty("engineVersion")
            ? (int) state.getProperty("engineVersion")
            : 0;
        state.removeProperty("engineVersion", nullptr);
        if (state.hasProperty("editorWidth"))
            editorWidth.store((int) state.getProperty("editorWidth"));
        state.removeProperty("editorWidth", nullptr);
        satLowMemory[0] = satLowMemory[1] = satHighMemory[0] = satHighMemory[1] = 0.0f;
        satLowMemoryPrev[0] = satLowMemoryPrev[1] = satHighMemoryPrev[0] = satHighMemoryPrev[1] = 0.0f;
        {
            const juce::ScopedLock lock(compareLock);
            parameters.replaceState(state);
            compareSlot.store(storedSlot);
            compareSlotA = bankA.isValid() ? bankA : parameters.copyState();
            compareSlotB = bankB.isValid() ? bankB : parameters.copyState();
        }

        // The session keeps its reference path even if the file is currently missing;
        // the analysis runs off the calling thread so session restore is not blocked.
        clearReference();
        if (storedReference.isNotEmpty())
        {
            const juce::File referenceFile(storedReference);
            {
                const juce::ScopedLock lock(referenceLock);
                referenceName = referenceFile.getFileNameWithoutExtension();
                referencePath = storedReference;
            }
            if (referenceLoader != nullptr)
                referenceLoader->request(referenceFile, true);
        }
        capturePresetOrigin();
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new M4NUMasterChannelAudioProcessor();
}
