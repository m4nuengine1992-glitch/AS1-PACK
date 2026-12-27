#include "FlowGrid.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace
{
double median (std::vector<double> values)
{
    if (values.empty())
        return 0.0;

    const auto middle = values.begin() + (std::ptrdiff_t) (values.size() / 2);
    std::nth_element (values.begin(), middle, values.end());
    return *middle;
}

double getPeriod (const std::vector<double>& times)
{
    std::vector<double> gaps;

    for (size_t i = 1; i < times.size(); ++i)
        gaps.push_back (times[i] - times[i - 1]);

    return median (std::move (gaps));
}

/** The one that stands out most near a moment. Null: none within reach. */
const FlowGrid::Accent* findNear (const std::vector<FlowGrid::Accent>& accents, double time, double reach)
{
    const FlowGrid::Accent* best = nullptr;
    double bestScore = 0.0;

    for (auto a = std::lower_bound (accents.begin(), accents.end(), time - reach, [] (const auto& x, double t) { return x.time < t; }); a != accents.end() && a->time <= time + reach; ++a)
        if (const double score = (0.25 + a->strength) * (1.0 - 0.8 * std::abs (a->time - time) / reach); score > bestScore)
        {
            bestScore = score;
            best = &*a;
        }

    return best;
}

int wrap (int value, int size)      { return ((value % size) + size) % size; }
}

std::vector<FlowGrid::Accent> FlowGrid::findAccents (const std::vector<Clip>& clips, const std::function<const std::vector<AudioAnalysis::Onset>& (const juce::File&)>& getOnsets)
{
    std::vector<Accent> accents;

    for (const auto& clip : clips)
    {
        if (clip.muted)
            continue;

        for (const auto& onset : getOnsets (clip.file))
            if (const double time = clip.toTime (onset.time); time >= clip.start - 1.0e-6 && time < clip.end)
                accents.push_back ({ time, onset.strength * (float) (0.5 + juce::jmin (0.5, (onset.end - onset.time) * 2.0)) }); // what is stressed is longer as well
    }

    std::sort (accents.begin(), accents.end(), [] (const auto& a, const auto& b) { return a.time < b.time; });
    return accents;
}

FlowGrid::Beats FlowGrid::suggest (const std::vector<Accent>& accents, int beatsPerBar, double expectedBpm)
{
    if (accents.size() < 8)
        return {};

    // The strength over time, each accent as a small hill
    constexpr double hop = 0.01;
    const double origin = accents.front().time - 1.0;
    const int count = (int) ((accents.back().time - origin + 1.0) / hop);
    std::vector<double> hills ((size_t) count);

    for (const auto& accent : accents)
    {
        const double centre = (accent.time - origin) / hop;

        for (int i = juce::jmax (0, (int) centre - 8); i <= juce::jmin (count - 1, (int) centre + 9); ++i)
            hills[(size_t) i] += accent.strength * std::exp (-0.5 * std::pow ((i - centre) / 2.5, 2.0));
    }

    const double mean = std::accumulate (hills.begin(), hills.end(), 0.0) / count;
    double energy = 0.0;

    for (auto& hill : hills)
    {
        hill -= mean;
        energy += hill * hill;
    }

    const double spread = std::sqrt (energy / count);

    for (auto& hill : hills)
        hill /= juce::jmax (1.0e-9, spread);

    /** The best run of beats at about one tempo, that may give way a little from one to the next. */
    const auto track = [&] (double period, std::vector<double>& times)
    {
        constexpr double tightness = 90.0;
        const int shortest = (int) (period * 0.6), longest = (int) (period * 1.6);
        std::vector<double> costs, score ((size_t) count), total;
        std::vector<int> before ((size_t) count, -1);

        for (int gap = shortest; gap <= longest; ++gap)
            costs.push_back (-tightness * std::pow (std::log (gap / period), 2.0));

        for (int i = 0; i < count; ++i)
        {
            double best = 0.0;

            for (int gap = shortest; gap <= juce::jmin (longest, i); ++gap)
                if (const double s = score[(size_t) (i - gap)] + costs[(size_t) (gap - shortest)]; s > best)
                {
                    best = s;
                    before[(size_t) i] = i - gap;
                }

            score[(size_t) i] = hills[(size_t) i] + best;
        }

        int at = (int) (std::max_element (score.end() - juce::jmin (count, longest + 100), score.end()) - score.begin());
        const double result = score[(size_t) at];

        for (; at >= 0; at = before[(size_t) at])
            times.push_back (origin + at * hop);

        std::reverse (times.begin(), times.end());
        return result;
    };

    // Which tempo carries most per beat? Rap mostly lies between 70 and 110, the twice as fast one is the same music.
    double bestScore = -1.0e9;
    std::vector<double> best;
    const double centre = expectedBpm > 0.0 ? expectedBpm : 90.0, width = expectedBpm > 0.0 ? 0.1 : 0.35;

    for (double bpm = juce::jmax (40.0, centre * (1.0 - 1.4 * width)); bpm <= centre * (1.0 + 2.0 * width); bpm *= 1.03)
    {
        std::vector<double> times;
        const double sum = track (60.0 / bpm / hop, times);

        if (times.size() < 4)
            continue;

        const double score = sum / std::sqrt ((double) times.size()) * std::exp (-0.5 * std::pow (std::log2 (bpm / centre) / (width * 1.6), 2.0));

        if (score > bestScore)
        {
            bestScore = score;
            best = std::move (times);
        }
    }

    // Without what hangs over at both ends
    while (best.size() > 4 && best.front() < accents.front().time - 0.12)
        best.erase (best.begin());

    while (best.size() > 4 && best.back() > accents.back().time + 0.12)
        best.pop_back();

    // The one is where most of the weight is.
    Beats result { std::move (best), 0 };
    std::vector<double> weights ((size_t) beatsPerBar);

    for (size_t i = 0; i < result.times.size(); ++i)
        if (const auto* accent = findNear (accents, result.times[i], 0.07))
            weights[i % (size_t) beatsPerBar] += accent->strength;

    result.first = wrap (-(int) (std::max_element (weights.begin(), weights.end()) - weights.begin()), beatsPerBar);
    return result;
}

FlowGrid::Beats FlowGrid::fromTaps (std::vector<double> taps, const std::vector<Accent>& accents)
{
    std::sort (taps.begin(), taps.end());

    if (taps.size() < 4)
        return {};

    // Double hits. The period is that of the others.
    double period = getPeriod (taps);
    std::vector<double> clean;

    for (const double tap : taps)
        if (clean.empty() || tap - clean.back() > period * 0.4)
            clean.push_back (tap);

    period = getPeriod (clean);

    // How early or late the hand is on the whole. Only counts if most of the taps agree.
    std::vector<double> differences;

    for (const double tap : clean)
        if (const auto* accent = findNear (accents, tap, juce::jmin (0.13, period * 0.25)))
            differences.push_back (accent->time - tap);

    double offset = 0.0;

    if (differences.size() * 3 > clean.size())
    {
        const double middle = median (differences);
        std::vector<double> distances;

        for (const double difference : differences)
            distances.push_back (std::abs (difference - middle));

        if (median (std::move (distances)) < 0.045)
            offset = middle;
    }

    Beats beats;

    for (size_t i = 0; i < clean.size(); ++i)
    {
        if (i > 0)
        {
            // Missed ones, going by the tempo around here
            std::vector<double> around;

            for (size_t k = i > 4 ? i - 4 : 1; k < juce::jmin (clean.size(), i + 5); ++k)
                around.push_back (clean[k] - clean[k - 1]);

            const double gap = clean[i] - clean[i - 1];
            const int steps = juce::jmax (1, (int) std::lround (gap / juce::jmax (0.01, median (around))));

            for (int k = 1; k < steps; ++k)
                beats.times.push_back (clean[i - 1] + gap * k / steps + offset);
        }

        beats.times.push_back (clean[i] + offset);
    }

    return beats;
}

FlowGrid::Beats FlowGrid::fromMap (const BeatMap& map, double from, double to)
{
    Beats beats;
    const double first = std::ceil (juce::jmax (0.0, map.toBeats (from)) - 0.25);
    const auto bar = map.getBar (first);
    beats.first = juce::roundToInt (first - bar.start);

    for (double beat = first; map.toSeconds (beat) <= to + 0.05; beat += 1.0)
        beats.times.push_back (map.toSeconds (beat));

    return beats;
}

FlowGrid::Beats FlowGrid::twice (const Beats& beats, int beatsPerBar)
{
    Beats result;
    result.first = wrap (beats.first * 2, beatsPerBar);

    for (size_t i = 0; i < beats.times.size(); ++i)
    {
        if (i > 0)
            result.times.push_back ((beats.times[i - 1] + beats.times[i]) * 0.5);

        result.times.push_back (beats.times[i]);
    }

    return result;
}

FlowGrid::Beats FlowGrid::half (const Beats& beats, int beatsPerBar)
{
    // The one has to stay.
    Beats result;
    const int skipped = wrap (beats.first, 2);
    result.first = wrap ((beats.first + skipped) / 2, beatsPerBar);

    for (size_t i = (size_t) skipped; i < beats.times.size(); i += 2)
        result.times.push_back (beats.times[i]);

    return result;
}

BeatMap FlowGrid::makeMap (const Beats& beats, const std::vector<Accent>& accents, double follow, int beatsPerBar)
{
    BeatMap map;
    map.beatsPerBar = beatsPerBar;
    const auto count = beats.times.size();

    if (count < 2)
        return map;

    std::vector<double> close, times;

    for (size_t i = 0; i < count; ++i)
    {
        const double gap = i > 0 ? beats.times[i] - beats.times[i - 1] : beats.times[1] - beats.times[0];
        const auto* accent = findNear (accents, beats.times[i], juce::jmin (0.09, gap * 0.16));
        close.push_back (accent != nullptr ? accent->time : beats.times[i]);
    }

    // The straight line through the beats around each one. The less it follows, the further it looks,
    // so first the shaking goes, then the swaying, and only in the end the drift.
    const double width = follow > 1.0e-3 ? (1.0 - follow) / follow * 4.0 : 1.0e9;
    double period = 0.0;
    const auto getLine = [&] (size_t at, double reach)
    {
        double weights = 0.0, index = 0.0, time = 0.0, above = 0.0, below = 0.0;
        const auto getWeight = [&] (size_t k) { return std::exp (-0.5 * std::pow (((double) k - (double) at) / reach, 2.0)); };

        for (size_t k = 0; k < count; ++k)
        {
            const double weight = getWeight (k);
            weights += weight;
            index += weight * (double) k;
            time += weight * close[k];
        }

        index /= weights;
        time /= weights;

        for (size_t k = 0; k < count; ++k)
        {
            above += getWeight (k) * ((double) k - index) * (close[k] - time);
            below += getWeight (k) * std::pow ((double) k - index, 2.0);
        }

        period = above / juce::jmax (1.0e-12, below);
        return time + ((double) at - index) * period;
    };

    for (size_t i = 0; i < count; ++i)
        times.push_back (width < 0.3 ? close[i] : getLine (i, width));

    getLine (0, 1.0e9);
    period = juce::jlimit (60.0 / BeatMap::maxBpm, 60.0 / BeatMap::minBpm, period);

    // What comes before takes whole bars, at about the same tempo. Only if there is no room for that, the grid begins a little later.
    const double usual = 60.0 / period;
    map.bpm = usual;

    for (size_t i = 0; i < count; ++i)
    {
        const int place = wrap (beats.first + (int) i, beatsPerBar);
        double number = -1.0, nearest = std::log (2.6);

        if (place == 0 && std::abs (times[i]) < 1.0e-6)
            number = 0.0;
        else if (times[i] > 0.0)
            for (double candidate = place > 0 ? place : beatsPerBar; candidate <= times[i] / period * 2.6; candidate += beatsPerBar)
                if (const double lead = candidate * 60.0 / times[i], distance = std::abs (std::log (lead / usual)); lead > BeatMap::minBpm && lead < BeatMap::maxBpm && distance < nearest)
                {
                    nearest = distance;
                    number = candidate;
                }

        if (number < 0.0)
            continue;

        std::vector<BeatMap::Anchor> anchors;

        for (size_t k = i; k < count; ++k)
            anchors.push_back ({ number + (double) (k - i), times[k] });

        map.follow (anchors);
        map.setTempoAt (anchors.back().beat, usual); // and the song goes on
        break;
    }

    return map;
}
