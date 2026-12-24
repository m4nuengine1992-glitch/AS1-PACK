#include "Exporter.h"
#include "SongStream.h"

#include <algorithm>

/** The whole mix, or what one track plays before its fader. */
static ExportReport renderToFile (const Song& original, juce::int64 onlyTrack, const juce::File& target, const ExportSettings& settings,
                                  PluginHost& plugins, const std::function<bool (double)>& progress)
{
    ExportReport report;
    SourceCache sources;

    auto song = original;
    song.loop = false;
    song.forEachFile ([&] (juce::File& file)
    {
        if (sources.get (file) == nullptr)
            report.missingFiles.addIfNotAlreadyThere (file.getFileName());
    });

    Mixer mixer;
    mixer.updateStrips (song, false);
    mixer.setTapped (onlyTrack);
    mixer.rebuild (song, plugins, settings.sampleRate);
    const auto tapped = onlyTrack != 0 ? mixer.findStrip (onlyTrack) : nullptr;
    SongStream stream (song, mixer.getStrips (song), sources, settings.sampleRate, 0, 0, 1, false);

    if (stream.getEnd() <= 0)
    {
        report.result = juce::Result::fail (juce::String::fromUTF8 ("Es gibt nichts zu exportieren, das Projekt ist leer."));
        return report;
    }

    // Written next to the target first, so a failed export never destroys an older one.
    juce::TemporaryFile temporary (target);
    const auto writeError = juce::Result::fail ("Kann nicht schreiben: " + target.getFullPathName());

    {
        std::unique_ptr<juce::OutputStream> output = temporary.getFile().createOutputStream();

        if (output == nullptr)
        {
            report.result = writeError;
            return report;
        }

        using SampleFormat = juce::AudioFormatWriterOptions::SampleFormat;
        juce::WavAudioFormat format;
        const auto writer = format.createWriterFor (output, juce::AudioFormatWriterOptions{}
                                                                .withSampleRate (settings.sampleRate)
                                                                .withNumChannels (2)
                                                                .withBitsPerSample (settings.bits)
                                                                .withSampleFormat (settings.bits == 32 ? SampleFormat::floatingPoint : SampleFormat::integral));

        if (writer == nullptr)
        {
            report.result = writeError;
            return report;
        }

        // Plugins with latency push everything back. That much is thrown away at the start. Reverbs may ring
        // out at the end, until 0.3 s were silent.
        const bool hasPlugins = song.master.inserts.size() + (size_t) std::count_if (song.tracks.begin(), song.tracks.end(), [] (const auto& t) { return ! t.inserts.empty(); }) > 0;
        const auto latency = (juce::int64) (tapped != nullptr ? mixer.getDeparture (onlyTrack) : mixer.getLatency()), end = stream.getEnd() + latency;
        const auto last = end + (hasPlugins ? (juce::int64) (longestTail * settings.sampleRate) : 0);
        const int blockSize = ChannelStrip::blockSize, quietEnough = (int) (0.3 * settings.sampleRate);
        juce::AudioBuffer<float> whole (2, blockSize);
        juce::Random random (1);
        int quietFrames = 0;
        plugins.playHead.beats = &song;
        plugins.playHead.info.setIsPlaying (true);

        for (juce::int64 done = 0; done < last && (done < end || quietFrames < quietEnough);)
        {
            const int count = (int) juce::jmin ((juce::int64) blockSize, (done < end ? end : last) - done);

            while (! stream.canDeliver (count))
                stream.fillNextChunk();

            stream.addTo (0, count, 1.0f, 1.0f, true);
            mixer.process (whole.getWritePointer (0), whole.getWritePointer (1), count, plugins.playHead, [done] (int older) { return done - older; });

            if (tapped != nullptr)
                for (int channel = 0; channel < 2; ++channel)
                    whole.copyFrom (channel, 0, tapped->tap[(size_t) channel].data(), count);

            const int skipped = (int) juce::jlimit ((juce::int64) 0, (juce::int64) count, latency - done), frames = count - skipped;
            quietFrames = whole.getMagnitude (0, count) < 1.0e-4f ? quietFrames + count : 0;
            done += count;

            if (frames == 0)
                continue;

            juce::AudioBuffer<float> block (whole.getArrayOfWritePointers(), 2, skipped, frames);
            report.peak = juce::jmax (report.peak, block.getMagnitude (0, frames));

            if (settings.bits == 16) // triangular dither, one step either way
                for (int channel = 0; channel < 2; ++channel)
                    for (int i = 0; i < frames; ++i)
                        if (! juce::exactlyEqual (block.getSample (channel, i), 0.0f))
                            block.addSample (channel, i, (random.nextFloat() - random.nextFloat()) / 32768.0f);

            if (! writer->writeFromAudioSampleBuffer (block, 0, frames))
            {
                report.result = writeError;
                return report;
            }

            if (! progress (juce::jmin (1.0, (double) done / (double) end)))
            {
                report.result = juce::Result::fail ("Abgebrochen.");
                return report;
            }
        }
    }

    if (! temporary.overwriteTargetFileWithTemporary())
        report.result = writeError;

    return report;
}

ExportReport exportSong (const Song& song, const juce::File& target, const ExportSettings& settings,
                         PluginHost& plugins, const std::function<bool (double)>& progress)
{
    return renderToFile (song, 0, target, settings, plugins, progress);
}

ExportReport exportTrack (const Song& original, juce::int64 trackID, const juce::File& target, double sampleRate,
                          PluginHost& plugins, const std::function<bool (double)>& progress)
{
    // Only what it needs, which can be more tracks if a plugin on it listens to them
    auto part = original;
    const auto sources = original.getSources (trackID);
    std::erase_if (part.tracks, [&] (const auto& t) { return t.id != trackID && sources.count (t.id) == 0; });

    if (part.findTrack (trackID) == nullptr)
        return { juce::Result::fail ("Diese Spur gibt es nicht mehr."), 0.0f, {} };

    part.master = Song().master;
    part.findTrack (trackID)->thaw();
    return renderToFile (part, trackID, target, { sampleRate, 32 }, plugins, progress);
}
