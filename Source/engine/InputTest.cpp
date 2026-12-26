#include "InputTest.h"

#include <juce_dsp/juce_dsp.h>

void InputTest::process (const float* const* inputs, int numInputs, int offset, float* left, float* right, int numFrames) noexcept
{
    const int now = position.load(), count = juce::jmin (numFrames, (int) signal.size() - now);
    juce::FloatVectorOperations::clear (left, numFrames);
    juce::FloatVectorOperations::clear (right, numFrames);

    if (count <= 0)
        return;

    juce::FloatVectorOperations::copy (left, signal.data() + now, count);
    juce::FloatVectorOperations::copy (right, signal.data() + now, count);

    if (channel >= 0 && channel < numInputs && inputs[channel] != nullptr)
        juce::FloatVectorOperations::copy (recorded.data() + now, inputs[channel] + offset, count);

    position = now + count;
}

//==============================================================================
namespace LatencyTest
{
namespace
{
constexpr double lead = 0.3, interval = 0.8, sweepLength = 0.12;

int getStart (int pass, double rate)    { return juce::roundToInt ((lead + pass * interval) * rate); }

/** What small headphones and a voice microphone both can do. */
std::vector<float> makeSweep (double rate)
{
    constexpr double low = 400.0, high = 7000.0, level = 0.25;
    std::vector<float> sweep ((size_t) juce::roundToInt (sweepLength * rate));
    const double ratio = std::log (high / low);

    for (size_t i = 0; i < sweep.size(); ++i)
    {
        const double t = (double) i / (double) sweep.size();
        const double edge = juce::jmin (1.0, juce::jmin (t, 1.0 - t) * 8.0);
        const double fade = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * edge);
        sweep[i] = (float) (level * fade * std::sin (juce::MathConstants<double>::twoPi * low * sweepLength / ratio * (std::exp (t * ratio) - 1.0)));
    }

    return sweep;
}
}

std::vector<float> makeSignal (double rate)
{
    const auto sweep = makeSweep (rate);
    std::vector<float> signal ((size_t) getStart (passes, rate), 0.0f);

    for (int pass = 0; pass < passes; ++pass)
        std::copy (sweep.begin(), sweep.end(), signal.begin() + getStart (pass, rate));

    return signal;
}

Result evaluate (const std::vector<float>& recorded, double rate)
{
    Result result;

    if (recorded.empty() || rate <= 0.0)
        return result;

    const auto range = juce::FloatVectorOperations::findMinAndMax (recorded.data(), (int) recorded.size());

    if (juce::jmax (-range.getStart(), range.getEnd()) < 0.0003f) // -70 dB
        return result;

    const auto sweep = makeSweep (rate);
    const int length = getStart (1, rate) - getStart (0, rate), numLags = juce::roundToInt (longest * rate);
    const int order = juce::roundToInt (std::ceil (std::log2 ((double) length + (double) sweep.size())));
    juce::dsp::FFT fft (order);
    const auto size = (size_t) fft.getSize();
    std::vector<float> pattern (size * 2, 0.0f), data (size * 2);
    std::copy (sweep.begin(), sweep.end(), pattern.begin());
    fft.performRealOnlyForwardTransform (pattern.data());
    std::array<double, passes> found {};
    result.state = Result::State::notFound;

    for (int pass = 0; pass < passes; ++pass)
    {
        const int start = getStart (pass, rate), count = juce::jmin (length, (int) recorded.size() - start);

        if (count < length)
            return result;

        std::fill (data.begin(), data.end(), 0.0f);
        std::copy_n (recorded.begin() + start, count, data.begin());
        fft.performRealOnlyForwardTransform (data.data());

        for (size_t bin = 0; bin < size; ++bin)
        {
            const std::complex<float> x (data[bin * 2], data[bin * 2 + 1]), y (pattern[bin * 2], pattern[bin * 2 + 1]);
            const auto product = x * std::conj (y);
            data[bin * 2] = product.real();
            data[bin * 2 + 1] = product.imag();
        }

        fft.performRealOnlyInverseTransform (data.data());

        // A microphone may turn the polarity around.
        const auto get = [&] (int lag) { return (double) std::abs (data[(size_t) lag]); };
        int best = 1;

        for (int lag = 1; lag < numLags; ++lag)
            if (get (lag) > get (best))
                best = lag;

        // It has to stand out clearly from everything that is not the first sound.
        const int around = juce::roundToInt (0.01 * rate);
        double sum = 0.0;
        int counted = 0;

        for (int lag = 1; lag < numLags; ++lag)
            if (std::abs (lag - best) > around)
            {
                sum += get (lag) * get (lag);
                ++counted;
            }

        if (best >= numLags - 1 || counted == 0 || get (best) < 8.0 * std::sqrt (sum / counted))
            return result;

        const double before = get (best - 1), here = get (best), after = get (best + 1), bend = before - 2.0 * here + after;
        found[(size_t) pass] = (best + (bend < 0.0 ? 0.5 * (before - after) / bend : 0.0)) / rate;
    }

    std::sort (found.begin(), found.end());
    result.seconds = found[passes / 2];
    result.spread = found.back() - found.front();
    result.state = result.spread > tolerance ? Result::State::unsteady : Result::State::good;
    return result;
}
}

//==============================================================================
juce::String LatencyCorrections::getKey (const juce::String& type, const juce::String& input, const juce::String& output, double rate, int bufferSize)
{
    return juce::StringArray { type, input, output, juce::String (juce::roundToInt (rate)), juce::String (bufferSize) }.joinIntoString ("|");
}

std::optional<LatencyCorrections::Correction> LatencyCorrections::get (const juce::String& key) const
{
    const auto it = corrections.find (key);
    return it != corrections.end() ? std::optional (it->second) : std::nullopt;
}

std::unique_ptr<juce::XmlElement> LatencyCorrections::toXml() const
{
    auto xml = std::make_unique<juce::XmlElement> ("LATENCIES");

    for (const auto& [key, correction] : corrections)
    {
        auto* one = xml->createNewChildElement ("DEVICE");
        one->setAttribute ("key", key);
        one->setAttribute ("ms", correction.ms);
        one->setAttribute ("measured", correction.measured);
    }

    return xml;
}

void LatencyCorrections::fromXml (const juce::XmlElement* xml)
{
    corrections.clear();

    if (xml != nullptr)
        for (const auto* one : xml->getChildWithTagNameIterator ("DEVICE"))
            corrections[one->getStringAttribute ("key")] = { juce::jlimit (-200.0, 500.0, one->getDoubleAttribute ("ms")), one->getBoolAttribute ("measured") };
}
