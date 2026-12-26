#include "AudioAnalysis.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

juce::Range<double> AudioAnalysis::findSound (juce::AudioFormatReader& reader, double time)
{
    constexpr double stepLength = 0.005, reach = 0.8;
    constexpr int numSteps = 2 * (int) (reach / stepLength);
    const int step = juce::jmax (1, (int) std::lround (reader.sampleRate * stepLength));
    const auto first = (juce::int64) std::llround (time * reader.sampleRate) - (juce::int64) step * numSteps / 2;
    juce::AudioBuffer<float> audio (2, step * numSteps);
    reader.read (&audio, 0, audio.getNumSamples(), first, true, true);
    std::vector<float> loud ((size_t) numSteps);

    for (int i = 0; i < numSteps; ++i)
        loud[(size_t) i] = juce::jmax (audio.getRMSLevel (0, i * step, step), audio.getRMSLevel (1, i * step, step));

    // The click may be a bit beside it, so the loudest place close by counts.
    const auto middle = loud.begin() + numSteps / 2;
    const auto top = std::max_element (middle - 6, middle + 7);

    if (*top < 0.0015f)
        return {};

    // Outwards until it is much softer, or until it gets louder again behind a dip. That is the next syllable.
    const auto findEnd = [&] (int direction)
    {
        float peak = *top, lowest = *top;
        auto at = top, lowestAt = top;

        while (at != loud.begin() && at != loud.end() - 1)
        {
            at += direction;
            peak = juce::jmax (peak, lowest > peak * 0.5f ? *at : 0.0f);

            if (*at < lowest)
            {
                lowest = *at;
                lowestAt = at;
            }

            if (lowest < peak * 0.12f || (lowest < peak * 0.5f && *at > lowest * 2.0f))
                break;
        }

        return (int) (lowestAt - loud.begin());
    };

    const int from = findEnd (-1), to = findEnd (1) + 1;
    return { juce::jmax (0.0, (double) (first + (juce::int64) from * step) / reader.sampleRate), (double) (first + (juce::int64) to * step) / reader.sampleRate };
}

//==============================================================================
namespace
{
/** How loud a file is in some frequency bands, every few milliseconds. */
struct Spectrum
{
    static constexpr int numBands = 20;
    using Frame = std::array<float, numBands>;

    double hop = 0.0;                   // seconds
    std::vector<Frame> frames;          // dB. Each stands for the moment number * hop
    std::vector<float> levels;          // of all bands together, linear
    float peak = -200.0f;

    Spectrum (juce::AudioFormatReader& reader, double wantedHop, double from = 0.0, double to = 1.0e9)
    {
        const double rate = reader.sampleRate;
        const int order = rate > 60000.0 ? 11 : 10, size = 1 << order, step = juce::jmax (1, (int) std::lround (rate * wantedHop));
        hop = step / rate;
        first = (juce::int64) std::floor (juce::jmax (0.0, from) / hop);
        const auto last = (juce::int64) std::ceil (juce::jmin (to, (double) reader.lengthInSamples / rate) / hop);
        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann, false);
        std::array<int, numBands + 1> edges;

        for (int i = 0; i <= numBands; ++i)
            edges[(size_t) i] = juce::jlimit (1, size / 2, (int) std::lround (90.0 * std::pow (11000.0 / 90.0, (double) i / numBands) * size / rate));

        for (size_t i = 1; i < edges.size(); ++i)
            edges[i] = juce::jmax (edges[i], edges[i - 1] + 1);

        juce::AudioBuffer<float> audio (2, step * 256 + size);
        std::vector<float> work ((size_t) size * 2);

        for (auto block = first; block < last; block += 256)
        {
            reader.read (&audio, 0, audio.getNumSamples(), block * step - size / 2, true, true);
            audio.addFrom (0, 0, audio, 1, 0, audio.getNumSamples());

            for (int i = 0; i < (int) juce::jmin ((juce::int64) 256, last - block); ++i)
            {
                std::fill (work.begin(), work.end(), 0.0f);
                std::copy_n (audio.getReadPointer (0, i * step), size, work.begin());
                window.multiplyWithWindowingTable (work.data(), (size_t) size);
                fft.performFrequencyOnlyForwardTransform (work.data(), true);
                Frame frame;
                float power = 0.0f;

                for (size_t band = 0; band < numBands; ++band)
                {
                    float sum = 0.0f;

                    for (int bin = edges[band]; bin < edges[band + 1]; ++bin)
                        sum += juce::square (work[(size_t) bin]);

                    power += sum;
                    frame[band] = 10.0f * std::log10 (sum / (float) (size * size) + 1.0e-12f);
                    peak = juce::jmax (peak, frame[band]);
                }

                frames.push_back (frame);
                levels.push_back (std::sqrt (power));
            }
        }
    }

    /** 0 is 50 dB below the loudest place of the file or less, 1 is the loudest. */
    float get (int frame, size_t band) const noexcept
    {
        return juce::isPositiveAndBelow (frame, (int) frames.size()) ? juce::jmax (0.0f, (frames[(size_t) frame][band] - peak + 50.0f) / 50.0f) : 0.0f;
    }

    float get (double fileTime, size_t band) const noexcept      { return get ((int) (std::llround (fileTime / hop) - first), band); }

    /** How much gets louder here, in all bands together. */
    float getRise (int frame) const noexcept
    {
        float rise = 0.0f;

        for (size_t band = 0; band < numBands; ++band)
            rise += juce::jmax (0.0f, get (frame + 1, band) - get (frame - 2, band));

        return rise / (float) numBands;
    }

    juce::int64 first = 0;
};
}

AudioAnalysis::Pulse AudioAnalysis::findPulse (juce::AudioFormatReader& reader)
{
    if (reader.sampleRate <= 0.0 || reader.lengthInSamples < (juce::int64) (reader.sampleRate * 6.0))
        return {};

    const Spectrum spectrum (reader, 0.005, 0.0, 150.0);

    if (spectrum.peak < -90.0f)
        return {};

    const int count = (int) spectrum.frames.size();
    const double hop = spectrum.hop;
    std::vector<float> rise ((size_t) count);

    for (int i = 0; i < count; ++i)
        rise[(size_t) i] = spectrum.getRise (i);

    // Only what stands out
    float mean = 0.0f;

    for (const float value : rise)
        mean += value / (float) count;

    for (auto& value : rise)
        value = juce::jmax (0.0f, value - mean * 1.5f);

    const auto getRise = [&] (double frame)
    {
        const int index = (int) frame;
        const float part = (float) (frame - index);
        return index + 1 < count ? rise[(size_t) index] * (1.0f - part) + rise[(size_t) index + 1] * part : 0.0f;
    };

    // How well the sound fits to itself, some beats later
    const int furthest = (int) (60.0 / 75.0 / hop * 8.0) + 2;
    std::vector<double> match ((size_t) furthest + 1, 0.0);

    for (int lag = 0; lag <= furthest && lag < count; ++lag)
    {
        for (int i = 0; i + lag < count; ++i)
            match[(size_t) lag] += (double) rise[(size_t) i] * rise[(size_t) (i + lag)];

        match[(size_t) lag] /= count - lag;
    }

    const auto getMatch = [&] (double lag)
    {
        const auto index = (size_t) lag;
        return index + 1 < match.size() ? match[index] * (1.0 - (lag - (double) index)) + match[index + 1] * (lag - (double) index) : 0.0;
    };

    if (match[0] <= 0.0)
        return {};

    double best = 0.0, bpm = 0.0;

    for (double candidate = 75.0; candidate < 160.0; candidate += 0.1)
    {
        const double lag = 60.0 / candidate / hop;
        const double score = getMatch (lag) * 0.7 + getMatch (lag * 2.0) + getMatch (lag * 4.0) * 1.2 + getMatch (lag * 8.0) * 1.2;

        if (score > best)
        {
            best = score;
            bpm = candidate;
        }
    }

    // Something that comes back is much more like itself than chance.
    if (best < match[0] * 0.8)
        return {};

    // Over the whole length even a hundredth counts.
    const auto fit = [&] (double tempo, double phase)
    {
        const double period = 60.0 / tempo / hop;
        double sum = 0.0;
        int beats = 0;

        for (double frame = phase; frame < count; frame += period, ++beats)
            sum += getRise (frame);

        return beats > 0 ? sum / beats : 0.0;
    };
    double phase = 0.0;
    best = -1.0;

    for (const double step : { 0.05, 0.005 })
    {
        const double middle = bpm;
        best = -1.0;

        for (int i = -10; i <= 10; ++i)
            for (double p = 0.0, period = 60.0 / (middle + i * step) / hop; p < period; p += 1.0)
                if (const double value = fit (middle + i * step, p); value > best)
                {
                    best = value;
                    bpm = middle + i * step;
                    phase = p;
                }
    }

    // Beats are made with whole numbers nearly always.
    const double tolerance = juce::jmax (0.02, 2.0 / juce::jmax (1.0, count * hop / 60.0 * bpm));

    if (const double whole = std::round (bpm); std::abs (bpm - whole) < tolerance)
        bpm = whole;
    else if (const double twice = std::round (bpm * 2.0); twice <= 160.0 && std::abs (bpm * 2.0 - twice) < tolerance)
        bpm = twice; // 77.5 is 155, counted at half the speed

    // A loud hi-hat between the beats must not pass for the beat. The kick knows better.
    std::vector<float> low ((size_t) count);
    float loudest = 0.0f;

    for (int i = 0; i < count; ++i)
    {
        for (size_t band = 0; band < 3; ++band)
            low[(size_t) i] += juce::Decibels::decibelsToGain (spectrum.frames[(size_t) i][band], -200.0f);

        loudest = juce::jmax (loudest, low[(size_t) i]);
    }

    for (int i = 2; i + 1 < count && loudest > 0.0f; ++i)
        rise[(size_t) i] += juce::jmax (0.0f, low[(size_t) i + 1] - low[(size_t) i - 2]) / loudest;

    best = -1.0;

    for (double p = 0.0; p < 60.0 / bpm / hop; p += 0.5)
        if (const double value = fit (bpm, p); value > best)
        {
            best = value;
            phase = p;
        }

    // Its beginning to the millisecond, from the hits that lie on the beat
    const double beat = 60.0 / bpm;
    std::vector<double> distances;
    const juce::int64 length = (juce::int64) (juce::jmin (40.0, count * hop) * reader.sampleRate);
    juce::AudioSubsectionReader beginning (&reader, 0, juce::jmin (length, reader.lengthInSamples), false);

    for (const auto& onset : findOnsets (beginning))
        if (const double from = onset.time - phase * hop, distance = from - std::round (from / beat) * beat; std::abs (distance) < 0.03)
            distances.push_back (distance);

    double first = phase * hop;

    if (! distances.empty())
    {
        std::nth_element (distances.begin(), distances.begin() + (std::ptrdiff_t) distances.size() / 2, distances.end());
        first += distances[distances.size() / 2];
    }

    return { bpm, first < -0.03 ? first + beat : juce::jmax (0.0, first) };
}

std::vector<AudioAnalysis::Onset> AudioAnalysis::findOnsets (juce::AudioFormatReader& reader)
{
    std::vector<Onset> onsets;

    if (reader.sampleRate <= 0.0 || reader.lengthInSamples <= 0)
        return onsets;

    const Spectrum spectrum (reader, 0.005);

    if (spectrum.peak < -90.0f)
        return onsets;

    const int count = (int) spectrum.frames.size();
    std::vector<float> rise ((size_t) count);

    for (int i = 0; i < count; ++i)
        rise[(size_t) i] = spectrum.getRise (i);

    constexpr int around = 30, close = 7;
    double sum = 0.0;

    for (int i = -around; i < count; ++i) // sum is that of all from i - around to i + around
    {
        sum += i + around < count ? (double) rise[(size_t) (i + around)] : 0.0;

        if (i < 0)
            continue;

        const auto here = rise.begin() + i;
        const float mean = (float) sum / (2 * around + 1);
        sum -= i >= around ? (double) *(here - around) : 0.0;

        if (*here < 0.035f + mean * 1.5f || *std::max_element (here - juce::jmin (i, close), here + juce::jmin (count - i, close + 1)) > *here)
            continue;

        // The exact place: where the sound has just begun to rise, to the millisecond
        const double rate = reader.sampleRate;
        const int step = juce::jmax (1, (int) std::lround (rate * 0.001));
        juce::AudioBuffer<float> audio (2, step * 90);
        reader.read (&audio, 0, audio.getNumSamples(), (juce::int64) std::llround (i * spectrum.hop * rate) - 50 * step, true, true);
        std::array<float, 90> loud;

        for (int k = 0; k < 90; ++k) // over 4 ms, so single waves do not count
            loud[(size_t) k] = juce::jmax (audio.getRMSLevel (0, k * step, juce::jmin (4, 90 - k) * step), audio.getRMSLevel (1, k * step, juce::jmin (4, 90 - k) * step));

        const auto top = std::max_element (loud.begin() + 40, loud.end());
        const auto low = std::min_element (loud.begin() + 15, top + 1);
        auto at = top;

        while (at != low && *at > *low + (*top - *low) * 0.12f)
            --at;

        const double time = i * spectrum.hop + ((double) (at - loud.begin()) - 50.0 + 3.0) * 0.001;

        if (onsets.empty() || time > onsets.back().time + 0.05)
            onsets.push_back ({ juce::jmax (0.0, time), 0.0, *here });
        else if (*here > onsets.back().strength)
            onsets.back() = { juce::jmax (0.0, time), 0.0, *here };
    }

    float strongest = 0.0f;

    for (const auto& onset : onsets)
        strongest = juce::jmax (strongest, onset.strength);

    for (size_t i = 0; i < onsets.size(); ++i)
    {
        onsets[i].strength /= strongest;
        onsets[i].end = i + 1 < onsets.size() ? onsets[i + 1].time : (double) reader.lengthInSamples / reader.sampleRate;
        float loudest = 0.0f;

        for (int frame = (int) (onsets[i].time / spectrum.hop) + 1; frame < juce::jmin (count, (int) (onsets[i].end / spectrum.hop) - 1); ++frame)
        {
            loudest = juce::jmax (loudest, spectrum.levels[(size_t) frame]);

            if (spectrum.levels[(size_t) frame] < loudest * 0.06f)
            {
                onsets[i].end = frame * spectrum.hop;
                break;
            }
        }
    }

    return onsets;
}

//==============================================================================
namespace
{
struct Move
{
    double file = 0.0, time = 0.0;      // this moment of the file goes to this time on the timeline
    float weight = 0.0f;
};

/** Makes warp points of them. What is cut off at the edges of the clip stays where it is. */
void applyMoves (Clip& clip, std::vector<Move> moves)
{
    auto changed = clip;
    changed.warp.clear();
    const auto edges = std::minmax ({ clip.toFileTime (clip.start), clip.toFileTime (clip.end) });

    for (const double edge : { edges.first, edges.second })
        if (edge > 0.002 && edge < clip.getFileLength() - 0.002)
            changed.setWarpPoint (edge, clip.getPlace (edge));

    // Strong ones first. The weak ones have to live with what is left, or stay where the others leave them.
    std::stable_sort (moves.begin(), moves.end(), [] (const auto& a, const auto& b) { return a.weight > b.weight; });

    for (const auto& move : moves)
    {
        const double place = changed.toPlace (move.time);
        const auto isTight = [&] (const auto& p) { return std::abs (p.file - move.file) < 0.04 || std::abs (p.place - place) < 0.03 || (p.file < move.file) != (p.place < place); };

        if (move.file > edges.first && move.file < edges.second && std::none_of (changed.warp.begin(), changed.warp.end(), isTight))
            changed.setWarpPoint (move.file, place);
    }

    clip.warp = std::move (changed.warp);
}
}

void AudioAnalysis::keepLengths (Clip& clip, const std::vector<Onset>& onsets)
{
    std::erase_if (clip.warp, [] (const auto& p) { return p.isEnd; });

    if (clip.warp.empty())
        return;

    const double length = clip.getFileLength();
    std::vector<Clip::WarpPoint> all;

    for (size_t i = 0; i <= clip.warp.size(); ++i)
    {
        const auto a = i == 0 ? Clip::WarpPoint() : clip.warp[i - 1];
        const auto b = i == clip.warp.size() ? Clip::WarpPoint { length, length, false } : clip.warp[i];

        if (i > 0)
            all.push_back (a);

        // The last sound between the two
        const auto next = std::lower_bound (onsets.begin(), onsets.end(), b.file - 0.003, [] (const auto& onset, double time) { return onset.time < time; });

        if (next == onsets.begin())
            continue;

        const double end = (next - 1)->end, before = end - a.file, after = b.file - end;

        if (before < 0.02 || after < 0.01)
            continue;

        const double low = b.place - after * Clip::maxWarp, high = b.place - after * Clip::minWarp;
        const double place = juce::jlimit (low, high, a.place + before);

        if (place - a.place > before * Clip::minWarp && place - a.place < before * Clip::maxWarp)
            all.push_back ({ end, place, true });
    }

    clip.warp = std::move (all);
}

void AudioAnalysis::quantise (Clip& clip, const std::vector<Onset>& onsets, const BeatMap& beats, double grid, double amount)
{
    std::vector<Move> moves;

    for (const auto& onset : onsets)
    {
        const double time = clip.toTime (onset.time);

        if (time < clip.start || time > clip.end || grid <= 0.0)
            continue;

        const double beat = beats.toBeats (time), target = beats.toSeconds (beats.snap (beat, grid));
        moves.push_back ({ onset.time, time + (target - time) * amount, onset.strength - (float) (std::abs (beats.toBeats (target) - beat) / grid) * 0.5f });
    }

    if (moves.empty())
        return;

    applyMoves (clip, std::move (moves));
    keepLengths (clip, onsets);
}

int AudioAnalysis::alignTo (Clip& clip, const std::vector<Clip>& lead, juce::AudioFormatManager& formats, double maxShift)
{
    constexpr double step = 0.01;
    const double from = clip.start, to = clip.end;
    const int count = (int) std::ceil ((to - from) / step), reach = (int) std::lround (maxShift / step), width = 2 * reach + 1;
    using Row = std::array<float, Spectrum::numBands>;

    const std::unique_ptr<juce::AudioFormatReader> own (formats.createReaderFor (clip.file));

    if (own == nullptr || count < 10)
        return 0;

    // Both as they are heard: the clip from its start to its end, the lead with some room around that
    const auto addClip = [&] (std::vector<Row>& rows, const Clip& source, juce::AudioFormatReader& reader, double origin)
    {
        const double first = juce::jmax (source.start, origin), last = juce::jmin (source.end, origin + (double) rows.size() * step);

        if (last <= first)
            return;

        const auto range = std::minmax ({ source.toFileTime (first), source.toFileTime (last) });
        const Spectrum spectrum (reader, 0.005, range.first - 0.1, range.second + 0.1);

        for (size_t i = 0; i < rows.size(); ++i)
            if (const double time = origin + (double) i * step; time >= first && time <= last)
                for (size_t band = 0; band < Spectrum::numBands; ++band)
                    rows[i][band] = juce::jmax (rows[i][band], spectrum.get (source.toFileTime (time), band));
    };

    std::vector<Row> mine ((size_t) count, Row {}), theirs ((size_t) (count + 2 * reach), Row {});
    std::vector<double> leadOnsets;
    addClip (mine, clip, *own, from);

    for (const auto& other : lead)
    {
        if (other.muted || other.end <= from - maxShift || other.start >= to + maxShift)
            continue;

        if (const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (other.file)); reader != nullptr)
        {
            addClip (theirs, other, *reader, from - maxShift);

            for (const auto& onset : findOnsets (*reader))
                if (const double time = other.toTime (onset.time); time >= other.start && time < other.end)
                    leadOnsets.push_back (time);
        }
    }

    if (leadOnsets.empty())
        return 0;

    std::sort (leadOnsets.begin(), leadOnsets.end());

    // Where they begin and end matters as much as how they sound.
    const auto addRises = [] (std::vector<Row>& rows)
    {
        std::vector<float> rises (rows.size(), 0.0f);

        for (size_t i = 2; i + 1 < rows.size(); ++i)
            for (size_t band = 0; band < Spectrum::numBands; ++band)
                rises[i] += juce::jmax (0.0f, rows[i + 1][band] - rows[i - 2][band]) / (float) Spectrum::numBands;

        return rises;
    };
    const auto myRises = addRises (mine), theirRises = addRises (theirs);

    // The cheapest way through both at once. shift is how many steps later (or earlier) the lead is.
    constexpr float bend = 0.02f, far = 1.0e20f;
    std::vector<float> cost ((size_t) width, 0.0f), previous;
    std::vector<signed char> steps ((size_t) count * (size_t) width, 0);

    for (int i = 0; i < count; ++i)
    {
        previous = cost;

        for (int shift = 0; shift < width; ++shift)
        {
            // From the same shift, one less (the lead ran on by two) or one more (it stood still)
            float best = previous[(size_t) shift];
            signed char way = 0;

            if (i > 0 && shift > 0 && previous[(size_t) shift - 1] + bend < best)
            {
                best = previous[(size_t) shift - 1] + bend;
                way = -1;
            }

            if (i > 0 && shift + 1 < width && previous[(size_t) shift + 1] + bend < best)
            {
                best = previous[(size_t) shift + 1] + bend;
                way = 1;
            }

            const auto &a = mine[(size_t) i], &b = theirs[(size_t) (i + shift)];
            float distance = std::abs (myRises[(size_t) i] - theirRises[(size_t) (i + shift)]) * 2.0f;

            for (size_t band = 0; band < Spectrum::numBands; ++band)
                distance += std::abs (a[band] - b[band]) / (float) Spectrum::numBands;

            cost[(size_t) shift] = juce::jmin (far, best + distance + (i == 0 ? (float) std::abs (shift - reach) * 0.002f : 0.0f));
            steps[(size_t) i * (size_t) width + (size_t) shift] = way;
        }
    }

    std::vector<int> shifts ((size_t) count);
    int shift = (int) (std::min_element (cost.begin(), cost.end()) - cost.begin());

    for (int i = count; --i >= 0;)
    {
        shifts[(size_t) i] = shift - reach;
        shift += steps[(size_t) i * (size_t) width + (size_t) shift];
    }

    std::vector<Move> moves;

    const auto ownOnsets = findOnsets (*own);

    for (const auto& onset : ownOnsets)
    {
        const double time = clip.toTime (onset.time);
        const int index = (int) std::lround ((time - from) / step);

        if (time < from || index >= count)
            continue;

        // The way is only right to about a syllable's rise. The lead's own onset nearby is exact.
        const double wanted = time + shifts[(size_t) index] * step;
        const auto next = std::lower_bound (leadOnsets.begin(), leadOnsets.end(), wanted);
        double nearest = next == leadOnsets.end() ? leadOnsets.back() : *next;

        if (next != leadOnsets.begin() && wanted - *(next - 1) < std::abs (nearest - wanted))
            nearest = *(next - 1);

        if (const double distance = std::abs (nearest - wanted); distance < 0.05)
            moves.push_back ({ onset.time, nearest, onset.strength - (float) distance * 5.0f });
    }

    if (moves.empty())
        return 0;

    applyMoves (clip, moves);
    keepLengths (clip, ownOnsets);
    return (int) moves.size();
}

std::map<juce::int64, std::vector<Clip::WarpPoint>> AudioAnalysis::alignTo (const Song& song, const std::set<juce::int64>& clipIDs, juce::int64 leadTrackID, juce::AudioFormatManager& formats)
{
    std::map<juce::int64, std::vector<Clip::WarpPoint>> warps;
    const auto* lead = song.findTrack (leadTrackID);

    if (lead == nullptr)
        return warps;

    for (const auto& track : song.tracks)
        if (track.id != leadTrackID)
            for (auto clip : track.clips)
                if (clipIDs.count (clip.id) > 0 && alignTo (clip, lead->clips, formats) > 0)
                    warps[clip.id] = clip.warp;

    return warps;
}

//==============================================================================
AudioAnalysis::Phase AudioAnalysis::comparePhase (const Clip& clip, const std::vector<Clip>& others, juce::AudioFormatManager& formats, double maxDelay)
{
    Phase result;
    const std::unique_ptr<juce::AudioFormatReader> own (formats.createReaderFor (clip.file));

    if (own == nullptr)
        return result;

    constexpr int order = 19, size = 1 << order, most = size / 2;
    const double rate = own->sampleRate;

    // In mono, as it is heard
    const auto mix = [&] (std::vector<float>& target, const Clip& source, juce::AudioFormatReader& reader, double origin, int count)
    {
        const auto range = std::minmax ({ source.toFileTime (origin), source.toFileTime (origin + count / rate) });
        const auto first = (juce::int64) std::floor (range.first * reader.sampleRate) - 1;
        juce::AudioBuffer<float> audio (2, (int) ((juce::int64) std::ceil (range.second * reader.sampleRate) + 3 - first));
        reader.read (&audio, 0, audio.getNumSamples(), first, true, true);
        audio.addFrom (0, 0, audio, 1, 0, audio.getNumSamples());

        for (int i = 0; i < count; ++i)
        {
            const double time = origin + i / rate;

            if (time < source.start || time >= source.end)
                continue;

            const double position = source.toFileTime (time) * reader.sampleRate - (double) first;
            const int index = juce::jlimit (0, audio.getNumSamples() - 2, (int) position);
            const float a = audio.getSample (0, index), b = audio.getSample (0, index + 1);
            target[(size_t) i] += (a + (b - a) * (float) (position - index)) * source.getGainAt (time) * (source.inverted ? -1.0f : 1.0f);
        }
    };

    // The part where the others are playing
    double from = clip.end, to = clip.start;

    for (const auto& other : others)
        if (! other.muted && other.end > clip.start && other.start < clip.end)
        {
            from = juce::jmin (from, juce::jmax (clip.start, other.start));
            to = juce::jmax (to, juce::jmin (clip.end, other.end));
        }

    if (to - from < 0.05)
        return result;

    // If it is long, the loudest piece will do.
    int count = (int) juce::jmin ((double) most, (to - from) * rate);

    if ((to - from) * rate > most)
    {
        double loudest = -1.0, best = from;

        for (double start = from; start + most / rate <= to; start += most / rate)
        {
            std::vector<float> piece ((size_t) most, 0.0f);
            mix (piece, clip, *own, start, most);
            double power = 0.0;

            for (const float sample : piece)
                power += (double) sample * sample;

            if (power > loudest)
            {
                loudest = power;
                best = start;
            }
        }

        from = best;
    }

    std::vector<float> a ((size_t) size * 2, 0.0f), b ((size_t) size * 2, 0.0f);
    mix (a, clip, *own, from, count);

    for (const auto& other : others)
        if (! other.muted && other.end > from && other.start < from + count / rate)
            if (const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (other.file)); reader != nullptr)
                mix (b, other, *reader, from, count);

    double powerA = 0.0, powerB = 0.0;

    for (int i = 0; i < count; ++i)
    {
        powerA += (double) a[(size_t) i] * a[(size_t) i];
        powerB += (double) b[(size_t) i] * b[(size_t) i];
    }

    if (powerA < 1.0e-9 || powerB < 1.0e-9)
        return result;

    juce::dsp::FFT fft (order);
    fft.performRealOnlyForwardTransform (a.data());
    fft.performRealOnlyForwardTransform (b.data());
    auto* x = reinterpret_cast<std::complex<float>*> (a.data());
    const auto* y = reinterpret_cast<const std::complex<float>*> (b.data());

    for (int i = 0; i < size; ++i)
        x[i] *= std::conj (y[i]);

    fft.performRealOnlyInverseTransform (a.data());
    const int reach = juce::jmin (size / 4, (int) std::lround (maxDelay * rate));
    const auto at = [&] (int delay) { return (double) a[(size_t) ((delay + size) % size)]; };
    int best = 0;

    for (int delay = -reach; delay <= reach; ++delay)
        if (std::abs (at (delay)) > std::abs (at (best)))
            best = delay;

    const double before = std::abs (at (best - 1)), middle = std::abs (at (best)), after = std::abs (at (best + 1)), bend = before - 2.0 * middle + after;
    result.delay = (best + (std::abs (best) < reach && bend < 0.0 ? 0.5 * (before - after) / bend : 0.0)) / rate;
    result.inverted = at (best) < 0.0;
    result.match = (float) juce::jmin (1.0, middle / std::sqrt (powerA * powerB));
    return result;
}

std::vector<juce::int64> AudioAnalysis::findLeads (const Song& song, const std::set<juce::int64>& clipIDs)
{
    struct Candidate { const Track* track; bool isChosen; };
    std::vector<Candidate> found;
    const auto isChosen = [&] (const Clip& clip) { return clipIDs.count (clip.id) > 0; };

    for (const auto& track : song.tracks)
    {
        const bool overlaps = std::any_of (track.clips.begin(), track.clips.end(), [&] (const auto& clip)
        {
            return ! clip.muted && std::any_of (song.tracks.begin(), song.tracks.end(), [&] (const auto& other)
            {
                return other.id != track.id && std::any_of (other.clips.begin(), other.clips.end(), [&] (const auto& c) { return isChosen (c) && c.end > clip.start && c.start < clip.end; });
            });
        });

        if (overlaps)
            found.push_back ({ &track, std::any_of (track.clips.begin(), track.clips.end(), isChosen) });
    }

    const auto keepOnly = [&] (auto test) // unless nothing would be left
    {
        if (std::any_of (found.begin(), found.end(), test))
            std::erase_if (found, [&] (const auto& c) { return ! test (c); });
    };
    const auto isNamed = [] (const Candidate& c, std::initializer_list<const char*> words)
    {
        return std::any_of (words.begin(), words.end(), [&] (const char* word) { return c.track->name.containsIgnoreCase (word); });
    };

    keepOnly ([&] (const Candidate& c) { return ! isNamed (c, { "beat", "instrumental", "doub", "dopp", "adlib", "ad-lib", "back", "fx" }); });
    keepOnly ([&] (const Candidate& c) { return isNamed (c, { "lead", "main", "haupt" }); });
    keepOnly ([] (const Candidate& c) { return ! c.isChosen; });

    std::vector<juce::int64> ids;

    for (const auto& c : found)
        ids.push_back (c.track->id);

    return ids;
}
