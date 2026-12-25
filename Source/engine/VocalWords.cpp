#include "VocalWords.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
/** Where a moment of the file would be on the timeline without any warping. */
double toOriginalTime (const Clip& clip, double file)
{
    const double place = file * clip.stretch;
    return clip.reversed ? clip.fileStart + clip.fileLength - place : clip.fileStart + place;
}

struct Sound
{
    const Clip* clip = nullptr;
    double from = 0.0, to = 0.0;        // in the file
    double start = 0.0, end = 0.0;      // on the timeline, unwarped
    float strength = 0.0f;
};

constexpr double same = 0.0015;
}

int VocalWords::countSyllables (const juce::String& word)
{
    static const auto vowels = juce::String::fromUTF8 ("aeiouyäöü");
    int count = 0;
    bool inside = false;

    const auto lower = word.toLowerCase();

    for (auto p = lower.getCharPointer(); ! p.isEmpty(); ++p)
    {
        const bool vowel = vowels.containsChar (*p);
        count += vowel && ! inside ? 1 : 0;
        inside = vowel;
    }

    return juce::jmax (1, count);
}

std::vector<VocalWords::Word> VocalWords::place (const juce::String& line, const std::vector<Voice>& voices, double start, double end)
{
    std::vector<Sound> sounds;

    for (const auto& [clip, onsets] : voices)
        if (clip != nullptr && onsets != nullptr && ! clip->muted)
            for (const auto& onset : *onsets)
            {
                const double heard = clip->toTime (onset.time), a = toOriginalTime (*clip, onset.time), b = toOriginalTime (*clip, onset.end);

                if (heard >= clip->start && heard < clip->end && a >= start && a < end)
                    sounds.push_back ({ clip, onset.time, onset.end, a, juce::jmax (a, b), onset.strength });
            }

    std::sort (sounds.begin(), sounds.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
    const auto words = juce::StringArray::fromTokens (line, " \t", {});
    juce::StringArray texts;

    for (const auto& word : words)
        if (word.isNotEmpty())
            texts.add (word);

    std::vector<Word> result;

    if (sounds.empty())
        return result;

    if (texts.isEmpty())
    {
        for (const auto& sound : sounds)
            result.push_back ({ {}, sound.clip->id, sound.from, sound.to });

        return result;
    }

    // Where each word would begin if every syllable took the same time
    const int numWords = texts.size(), numSounds = (int) sounds.size();
    std::vector<double> expected, lengths;
    double total = 0.0;

    for (const auto& text : texts)
    {
        expected.push_back (total);
        lengths.push_back (countSyllables (text));
        total += lengths.back();
    }

    const double first = sounds.front().start, syllable = juce::jmax (0.03, (sounds.back().end - first) / total);

    for (auto& e : expected)
        e = first + e * syllable;

    // The cheapest way to give words to sounds. The first word gets the first sound, a word may go without.
    constexpr double far = 1.0e9, without = 1.4;
    std::vector<std::vector<double>> cost ((size_t) numWords, std::vector<double> ((size_t) numSounds, far));     // word i or an earlier one took sound j last
    std::vector<std::vector<int>> from ((size_t) numWords, std::vector<int> ((size_t) numSounds, -1));             // -2: went without
    cost[0][0] = 0.0;

    for (int i = 1; i < numWords; ++i)
    {
        double best = far;
        int bestSound = -1;

        for (int j = 0; j < numSounds; ++j)
        {
            const auto& sound = sounds[(size_t) j];

            if (bestSound >= 0)
            {
                cost[(size_t) i][(size_t) j] = best + std::abs (sound.start - expected[(size_t) i]) / syllable + 0.5 * (1.0 - sound.strength);
                from[(size_t) i][(size_t) j] = bestSound;
            }

            const double before = cost[(size_t) i - 1][(size_t) j];

            if (before + without < cost[(size_t) i][(size_t) j])
            {
                cost[(size_t) i][(size_t) j] = before + without;
                from[(size_t) i][(size_t) j] = -2;
            }

            if (before < best)
            {
                best = before;
                bestSound = j;
            }
        }
    }

    std::vector<int> taken ((size_t) numWords, -1);
    const auto& last = cost.back();
    int sound = (int) (std::min_element (last.begin(), last.end()) - last.begin());

    for (int i = numWords - 1; i > 0; --i)
        if (const int before = from[(size_t) i][(size_t) sound]; before != -2)
        {
            taken[(size_t) i] = sound;
            sound = before;
        }

    taken[0] = 0;

    // Words without a sound of their own share that of the one before.
    for (int i = 0; i < numWords;)
    {
        int next = i + 1;

        while (next < numWords && taken[(size_t) next] < 0)
            ++next;

        const auto& begin = sounds[(size_t) taken[(size_t) i]];
        const int lastSound = next < numWords ? taken[(size_t) next] - 1 : numSounds - 1;
        double fileEnd = begin.to, share = 0.0;

        for (int s = taken[(size_t) i]; s <= lastSound; ++s)
            if (sounds[(size_t) s].clip == begin.clip)
                fileEnd = juce::jmax (fileEnd, sounds[(size_t) s].to);

        for (int k = i; k < next; ++k)
            share += lengths[(size_t) k];

        double at = begin.from;

        for (int k = i; k < next; ++k)
        {
            const double to = k + 1 == next ? fileEnd : at + (fileEnd - begin.from) * lengths[(size_t) k] / share;
            result.push_back ({ texts[k], begin.clip->id, at, to });
            at = to;
        }

        i = next;
    }

    return result;
}

double VocalWords::getShift (const Clip& clip, const Word& word)
{
    return (clip.getPlace (word.from) - word.from) * clip.stretch * (clip.reversed ? -1.0 : 1.0);
}

void VocalWords::setShift (Clip& clip, const Word& word, const Word* before, const Word* after, double seconds)
{
    constexpr double pause = 0.03;
    const double length = clip.getFileLength();
    double left = 0.0, right = length;

    if (before != nullptr && before->clipID == word.clipID)
        left = before->to < word.from - pause ? before->to : before->from;

    if (after != nullptr && after->clipID == word.clipID)
        right = after->from > word.to + pause ? after->from : after->to;

    const double leftPlace = clip.getPlace (left), rightPlace = clip.getPlace (right);
    std::erase_if (clip.warp, [&] (const auto& p) { return p.file > left + same && p.file < right - same; });

    if (left > same)
        clip.setWarpPoint (left, leftPlace);

    if (right < length - same)
        clip.setWarpPoint (right, rightPlace);

    const double shift = seconds / clip.stretch * (clip.reversed ? -1.0 : 1.0);
    clip.setWarpPoint (word.from, word.from + shift);
    const auto end = clip.setWarpPoint (word.to, clip.getPlace (word.from) + word.to - word.from);
    clip.warp[end].isEnd = true;

    if (std::all_of (clip.warp.begin(), clip.warp.end(), [] (const auto& p) { return std::abs (p.place - p.file) < 1.0e-6; }))
        clip.warp.clear();
}

float VocalWords::getGain (const Clip& clip, const Word& word)
{
    return clip.gainCurve.getValue ((word.from + word.to) * 0.5, 0.0f);
}

void VocalWords::setGain (Clip& clip, const Word& word, float decibels)
{
    auto& points = clip.gainCurve.points;
    decibels = juce::jlimit (Clip::lowestLineGain, Clip::highestLineGain, decibels);
    std::vector<size_t> inside;
    bool hasEnds[2] { false, false };

    for (size_t i = 0; i < points.size(); ++i)
    {
        if (std::abs (points[i].time - word.from) < same)
            hasEnds[0] = true;
        else if (std::abs (points[i].time - word.to) < same)
            hasEnds[1] = true;
        else if (points[i].time > word.from && points[i].time < word.to)
            inside.push_back (i);
    }

    if (! hasEnds[0] || ! hasEnds[1] || inside.size() != 2)
    {
        const auto first = clip.addGainStep (word.from, word.to);
        inside = { first, first + 1 };
    }

    for (const auto i : inside)
        points[i].value = decibels;

    if (std::all_of (points.begin(), points.end(), [] (const auto& p) { return std::abs (p.value) < 0.01f; }))
        points.clear();
}
