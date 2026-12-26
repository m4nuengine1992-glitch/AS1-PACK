#include "AudioRepair.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <functional>
#include <numeric>

namespace
{
using Complex = std::complex<float>;

//==============================================================================
/** Changes the spectrum of a stretch. Only the difference is added, so everything that is not touched stays bit for bit.
    change gets the frames of one channel, each with the bins from 0 to size / 2, and says which part of them is to go on top. */
void processSpectrum (juce::AudioBuffer<float>& audio, double rate, const AudioRepair::Region& region,
                      const std::function<void (std::vector<std::vector<Complex>>& frames, int firstInside, int endInside, int firstBin, int endBin)>& change)
{
    // Short sounds need short windows, long ones a fine look at the pitches.
    const int order = (region.to - region.from < 0.06 ? 9 : 11) + (rate > 60000.0 ? 1 : 0), size = 1 << order, hop = size / 4;
    const auto from = (juce::int64) std::llround (region.from * rate), to = juce::jmin ((juce::int64) audio.getNumSamples(), (juce::int64) std::llround (region.to * rate));

    if (to <= from)
        return;

    constexpr int context = 12; // frames on each side to compare with
    const int inside = (int) ((to - from + hop - 1) / hop) + 1, count = inside + 2 * context;
    const auto start = from - (juce::int64) context * hop - size / 2;
    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) size), work ((size_t) size * 2);

    for (int i = 0; i < size; ++i)
        window[(size_t) i] = std::sqrt (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size));

    const int firstBin = juce::jlimit (0, size / 2, (int) std::floor (region.low * size / rate)), endBin = juce::jlimit (firstBin + 1, size / 2 + 1, (int) std::ceil (region.high * size / rate) + 1);

    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
    {
        std::vector<std::vector<Complex>> frames ((size_t) count, std::vector<Complex> ((size_t) size / 2 + 1));

        for (int i = 0; i < count; ++i)
        {
            std::fill (work.begin(), work.end(), 0.0f);

            for (int k = 0; k < size; ++k)
                if (const auto at = start + (juce::int64) i * hop + k; at >= 0 && at < audio.getNumSamples())
                    work[(size_t) k] = audio.getSample (channel, (int) at) * window[(size_t) k];

            fft.performRealOnlyForwardTransform (work.data(), true);

            for (size_t bin = 0; bin <= (size_t) size / 2; ++bin)
                frames[(size_t) i][bin] = { work[bin * 2], work[bin * 2 + 1] };
        }

        change (frames, context, context + inside, firstBin, endBin);

        for (int i = context; i < context + inside; ++i)
        {
            std::fill (work.begin(), work.end(), 0.0f);

            for (int bin = firstBin; bin < endBin; ++bin)
            {
                work[(size_t) bin * 2] = frames[(size_t) i][(size_t) bin].real();
                work[(size_t) bin * 2 + 1] = frames[(size_t) i][(size_t) bin].imag();
            }

            for (int bin = 1; bin < size / 2; ++bin) // the mirrored half
            {
                work[(size_t) (size - bin) * 2] = work[(size_t) bin * 2];
                work[(size_t) (size - bin) * 2 + 1] = -work[(size_t) bin * 2 + 1];
            }

            fft.performRealOnlyInverseTransform (work.data());

            for (int k = 0; k < size; ++k)
                if (const auto at = start + (juce::int64) i * hop + k; at >= 0 && at < audio.getNumSamples())
                    audio.addSample (channel, (int) at, work[(size_t) k] * window[(size_t) k] * 0.5f); // squared windows add up to 2
        }
    }
}

/** 1 inside, falling at the edges so nothing rings. */
float getEdge (int bin, int firstBin, int endBin) noexcept
{
    const int distance = juce::jmin (firstBin == 0 ? 100 : bin - firstBin + 1, endBin - bin);
    return juce::jmin (1.0f, (float) distance / 3.0f);
}

//==============================================================================
/** How each sample follows from the ones before it, for a piece of audio. The first number is 1. */
std::vector<double> findPrediction (const float* samples, int count, int order)
{
    std::vector<double> correlation ((size_t) order + 1, 0.0), windowed ((size_t) count);

    for (int i = 0; i < count; ++i)
        windowed[(size_t) i] = samples[i] * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (i + 0.5) / count));

    for (int lag = 0; lag <= order; ++lag)
        for (int i = lag; i < count; ++i)
            correlation[(size_t) lag] += windowed[(size_t) i] * windowed[(size_t) (i - lag)];

    std::vector<double> a ((size_t) order + 1, 0.0);
    a[0] = 1.0;
    double error = correlation[0] * 1.000001 + 1.0e-12;

    for (int m = 1; m <= order; ++m)
    {
        double sum = correlation[(size_t) m];

        for (int k = 1; k < m; ++k)
            sum += a[(size_t) k] * correlation[(size_t) (m - k)];

        const double reflection = -sum / error;
        auto next = a;

        for (int k = 1; k < m; ++k)
            next[(size_t) k] += reflection * a[(size_t) (m - k)];

        next[(size_t) m] = reflection;
        a = std::move (next);
        error *= 1.0 - reflection * reflection;

        if (error <= 1.0e-14)
            break;
    }

    return a;
}

/** Draws the wave through a gap so that it follows from both sides. */
void interpolate (float* samples, int total, int from, int to)
{
    constexpr int order = 32, around = 700;
    const int first = juce::jmax (0, from - around), last = juce::jmin (total, to + around), count = to - from;

    if (from - first < order * 2 || last - to < order * 2 || count <= 0)
        return;

    // The gap itself must not teach anything: a straight line in its place.
    std::vector<float> clean (samples + first, samples + last);
    const float before = samples[from - 1], after = samples[to];

    for (int i = 0; i < count; ++i)
        clean[(size_t) (from - first + i)] = before + (after - before) * (float) (i + 1) / (float) (count + 1);

    const auto a = findPrediction (clean.data(), (int) clean.size(), order);
    std::vector<double> b ((size_t) order + 1, 0.0);

    for (int lag = 0; lag <= order; ++lag)
        for (int k = 0; k + lag <= order; ++k)
            b[(size_t) lag] += a[(size_t) k] * a[(size_t) (k + lag)];

    // The samples with the smallest surprise: a symmetric system, solved by Cholesky
    const auto n = (size_t) count;
    std::vector<double> matrix (n * n, 0.0), x (n, 0.0);

    for (size_t i = 0; i < n; ++i)
    {
        for (size_t k = 0; k <= i; ++k)
            matrix[i * n + k] = i - k <= (size_t) order ? b[i - k] : 0.0;

        matrix[i * n + i] += 1.0e-9 * b[0];
        const int at = from + (int) i;

        for (int lag = 1; lag <= order; ++lag)
        {
            if (at - lag < from)
                x[i] -= b[(size_t) lag] * samples[at - lag];

            if (at + lag >= to)
                x[i] -= b[(size_t) lag] * samples[at + lag];
        }
    }

    for (size_t i = 0; i < n; ++i)
        for (size_t k = 0; k <= i; ++k)
        {
            double sum = matrix[i * n + k];

            for (size_t m = 0; m < k; ++m)
                sum -= matrix[i * n + m] * matrix[k * n + m];

            matrix[i * n + k] = i == k ? std::sqrt (juce::jmax (1.0e-15, sum)) : sum / matrix[k * n + k];
        }

    for (size_t i = 0; i < n; ++i)
    {
        for (size_t k = 0; k < i; ++k)
            x[i] -= matrix[i * n + k] * x[k];

        x[i] /= matrix[i * n + i];
    }

    for (size_t i = n; i-- > 0;)
    {
        for (size_t k = i + 1; k < n; ++k)
            x[i] -= matrix[k * n + i] * x[k];

        x[i] /= matrix[i * n + i];
    }

    for (size_t i = 0; i < n; ++i)
        samples[from + (int) i] = (float) juce::jlimit (-2.0, 2.0, x[i]);
}
}

//==============================================================================
int AudioRepair::removeClicks (juce::AudioBuffer<float>& audio, double rate, juce::Range<double> seconds, std::vector<double>* places)
{
    constexpr int order = 20, step = 1024, size = 2048;
    const int first = juce::jmax (0, (int) (seconds.getStart() * rate)), last = juce::jmin (audio.getNumSamples(), (int) juce::jmin (1.0e9, seconds.getEnd() * rate));
    const int longest = (int) (rate * 0.003), near = (int) (rate * 0.018);
    std::vector<std::pair<int, int>> found;

    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
    {
        auto* samples = audio.getWritePointer (channel);
        std::vector<float> surprise ((size_t) audio.getNumSamples(), 0.0f), usual ((size_t) audio.getNumSamples() / step + 2, 0.0f), sorted;

        for (int block = juce::jmax (0, first / step - 2); block * step < juce::jmin (audio.getNumSamples(), last + 3 * step); ++block)
        {
            const int start = block * step, count = juce::jmin (step, audio.getNumSamples() - start), from = juce::jmax (0, start - (size - step) / 2);
            const auto a = findPrediction (samples + from, juce::jmin (size, audio.getNumSamples() - from), order);
            sorted.clear();

            for (int i = start; i < start + count; ++i)
            {
                double error = 0.0;

                for (int k = 0; k <= juce::jmin (order, i); ++k)
                    error += a[(size_t) k] * samples[i - k];

                surprise[(size_t) i] = (float) std::abs (error);
                sorted.push_back (surprise[(size_t) i]);
            }

            std::nth_element (sorted.begin(), sorted.begin() + (int) sorted.size() / 2, sorted.end());
            usual[(size_t) block] = sorted[sorted.size() / 2];
        }

        const auto limitAt = [&] (int i) { return juce::jmax (0.0015f, 14.0f * usual[(size_t) (i / step)]); };
        std::vector<std::pair<int, int>> gaps;

        for (int i = juce::jmax (first, order); i < last; ++i)
        {
            if (surprise[(size_t) i] < limitAt (i))
                continue;

            // All that belongs to it
            int end = i + 1;
            float height = surprise[(size_t) i];

            for (int k = i; k < juce::jmin (audio.getNumSamples(), end + 24); ++k)
                if (surprise[(size_t) k] > limitAt (i) * 0.25f)
                {
                    end = k + 1;
                    height = juce::jmax (height, surprise[(size_t) k]);
                }

            // A voice jumps too, but again and again, once for each vibration. A click stands alone.
            float rival = 0.0f;

            for (int k = juce::jmax (0, i - near); k < juce::jmin (audio.getNumSamples(), end + near); ++k)
                if (k < i - 12 || k >= end + 24)
                    rival = juce::jmax (rival, surprise[(size_t) k]);

            if (end - i <= longest && rival < height * 0.4f)
                gaps.push_back ({ juce::jmax (0, i - 3), juce::jmin (audio.getNumSamples(), end + 3) });

            i = end + 24;
        }

        for (const auto& gap : gaps)
        {
            interpolate (samples, audio.getNumSamples(), gap.first, gap.second);
            found.push_back (gap);
        }
    }

    // The same click on both channels is one.
    std::sort (found.begin(), found.end());
    int count = 0, end = -1;

    for (const auto& gap : found)
    {
        if (gap.first >= end)
        {
            ++count;

            if (places != nullptr)
                places->push_back (gap.first / rate);
        }

        end = juce::jmax (end, gap.second);
    }

    return count;
}

//==============================================================================
AudioRepair::VoiceLevel::VoiceLevel (double sampleRate)  : step (juce::jmax (1, (int) std::lround (sampleRate * 0.002))) {}

void AudioRepair::VoiceLevel::add (const juce::AudioBuffer<float>& audio, int numSamples)
{
    for (int i = 0; i < numSamples; ++i)
    {
        for (int channel = 0; channel < juce::jmin (2, audio.getNumChannels()); ++channel)
            sums[(size_t) channel] += juce::square (audio.getSample (channel, i));

        if (++filled == step)
        {
            levels.push_back (juce::jmax (sums[0], sums[1]) / (float) step);
            sums = {};
            filled = 0;
        }
    }
}

float AudioRepair::VoiceLevel::getDecibels() const
{
    if (levels.empty())
        return -120.0f;

    auto sorted = levels;
    const auto place = sorted.begin() + (std::ptrdiff_t) (sorted.size() * 9 / 10);
    std::nth_element (sorted.begin(), place, sorted.end());
    return 10.0f * std::log10 (*place + 1.0e-12f);
}

int AudioRepair::removeSmacks (juce::AudioBuffer<float>& audio, double rate, juce::Range<double> seconds, std::optional<float> wholeVoice, std::vector<double>* places)
{
    // Loudness every 2 ms: of everything, and of what is above 2 kHz
    const int step = juce::jmax (1, (int) std::lround (rate * 0.002)), count = audio.getNumSamples() / step;
    const double tick = step / rate;

    if (count < 100)
        return 0;

    std::vector<float> all ((size_t) count, 0.0f), high ((size_t) count, 0.0f);

    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
    {
        juce::IIRFilter filter;
        filter.setCoefficients (juce::IIRCoefficients::makeHighPass (rate, 2000.0));
        const auto* samples = audio.getReadPointer (channel);

        for (int i = 0; i < count; ++i)
        {
            float sum = 0.0f, highSum = 0.0f;

            for (int k = i * step; k < (i + 1) * step; ++k)
            {
                sum += juce::square (samples[k]);
                highSum += juce::square (filter.processSingleSampleRaw (samples[k]));
            }

            all[(size_t) i] = juce::jmax (all[(size_t) i], sum / (float) step);
            high[(size_t) i] = juce::jmax (high[(size_t) i], highSum / (float) step);
        }
    }

    for (auto* values : { &all, &high })
        for (auto& value : *values)
            value = 10.0f * std::log10 (value + 1.0e-12f);

    if (! wholeVoice)
    {
        VoiceLevel level (rate);
        level.add (audio, audio.getNumSamples());
        wholeVoice = level.getDecibels();
    }

    const float voice = *wholeVoice;
    int removed = 0;

    for (int i = 10; i < count - 10; ++i)
    {
        const float peak = high[(size_t) i];

        if (i * tick < seconds.getStart() || i * tick >= seconds.getEnd() || peak < -72.0f || all[(size_t) i] > voice - 14.0f
             || *std::max_element (high.begin() + i - 5, high.begin() + i + 6) > peak)
            continue;

        int from = i, to = i;

        while (from > 0 && i - from < 25 && high[(size_t) from] > peak - 12.0f)
            --from;

        while (to < count - 1 && to - i < 25 && high[(size_t) to] > peak - 12.0f)
            ++to;

        if (to - from > 18) // longer than 36 ms is a breath or an s
            continue;

        // Quiet on both sides, and no word right behind it: that would be its t or k.
        std::vector<float> around;

        for (int k = juce::jmax (0, i - 40); k < juce::jmin (count, i + 41); ++k)
            if (k < from - 2 || k > to + 2)
                around.push_back (high[(size_t) k]);

        std::nth_element (around.begin(), around.begin() + (int) around.size() / 2, around.end());
        const float loudestBehind = *std::max_element (all.begin() + to, all.begin() + juce::jmin (count, to + 25));
        const float loudestBefore = *std::max_element (all.begin() + juce::jmax (0, from - 10), all.begin() + from + 1);

        if (peak < around[around.size() / 2] + 14.0f || loudestBehind > voice - 12.0f || loudestBefore > voice - 12.0f)
            continue;

        heal (audio, rate, { from * tick - 0.003, to * tick + 0.005, 300.0, rate * 0.5 });
        ++removed;

        if (places != nullptr)
            places->push_back (i * tick);

        i = to + 5;
    }

    return removed;
}

//==============================================================================
std::vector<double> AudioRepair::findHum (const Read& read, int numChannels, juce::int64 length, double rate)
{
    const int order = rate > 60000.0 ? 17 : 16, size = 1 << order;

    if (length < size)
        return {};

    // Where nobody speaks, only the hum is left. So the quieter half counts.
    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::blackmanHarris, false);
    struct Piece { float level; juce::int64 start; };
    std::vector<Piece> pieces;
    juce::AudioBuffer<float> audio (numChannels, size);

    for (juce::int64 start = 0; start + size <= length; start += size / 2)
    {
        read (audio, start);
        pieces.push_back ({ audio.getRMSLevel (0, 0, size), start });
    }

    std::sort (pieces.begin(), pieces.end(), [] (const auto& a, const auto& b) { return a.level < b.level; });
    pieces.resize (juce::jmin ((size_t) 32, (pieces.size() + 1) / 2));
    std::vector<float> spectrum ((size_t) size / 2), work ((size_t) size * 2);
    std::vector<std::vector<float>> powers (spectrum.size());

    for (const auto& piece : pieces)
    {
        std::fill (work.begin(), work.end(), 0.0f);
        read (audio, piece.start);

        for (int channel = 0; channel < numChannels; ++channel)
            juce::FloatVectorOperations::add (work.data(), audio.getReadPointer (channel), size);

        window.multiplyWithWindowingTable (work.data(), (size_t) size);
        fft.performFrequencyOnlyForwardTransform (work.data(), true);

        for (size_t i = 0; i < spectrum.size(); ++i)
            powers[i].push_back (work[i] * work[i]);
    }

    // Hum never stops, a voice does. So what counts is how much there is of it even when there is little.
    for (size_t i = 0; i < spectrum.size(); ++i)
    {
        auto& all = powers[i];
        std::nth_element (all.begin(), all.begin() + (int) all.size() / 4, all.end());
        spectrum[i] = all[all.size() / 4];
    }

    const double binWidth = rate / size;
    const auto look = [&] (double frequency) // how far it sticks out in dB, and where exactly
    {
        const int middle = (int) std::lround (frequency / binWidth), reach = juce::jmax (2, (int) std::lround (juce::jmin (4.0, 0.006 * frequency) / binWidth) + 1), wide = (int) std::lround (14.0 / binWidth);
        int best = juce::jmax (1, middle - reach);
        std::vector<float> around;

        for (int i = juce::jmax (1, middle - wide); i <= juce::jmin ((int) spectrum.size() - 2, middle + wide); ++i)
        {
            if (std::abs (i - middle) <= reach && spectrum[(size_t) i] > spectrum[(size_t) best])
                best = i;

            if (std::abs (i - middle) > reach + 4)
                around.push_back (spectrum[(size_t) i]);
        }

        std::nth_element (around.begin(), around.begin() + (int) around.size() / 2, around.end());
        const float a = std::sqrt (spectrum[(size_t) best - 1]), b = std::sqrt (spectrum[(size_t) best]), c = std::sqrt (spectrum[(size_t) best + 1]);
        const double offset = a + c < 2.0f * b ? 0.5 * (a - c) / (a - 2.0f * b + c) : 0.0;
        return std::pair { 10.0 * std::log10 ((spectrum[(size_t) best] + 1.0e-20) / (around[around.size() / 2] + 1.0e-20)), (best + offset) * binWidth };
    };

    double mains = 0.0, strongest = 0.0;

    for (const double base : { 50.0, 60.0 })
    {
        double sum = 0.0;
        int count = 0;

        for (int k = 1; k <= 8; ++k)
            if (const double height = look (base * k).first; height > 13.0)
            {
                sum += height;
                ++count;
            }

        if (count >= 2 && sum > strongest)
        {
            strongest = sum;
            mains = base;
        }
    }

    std::vector<double> removed;

    if (mains <= 0.0)
        return removed;

    for (int k = 1; k <= 24 && mains * k < rate * 0.4; ++k)
    {
        const auto [height, frequency] = look (mains * k);

        if (height < 11.0)
            continue;

        removed.push_back (frequency);
    }

    return removed;
}

AudioRepair::HumFilter::HumFilter (double rate, double frequency)
{
    // A notch 3 Hz wide
    const double n = 1.0 / std::tan (juce::MathConstants<double>::pi * frequency / rate), q = frequency / 3.0, scale = 1.0 / (1.0 + n / q + n * n);
    b0 = b2 = scale * (1.0 + n * n);
    b1 = a1 = 2.0 * scale * (1.0 - n * n);
    a2 = scale * (1.0 - n / q + n * n);
}

void AudioRepair::HumFilter::process (float* samples, int count) noexcept
{
    for (int i = 0; i < count; ++i)
    {
        const double in = samples[i], out = b0 * in + z1;
        z1 = b1 * in - a1 * out + z2;
        z2 = b2 * in - a2 * out;
        samples[i] = (float) out;
    }
}

std::vector<double> AudioRepair::removeHum (juce::AudioBuffer<float>& audio, double rate)
{
    const int length = audio.getNumSamples();
    const auto frequencies = findHum ([&] (auto& piece, juce::int64 start)
    {
        for (int channel = 0; channel < piece.getNumChannels(); ++channel)
            piece.copyFrom (channel, 0, audio, channel, (int) start, piece.getNumSamples());
    }, audio.getNumChannels(), length, rate);

    for (int pass = 0; pass < 2; ++pass)
    {
        audio.reverse (0, length);

        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            for (const double frequency : frequencies)
                HumFilter (rate, frequency).process (audio.getWritePointer (channel), length);
    }

    return frequencies;
}

//==============================================================================
int AudioRepair::getReach (double rate) noexcept        { return rate > 60000.0 ? 32768 : 16384; }

void AudioRepair::change (juce::AudioBuffer<float>& audio, double rate, const Region& region, float decibels)
{
    const float gain = juce::Decibels::decibelsToGain (decibels, -90.0f);
    processSpectrum (audio, rate, region, [&] (auto& frames, int, int, int firstBin, int endBin)
    {
        for (auto& frame : frames)
            for (int bin = firstBin; bin < endBin; ++bin)
                frame[(size_t) bin] *= (gain - 1.0f) * getEdge (bin, firstBin, endBin);
    });
}

void AudioRepair::heal (juce::AudioBuffer<float>& audio, double rate, const Region& region)
{
    processSpectrum (audio, rate, region, [&] (auto& frames, int first, int end, int firstBin, int endBin)
    {
        // Windows reach four steps far, so the nearest ones that know nothing of the region are a bit away.
        const int count = (int) frames.size();
        const auto average = [&] (int from, int to, int bin)
        {
            float sum = 0.0f;
            int number = 0;

            for (int i = juce::jmax (0, from); i < juce::jmin (count, to); ++i)
                for (int k = juce::jmax (0, bin - 1); k <= juce::jmin ((int) frames[0].size() - 1, bin + 1); ++k, ++number)
                    sum += std::norm (frames[(size_t) i][(size_t) k]);

            return number > 0 ? std::sqrt (sum / (float) number) : 0.0f;
        };

        for (int bin = firstBin; bin < endBin; ++bin)
        {
            const float before = average (first - 8, first - 2, bin) + 1.0e-9f, after = average (end + 2, end + 8, bin) + 1.0e-9f;

            for (int i = first; i < end; ++i)
            {
                auto& value = frames[(size_t) i][(size_t) bin];
                const float wanted = before * std::pow (after / before, ((float) (i - first) + 0.5f) / (float) (end - first));
                const float gain = juce::jmin (1.0f, wanted / (std::abs (value) + 1.0e-12f));
                value *= (gain - 1.0f) * getEdge (bin, firstBin, endBin);
            }
        }
    });
}

//==============================================================================
namespace
{
std::vector<float> makeSineWindow (int size)
{
    std::vector<float> window ((size_t) size);

    for (int i = 0; i < size; ++i)
        window[(size_t) i] = std::sin (juce::MathConstants<float>::pi * ((float) i + 0.5f) / (float) size); // its squares add up to size / 2

    return window;
}
}

AudioRepair::NoiseProfile::NoiseProfile (const juce::AudioBuffer<float>& silence, double rate)
{
    const int order = rate > 60000.0 ? 12 : 11, size = 1 << order;

    if (silence.getNumSamples() < size * 4 || rate <= 0.0)
        return;

    juce::dsp::FFT fft (order);
    const auto window = makeSineWindow (size);
    std::vector<float> work ((size_t) size * 2);
    std::vector<double> sums ((size_t) size / 2 + 1, 0.0);
    int count = 0;

    for (int start = 0; start + size <= silence.getNumSamples(); start += size / 2, ++count)
    {
        std::fill (work.begin(), work.end(), 0.0f);
        juce::FloatVectorOperations::multiply (work.data(), silence.getReadPointer (0, start), window.data(), size);
        fft.performFrequencyOnlyForwardTransform (work.data(), true);

        for (size_t bin = 0; bin < sums.size(); ++bin)
            sums[bin] += juce::square ((double) work[bin]);
    }

    binWidth = rate / size;
    density.resize (sums.size());

    for (size_t bin = 0; bin < sums.size(); ++bin)
    {
        const size_t from = bin > 0 ? bin - 1 : 0, to = juce::jmin (bin + 2, sums.size());
        density[bin] = (float) (std::accumulate (sums.begin() + (std::ptrdiff_t) from, sums.begin() + (std::ptrdiff_t) to, 0.0) / (double) (to - from) / count / (size * 0.5) / rate);
    }
}

float AudioRepair::NoiseProfile::getDensity (double frequency) const noexcept
{
    if (density.empty())
        return 0.0f;

    // The converter's filter begins shortly before the end. Beyond that the profile says nothing, so the last good value counts.
    const double place = juce::jlimit (0.0, (double) density.size() * 0.9, frequency / binWidth);
    const auto index = juce::jmin ((size_t) place, density.size() - 2);
    const float part = (float) (place - (double) index);
    return density[index] * (1.0f - part) + density[index + 1] * part;
}

AudioRepair::NoiseLevel::NoiseLevel (const NoiseProfile& profile, double rate)
    : window (makeSineWindow (1 << order)), work ((size_t) 2 << order)
{
    const int size = 1 << order;
    firstBin = juce::jmax (1, (int) std::ceil (120.0 * size / rate)); // hum and rumble change more than the rest
    endBin = juce::jlimit (firstBin + 1, size / 2, (int) (juce::jmin (12000.0, rate * 0.4) * size / rate));

    for (int bin = firstBin; bin < endBin; ++bin)
        expected.push_back (profile.getDensity (bin * rate / size) * (float) (size * 0.5 * rate) + 1.0e-20f);

    frames.resize ((size_t) size);
    ratios.resize (expected.size());
}

void AudioRepair::NoiseLevel::add (const juce::AudioBuffer<float>& audio, int numSamples)
{
    for (int i = 0; i < numSamples; ++i)
    {
        frames[(size_t) filled] = audio.getSample (0, i);

        if (++filled == (int) frames.size())
        {
            measure();
            filled = 0;
        }
    }
}

void AudioRepair::NoiseLevel::measure()
{
    std::fill (work.begin(), work.end(), 0.0f);
    juce::FloatVectorOperations::multiply (work.data(), frames.data(), window.data(), (int) frames.size());
    float sum = 0.0f;

    for (const float sample : frames)
        sum += sample * sample;

    if (sum < 1.0e-12f * (float) frames.size()) // cut out or muted, this says nothing
        return;

    fft.performFrequencyOnlyForwardTransform (work.data(), true);

    for (size_t i = 0; i < ratios.size(); ++i)
        ratios[i] = work[i + (size_t) firstBin] * work[i + (size_t) firstBin] / expected[i];

    // The median, since a voice leaves many of them alone. For plain noise it lies at ln 2 of the average.
    std::nth_element (ratios.begin(), ratios.begin() + (std::ptrdiff_t) ratios.size() / 2, ratios.end());
    offsets.push_back (10.0f * std::log10 (ratios[ratios.size() / 2] / 0.6931f + 1.0e-12f));
}

std::optional<float> AudioRepair::NoiseLevel::getOffset() const
{
    if (offsets.empty())
        return {};

    // The quietest moments are the pauses.
    auto sorted = offsets;
    const auto place = sorted.begin() + (std::ptrdiff_t) sorted.size() / 20;
    std::nth_element (sorted.begin(), place, sorted.end());
    return *place;
}

void AudioRepair::removeNoise (juce::AudioBuffer<float>& audio, double rate, const Region& region, const NoiseProfile& profile, float offset, float decibels)
{
    if (profile.isEmpty() || decibels <= 0.0f)
        return;

    const float floor = juce::Decibels::decibelsToGain (-decibels), scale = juce::Decibels::decibelsToGain (offset);

    processSpectrum (audio, rate, region, [&] (std::vector<std::vector<Complex>>& frames, int first, int end, int firstBin, int endBin)
    {
        const int bins = (int) frames[0].size(), size = (bins - 1) * 2, count = (int) frames.size();
        std::vector<float> scales ((size_t) bins);

        for (int bin = 0; bin < bins; ++bin)
            scales[(size_t) bin] = 1.0f / (profile.getDensity (bin * rate / size) * (float) (size * 0.5 * rate) * scale * scale + 1.0e-20f);

        // How far each place stands out. Single ones jump about, so three averages look at the surroundings: a round one, a long
        // one for tones and a tall one for consonants. Nothing here looks further than the frames around, so pieces join.
        std::vector<std::vector<double>> sums ((size_t) count, std::vector<double> ((size_t) bins + 1, 0.0)); // of all bins below

        for (int i = 0; i < count; ++i)
        {
            double line = 0.0;

            for (int bin = 0; bin < bins; ++bin)
            {
                line += (double) juce::jmin (1.0e6f, std::norm (frames[(size_t) i][(size_t) bin]) * scales[(size_t) bin]);
                sums[(size_t) i][(size_t) bin + 1] = line;
            }
        }

        const auto average = [&] (int frame, int bin, int long_, int tall)
        {
            const int from = juce::jmax (0, bin - tall), to = juce::jmin (bins, bin + tall + 1);
            double sum = 0.0;

            for (int i = frame - long_; i <= frame + long_; ++i)
                sum += sums[(size_t) i][(size_t) to] - sums[(size_t) i][(size_t) from];

            return (float) (sum / ((2 * long_ + 1) * (to - from)));
        };

        std::vector<std::vector<float>> gains ((size_t) count, std::vector<float> ((size_t) bins, 1.0f));

        for (int i = first - 1; i <= end; ++i)
            for (int bin = 0; bin < bins; ++bin)
            {
                const int tall = 2 + bin * 2048 / size / 60;
                const float round = average (i, bin, 3, tall) / 2.1f, along = average (i, bin, 6, 0) / 3.4f, across = average (i, bin, 1, tall * 3) / 2.1f;
                const float above = juce::jmax (round, along, across);
                gains[(size_t) i][(size_t) bin] = juce::jmax (floor, above > 1.0f ? std::sqrt (1.0f - 1.0f / above) : 0.0f);
            }

        for (int i = first; i < end; ++i)
            for (int bin = firstBin; bin < endBin; ++bin)
            {
                float gain = 0.0f;

                for (int k = -1; k <= 1; ++k)
                    gain += gains[(size_t) (i + k)][(size_t) juce::jlimit (0, bins - 1, bin)] * 0.2f + gains[(size_t) i][(size_t) juce::jlimit (0, bins - 1, bin + k)] * (2.0f / 15.0f);

                frames[(size_t) i][(size_t) bin] *= (gain - 1.0f) * getEdge (bin, firstBin, endBin);
            }
    });
}
