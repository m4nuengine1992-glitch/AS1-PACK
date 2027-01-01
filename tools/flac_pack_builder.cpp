#include "engine/Resampler.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace
{
constexpr double kTargetRate = 44100.0;
constexpr double kLoopStartSec = 2.0; // must match RecordedInstrument::loopStart
constexpr double kLoopFadeSec = 0.5;
constexpr double kLoopMinLenSec = 3.2;
constexpr double kLoopMinEndSec = 3.4;
constexpr double kLoopMaxEndSec = 4.8;
constexpr double kTargetPeak = 0.75;

struct Entry
{
    juce::String name;
    juce::File wavFile;
    int midiKey = -1;
    bool isLooped = false;
    double maxSec = 0.0;
    double latestAttackSec = 0.02;
};

struct ProcessedZone
{
    int midiKey = 60;
    juce::AudioBuffer<float> audio;
    bool looped = false;
    double loopCorr = 0.0;
};

juce::AudioBuffer<float> loadStereo44k (juce::AudioFormatManager& fm, const juce::File& file, juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr)
    {
        error = "Cannot read: " + file.getFullPathName();
        return {};
    }

    const int srcChannels = (int) reader->numChannels;
    const juce::int64 srcLen = reader->lengthInSamples;
    if (srcChannels <= 0 || srcLen <= 0)
    {
        error = "Empty audio: " + file.getFullPathName();
        return {};
    }

    // Cap reading to 16 seconds to keep memory & processing bounded.
    const juce::int64 maxRead = (juce::int64) std::llround (reader->sampleRate * 16.0);
    const juce::int64 readLen = std::min (srcLen, maxRead);

    juce::AudioBuffer<float> raw (std::max (2, srcChannels), (int) readLen);
    reader->read (&raw, 0, (int) readLen, 0, true, srcChannels > 1);
    if (srcChannels == 1)
        raw.copyFrom (1, 0, raw, 0, 0, (int) readLen);

    Resampler resampler (reader->sampleRate, kTargetRate);
    if (resampler.isPassThrough())
    {
        juce::AudioBuffer<float> out (2, (int) readLen);
        out.copyFrom (0, 0, raw, 0, 0, (int) readLen);
        out.copyFrom (1, 0, raw, 1, 0, (int) readLen);
        return out;
    }

    const int hw = resampler.getHalfWidth();
    const int padLen = (int) readLen + 2 * hw;
    juce::AudioBuffer<float> padded (2, padLen);
    padded.clear();
    padded.copyFrom (0, hw, raw, 0, 0, (int) readLen);
    padded.copyFrom (1, hw, raw, 1, 0, (int) readLen);

    const int outLen = (int) resampler.toOutputLength (readLen);
    juce::AudioBuffer<float> out (2, outLen);
    const float* inL = padded.getReadPointer (0);
    const float* inR = padded.getReadPointer (1);
    float* outL = out.getWritePointer (0);
    float* outR = out.getWritePointer (1);

    for (int i = 0; i < outLen; ++i)
    {
        const double pos = resampler.toSourcePosition (i) + (double) hw;
        const double maxPos = (double) (padLen - hw - 1);
        if (pos < (double) hw || pos > maxPos)
        {
            outL[i] = 0.0f;
            outR[i] = 0.0f;
            continue;
        }
        auto s = resampler.interpolate (inL, inR, 0, pos);
        outL[i] = s.first;
        outR[i] = s.second;
    }
    return out;
}

int detectMidiKeyYin (const juce::AudioBuffer<float>& buf)
{
    const int n = buf.getNumSamples();
    if (n < 2048)
        return 60;

    // Pick a stable analysis window after initial attack.
    int start = std::min (n / 4, (int) (0.25 * kTargetRate));
    int win = std::min (n - start, (int) (0.12 * kTargetRate));
    if (win < 2048)
    {
        start = 0;
        win = std::min (n, 8192);
    }

    const int halfWin = std::min (win / 2, 2048);
    const int minLag = std::max (2, (int) std::floor (kTargetRate / 2100.0));
    const int maxLag = std::min (halfWin - 1, (int) std::ceil (kTargetRate / 32.0));
    if (maxLag <= minLag)
        return 60;

    std::vector<float> mono ((size_t) win, 0.0f);
    const float* l = buf.getReadPointer (0);
    const float* r = buf.getReadPointer (1);
    for (int i = 0; i < win; ++i)
        mono[(size_t) i] = 0.5f * (l[start + i] + r[start + i]);

    std::vector<double> diff ((size_t) (maxLag + 1), 0.0);
    for (int tau = 1; tau <= maxLag; ++tau)
    {
        double sum = 0.0;
        for (int i = 0; i < halfWin; ++i)
        {
            const double d = (double) mono[(size_t) i] - (double) mono[(size_t) (i + tau)];
            sum += d * d;
        }
        diff[(size_t) tau] = sum;
    }

    std::vector<double> cmnd ((size_t) (maxLag + 1), 1.0);
    double runningSum = 0.0;
    for (int tau = 1; tau <= maxLag; ++tau)
    {
        runningSum += diff[(size_t) tau];
        cmnd[(size_t) tau] = runningSum > 0.0 ? diff[(size_t) tau] * tau / runningSum : 1.0;
    }

    int bestTau = -1;
    for (int tau = minLag; tau < maxLag; ++tau)
    {
        if (cmnd[(size_t) tau] < 0.15)
        {
            while (tau + 1 < maxLag && cmnd[(size_t) (tau + 1)] < cmnd[(size_t) tau])
                ++tau;
            bestTau = tau;
            break;
        }
    }

    if (bestTau < 0)
    {
        double bestVal = 1.0e9;
        for (int tau = minLag; tau <= maxLag; ++tau)
        {
            if (cmnd[(size_t) tau] < bestVal)
            {
                bestVal = cmnd[(size_t) tau];
                bestTau = tau;
            }
        }
    }

    double refinedTau = (double) bestTau;
    if (bestTau > 1 && bestTau < maxLag)
    {
        const double y0 = cmnd[(size_t) (bestTau - 1)];
        const double y1 = cmnd[(size_t) bestTau];
        const double y2 = cmnd[(size_t) (bestTau + 1)];
        const double denom = (y0 - 2.0 * y1 + y2);
        if (std::abs (denom) > 1.0e-12)
            refinedTau += 0.5 * (y0 - y2) / denom;
    }

    if (refinedTau <= 0.0)
        return 60;
    const double hz = kTargetRate / refinedTau;
    const double midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
    return juce::jlimit (21, 108, (int) std::llround (midi));
}

juce::AudioBuffer<float> trimAttack (const juce::AudioBuffer<float>& in, double latestAttackSec)
{
    const int n = in.getNumSamples();
    if (n <= 64)
        return in;

    const float* l = in.getReadPointer (0);
    const float* r = in.getReadPointer (1);

    // Moving RMS over ~5 ms window (220 samples at 44.1 kHz).
    const int envWin = 220;
    std::vector<double> env ((size_t) n, 0.0);
    double sumSq = 0.0;
    double maxEnv = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double p = 0.5 * ((double) l[i] * l[i] + (double) r[i] * r[i]);
        sumSq += p;
        if (i >= envWin)
        {
            const int old = i - envWin;
            sumSq -= 0.5 * ((double) l[old] * l[old] + (double) r[old] * r[old]);
        }
        const int denom = std::min (i + 1, envWin);
        const double e = std::sqrt (std::max (0.0, sumSq / (double) denom));
        env[(size_t) i] = e;
        if (e > maxEnv)
            maxEnv = e;
    }

    if (maxEnv <= 1.0e-6)
        return in;

    int first = 0;
    for (int i = 0; i < n; ++i)
    {
        if (env[(size_t) i] > 0.02 * maxEnv)
        {
            first = i;
            break;
        }
    }

    const int attackLimit = std::min (n, first + (int) (0.8 * kTargetRate));
    double localMax = 0.0;
    for (int i = first; i < attackLimit; ++i)
        if (env[(size_t) i] > localMax)
            localMax = env[(size_t) i];

    int half = first;
    for (int i = first; i < attackLimit; ++i)
    {
        if (env[(size_t) i] > 0.55 * localMax)
        {
            half = i;
            break;
        }
    }

    int start = std::max ({ 0, first - 40, half - (int) std::llround (latestAttackSec * kTargetRate) });
    start = std::min (start, n - 64);

    const int outLen = n - start;
    juce::AudioBuffer<float> out (2, outLen);
    out.copyFrom (0, 0, in, 0, start, outLen);
    out.copyFrom (1, 0, in, 1, start, outLen);

    const int fadeLen = (start > first)
        ? std::min ({ outLen, (int) (0.004 * kTargetRate), std::max (1, half - start) })
        : std::min (outLen, 30);

    float* outL = out.getWritePointer (0);
    float* outR = out.getWritePointer (1);
    for (int i = 0; i < fadeLen; ++i)
    {
        const float g = fadeLen > 1 ? (float) i / (float) (fadeLen - 1) : 1.0f;
        outL[i] *= g;
        outR[i] *= g;
    }
    return out;
}

double makeSeamlessLoop (juce::AudioBuffer<float>& buf)
{
    const int n = buf.getNumSamples();
    const int s = (int) std::llround (kLoopStartSec * kTargetRate);
    int f = (int) std::llround (kLoopFadeSec * kTargetRate);
    if (f > s / 2)
        f = s / 2;

    const int eMin = std::max (s + f + 100, (int) std::llround (kLoopMinEndSec * kTargetRate));
    const int eMax = std::min (n - (int) std::llround (0.15 * kTargetRate),
                               (int) std::llround (kLoopMaxEndSec * kTargetRate));
    if (eMax <= eMin)
        return 0.0;

    const float* l = buf.getReadPointer (0);
    const float* r = buf.getReadPointer (1);

    std::vector<double> head ((size_t) f, 0.0);
    double headEnergy = 0.0;
    for (int i = 0; i < f; ++i)
    {
        const double v = 0.5 * ((double) l[s - f + i] + (double) r[s - f + i]);
        head[(size_t) i] = v;
        if (i % 3 == 0)
            headEnergy += v * v;
    }

    double bestCorr = -2.0;
    int bestEnd = eMin;

    for (int e = eMin; e <= eMax; e += 7)
    {
        double dot = 0.0;
        double tailEnergy = 0.0;
        for (int i = 0; i < f; i += 3)
        {
            const double tv = 0.5 * ((double) l[e - f + i] + (double) r[e - f + i]);
            dot += head[(size_t) i] * tv;
            tailEnergy += tv * tv;
        }
        const double denom = std::sqrt (headEnergy * tailEnergy);
        const double corr = denom > 1.0e-12 ? dot / denom : 0.0;
        if (corr > bestCorr)
        {
            bestCorr = corr;
            bestEnd = e;
        }
    }

    double aPow = 0.0, bPow = 0.0;
    for (int i = 0; i < f; ++i)
    {
        const int ai = s - f + i;
        const int bi = bestEnd - f + i;
        aPow += 0.5 * ((double) l[ai] * l[ai] + (double) r[ai] * r[ai]);
        bPow += 0.5 * ((double) l[bi] * l[bi] + (double) r[bi] * r[bi]);
    }
    const double levelRatio = aPow > 1.0e-12 ? std::sqrt (bPow / aPow) : 1.0;

    // Copy head segment before modifying buf in place.
    std::vector<float> aL ((size_t) f), aR ((size_t) f);
    for (int i = 0; i < f; ++i)
    {
        aL[(size_t) i] = l[s - f + i];
        aR[(size_t) i] = r[s - f + i];
    }

    float* wl = buf.getWritePointer (0);
    float* wr = buf.getWritePointer (1);
    const double c = std::max (0.0, bestCorr);
    const double halfPi = juce::MathConstants<double>::halfPi;

    for (int i = 0; i < f; ++i)
    {
        const double t = f > 1 ? (double) i / (double) (f - 1) : 1.0;
        const double sn = std::sin (t * halfPi);
        const double cs = std::cos (t * halfPi);
        const double up = sn * sn;
        const double down = cs * cs;
        const double norm = 1.0 / std::sqrt (up * up + down * down + 2.0 * up * down * c);
        const double ramp = 1.0 + (levelRatio - 1.0) * down;

        const int bi = bestEnd - f + i;
        wl[bi] = (float) ((aL[(size_t) i] * up * ramp + (double) wl[bi] * down) * norm);
        wr[bi] = (float) ((aR[(size_t) i] * up * ramp + (double) wr[bi] * down) * norm);
    }

    buf.setSize (2, bestEnd, true, false, true);
    return bestCorr;
}

void trimAndFadeOut (juce::AudioBuffer<float>& buf, double maxSec)
{
    int n = buf.getNumSamples();
    if (maxSec > 0.0)
    {
        const int cap = (int) std::llround (maxSec * kTargetRate);
        if (n > cap)
        {
            buf.setSize (2, cap, true, false, true);
            n = cap;
        }
    }

    const double fadeSec = maxSec > 0.0 ? std::min (1.5, maxSec / 3.0) : 0.35;
    const int fadeLen = std::min (n, std::max (32, (int) std::llround (fadeSec * kTargetRate)));
    float* wl = buf.getWritePointer (0);
    float* wr = buf.getWritePointer (1);
    const double pi = juce::MathConstants<double>::pi;
    for (int i = 0; i < fadeLen; ++i)
    {
        const double t = fadeLen > 1 ? (double) i / (double) (fadeLen - 1) : 1.0;
        const float g = (float) (0.5 * std::cos (t * pi) + 0.5);
        const int idx = n - fadeLen + i;
        wl[idx] *= g;
        wr[idx] *= g;
    }
}

void balanceAndNormalizeGroup (std::vector<ProcessedZone>& zones)
{
    if (zones.empty())
        return;

    const int count = (int) zones.size();
    std::vector<double> xs, ys;
    xs.reserve ((size_t) count);
    ys.reserve ((size_t) count);

    for (const auto& z : zones)
    {
        const int rmsLen = std::min (z.audio.getNumSamples(), (int) (0.8 * kTargetRate));
        double sumSq = 0.0;
        const float* l = z.audio.getReadPointer (0);
        const float* r = z.audio.getReadPointer (1);
        for (int i = 0; i < rmsLen; ++i)
            sumSq += 0.5 * ((double) l[i] * l[i] + (double) r[i] * r[i]);
        const double rms = std::max (1.0e-5, std::sqrt (sumSq / std::max (1, rmsLen)));
        xs.push_back ((double) z.midiKey);
        ys.push_back (20.0 * std::log10 (rms));
    }

    if (count >= 2)
    {
        double meanX = 0.0, meanY = 0.0;
        for (int i = 0; i < count; ++i)
        {
            meanX += xs[(size_t) i];
            meanY += ys[(size_t) i];
        }
        meanX /= count;
        meanY /= count;

        double num = 0.0, den = 0.0;
        for (int i = 0; i < count; ++i)
        {
            const double dx = xs[(size_t) i] - meanX;
            num += dx * (ys[(size_t) i] - meanY);
            den += dx * dx;
        }
        const double slope = den > 1.0e-9 ? num / den : 0.0;
        const double intercept = meanY - slope * meanX;

        for (int i = 0; i < count; ++i)
        {
            const double targetDb = slope * xs[(size_t) i] + intercept;
            const double gainDb = juce::jlimit (-12.0, 12.0, 0.90 * (targetDb - ys[(size_t) i]));
            const float gain = (float) std::pow (10.0, gainDb / 20.0);
            zones[(size_t) i].audio.applyGain (gain);
        }
    }

    float maxPeak = 0.0f;
    for (const auto& z : zones)
    {
        const float p = z.audio.getMagnitude (0, z.audio.getNumSamples());
        if (p > maxPeak)
            maxPeak = p;
    }

    if (maxPeak > 1.0e-6f)
    {
        const float norm = (float) kTargetPeak / maxPeak;
        for (auto& z : zones)
            z.audio.applyGain (norm);
    }
}

bool writeFlac16 (const juce::File& dest, const juce::AudioBuffer<float>& buf, juce::String& error)
{
    if (dest.existsAsFile())
        dest.deleteFile();

    std::unique_ptr<juce::OutputStream> out (dest.createOutputStream());
    if (out == nullptr || static_cast<juce::FileOutputStream*> (out.get())->failedToOpen())
    {
        error = "Cannot create: " + dest.getFullPathName();
        return false;
    }

    juce::FlacAudioFormat flac;
    const auto opts = juce::AudioFormatWriterOptions()
        .withSampleRate (kTargetRate)
        .withNumChannels (2)
        .withBitsPerSample (16)
        .withQualityOptionIndex (juce::jmax (0, flac.getQualityOptions().size() - 1));

    std::unique_ptr<juce::AudioFormatWriter> writer (flac.createWriterFor (out, opts));
    if (writer == nullptr)
    {
        error = "Cannot create FLAC writer: " + dest.getFullPathName();
        return false;
    }

    if (! writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples()))
    {
        error = "Failed writing FLAC: " + dest.getFullPathName();
        return false;
    }
    return true;
}
} // namespace

int main (int argc, char* argv[])
{
    if (argc < 3)
    {
        std::fprintf (stderr, "Usage: daw_flac_builder <manifest.tsv> <outputDir>\n");
        return 1;
    }

    const juce::File manifestFile = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
    const juce::File outDir = juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]);

    if (! manifestFile.existsAsFile())
    {
        std::fprintf (stderr, "Manifest not found: %s\n", manifestFile.getFullPathName().toRawUTF8());
        return 1;
    }
    outDir.createDirectory();

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();

    juce::StringArray lines;
    manifestFile.readLines (lines);

    std::map<juce::String, std::vector<Entry>> groups;
    std::vector<juce::String> order;

    for (const auto& rawLine : lines)
    {
        const auto line = rawLine.trim();
        if (line.isEmpty() || line.startsWithChar ('#'))
            continue;

        auto parts = juce::StringArray::fromTokens (line, "\t", "");
        if (parts.size() < 6)
        {
            std::fprintf (stderr, "Invalid TSV line: %s\n", line.toRawUTF8());
            return 1;
        }

        Entry e;
        e.name = parts[0].trim();
        e.wavFile = juce::File (parts[1].trim());
        e.midiKey = parts[2].trim().getIntValue();
        e.isLooped = parts[3].trim().getIntValue() != 0;
        e.maxSec = parts[4].trim().getDoubleValue();
        e.latestAttackSec = parts[5].trim().getDoubleValue();
        if (e.latestAttackSec <= 0.0)
            e.latestAttackSec = 0.02;

        if (! groups.count (e.name))
            order.push_back (e.name);
        groups[e.name].push_back (e);
    }

    juce::int64 grandTotalBytes = 0;
    int grandTotalFiles = 0;

    for (const auto& name : order)
    {
        const auto& entries = groups[name];
        std::vector<ProcessedZone> zones;
        zones.reserve (entries.size());

        for (const auto& e : entries)
        {
            juce::String err;
            auto buf = loadStereo44k (fm, e.wavFile, err);
            if (buf.getNumSamples() <= 0)
            {
                std::fprintf (stderr, "[ERROR] %s (%s): %s\n",
                              e.name.toRawUTF8(), e.wavFile.getFileName().toRawUTF8(), err.toRawUTF8());
                return 2;
            }

            const int yinKey = detectMidiKeyYin (buf);
            const int key = e.midiKey > 0 ? e.midiKey : yinKey;
            if (e.midiKey > 0 && std::abs (yinKey - e.midiKey) >= 6)
            {
                std::printf ("  [PITCH-WARN] %s %s: label=%d yin=%d (diff=%+d)\n",
                             e.name.toRawUTF8(), e.wavFile.getFileName().toRawUTF8(),
                             e.midiKey, yinKey, yinKey - e.midiKey);
            }
            buf = trimAttack (buf, e.latestAttackSec);

            ProcessedZone z;
            z.midiKey = key;
            z.audio = std::move (buf);

            if (e.isLooped && (double) z.audio.getNumSamples() >= kLoopMinLenSec * kTargetRate)
            {
                z.looped = true;
                z.loopCorr = makeSeamlessLoop (z.audio);
            }
            else
            {
                z.looped = false;
                trimAndFadeOut (z.audio, e.maxSec > 0.0 ? e.maxSec : 4.0);
            }

            zones.push_back (std::move (z));
        }

        // Ensure unique MIDI keys within an instrument.
        std::sort (zones.begin(), zones.end(),
                   [] (const ProcessedZone& a, const ProcessedZone& b) { return a.midiKey < b.midiKey; });
        balanceAndNormalizeGroup (zones);

        juce::int64 groupBytes = 0;
        juce::String keySummary;
        for (size_t i = 0; i < zones.size(); ++i)
        {
            const auto& z = zones[i];
            if (i > 0 && z.midiKey == zones[i - 1].midiKey)
                continue;

            const auto dest = outDir.getChildFile (name + " " + juce::String (z.midiKey) + ".flac");
            juce::String err;
            if (! writeFlac16 (dest, z.audio, err))
            {
                std::fprintf (stderr, "[ERROR] %s\n", err.toRawUTF8());
                return 3;
            }
            groupBytes += dest.getSize();
            ++grandTotalFiles;

            if (keySummary.isNotEmpty())
                keySummary += ", ";
            keySummary += juce::String (z.midiKey);
            if (z.looped)
                keySummary += juce::String::formatted ("(L:%.2f)", z.loopCorr);
        }

        grandTotalBytes += groupBytes;
        std::printf ("%-22s %2d keys  %5.2f MB  [%s]\n",
                     name.toRawUTF8(),
                     (int) zones.size(),
                     (double) groupBytes / (1024.0 * 1024.0),
                     keySummary.toRawUTF8());
        std::fflush (stdout);
    }

    std::printf ("TOTAL: %d files, %.2f MB\n",
                 grandTotalFiles,
                 (double) grandTotalBytes / (1024.0 * 1024.0));
    return 0;
}
