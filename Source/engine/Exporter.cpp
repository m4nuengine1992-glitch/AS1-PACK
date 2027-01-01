#include "Exporter.h"
#include "Loudness.h"
#include "Mp3Writer.h"
#include "SongStream.h"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <set>
#include <thread>

namespace
{
/** A file in the wanted format. */
struct FileWriter
{
    FileWriter (const juce::File& file, const ExportSettings& s)
        : dithers (s.bits <= 16 && s.format != ExportSettings::Format::mp3),
          quality (s.quality)
    {
        if (s.format == ExportSettings::Format::mp3)
        {
            mp3 = Mp3Writer::open (file, s.sampleRate, s.kbps);
        }
        else if (std::unique_ptr<juce::OutputStream> output = file.createOutputStream(); output != nullptr)
        {
            using SampleFormat = juce::AudioFormatWriterOptions::SampleFormat;
            const auto options = juce::AudioFormatWriterOptions{}
                                     .withSampleRate (s.sampleRate)
                                     .withNumChannels (2)
                                     .withBitsPerSample (s.bits)
                                     .withQualityOptionIndex (s.format == ExportSettings::Format::flac ? getFlacQuality (s.bits, s.quality) : 0)
                                     .withSampleFormat (s.bits == 32 ? SampleFormat::floatingPoint : SampleFormat::integral);

            writer = s.format == ExportSettings::Format::flac ? juce::FlacAudioFormat().createWriterFor (output, options)
                                                              : juce::WavAudioFormat().createWriterFor (output, options);
        }
    }

    static int getFlacQuality (int bits, ExportSettings::Quality quality) noexcept
    {
        // FLAC is always lossless; higher compression levels (0..8) yield smaller files.
        if (bits >= 24)
            return 8;

        switch (quality)
        {
            case ExportSettings::Quality::medium:    return 5;
            case ExportSettings::Quality::high:      return 6;
            case ExportSettings::Quality::mastering: return 8;
        }

        return 5;
    }

    bool isOpen() const     { return writer != nullptr || mp3 != nullptr; }

    /** First-order high-pass TPDF dither (u[n] - u[n-1]): exact [-1, +1] LSB triangular distribution
        with energy shifted away from the midrange toward Nyquist. */
    float highPassDither (int channel) noexcept
    {
        const float u = random.nextFloat() - 0.5f;
        const float d = u - previousUniform[channel];
        previousUniform[channel] = u;
        return d / 32768.0f;
    }

    /** Flat TPDF dither in [-1, +1] LSB. */
    float simpleDither() noexcept
    {
        return (random.nextFloat() - random.nextFloat()) / 32768.0f;
    }

    /** Applies dithering to 16-bit integer outputs, clamped to [-1, 1] to prevent wrap/clip. */
    bool write (juce::AudioBuffer<float>& block, int frames)
    {
        if (dithers)
        {
            const bool useHighPass = quality != ExportSettings::Quality::medium;

            for (int channel = 0; channel < 2; ++channel)
            {
                auto* samples = block.getWritePointer (channel);

                for (int i = 0; i < frames; ++i)
                {
                    if (juce::exactlyEqual (samples[i], 0.0f))
                    {
                        previousUniform[channel] = 0.0f;
                        continue;
                    }

                    const float dither = useHighPass ? highPassDither (channel) : simpleDither();
                    samples[i] = std::clamp (samples[i] + dither, -1.0f, 1.0f);
                }
            }
        }

        return writer != nullptr ? writer->writeFromAudioSampleBuffer (block, 0, frames) : mp3->write (block, frames);
    }

    bool finish()           { return mp3 == nullptr || mp3->finish(); }

    const bool dithers;
    const ExportSettings::Quality quality;
    float previousUniform[2] = {};
    juce::Random random { 1 };
    std::unique_ptr<juce::AudioFormatWriter> writer;
    std::unique_ptr<Mp3Writer> mp3;
};
}

namespace
{
/** Decodes ahead on threads of its own while the mixer is at work. */
class Decoder
{
public:
    explicit Decoder (SongStream& s)  : stream (s), thread ([this] { run(); }) {}

    ~Decoder()
    {
        leaving = true;
        thread.join();
    }

    void waitFor (int numFrames) const
    {
        for (int tries = 0; ! stream.canDeliver (numFrames); ++tries)
            rest (tries);
    }

private:
    void run()
    {
        ParallelLoop loop (juce::jlimit (0, 7, juce::SystemStats::getNumCpus() - 1));

        for (int tries = 0; ! leaving; ++tries)
            if (stream.fillNextChunk (loop))
                tries = 0;
            else
                rest (tries);
    }

    static void rest (int tries)
    {
        if (tries < 50)
            std::this_thread::yield();
        else
            std::this_thread::sleep_for (std::chrono::microseconds (300));
    }

    SongStream& stream;
    std::atomic<bool> leaving { false };
    std::thread thread;     // the last one, it uses the others
};
}

/** The whole mix, or what one track plays before its fader. Without a target it is only measured. */
static ExportReport renderToFile (const Song& original, juce::int64 onlyTrack, const juce::File& target, const ExportSettings& settings,
                                  PluginHost& plugins, const std::function<bool (double)>& progress, Loudness* loudness = nullptr)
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
    SongStream stream (std::make_shared<const Song> (song), mixer.getStrips (song), sources, settings.sampleRate, start, 0, 1, false);

    if (stream.getEnd() <= 0 && ! ranged)
    {
        report.result = juce::Result::fail (juce::String::fromUTF8 ("Export nicht möglich: Das Projekt ist leer."));
        return report;
    }

    // Written next to the target first, so a failed export never destroys an older one.
    juce::TemporaryFile temporary (target != juce::File() ? target : juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("AS1.wav"));
    const auto writeError = juce::Result::fail ("Schreiben fehlgeschlagen: " + target.getFullPathName());

    {
        std::unique_ptr<FileWriter> writer;

        if (target != juce::File())
            writer = std::make_unique<FileWriter> (temporary.getFile(), settings);

        if (writer != nullptr && ! writer->isOpen())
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
        const int blockSize = ChannelStrip::blockSize, quietEnough = (int) (0.6 * settings.sampleRate);
        juce::AudioBuffer<float> whole (2, blockSize);
        int quietFrames = 0;
        Decoder decoder (stream);
        plugins.playHead.beats = &song;
        plugins.playHead.info.setIsPlaying (true);

        for (juce::int64 done = 0; done < last && (done < end || quietFrames < quietEnough);)
        {
            const int count = (int) juce::jmin ((juce::int64) blockSize, (done < end ? end : last) - done);

            decoder.waitFor (count);

            stream.addTo (0, count, 1.0f, 1.0f, true);
            mixer.process (whole.getWritePointer (0), whole.getWritePointer (1), count, plugins.playHead, [=] (int older) { return start + done - older; });

            if (tapped != nullptr)
                for (int channel = 0; channel < 2; ++channel)
                    whole.copyFrom (channel, 0, tapped->tap[(size_t) channel].data(), count);

            const int skipped = (int) juce::jlimit ((juce::int64) 0, (juce::int64) count, unheard - done), frames = count - skipped;
            quietFrames = whole.getMagnitude (0, count) < 1.0e-5f ? quietFrames + count : 0;
            done += count;

            if (frames == 0)
                continue;

            juce::AudioBuffer<float> block (whole.getArrayOfWritePointers(), 2, skipped, frames);
            report.peak = juce::jmax (report.peak, block.getMagnitude (0, frames));

            if (loudness != nullptr)
                loudness->add (block, frames);

            if (writer != nullptr && ! writer->write (block, frames))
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

        if (writer != nullptr && ! writer->finish())
        {
            report.result = writeError;
            return report;
        }
    }

    song.forEachChannel ([&] (const Track& track)
    {
        for (const auto& insert : track.inserts)
            if (const auto slot = plugins.find (insert.id); slot != nullptr && slot->hasCrashed() && report.result.wasOk())
                report.result = juce::Result::fail (juce::String::fromUTF8 ("Plugin beim Export abgestürzt: ") + insert.name + " (" + track.name + ")");
    });

    if (report.result.failed())
        return report;

    if (target != juce::File() && ! temporary.overwriteTargetFileWithTemporary())
        report.result = writeError;

    return report;
}

ExportReport exportSong (const Song& song, const juce::File& target, const ExportSettings& settings,
                         PluginHost& plugins, const std::function<bool (double)>& progress)
{
    Loudness loudness (settings.sampleRate);
    const auto note = [&] (ExportReport& report)
    {
        report.loudness = loudness.getIntegrated();
        report.truePeak = juce::Decibels::gainToDecibels ((double) loudness.getTruePeak(), -100.0);
    };

    if (! settings.levelled)
    {
        auto report = renderToFile (song, 0, target, settings, plugins, progress, &loudness);
        note (report);
        return report;
    }

    // How far it may go up is only known at the end, so the mix waits in a file of its own.
    const juce::TemporaryFile waiting (target.withFileExtension ("wav"), juce::TemporaryFile::useHiddenFile);
    auto plain = settings;
    plain.format = ExportSettings::Format::wav;
    plain.bits = 32;
    auto report = renderToFile (song, 0, waiting.getFile(), plain, plugins, [&] (double done) { return progress (done * 0.9); }, &loudness);
    note (report);

    if (report.result.failed())
        return report;

    report.gain = Loudness::getStreamingGain (report.loudness, report.truePeak, settings.headroomDb);
    const float gain = juce::Decibels::decibelsToGain ((float) report.gain);
    const juce::TemporaryFile temporary (target);
    const auto writeError = juce::Result::fail ("Schreiben fehlgeschlagen: " + target.getFullPathName());
    {
        const std::unique_ptr<juce::AudioFormatReader> reader (juce::WavAudioFormat().createReaderFor (waiting.getFile().createInputStream().release(), true));
        FileWriter writer (temporary.getFile(), settings);

        if (reader == nullptr || ! writer.isOpen())
        {
            report.result = writeError;
            return report;
        }

        juce::AudioBuffer<float> block (2, 16384);

        for (juce::int64 done = 0; done < reader->lengthInSamples;)
        {
            const int frames = (int) juce::jmin ((juce::int64) block.getNumSamples(), reader->lengthInSamples - done);

            if (! reader->read (&block, 0, frames, done, true, true))
            {
                report.result = writeError;
                return report;
            }

            block.applyGain (0, frames, gain);

            if (! writer.write (block, frames))
            {
                report.result = writeError;
                return report;
            }

            done += frames;

            if (! progress (0.9 + 0.1 * (double) done / (double) juce::jmax<juce::int64> (1, reader->lengthInSamples)))
            {
                report.result = juce::Result::fail ("Abgebrochen.");
                return report;
            }
        }

        if (! writer.finish())
        {
            report.result = writeError;
            return report;
        }
    }

    if (! temporary.overwriteTargetFileWithTemporary())
        report.result = writeError;

    report.peak *= gain;
    report.truePeak += report.gain;

    if (report.loudness > Loudness::nothing)
        report.loudness += report.gain;

    return report;
}

ExportReport measureSong (const Song& song, const ExportSettings& settings, PluginHost& plugins, const std::function<bool (double)>& progress)
{
    auto plain = settings;
    plain.levelled = false;
    return exportSong (song, juce::File(), plain, plugins, progress);
}

ExportReport exportTrack (const Song& original, juce::int64 trackID, const juce::File& target, double sampleRate,
                          PluginHost& plugins, const std::function<bool (double)>& progress)
{
    // Only what it needs, which can be more tracks if a plugin on it listens to them
    auto part = original;
    const auto sources = original.getSources (trackID);
    std::erase_if (part.tracks, [&] (const auto& t) { return t.id != trackID && sources.count (t.id) == 0; });

    if (part.findTrack (trackID) == nullptr)
        return { juce::Result::fail ("Die Spur ist nicht mehr vorhanden."), 0.0f, {} };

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
        all.result = juce::Result::fail (juce::String::fromUTF8 ("Export nicht möglich: Das Projekt ist leer."));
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
        const auto report = renderToFile (alone, 0, file, settings, plugins, [&] (double fraction) { return progress (((double) i + fraction) / (double) stems.size()); });
        all.result = report.result;
        all.peak = juce::jmax (all.peak, report.peak);

        for (const auto& missing : report.missingFiles)
            all.missingFiles.addIfNotAlreadyThere (missing);
    }

    return all;
}
