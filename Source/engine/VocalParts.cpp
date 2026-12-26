#include "VocalParts.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>

namespace
{
constexpr double hop = 0.01;

struct Frame
{
    float level = -120.0f;      // dB, without rumble
    float voicing = 0.0f;       // 1: vibrates evenly, 0: noise
    float hiss = 0.0f;          // the part of it above 5 kHz
};

std::vector<Frame> getFrames (juce::AudioFormatReader& reader)
{
    const double rate = reader.sampleRate;
    const int order = rate > 60000.0 ? 12 : 11, size = 1 << order, count = (int) ((double) reader.lengthInSamples / rate / hop) + 1;
    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) size), work ((size_t) size * 2), even ((size_t) size * 2, 0.0f);

    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);

    // The correlation of the window itself has to be taken out of that of the sound.
    const auto correlate = [&] (std::vector<float>& data)
    {
        for (int bin = 0; bin <= size / 2; ++bin)
        {
            const float power = juce::square (data[(size_t) bin * 2]) + juce::square (data[(size_t) bin * 2 + 1]);
            data[(size_t) bin * 2] = power;
            data[(size_t) bin * 2 + 1] = 0.0f;
        }

        for (int bin = 1; bin < size / 2; ++bin)
        {
            data[(size_t) (size - bin) * 2] = data[(size_t) bin * 2];
            data[(size_t) (size - bin) * 2 + 1] = 0.0f;
        }

        fft.performRealOnlyInverseTransform (data.data());
    };

    std::copy (window.begin(), window.end(), even.begin());
    fft.performRealOnlyForwardTransform (even.data(), true);
    correlate (even);

    std::vector<Frame> frames ((size_t) count);
    juce::AudioBuffer<float> audio (2, size);
    const int low = juce::jmax (1, (int) std::lround (110.0 * size / rate)), high = (int) (5000.0 * size / rate), top = juce::jmin (size / 2, (int) (16000.0 * size / rate));
    const int shortest = (int) (rate / 500.0), longest = (int) (rate / 70.0);

    for (int i = 0; i < count; ++i)
    {
        reader.read (&audio, 0, size, (juce::int64) std::llround (i * hop * rate) - size / 2, true, true);
        auto& frame = frames[(size_t) i];

        for (int channel = 0; channel < juce::jlimit (1, 2, (int) reader.numChannels); ++channel)
        {
            std::fill (work.begin(), work.end(), 0.0f);
            juce::FloatVectorOperations::multiply (work.data(), audio.getReadPointer (channel), window.data(), size);
            fft.performRealOnlyForwardTransform (work.data(), true);
            std::fill (work.begin(), work.begin() + low * 2, 0.0f);
            float sum = 0.0f, hiss = 0.0f;

            for (int bin = low; bin < top; ++bin)
            {
                const float power = juce::square (work[(size_t) bin * 2]) + juce::square (work[(size_t) bin * 2 + 1]);
                sum += power;
                hiss += bin >= high ? power : 0.0f;
            }

            const float level = 10.0f * std::log10 (sum / ((float) size * (float) size * 0.1875f) + 1.0e-12f); // that of a sine is its RMS

            if (level <= frame.level)
                continue;

            frame.level = level;
            frame.hiss = hiss / (sum + 1.0e-20f);
            frame.voicing = 0.0f;
            correlate (work);

            for (int lag = shortest; lag < longest; ++lag)
                frame.voicing = juce::jmax (frame.voicing, work[(size_t) lag] / (work[0] + 1.0e-20f) * even[0] / even[(size_t) lag]);
        }
    }

    return frames;
}

float getPercentile (std::vector<float> values, double part)
{
    const auto place = values.begin() + (std::ptrdiff_t) ((double) (values.size() - 1) * part);
    std::nth_element (values.begin(), place, values.end());
    return *place;
}
}

VocalParts VocalParts::find (juce::AudioFormatReader& reader)
{
    VocalParts parts;

    if (reader.sampleRate <= 0.0 || reader.lengthInSamples <= 0)
        return parts;

    const auto frames = getFrames (reader);
    const int count = (int) frames.size();
    std::vector<float> levels;

    for (const auto& frame : frames)
        if (frame.level > -100.0f) // digital silence says nothing about the room
            levels.push_back (frame.level);

    if (levels.empty())
        return parts;

    const float quietest = getPercentile (levels, 0.05), loudest = getPercentile (levels, 0.995);
    std::erase_if (levels, [&] (float level) { return level < loudest - 20.0f; });
    const float voice = getPercentile (levels, 0.5);
    const float floor = juce::jmin (quietest, voice - 24.0f); // without any pause, the quietest is a voice too
    const float limit = juce::jmin (juce::jmax (floor + 8.0f, voice - 45.0f), juce::jmax (voice - 20.0f, floor + 6.0f));

    if (voice < -70.0f)
        return parts;

    struct Stretch { int from = 0, to = 0; };
    std::vector<Stretch> sections;

    for (int i = 0; i < count; ++i)
    {
        if (frames[(size_t) i].level < limit)
            continue;

        Stretch section { i, i + 1 };
        float peak = frames[(size_t) i].level;

        while (section.to < count && frames[(size_t) section.to].level >= limit)
            peak = juce::jmax (peak, frames[(size_t) section.to++].level);

        i = section.to;

        // A window reaches 20 ms to each side, so a click alone fills four or five frames.
        if (section.to - section.from < 7 && peak < voice - 15.0f)
            continue;

        // The beginning and the end are softer than the rest.
        for (int k = 0; k < 6 && section.from > 0 && frames[(size_t) section.from - 1].level > limit - 4.0f; ++k)
            --section.from;

        for (int k = 0; k < 6 && section.to < count && frames[(size_t) section.to].level > limit - 4.0f; ++k)
            ++section.to;

        if (! sections.empty() && section.from <= sections.back().to)
            sections.back().to = section.to;
        else
            sections.push_back (section);
    }

    const double length = (double) reader.lengthInSamples / reader.sampleRate;
    const auto toRange = [&] (int from, int to) { return juce::Range<double> (juce::jlimit (0.0, length, from * hop - hop * 0.5), juce::jlimit (0.0, length, to * hop - hop * 0.5)); };

    for (const auto& section : sections)
    {
        parts.sounds.push_back (toRange (section.from, section.to));

        // A breath is noise, softer than the voice and longer than any consonant. It does not hang on the end of a word.
        const auto isAir = [&] (int i) { const auto& f = frames[(size_t) i]; return f.voicing < 0.5f && f.level < voice - 14.0f && f.hiss < 0.65f; };

        for (int i = section.from; i < section.to; ++i)
        {
            if (! isAir (i))
                continue;

            int end = i + 1;

            while (end < section.to && (isAir (end) || (end + 2 < section.to && isAir (end + 1) && isAir (end + 2))))
                ++end;

            std::vector<float> inside;

            for (int k = i; k < end; ++k)
                inside.push_back (frames[(size_t) k].level);

            const float usual = getPercentile (inside, 0.6);

            // Its own part of it: from dip to dip
            int from = i, to = end;
            const auto isDip = [&] (int k) { return frames[(size_t) k].level < usual - 7.0f; };

            while (from < to && isDip (from))
                ++from;

            while (to > from && isDip (to - 1))
                --to;

            for (int k = from + 5; k < to - 5; ++k)
                if (isDip (k) && isDip (k + 1))
                {
                    // Two sounds with a gap between them. The longer one counts, the other one is a consonant.
                    if (k - from > to - k)
                        to = k;
                    else
                        from = k + 2;
                }

            while (from < to && isDip (from))
                ++from;

            const bool opens = from > i || i - section.from <= 2, closes = to < end || section.to - end <= 2;
            const int frameCount = to - from;

            if (opens && frameCount <= 130 && frameCount >= (closes ? 13 : 20) && usual < voice - (closes ? 14.0f : 18.0f))
                parts.breaths.push_back (toRange (juce::jmax (section.from, from - 1), closes ? juce::jmin (section.to, to + 1) : to - 2));

            i = end;
        }
    }

    return parts;
}

//==============================================================================
namespace
{
/** Where a stretch of the file plays. */
juce::Range<double> toTimeline (const Clip& clip, juce::Range<double> range)
{
    const auto times = std::minmax ({ clip.toTime (range.getStart()), clip.toTime (range.getEnd()) });
    return { times.first, times.second };
}

bool isHeard (const Clip& clip, juce::Range<double> time, juce::Range<double> within)
{
    const double middle = time.getStart() + time.getLength() * 0.5;
    return middle >= juce::jmax (clip.start, within.getStart()) && middle <= juce::jmin (clip.end, within.getEnd());
}
}

int VocalParts::countBreaths (const Clip& clip, juce::Range<double> within) const
{
    return (int) std::count_if (breaths.begin(), breaths.end(), [&] (const auto& breath) { return isHeard (clip, toTimeline (clip, breath), within); });
}

int VocalParts::removePauses (Song& song, juce::int64 clipID, double shortest, juce::Range<double> within) const
{
    for (auto& track : song.tracks)
    {
        const auto found = std::find_if (track.clips.begin(), track.clips.end(), [&] (const auto& c) { return c.id == clipID; });

        if (found == track.clips.end())
            continue;

        const Clip clip = *found;
        const auto range = within.getIntersectionWith ({ clip.start, clip.end });

        if (range.isEmpty())
            return 0;

        std::vector<juce::Range<double>> heard;

        for (const auto& sound : sounds)
            if (const auto time = toTimeline (clip, sound); time.intersects ({ clip.start, clip.end }))
                heard.push_back (time.getIntersectionWith ({ clip.start, clip.end }));

        std::sort (heard.begin(), heard.end(), [] (const auto& a, const auto& b) { return a.getStart() < b.getStart(); });

        // The gaps between them, with the edges of the clip as neighbours that need no room
        std::vector<juce::Range<double>> gaps;
        double last = clip.start;
        bool hasLeft = false;

        const auto addGap = [&] (double end, bool hasRight)
        {
            if (end - last < shortest)
                return;

            const auto gap = juce::Range<double> (last + (hasLeft ? after : 0.0), juce::jmax (last, end - (hasRight ? before : 0.0))).getIntersectionWith (range);

            if (gap.getLength() > 0.02)
                gaps.push_back (gap);
        };

        for (const auto& sound : heard)
        {
            addGap (sound.getStart(), true);
            last = juce::jmax (last, sound.getEnd());
            hasLeft = true;
        }

        addGap (clip.end, false);

        if (gaps.empty())
            return 0;

        std::vector<Clip> pieces;
        double start = clip.start;

        const auto addPiece = [&] (double end)
        {
            if (end - start < 0.005)
                return;

            auto piece = clip;
            piece.start = start;
            piece.end = end;

            if (start > clip.start)
                piece.setFadeIn (0.02);

            if (end < clip.end)
                piece.setFadeOut (0.06);

            piece.constrain();
            pieces.push_back (piece);
        };

        for (const auto& gap : gaps)
        {
            addPiece (gap.getStart());
            start = gap.getEnd();
        }

        addPiece (clip.end);

        for (size_t i = 1; i < pieces.size(); ++i)
            pieces[i].id = song.nextID++;

        const auto place = track.clips.erase (found);
        track.clips.insert (place, pieces.begin(), pieces.end());
        return (int) gaps.size();
    }

    return 0;
}

int VocalParts::setBreathLevel (Song& song, juce::int64 clipID, float decibels, juce::Range<double> within) const
{
    auto* clip = song.findClip (clipID);

    if (clip == nullptr)
        return 0;

    int count = 0;

    for (const auto& breath : breaths)
    {
        const auto time = toTimeline (*clip, breath);

        if (! isHeard (*clip, time, within))
            continue;

        const double middle = time.getStart() + time.getLength() * 0.5;
        const float change = decibels - clip->gainCurve.getValue (clip->toFileTime (middle), 0.0f);

        if (std::abs (change) < 0.05f)
            continue;

        clip->changeGain (time.getStart(), time.getEnd(), change, 0.025);
        ++count;
    }

    return count;
}
