#include "Exporter.h"
#include "Mp3Writer.h"
#include "SongStream.h"

#include <algorithm>
#include <cmath>
#include <set>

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

    // A range starts a little earlier, unheard, so that reverbs and compressors are where they would be.
    const auto toFrame = [&] (double seconds) { return (juce::int64) std::llround (seconds * settings.sampleRate); };
    const bool ranged = settings.to > settings.from;
    const auto from = ranged ? toFrame (juce::jmax (0.0, settings.from)) : 0, start = juce::jmax ((juce::int64) 0, from - toFrame (8.0));
    SongStream stream (song, mixer.getStrips (song), sources, settings.sampleRate, start, 0, 1, false);

    if (stream.getEnd() <= 0 && ! ranged)
    {
        report.result = juce::Result::fail (juce::String::fromUTF8 ("Es gibt nichts zu exportieren, das Projekt ist leer."));
        return report;
    }

    // Written next to the target first, so a failed export never destroys an older one.
    juce::TemporaryFile temporary (target);
    const auto writeError = juce::Result::fail ("Kann nicht schreiben: " + target.getFullPathName());

    {
        std::unique_ptr<juce::AudioFormatWriter> writer;
        std::unique_ptr<Mp3Writer> mp3;

        if (settings.format == ExportSettings::Format::mp3)
        {
            mp3 = Mp3Writer::open (temporary.getFile(), settings.sampleRate, settings.kbps);
        }
        else if (std::unique_ptr<juce::OutputStream> output = temporary.getFile().createOutputStream(); output != nullptr)
        {
            using SampleFormat = juce::AudioFormatWriterOptions::SampleFormat;
            const auto options = juce::AudioFormatWriterOptions{}
                                     .withSampleRate (settings.sampleRate)
                                     .withNumChannels (2)
                                     .withBitsPerSample (settings.bits)
                                     .withQualityOptionIndex (settings.format == ExportSettings::Format::flac ? 5 : 0)
                                     .withSampleFormat (settings.bits == 32 ? SampleFormat::floatingPoint : SampleFormat::integral);
            writer = settings.format == ExportSettings::Format::flac ? juce::FlacAudioFormat().createWriterFor (output, options)
                                                                     : juce::WavAudioFormat().createWriterFor (output, options);
        }

        if (writer == nullptr && mp3 == nullptr)
        {
            report.result = writeError;
            return report;
        }

        // Plugins with latency push everything back. That much is thrown away at the start. Reverbs may ring
        // out at the end, until 0.3 s were silent.
        const bool hasPlugins = song.master.inserts.size() + (size_t) std::count_if (song.tracks.begin(), song.tracks.end(), [] (const auto& t) { return ! t.inserts.empty(); }) > 0;
        const auto latency = (juce::int64) (tapped != nullptr ? mixer.getDeparture (onlyTrack) : mixer.getLatency()), unheard = latency + from - start;
        const auto end = ranged ? toFrame (settings.to) - start + latency : stream.getEnd() + latency;
        const auto last = end + (hasPlugins && ! ranged ? (juce::int64) (longestTail * settings.sampleRate) : 0);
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
            mixer.process (whole.getWritePointer (0), whole.getWritePointer (1), count, plugins.playHead, [=] (int older) { return start + done - older; });

            if (tapped != nullptr)
                for (int channel = 0; channel < 2; ++channel)
                    whole.copyFrom (channel, 0, tapped->tap[(size_t) channel].data(), count);

            const int skipped = (int) juce::jlimit ((juce::int64) 0, (juce::int64) count, unheard - done), frames = count - skipped;
            quietFrames = whole.getMagnitude (0, count) < 1.0e-4f ? quietFrames + count : 0;
            done += count;

            if (frames == 0)
                continue;

            juce::AudioBuffer<float> block (whole.getArrayOfWritePointers(), 2, skipped, frames);
            report.peak = juce::jmax (report.peak, block.getMagnitude (0, frames));

            if (settings.bits == 16 && writer != nullptr) // triangular dither, one step either way
                for (int channel = 0; channel < 2; ++channel)
                    for (int i = 0; i < frames; ++i)
                        if (! juce::exactlyEqual (block.getSample (channel, i), 0.0f))
                            block.addSample (channel, i, (random.nextFloat() - random.nextFloat()) / 32768.0f);

            if (writer != nullptr ? ! writer->writeFromAudioSampleBuffer (block, 0, frames) : ! mp3->write (block, frames))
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

        if (mp3 != nullptr && ! mp3->finish())
        {
            report.result = writeError;
            return report;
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

//==============================================================================
Song makeStemSong (const Song& original, bool raw)
{
    auto song = original;
    song.master = Song().master;

    if (! raw)
        return song;

    // Who is silent in the mix stays out of the stems.
    std::set<juce::int64> audible;

    for (const auto id : getStemTracks (original))
        audible.insert (id);

    std::erase_if (song.tracks, [&] (const auto& t) { return audible.count (t.id) == 0; });

    for (auto& track : song.tracks)
    {
        track.thaw();
        track.output = 0;
        track.volume = track.pan = 0.0f;
        track.volumeCurve = track.panCurve = {};
        track.mute = track.solo = false;
        track.sends.clear();
        track.inserts.resize (track.playsPlugin() ? juce::jmin ((size_t) 1, track.inserts.size()) : 0);
    }

    return song;
}

std::vector<juce::int64> getStemTracks (const Song& song)
{
    std::vector<juce::int64> result;

    for (const auto& track : song.tracks)
    {
        const auto* group = track.output != 0 ? song.findTrack (track.output) : nullptr;

        if (track.role == Track::Role::track && ! (track.clips.empty() && track.noteClips.empty()) && song.isAudible (track) && (group == nullptr || song.isAudible (*group)))
            result.push_back (track.id);
    }

    return result;
}

ExportReport exportStems (const Song& song, const juce::File& folder, const ExportSettings& settings,
                          PluginHost& plugins, const std::function<bool (double)>& progress)
{
    ExportReport all;
    const auto stems = getStemTracks (song);

    if (stems.empty())
        all.result = juce::Result::fail (juce::String::fromUTF8 ("Es gibt nichts zu exportieren, das Projekt ist leer."));
    else
        all.result = folder.createDirectory();

    for (size_t i = 0; i < stems.size() && all.result.wasOk(); ++i)
    {
        // The others only fall silent, so that side chains still hear them.
        auto alone = song;

        for (auto& track : alone.tracks)
            track.solo = track.id == stems[i];

        const auto name = juce::File::createLegalFileName (song.findTrack (stems[i])->name).trim();
        const auto file = folder.getChildFile (juce::String ((int) i + 1).paddedLeft ('0', 2) + " " + (name.isEmpty() ? "Spur" : name) + "." + settings.getExtension());
        const auto report = exportSong (alone, file, settings, plugins, [&] (double fraction) { return progress (((double) i + fraction) / (double) stems.size()); });
        all.result = report.result;
        all.peak = juce::jmax (all.peak, report.peak);

        for (const auto& missing : report.missingFiles)
            all.missingFiles.addIfNotAlreadyThere (missing);
    }

    return all;
}
