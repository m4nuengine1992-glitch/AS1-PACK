#include "BeatMap.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr double tolerance = 1.0e-6;

template <typename Change>
auto findNext (const std::vector<Change>& changes, double beat) noexcept      // the first one after it
{
    return std::upper_bound (changes.begin(), changes.end(), beat, [] (double b, const auto& change) { return b < change.beat; });
}
}

double BeatMap::toSeconds (double beat) const noexcept
{
    if (tempos.empty() || beat <= tempos.front().beat)
        return beat * (60.0 / bpm);

    const auto& last = *(findNext (tempos, beat) - 1);
    return tempos.front().beat * (60.0 / bpm) + last.offset + (beat - last.beat) * (60.0 / last.bpm);
}

double BeatMap::toBeats (double seconds) const noexcept
{
    if (tempos.empty())
        return seconds / (60.0 / bpm);

    const double after = seconds - tempos.front().beat * (60.0 / bpm);

    if (after <= 0.0)
        return seconds / (60.0 / bpm);

    const auto& last = *(std::upper_bound (tempos.begin(), tempos.end(), after, [] (double s, const auto& t) { return s < t.offset; }) - 1);
    return last.beat + (after - last.offset) / (60.0 / last.bpm);
}

double BeatMap::getTempoAt (double beat) const noexcept
{
    const auto next = findNext (tempos, beat + tolerance);
    return next == tempos.begin() ? bpm : (next - 1)->bpm;
}

BeatMap::Bar BeatMap::getBar (double beat) const noexcept
{
    double start = 0.0;
    int number = 0, length = beatsPerBar;

    for (const auto& metre : metres)
    {
        if (metre.beat > beat + tolerance)
            break;

        number += (int) std::ceil ((metre.beat - start) / length - tolerance);
        start = metre.beat;
        length = metre.beatsPerBar;
    }

    const double bars = std::floor ((beat - start) / length + tolerance);
    return { number + (int) bars, start + bars * length, length };
}

double BeatMap::getBarStart (int number) const noexcept
{
    double start = 0.0;
    int first = 0, length = beatsPerBar;

    for (const auto& metre : metres)
    {
        const int next = first + (int) std::ceil ((metre.beat - start) / length - tolerance);

        if (next > number)
            break;

        first = next;
        start = metre.beat;
        length = metre.beatsPerBar;
    }

    return start + (double) (number - first) * length;
}

double BeatMap::snapToBar (double beat) const noexcept
{
    const auto bar = getBar (beat);
    const double next = getBarStart (bar.number + 1);
    return beat - bar.start < next - beat ? bar.start : next;
}

double BeatMap::snap (double beat, double grid) const noexcept
{
    const auto bar = getBar (beat);

    if (grid > bar.length - tolerance)
    {
        const int bars = std::max (1, (int) std::lround (grid / beatsPerBar));

        if (bars == 1)
            return snapToBar (beat);

        const int below = (int) std::floor ((double) bar.number / bars) * bars;
        const double before = getBarStart (below), after = getBarStart (below + bars);
        return beat - before < after - beat ? before : after;
    }

    return std::min (bar.start + std::round ((beat - bar.start) / grid) * grid, getBarStart (bar.number + 1));
}

//==============================================================================
void BeatMap::setTempos (std::vector<Tempo> changes, bool tidy)
{
    std::stable_sort (changes.begin(), changes.end(), [] (const auto& a, const auto& b) { return a.beat < b.beat; });
    tempos.clear();

    for (auto& change : changes)
    {
        change.bpm = std::clamp (change.bpm, minBpm, maxBpm);

        if (change.beat <= tolerance)
        {
            bpm = change.bpm;
            continue;
        }

        // Of two at the same place the later one counts.
        if (! tempos.empty() && change.beat - tempos.back().beat < tolerance)
            tempos.pop_back();

        const double before = tempos.empty() ? bpm : tempos.back().bpm;

        if (tidy && std::abs (change.bpm - before) < 1.0e-9)
            continue;

        change.offset = tempos.empty() ? 0.0 : tempos.back().offset + (change.beat - tempos.back().beat) * (60.0 / tempos.back().bpm);
        tempos.push_back (change);
    }
}

void BeatMap::setMetres (std::vector<Metre> changes)
{
    std::stable_sort (changes.begin(), changes.end(), [] (const auto& a, const auto& b) { return a.beat < b.beat; });
    metres.clear();

    for (auto& change : changes)
    {
        change.beatsPerBar = std::clamp (change.beatsPerBar, 1, 16);
        change.beat = std::round (change.beat);

        if (change.beat < 0.5)
        {
            beatsPerBar = change.beatsPerBar;
            continue;
        }

        if (! metres.empty() && change.beat - metres.back().beat < 0.5)
            metres.pop_back();

        // The same metre again only matters if it cuts a bar short.
        if (const auto bar = getBar (change.beat); bar.length != change.beatsPerBar || std::abs (bar.start - change.beat) > tolerance)
            metres.push_back (change);
    }
}

void BeatMap::setTempoAt (double beat, double newBpm)
{
    auto changes = tempos;
    std::erase_if (changes, [beat] (const auto& t) { return std::abs (t.beat - beat) < tolerance; });
    changes.push_back ({ beat, newBpm });
    setTempos (std::move (changes), false);
}

void BeatMap::setMetreAt (double beat, int newBeatsPerBar)
{
    auto changes = metres;
    std::erase_if (changes, [beat] (const auto& m) { return std::abs (m.beat - std::round (beat)) < 0.5; });
    changes.push_back ({ beat, newBeatsPerBar });
    setMetres (std::move (changes));
}

void BeatMap::follow (const std::vector<Anchor>& anchors)
{
    std::vector<Tempo> changes;
    Anchor last;

    for (const auto& anchor : anchors)
    {
        const double beats = anchor.beat - last.beat, seconds = anchor.seconds - last.seconds;

        if (beats < tolerance || seconds <= 0.0 || beats * 60.0 / seconds < minBpm || beats * 60.0 / seconds > maxBpm)
            continue;

        changes.push_back ({ last.beat, beats * 60.0 / seconds });
        last = anchor;
    }

    if (! changes.empty())
        setTempos (std::move (changes));
}

void BeatMap::bend (double beat, double seconds, double fixedBefore, double fixedAfter)
{
    if (fixedBefore >= beat - tolerance || fixedAfter <= beat + tolerance)
        return;

    const double start = toSeconds (fixedBefore), end = toSeconds (fixedAfter), before = beat - fixedBefore, after = fixedAfter - beat;
    const double low = std::max (start + before * 60.0 / maxBpm, end - after * 60.0 / minBpm), high = std::min (start + before * 60.0 / minBpm, end - after * 60.0 / maxBpm);

    if (low > high)
        return;

    seconds = std::clamp (seconds, low, high);
    const double afterwards = getTempoAt (fixedAfter);
    auto changes = tempos;
    std::erase_if (changes, [=] (const auto& t) { return t.beat > fixedBefore - tolerance && t.beat < fixedAfter + tolerance; });
    changes.push_back ({ fixedBefore, before * 60.0 / (seconds - start) });
    changes.push_back ({ beat, after * 60.0 / (end - seconds) });
    changes.push_back ({ fixedAfter, afterwards });
    setTempos (std::move (changes));
}

void BeatMap::shift (double beat, double seconds, double fixedBefore)
{
    const double beats = beat - fixedBefore, start = toSeconds (fixedBefore), afterwards = getTempoAt (beat);

    if (beats < tolerance)
        return;

    auto changes = tempos;
    std::erase_if (changes, [=] (const auto& t) { return t.beat > fixedBefore - tolerance && t.beat < beat + tolerance; });
    changes.push_back ({ fixedBefore, beats * 60.0 / std::clamp (seconds - start, beats * 60.0 / maxBpm, beats * 60.0 / minBpm) });
    changes.push_back ({ beat, afterwards });
    setTempos (std::move (changes));
}

//==============================================================================
std::vector<BeatMap::Tempo> BeatMap::copyTempos (double from, double to) const
{
    std::vector<Tempo> copy { { 0.0, getTempoAt (from) } };

    for (const auto& tempo : tempos)
        if (tempo.beat > from + tolerance && tempo.beat < to - tolerance)
            copy.push_back ({ tempo.beat - from, tempo.bpm });

    return copy;
}

std::vector<BeatMap::Metre> BeatMap::copyMetres (double from, double to) const
{
    std::vector<Metre> copy { { 0.0, getBar (from).length } };

    for (const auto& metre : metres)
        if (metre.beat > from + tolerance && metre.beat < to - tolerance)
            copy.push_back ({ metre.beat - from, metre.beatsPerBar });

    return copy;
}

void BeatMap::insert (double at, double beats, std::vector<Tempo> newTempos, std::vector<Metre> newMetres)
{
    const auto before = at > 0.5 ? at - 1.0e-3 : at;

    if (newTempos.empty())
        newTempos.push_back ({ 0.0, getTempoAt (before) });

    if (newMetres.empty())
        newMetres.push_back ({ 0.0, getBar (before).length });

    const bool changesMetre = newMetres.size() > 1 || newMetres.front().beatsPerBar != getBar (at).length;
    const auto put = [&] (const auto& old, auto inside, auto behind)
    {
        std::vector<typename std::decay_t<decltype (old)>::value_type> result;

        for (auto change : inside)
        {
            change.beat += at;
            result.push_back (change);
        }

        behind.beat = at + beats;
        result.push_back (behind);

        for (auto change : old)
        {
            if (change.beat > at - tolerance && change.beat < at + tolerance)
                continue;

            change.beat += change.beat > at ? beats : 0.0;
            result.push_back (change);
        }

        return result;
    };

    auto changedTempos = put (tempos, std::move (newTempos), Tempo { 0.0, getTempoAt (at) });
    auto changedMetres = put (metres, std::move (newMetres), Metre { 0.0, getBar (at).length });

    setTempos (std::move (changedTempos));

    if (! metres.empty() || changesMetre)
        setMetres (std::move (changedMetres));
}

void BeatMap::remove (double from, double to)
{
    const auto cut = [=] (const auto& old, auto behind)
    {
        std::vector<typename std::decay_t<decltype (old)>::value_type> result;

        for (auto change : old)
        {
            if (change.beat > from - tolerance && change.beat < to + tolerance)
                continue;

            change.beat -= change.beat > to ? to - from : 0.0;
            result.push_back (change);
        }

        behind.beat = from;
        result.push_back (behind);
        return result;
    };

    auto changedTempos = cut (tempos, Tempo { 0.0, getTempoAt (to) });
    auto changedMetres = cut (metres, Metre { 0.0, getBar (to).length });
    setTempos (std::move (changedTempos));

    if (! metres.empty())
        setMetres (std::move (changedMetres));
}
