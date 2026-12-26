#include "EditRenderer.h"

namespace
{
constexpr int pieceSize = 1 << 19;      // frames. All that a repair needs around a piece comes on top

juce::Result diskProblem (const juce::File& file)
{
    return juce::Result::fail (juce::String::fromUTF8 ("Schreiben fehlgeschlagen, möglicherweise fehlt Speicherplatz: ") + file.getFullPathName());
}
}

struct EditRenderer::Source
{
    std::unique_ptr<juce::AudioFormatReader> reader;
    juce::int64 length = 0;
    double rate = 0.0;
    int channels = 1;

    /** Silence before the beginning and behind the end. */
    void read (juce::AudioBuffer<float>& audio, juce::int64 start, int count)
    {
        audio.setSize (channels, count, false, false, true);
        reader->read (&audio, 0, count, start, true, channels > 1);
    }
};

/** Writes under another name until all is there. */
struct EditRenderer::Target
{
    explicit Target (const juce::File& f)  : file (f), draft (f.withFileExtension ("tmp")) {}

    ~Target()
    {
        writer.reset();
        draft.deleteFile();
    }

    bool open (double rate, int channels)
    {
        draft.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = draft.createOutputStream();

        if (stream != nullptr)
            writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (channels).withBitsPerSample (32));

        return writer != nullptr;
    }

    bool write (const juce::AudioBuffer<float>& audio, int start, int count)    { return writer->writeFromAudioSampleBuffer (audio, start, count); }

    bool finish()
    {
        const bool done = writer->flush();
        writer.reset();
        return done && draft.moveFileTo (file);
    }

    const juce::File file, draft;
    std::unique_ptr<juce::AudioFormatWriter> writer;
};

//==============================================================================
EditRenderer::EditRenderer()  : Thread ("Audio edit")   { formats.registerBasicFormats(); }

EditRenderer::~EditRenderer()
{
    stopThread (20000);

    if (busy)
        for (const auto& [before, after] : made.files)
            after.deleteFile(); // nobody will ever ask for them
}

bool EditRenderer::start (Job newJob)
{
    if (busy)
        return false;

    stopThread (-1);
    job = std::move (newJob);
    made = {};
    made.kind = job.kind;
    progress = 0.0;
    finished = false;
    busy = true;
    startThread (Priority::low);
    return true;
}

std::optional<EditRenderer::Result> EditRenderer::takeResult()
{
    if (! busy || ! finished.load())
        return {};

    stopThread (-1);
    busy = false;
    return std::exchange (made, {});
}

void EditRenderer::run()
{
    if (job.kind == Kind::noise)
    {
        profile = {};
        Source room { std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (job.room)) };

        if (room.reader != nullptr)
        {
            juce::AudioBuffer<float> sound;
            room.read (sound, 0, (int) juce::jmin ((juce::int64) (10.0 * room.reader->sampleRate), room.reader->lengthInSamples));
            profile = AudioRepair::NoiseProfile (sound, room.reader->sampleRate);
        }

        if (profile.isEmpty())
            made.result = juce::Result::fail ("Kein Raumprofil vorhanden. Im Fenster Aufnahme den Raum aufnehmen.");
    }

    for (size_t i = 0; i < job.parts.size() && made.result.wasOk() && ! threadShouldExit(); ++i)
    {
        partIndex = (double) i;
        made.result = render (job.parts[i]);
    }

    made.cancelled = threadShouldExit();

    // All of it or nothing
    if (made.cancelled || made.result.failed())
    {
        for (const auto& [before, after] : made.files)
            after.deleteFile();

        made.files.clear();
    }

    progress = 1.0;
    finished = true;
}

juce::Result EditRenderer::render (const Part& part)
{
    Source source { std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (part.file)) };

    if (source.reader == nullptr || source.reader->lengthInSamples <= 0)
        return juce::Result::fail ("Datei fehlt: " + part.file.getFileName());

    source.length = source.reader->lengthInSamples;
    source.rate = source.reader->sampleRate;
    source.channels = juce::jlimit (1, 2, (int) source.reader->numChannels);

    if (const auto created = job.folder.createDirectory(); created.failed())
        return created;

    const juce::String suffix (" repariert");
    const auto name = part.file.getFileNameWithoutExtension();
    Target target (job.folder.getNonexistentChildFile ((name.contains (suffix) ? name.upToLastOccurrenceOf (suffix, false, false) : name) + suffix, ".wav", true));

    if (! target.open (source.rate, source.channels))
        return diskProblem (target.file);

    const int before = made.count;

    if (const auto result = job.kind == Kind::hum ? removeHum (source, target) : repairRegions (source, target, part.regions); result.failed() || threadShouldExit())
        return result;

    if (made.count == before)
        return juce::Result::ok(); // it would be the same file once more

    if (! target.finish())
        return diskProblem (target.file);

    made.files.emplace_back (part.file, target.file);
    return juce::Result::ok();
}

juce::Result EditRenderer::repairRegions (Source& source, Target& target, const std::vector<AudioRepair::Region>& regions)
{
    const double rate = source.rate;
    juce::AudioBuffer<float> audio, original;
    juce::int64 written = 0;

    const auto copyUntil = [&] (juce::int64 end)
    {
        while (written < end && ! threadShouldExit())
        {
            const int count = (int) juce::jmin ((juce::int64) 65536, end - written);
            source.read (original, written, count);

            if (! target.write (original, 0, count))
                return false;

            written += count;
            advance ((double) written / (double) source.length);
        }

        return true;
    };

    std::optional<float> voice;

    if (job.kind == Kind::smacks)
    {
        AudioRepair::VoiceLevel level (rate);

        for (juce::int64 at = 0; at < source.length && ! threadShouldExit(); at += 65536)
        {
            const int count = (int) juce::jmin ((juce::int64) 65536, source.length - at);
            source.read (original, at, count);
            level.add (original, count);
        }

        voice = level.getDecibels();
    }

    float noiseOffset = 0.0f;

    if (job.kind == Kind::noise)
    {
        AudioRepair::NoiseLevel level (profile, rate);

        for (juce::int64 at = 0; at < source.length && ! threadShouldExit(); at += 65536)
        {
            const int count = (int) juce::jmin ((juce::int64) 65536, source.length - at);
            source.read (original, at, count);
            level.add (original, count);
        }

        const auto found = level.getOffset();

        if (! found)
            return juce::Result::ok(); // nothing but silence

        if (*found > furthestOffset)
            return juce::Result::fail (juce::String::fromUTF8 ("Das Raumprofil passt nicht zu dieser Aufnahme: Ihr Grundrauschen liegt deutlich über dem Profil. Raum im Fenster Aufnahme mit gleichem Mikrofon und gleicher Verstärkung neu aufnehmen."));

        noiseOffset = *found;
    }

    auto sorted = regions;
    std::sort (sorted.begin(), sorted.end(), [] (const auto& a, const auto& b) { return a.from < b.from; });

    // Edges fall on a coarse grid of the analysis, so pieces go over into each other without a trace.
    const int reach = AudioRepair::getReach (rate);

    for (const auto& region : sorted)
    {
        const auto from = juce::jlimit (written, source.length, (juce::int64) std::llround (region.from * rate));
        const auto to = juce::jlimit (from, source.length, (juce::int64) std::llround (juce::jmin (region.to, 1.0e6) * rate));

        if (to <= from || region.high <= region.low)
            continue;

        if (job.kind == Kind::heal && (double) (to - from) > longestHeal * rate)
            return juce::Result::fail (juce::String::fromUTF8 ("Reparieren ist auf 30 Sekunden am Stück begrenzt. Bitte einen kürzeren Bereich markieren."));

        if (! copyUntil (from))
            return diskProblem (target.file);

        const auto fade = juce::jmin (edge * rate, (double) (to - from) * 0.25);
        const auto step = job.kind == Kind::heal ? to - from : (juce::int64) pieceSize;

        for (auto start = from; start < to && ! threadShouldExit(); start += step)
        {
            const auto end = juce::jmin (to, start + step);
            const auto first = juce::jmax ((juce::int64) 0, (start - 2 * reach) / 1024 * 1024), last = juce::jmin (source.length, end + 2 * reach);
            source.read (audio, first, (int) (last - first));
            original.makeCopyOf (audio, true);

            const auto toSeconds = [&] (juce::int64 frame) { return (double) (frame - first) / rate; };
            const juce::Range<double> wide { toSeconds (juce::jmax (from, start - reach)), toSeconds (juce::jmin (to, end + reach)) };
            const AudioRepair::Region local { wide.getStart(), wide.getEnd(), region.low, region.high };
            std::vector<double> places;

            switch (job.kind)
            {
                case Kind::clicks:  AudioRepair::removeClicks (audio, rate, wide, &places); break;
                case Kind::smacks:  AudioRepair::removeSmacks (audio, rate, wide, voice, &places); break;
                case Kind::heal:    AudioRepair::heal (audio, rate, local); ++made.count; break;
                case Kind::gain:    AudioRepair::change (audio, rate, local, job.decibels); ++made.count; break;
                case Kind::noise:   AudioRepair::removeNoise (audio, rate, local, profile, noiseOffset, job.decibels); ++made.count; break;
                case Kind::hum:     break;
            }

            for (const double place : places)
                made.count += place >= toSeconds (start) && place < toSeconds (end) ? 1 : 0;

            const int offset = (int) (start - first), count = (int) (end - start);

            for (int channel = 0; channel < source.channels; ++channel)
                for (int i = 0; i < count; ++i)
                {
                    const auto frame = start + i;
                    const auto inside = (double) juce::jmin (frame - from, to - 1 - frame);

                    if (inside >= fade)
                        continue;

                    const float dry = original.getSample (channel, offset + i), wet = audio.getSample (channel, offset + i);
                    audio.setSample (channel, offset + i, dry + (wet - dry) * (float) (inside / fade));
                }

            if (! target.write (audio, offset, count))
                return diskProblem (target.file);

            written = end;
            advance ((double) written / (double) source.length);
        }
    }

    return copyUntil (source.length) ? juce::Result::ok() : diskProblem (target.file);
}

juce::Result EditRenderer::removeHum (Source& source, Target& target)
{
    const auto frequencies = AudioRepair::findHum ([&] (auto& audio, juce::int64 start)
    {
        if (! threadShouldExit())
            source.read (audio, start, audio.getNumSamples());
    }, source.channels, source.length, source.rate);

    if (frequencies.empty() || threadShouldExit())
        return juce::Result::ok();

    made.frequency = frequencies.front();
    made.count += (int) frequencies.size();

    const auto makeFilters = [&]
    {
        std::vector<AudioRepair::HumFilter> filters;

        for (int channel = 0; channel < source.channels; ++channel)
            for (const double frequency : frequencies)
                filters.emplace_back (source.rate, frequency);

        return filters;
    };
    const auto filter = [&] (auto& filters, juce::AudioBuffer<float>& audio, int count)
    {
        for (size_t i = 0; i < filters.size(); ++i)
            filters[i].process (audio.getWritePointer ((int) (i / frequencies.size())), count);
    };

    // Once from the end to the beginning, into a file on the side. Read from its end, that one runs forwards again.
    const auto side = target.file.withFileExtension ("rev");
    const struct Cleaner { juce::File file; ~Cleaner() { file.deleteFile(); } } cleaner { side };
    const auto frameSize = (juce::int64) sizeof (float) * source.channels;
    constexpr int block = 65536;
    juce::AudioBuffer<float> audio;
    {
        side.deleteFile();
        juce::FileOutputStream out (side);
        auto filters = makeFilters();

        for (auto end = source.length; end > 0 && ! threadShouldExit();)
        {
            const int count = (int) juce::jmin ((juce::int64) block, end);
            end -= count;
            source.read (audio, end, count);
            audio.reverse (0, count);
            filter (filters, audio, count);

            for (int channel = 0; channel < source.channels; ++channel)
                if (! out.openedOk() || ! out.write (audio.getReadPointer (channel), (size_t) count * sizeof (float)))
                    return diskProblem (target.file);

            advance (0.5 * (1.0 - (double) end / (double) source.length));
        }

        out.flush();

        if (out.getStatus().failed())
            return diskProblem (target.file);
    }

    juce::FileInputStream in (side);
    auto filters = makeFilters();

    for (juce::int64 at = 0; at < source.length && ! threadShouldExit();)
    {
        // The blocks lie there in the opposite order. The short one was the last to be written.
        const int count = (int) (at == 0 && source.length % block != 0 ? source.length % block : block);
        audio.setSize (source.channels, count, false, false, true);

        if (! in.openedOk() || ! in.setPosition ((source.length - at - count) * frameSize))
            return diskProblem (target.file);

        for (int channel = 0; channel < source.channels; ++channel)
            if (const int bytes = count * (int) sizeof (float); in.read (audio.getWritePointer (channel), bytes) != bytes)
                return diskProblem (target.file);

        audio.reverse (0, count);
        filter (filters, audio, count);

        if (! target.write (audio, 0, count))
            return diskProblem (target.file);

        at += count;
        advance (0.5 + 0.5 * (double) at / (double) source.length);
    }

    return juce::Result::ok();
}
