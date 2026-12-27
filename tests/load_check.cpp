// Builds a project far bigger than a usual song and measures where the time goes. Usage: daw_load_check <empty folder> [pausen]

#include "BuiltInPlugins.h"
#include "Session.h"
#include "engine/Exporter.h"

#include <cstdio>

namespace
{
constexpr double length = 360.0, rate = 48000.0;
constexpr int numVocals = 32, clipsPerTrack = 80, numDrums = 8, numSynths = 10, numFiles = 8;
constexpr int block = 256;

double now()    { return juce::Time::getMillisecondCounterHiRes(); }

template <typename Function>
double measure (const char* what, int times, Function&& function)
{
    double longest = 0.0, sum = 0.0;

    for (int i = 0; i < times; ++i)
    {
        const double before = now();
        function (i);
        const double took = now() - before;
        longest = juce::jmax (longest, took);
        sum += took;
    }

    std::printf ("%-52s %9.2f ms, laengstens %9.2f ms\n", what, sum / times, longest);
    std::fflush (stdout);
    return sum / times;
}

/** Physical memory of this process in MB, only on Linux. */
double getMemory()
{
    juce::StringArray lines;
    juce::File ("/proc/self/status").readLines (lines);

    for (const auto& line : lines)
        if (line.startsWith ("VmRSS:"))
            return line.fromFirstOccurrenceOf (":", false, false).trim().getDoubleValue() / 1024.0;

    return 0.0;
}

/** Six minutes that could be a voice: phrases of a tone with noise, and pauses. */
juce::File writeVoice (const juce::File& folder, int number)
{
    const auto file = folder.getChildFile ("Vocal " + juce::String (number) + ".wav");
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (24));
    juce::AudioBuffer<float> audio (1, 44100);
    juce::Random random (number);

    for (int second = 0; second < (int) length; ++second)
    {
        for (int i = 0; i < 44100; ++i)
        {
            const double t = second + i / 44100.0, word = std::fmod (t * 2.7, 1.0);
            audio.setSample (0, i, second % 4 == 3 ? 0.0f : (float) (std::sin (t * 6.2832 * (110 + number * 13)) * 0.3 + (random.nextFloat() - 0.5) * 0.1) * (float) std::sin (word * 3.14159));
        }

        writer->writeFromAudioSampleBuffer (audio, 0, 44100);
    }

    return file;
}

void addPlugins (Song& song, Track& track, std::initializer_list<const char*> keys)
{
    for (const auto* key : keys)
    {
        Insert insert;
        insert.id = song.nextID++;
        insert.plugin = "m4nu:" + juce::String (key);
        insert.name = key;
        track.inserts.push_back (insert);
    }
}

Song makeSong (const std::vector<juce::File>& files)
{
    Song song;
    song.tracks.clear();
    song.bpm = 140.0;
    juce::Random random (9);
    std::vector<juce::int64> groups, effects;

    for (int i = 0; i < 4; ++i)
    {
        auto& track = song.addTrack ("Gruppe " + juce::String (i + 1), Track::Role::group);
        addPlugins (song, track, { "eq", "compressor" });
        groups.push_back (track.id);
    }

    for (int i = 0; i < 4; ++i)
    {
        auto& track = song.addTrack ("Effekt " + juce::String (i + 1), Track::Role::effect);
        addPlugins (song, track, { i % 2 == 0 ? "hall" : "delay", "eq" });
        effects.push_back (track.id);
    }

    for (int i = 0; i < numVocals; ++i)
    {
        auto& track = song.addTrack ("Vocal " + juce::String (i + 1));
        track.output = groups[(size_t) (i % 3)];
        track.volume = -14.0f;
        track.sends.push_back ({ effects[(size_t) (i % 4)], -14.0f, {}, false });
        addPlugins (song, track, { "eq", "compressor", "aw-DeBess" });

        for (int point = 0; point < 200; ++point)
            track.volumeCurve.add ({ point * length / 200.0, -14.0f + 3.0f * random.nextFloat() });

        const auto makeClip = [&] (int part)
        {
            Clip clip;
            clip.id = song.nextID++;
            clip.file = files[(size_t) ((i + part) % numFiles)];
            clip.fileLength = length;
            clip.start = part * length / clipsPerTrack;
            clip.end = clip.start + length / clipsPerTrack * 0.95;
            clip.setFadeIn (0.01);
            clip.setFadeOut (0.05);
            clip.gain = random.nextFloat() * 3.0f;

            for (int word = 0; word < 6; ++word)
                clip.gainCurve.add ({ clip.start + word * 0.5, random.nextFloat() * 2.0f });

            return clip;
        };

        for (int part = 0; part < clipsPerTrack; ++part)
            track.clips.push_back (makeClip (part));

        for (int take = 0; take < 4; ++take)
        {
            track.takes.push_back ({ "Take " + juce::String (take + 1), {} });

            for (int part = 0; part < clipsPerTrack; ++part)
                track.takes.back().clips.push_back (makeClip (part));
        }

        // Eight of them bend to the beat.
        if (i < 8)
            for (auto& clip : track.clips)
            {
                clip.stretch = 1.03;
                clip.fileLength *= 1.03;
            }
    }

    const double beats = length * song.bpm / 60.0;

    for (int i = 0; i < numDrums + numSynths; ++i)
    {
        const bool drums = i < numDrums;
        auto& track = song.addTrack ((drums ? "Drums " : "Synth ") + juce::String (i + 1));
        track.output = groups[3];
        track.volume = -14.0f;
        track.instrument.type = Instrument::Type::synth;

        if (drums)
            track.instrument = Instrument::makeDrums (i % Instrument::numKits);
        else
            track.instrument.synth = SynthPatch::getPresets()[(size_t) i % SynthPatch::getPresets().size()].second;

        addPlugins (song, track, { "eq", "compressor" });

        for (double start = 0.0; start + 16.0 <= beats; start += 16.0)
        {
            NoteClip clip;
            clip.id = song.nextID++;
            clip.start = clip.contentStart = start;
            clip.end = start + 16.0;
            clip.patternLength = 16.0;

            for (int note = 0; note < 64; ++note)
                clip.notes.push_back ({ song.nextID++, note * 0.25, drums ? 0.25 : 1.0, drums ? 36 + random.nextInt (16) : 36 + (note % 3) * 7 + random.nextInt (12), 0.8f, 1, 1.0f });

            track.noteClips.push_back (clip);
        }
    }

    song.gatherGroups();
    addPlugins (song, song.master, { "eq", "limiter" });
    return song;
}

std::unique_ptr<juce::AudioProcessor> makePlugin (const Insert& insert, double, int, juce::String& error)
{
    auto plugin = createBuiltInPlugin (insert.plugin.fromFirstOccurrenceOf (":", false, false));

    if (plugin == nullptr)
        std::printf ("FEHLT: %s\n", (error = insert.plugin).toRawUTF8());

    return plugin;
}

/** Plays in real time and says how much of the time the audio thread needs. */
void play (PlaybackEngine& engine, const char* what, double seconds, const std::function<void (int)>& meanwhile = {})
{
    std::atomic<bool> done { false };
    double busy = 0.0, longest = 0.0;
    int late = 0, count = 0;

    std::thread audio ([&]
    {
        juce::AudioBuffer<float> out (2, block);
        const double start = now(), wait = 1000.0 * block / rate;

        while (! done.load())
        {
            while (now() < start + count * wait)
                juce::Thread::sleep (1);

            const double before = now();
            engine.process (nullptr, 0, 0, out.getWritePointer (0), out.getWritePointer (1), block);
            const double took = now() - before;
            busy += took;
            longest = juce::jmax (longest, took);
            late += took > wait ? 1 : 0;
            ++count;
        }
    });

    const int before = engine.getUnderrunCount();

    for (int i = 0; i < (int) (seconds * 30.0); ++i)
    {
        juce::Thread::sleep (33);
        engine.updatePlugins();
        engine.collectLiveSounds();
        engine.collectTrackPeaks();

        if (meanwhile)
            meanwhile (i);
    }

    done = true;
    audio.join();
    std::printf ("%-52s %8.1f %% Last, laengster Block %.2f ms von %.2f ms, zu spaet %d, ohne Daten %d\n", what,
                 100.0 * busy / (count * 1000.0 * block / rate), longest, 1000.0 * block / rate, late, engine.getUnderrunCount() - before);
    std::fflush (stdout);
}

/** Until the disk thread has caught up with the last change. */
double waitUntilReady (PlaybackEngine& engine)
{
    juce::AudioBuffer<float> out (2, block);
    const double start = now();

    while (! engine.isReady() && now() - start < 60000.0)
    {
        engine.process (nullptr, 0, 0, out.getWritePointer (0), out.getWritePointer (1), block);
        juce::Thread::sleep (1);
    }

    return now() - start;
}
}

/** Eight vocal tracks with heavy plugins, and only one of them sings. */
void checkPauses (const juce::File& folder)
{
    folder.createDirectory();
    const auto voice = writeVoice (folder, 1);
    Song song;
    song.tracks.clear();

    for (int i = 0; i < 8; ++i)
    {
        auto& track = song.addTrack ("Vocal " + juce::String (i + 1));
        addPlugins (song, track, { "vok4lz", "fet" });

        if (i > 0)
            continue;

        Clip clip;
        clip.id = song.nextID++;
        clip.file = voice;
        clip.end = clip.fileLength = length;
        track.clips.push_back (clip);
    }

    PlaybackEngine engine (makePlugin);
    engine.prepare (rate, block);
    engine.setSong (song);
    waitUntilReady (engine);
    engine.play();
    play (engine, "8 Vocal-Spuren, eine singt", 5.0);
    play (engine, "(bis die Plugins der stillen ruhen)", 8.0);
    play (engine, "8 Vocal-Spuren, die stillen ruhen", 5.0);
    int resting = 0;

    for (const auto& track : song.tracks)
        for (const auto& insert : track.inserts)
            resting += engine.getPlugins().find (insert.id)->isResting() ? 1 : 0;

    std::printf ("%d von 16 Plugins ruhen\n", resting);
}

int main (int argc, char** argv)
{
    if (argc < 2)
        return 1;

    const juce::ScopedJuceInitialiser_GUI juce;
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1]));

    if (argc > 2 && juce::String (argv[2]) == "pausen")
    {
        checkPauses (folder);
        return 0;
    }

    folder.getChildFile ("Quellen").createDirectory();
    std::vector<juce::File> files;

    for (int i = 0; i < numFiles; ++i)
        files.push_back (writeVoice (folder.getChildFile ("Quellen"), i + 1));

    PlaybackEngine engine (makePlugin);
    Session session (engine, folder.getChildFile ("Aufnahmen"));
    engine.prepare (rate, block);
    const auto project = folder.getChildFile ("Gross" + juce::String (Session::getExtension()));
    const auto big = makeSong (files);
    size_t numClips = 0;

    for (const auto& track : big.tracks)
        numClips += track.clips.size() + track.noteClips.size();

    std::printf ("%d Spuren, %d Clips\n", (int) big.tracks.size(), (int) numClips);
    measure ("Song einsetzen, alle Plugins laden", 1, [&] (int) { session.edit ([&] (Song& s) { s = big; }); });
    measure ("Speichern", 2, [&] (int) { if (const auto r = session.save (project); r.failed()) std::puts (r.getErrorMessage().toRawUTF8()); });
    measure ("Oeffnen", 2, [&] (int) { if (const auto r = session.open (project); r.failed()) std::puts (r.getErrorMessage().toRawUTF8()); });
    measure ("Sicherung schreiben", 3, [&] (int) { session.writeBackup (folder.getChildFile ("Sicherung" + juce::String (Session::getExtension()))); });
    measure ("Song kopieren", 50, [&] (int) { const auto copy = session.getSong(); juce::ignoreUnused (copy); });

    const auto vocal = session.getSong().tracks.size() - 25;
    measure ("Fader bewegen", 200, [&] (int i) { session.edit ([&] (Song& s) { s.tracks[vocal].volume = -14.0f + (float) i * 0.01f; }, "fader"); });
    session.finishGesture();
    measure ("Clip schieben", 200, [&] (int) { session.edit ([&] (Song& s) { for (auto& t : s.tracks) if (! t.clips.empty()) { t.clips.back().moveBy (0.001); break; } }, "clip"); });
    session.finishGesture();

    engine.seek (100.0);
    std::printf ("%-52s %9.2f ms\n", "Bis der Sprung zu hoeren ist", waitUntilReady (engine));

    for (int i = 0; i < 2; ++i)
    {
        session.edit ([&] (Song& s) { for (auto& t : s.tracks) if (! t.clips.empty()) { t.clips.back().moveBy (0.01); break; } });
        std::printf ("%-52s %9.2f ms\n", "Bis eine Aenderung zu hoeren ist", waitUntilReady (engine));
    }

    engine.play();
    play (engine, "Abspielen", 8.0);
    play (engine, "Abspielen, dabei Fader bewegen", 5.0, [&] (int i) { session.edit ([&] (Song& s) { s.tracks[vocal].pan = (float) (i % 100) * 0.01f; }, "pan"); });
    session.finishGesture();
    play (engine, "Abspielen, dabei Clips schieben", 5.0, [&] (int) { session.edit ([&] (Song& s) { for (auto& t : s.tracks) if (! t.clips.empty()) { t.clips.back().moveBy (0.001); break; } }, "clip"); });
    session.finishGesture();
    engine.stop();

    const double before = getMemory();
    measure ("500 einzelne Schritte", 500, [&] (int i) { session.edit ([&] (Song& s) { s.tracks[vocal].volume = -14.0f + (float) (i % 2); }); });
    std::printf ("%-52s %9.1f MB, insgesamt %.1f MB\n", "Speicher fuer 500 Schritte", getMemory() - before, getMemory());
    measure ("Undo", 100, [&] (int) { session.undo(); });

    PluginHost offline (makePlugin);
    offline.update (session.getSong());
    ExportSettings settings;
    settings.sampleRate = rate;
    settings.from = 100.0;
    settings.to = 160.0;
    offline.prepare (settings.sampleRate, true);
    measure ("Eine Minute exportieren", 1, [&] (int) { exportSong (session.getSong(), folder.getChildFile ("Export.wav"), settings, offline, [] (double) { return true; }); });
    return 0;
}
