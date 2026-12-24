#include "Exporter.h"
#include "PlaybackEngine.h"

ExportReport exportSong (const Song& original, const juce::File& target, const ExportSettings& settings,
                         const std::function<bool (double)>& progress)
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

    SongStream::Strips strips;

    for (size_t i = 0; i < song.tracks.size(); ++i)
        strips.push_back (std::make_shared<ChannelStrip>());

    PlaybackEngine::updateStrips (song, strips, false);
    SongStream stream (song, strips, sources, settings.sampleRate, 0, 0, 1, false);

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

        const float master = juce::Decibels::decibelsToGain (song.masterVolume, Song::silentDb);
        const int blockSize = 4096;
        juce::AudioBuffer<float> block (2, blockSize);
        juce::Random random (1);

        for (juce::int64 done = 0; done < stream.getEnd();)
        {
            const int frames = (int) juce::jmin ((juce::int64) blockSize, stream.getEnd() - done);

            while (! stream.canDeliver (frames))
                stream.fillNextChunk();

            block.clear();
            stream.addTo (block.getWritePointer (0), block.getWritePointer (1), frames, 1.0f, 1.0f);
            block.applyGain (0, frames, master);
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

            done += frames;

            if (! progress ((double) done / (double) stream.getEnd()))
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
