// Checks the core and the project handling without a window or an audio device.

#include "Session.h"
#include "engine/Exporter.h"

#include <cstdio>
#include <cstdlib>
#include <new>

//==============================================================================
// Any allocation made while this flag is set happened on the audio thread.
static thread_local bool inAudioCallback = false;
static std::atomic<int> audioAllocations { 0 };

static void* countedAlloc (std::size_t size)
{
    if (inAudioCallback)
        ++audioAllocations;

    if (auto* p = std::malloc (size == 0 ? 1 : size))
        return p;

    throw std::bad_alloc();
}

void* operator new (std::size_t size)                       { return countedAlloc (size); }
void* operator new[] (std::size_t size)                     { return countedAlloc (size); }
void operator delete (void* p) noexcept                     { if (inAudioCallback) ++audioAllocations; std::free (p); }
void operator delete[] (void* p) noexcept                   { if (inAudioCallback) ++audioAllocations; std::free (p); }
void operator delete (void* p, std::size_t) noexcept        { if (inAudioCallback) ++audioAllocations; std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept      { if (inAudioCallback) ++audioAllocations; std::free (p); }

//==============================================================================
static int failures = 0;

static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what);
    std::fflush (stdout);
    failures += ok ? 0 : 1;
}

using Buffer = juce::AudioBuffer<float>;

static juce::File writeWav (const juce::File& folder, const juce::String& name, const Buffer& audio, double rate)
{
    const auto file = folder.getChildFile (name);
    file.deleteFile(); // an output stream would append
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    juce::WavAudioFormat format;
    auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                      .withSampleRate (rate)
                                                      .withNumChannels (audio.getNumChannels())
                                                      .withBitsPerSample (32)
                                                      .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    return file;
}

static Buffer makeNoise (int channels, int frames, int seed)
{
    juce::Random random (seed);
    Buffer buffer (channels, frames);

    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < frames; ++i)
            buffer.setSample (c, i, random.nextFloat() * 1.6f - 0.8f);

    return buffer;
}

static Buffer makeSine (double frequency, double rate, int frames)
{
    Buffer buffer (2, frames);

    for (int i = 0; i < frames; ++i)
        for (int c = 0; c < 2; ++c)
            buffer.setSample (c, i, (float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * frequency * i / rate)));

    return buffer;
}

static void processBlock (PlaybackEngine& engine, float* left, float* right, int frames)
{
    inAudioCallback = true;
    engine.process (nullptr, 0, 0, left, right, frames);
    inAudioCallback = false;
}

/** Runs silent blocks until the newest request has arrived. */
static bool waitUntilReady (PlaybackEngine& engine)
{
    Buffer scratch (2, 64);

    for (int i = 0; i < 5000; ++i)
    {
        processBlock (engine, scratch.getWritePointer (0), scratch.getWritePointer (1), 64);

        if (engine.isReady())
        {
            // Let the previous stream finish its fade-out.
            for (int k = 0; k < 8; ++k)
                processBlock (engine, scratch.getWritePointer (0), scratch.getWritePointer (1), 64);

            return true;
        }

        juce::Thread::sleep (1);
    }

    return false;
}

/** Collects output in changing block sizes, never faster than the disk thread can follow. */
static Buffer capture (PlaybackEngine& engine, int frames, int seed = 1)
{
    Buffer out (2, frames);
    juce::Random random (seed);

    for (int done = 0, debt = 0; done < frames;)
    {
        const int block = juce::jmin (frames - done, 1 + random.nextInt (1024));
        processBlock (engine, out.getWritePointer (0, done), out.getWritePointer (1, done), block);
        done += block;

        // About ten times real time.
        if ((debt += block) > 4410)
        {
            juce::Thread::sleep (10);
            debt = 0;
        }
    }

    return out;
}

static float maxDifference (const Buffer& a, int startA, const Buffer& b, int startB, int frames, int channelB = -1)
{
    float worst = 0.0f;

    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < frames; ++i)
            worst = juce::jmax (worst, std::abs (a.getSample (c, startA + i)
                                                 - b.getSample (channelB < 0 ? c : channelB, startB + i)));

    return worst;
}

static Clip makeClip (Song& song, const juce::File& file, double length, double at = 0.0)
{
    Clip clip;
    clip.id = song.nextID++;
    clip.file = file;
    clip.fileStart = clip.start = at;
    clip.fileLength = length;
    clip.end = at + length;
    return clip;
}

static Song songWith (const juce::File& file, double length)
{
    Song song;
    song.addTrack ("Test");
    song.tracks[0].clips.push_back (makeClip (song, file, length));
    return song;
}

//==============================================================================
static void checkExactPlayback (const juce::File& folder)
{
    const int frames = 44100 * 6;
    const auto stereo = makeNoise (2, frames, 7);
    PlaybackEngine engine;

    engine.setSong (songWith (writeWav (folder, "stereo.wav", stereo, 44100.0), 6.0));
    check (waitUntilReady (engine), "Stream kommt im Audio-Thread an");
    check (juce::approximatelyEqual (engine.getLengthSeconds(), 6.0), "Laenge stimmt");

    engine.play();
    const auto out = capture (engine, frames + 5000);
    check (juce::exactlyEqual (maxDifference (out, 0, stereo, 0, frames), 0.0f), "Wiedergabe ist bitgenau, vom ersten bis zum letzten Sample");
    check (juce::exactlyEqual (out.getMagnitude (frames, 5000), 0.0f), "Nach dem Ende ist Stille");
    check (! engine.isPlaying(), "Wiedergabe stoppt am Ende von selbst");
    check (engine.getUnderrunCount() == 0, "Keine Aussetzer");

    engine.play();
    check (waitUntilReady (engine) && engine.isPlaying(), "Play am Ende startet wieder von vorn");
    engine.stop();

    const auto mono = makeNoise (1, 44100, 9);
    engine.setSong (songWith (writeWav (folder, "mono.wav", mono, 44100.0), 1.0));
    engine.seek (0.0);
    waitUntilReady (engine);
    engine.play();
    check (juce::exactlyEqual (maxDifference (capture (engine, 44100), 0, mono, 0, 44100, 0), 0.0f), "Mono liegt auf beiden Kanaelen");

    engine.setSong (songWith (folder.getChildFile ("gibtsnicht.wav"), 1.0));
    engine.seek (0.0);
    waitUntilReady (engine);
    engine.play();
    check (juce::exactlyEqual (capture (engine, 5000).getMagnitude (0, 5000), 0.0f), "Fehlende Datei bleibt still statt abzustuerzen");
}

static void checkSeekAndStop (const juce::File& folder)
{
    const int fade = 256;
    const auto audio = makeNoise (2, 44100 * 10, 11);
    PlaybackEngine engine;
    engine.setSong (songWith (writeWav (folder, "seek.wav", audio, 44100.0), 10.0));
    engine.seek (4.0);
    waitUntilReady (engine);
    check (juce::approximatelyEqual (engine.getPositionSeconds(), 4.0), "Sprung bei Stopp setzt die Position");

    engine.play();
    auto out = capture (engine, 20000);
    check (juce::exactlyEqual (maxDifference (out, fade, audio, 4 * 44100 + fade, 20000 - fade), 0.0f), "Nach dem Sprung samplegenau");

    engine.stop();
    out = capture (engine, 4096);
    check (juce::exactlyEqual (out.getMagnitude (2048, 2048), 0.0f), "Stopp ist still");

    const auto resumeAt = (int) std::llround (engine.getPositionSeconds() * 44100.0);
    check (resumeAt == 4 * 44100 + 20000 + fade, "Stopp behaelt die Position");
    engine.play();
    out = capture (engine, 8000);
    check (juce::exactlyEqual (maxDifference (out, fade, audio, resumeAt + fade, 8000 - fade), 0.0f), "Weiter geht es ohne Luecke");

    // Many jumps and edits while playing: the last one wins and the core survives.
    juce::Random random (3);
    Buffer scratch (2, 128);
    const auto original = songWith (folder.getChildFile ("seek.wav"), 10.0);

    for (int i = 0; i < 3000; ++i)
    {
        if (random.nextInt (3) == 0)    engine.seek (random.nextDouble() * 9.0);
        if (random.nextInt (40) == 0)   engine.stop(); else engine.play();

        if (random.nextInt (5) == 0)
        {
            auto edited = original;
            edited.splitClip (edited.tracks[0].clips[0].id, 1.0 + random.nextDouble() * 8.0);
            engine.setSong (edited);
        }

        processBlock (engine, scratch.getWritePointer (0), scratch.getWritePointer (1), 128);

        if (random.nextInt (4) == 0)
            juce::Thread::sleep (1);
    }

    engine.stop();
    engine.setSong (original);
    engine.seek (2.0);
    waitUntilReady (engine);
    engine.play();
    out = capture (engine, 10000);
    check (juce::exactlyEqual (maxDifference (out, fade, audio, 2 * 44100 + fade, 10000 - fade), 0.0f), "Nach rund 1000 Spruengen und 600 Schnitten immer noch samplegenau");
}

//==============================================================================
static void checkMixer (const juce::File& folder)
{
    const int frames = 44100 * 3;
    const auto a = makeNoise (2, frames, 31), b = makeNoise (2, frames, 32);
    Song song;
    song.addTrack ("A");
    song.addTrack ("B");
    song.tracks[0].clips.push_back (makeClip (song, writeWav (folder, "a.wav", a, 44100.0), 3.0));
    song.tracks[1].clips.push_back (makeClip (song, writeWav (folder, "b.wav", b, 44100.0), 3.0));
    song.tracks[1].volume = -6.0f;
    song.tracks[1].pan = 1.0f;
    song.masterVolume = -3.0f;

    const auto render = [&] (const Song& s)
    {
        PlaybackEngine engine;
        engine.setSong (s);
        waitUntilReady (engine);
        engine.play();
        return capture (engine, 40000);
    };

    const auto worst = [] (const Buffer& out, const std::function<float (int, int)>& expected)
    {
        float result = 0.0f;

        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < out.getNumSamples(); ++i)
                result = juce::jmax (result, std::abs (out.getSample (c, i) - expected (c, i)));

        return result;
    };

    const float quiet = juce::Decibels::decibelsToGain (-6.0f), master = juce::Decibels::decibelsToGain (-3.0f);
    check (worst (render (song), [&] (int c, int i) { return master * (a.getSample (c, i) + (c == 1 ? quiet * b.getSample (c, i) : 0.0f)); }) < 1.0e-6f,
           "Zwei Spuren mit Lautstaerke, Pan und Master");

    song.tracks[0].mute = true;
    check (worst (render (song), [&] (int c, int i) { return c == 1 ? master * quiet * b.getSample (c, i) : 0.0f; }) < 1.0e-6f, "Mute");

    song.tracks[0].mute = false;
    song.tracks[0].solo = true;
    check (worst (render (song), [&] (int c, int i) { return master * a.getSample (c, i); }) < 1.0e-6f, "Solo");
}

static void checkClips (const juce::File& folder)
{
    // A file at 48 kHz in a 44.1 kHz project, cut into pieces, has to sound like one piece.
    const auto audio = makeNoise (2, 48000 * 4, 41);
    const auto whole = songWith (writeWav (folder, "teile.wav", audio, 48000.0), 4.0);
    auto pieces = whole;
    juce::Random random (5);

    for (int i = 0; i < 20; ++i)
    {
        const double time = random.nextDouble() * 4.0;

        for (const auto& clip : std::vector<Clip> (pieces.tracks[0].clips))
            pieces.splitClip (clip.id, time);
    }

    const auto render = [] (const Song& song, int frames)
    {
        PlaybackEngine engine;
        engine.setSong (song);
        waitUntilReady (engine);
        engine.play();
        return capture (engine, frames);
    };

    const auto reference = render (whole, 44100 * 4);
    check (pieces.tracks[0].clips.size() == 21, "20 Schnitte ergeben 21 Clips");
    check (juce::exactlyEqual (maxDifference (render (pieces, 44100 * 4), 0, reference, 0, 44100 * 4), 0.0f), "Schnitte sind unhoerbar, bitgenau");

    // Fades
    Buffer ones (2, 44100);
    for (int c = 0; c < 2; ++c)
        juce::FloatVectorOperations::fill (ones.getWritePointer (c), 0.5f, 44100);

    auto faded = songWith (writeWav (folder, "eins.wav", ones, 44100.0), 1.0);
    faded.tracks[0].clips[0].fadeIn = 0.25;
    faded.tracks[0].clips[0].fadeOut = 0.5;
    const auto out = render (faded, 44100);
    check (out.getSample (0, 0) < 0.001f && std::abs (out.getSample (0, 5512) - 0.25f) < 0.001f && juce::exactlyEqual (out.getSample (0, 15000), 0.5f)
             && std::abs (out.getSample (1, 33075) - 0.25f) < 0.001f && out.getSample (1, 44099) < 0.001f, "Fades");

    // Erasing a range
    auto song = whole;
    song.tracks[0].eraseRange (1.0, 2.0, song.nextID);
    const auto hole = render (song, 44100 * 3);
    check (song.tracks[0].clips.size() == 2 && juce::exactlyEqual (hole.getMagnitude (44100, 44100), 0.0f)
             && juce::exactlyEqual (maxDifference (hole, 0, reference, 0, 43000), 0.0f)
             && juce::exactlyEqual (maxDifference (hole, 89000, reference, 89000, 40000), 0.0f), "Bereich loeschen laesst den Rest unberuehrt");

    // An edit during playback must not be audible where nothing changed.
    PlaybackEngine engine;
    engine.setSong (whole);
    waitUntilReady (engine);
    engine.play();
    Buffer live (2, 44100 * 3);

    for (int block = 0; block * 441 < live.getNumSamples(); ++block)
    {
        if (block % 20 == 10)
        {
            auto edited = whole;
            edited.splitClip (edited.tracks[0].clips[0].id, 0.1 + block * 0.01);
            edited.addTrack ("Neu");
            engine.setSong (edited);
        }

        processBlock (engine, live.getWritePointer (0, block * 441), live.getWritePointer (1, block * 441), 441);
        juce::Thread::sleep (2);
    }

    check (waitUntilReady (engine) && maxDifference (live, 0, reference, 0, live.getNumSamples()) < 1.0e-6f && engine.getUnderrunCount() == 0,
           "Schneiden waehrend der Wiedergabe ist unhoerbar");
}

//==============================================================================
/** An audio interface whose output is wired to its input, with a given round trip. */
struct Loopback
{
    Loopback (PlaybackEngine& e, int latencyFrames) : engine (e), latency (latencyFrames), line ((size_t) latencyFrames, 0.0f) {}

    /** Runs in odd block sizes and returns what came out. voice is added to the input, by timeline frame. */
    Buffer run (int frames, const Buffer* voice = nullptr, int voicePosition = 0)
    {
        Buffer out (2, frames);
        juce::Random random (77);

        for (int done = 0; done < frames;)
        {
            const int block = juce::jmin (frames - done, latency, 1 + random.nextInt (300));
            std::vector<float> in ((size_t) block);

            for (int i = 0; i < block; ++i)
            {
                in[(size_t) i] = line[(size_t) i];

                if (const int v = voicePosition + done + i - latency; voice != nullptr && v >= 0 && v < voice->getNumSamples())
                    in[(size_t) i] += voice->getSample (0, v);
            }

            const float* inputs[] { in.data() };
            inAudioCallback = true;
            engine.process (inputs, 1, 0, out.getWritePointer (0, done), out.getWritePointer (1, done), block);
            inAudioCallback = false;

            line.erase (line.begin(), line.begin() + block);
            for (int i = 0; i < block; ++i)
                line.push_back (wired ? out.getSample (0, done + i) : 0.0f);

            done += block;
            juce::Thread::sleep (1);
        }

        return out;
    }

    PlaybackEngine& engine;
    const int latency;
    std::vector<float> line;
    bool wired = true;
};

static Buffer readWav (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr)
        return Buffer (2, 1);

    Buffer buffer (2, (int) reader->lengthInSamples);
    reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
    return buffer;
}

static void checkRecording (const juce::File& folder)
{
    const int latency = 700, rate = 48000;
    const auto beat = makeNoise (1, rate * 3, 51);
    PlaybackEngine engine;
    Session session (engine, folder.getChildFile ("Aufnahmen"));
    engine.prepare (rate, latency);
    Loopback device (engine, latency);

    // The beat goes out, comes back in and is recorded: it has to land exactly on itself.
    check (session.importAudio (writeWav (folder, "beat.wav", beat, rate), session.getSong().tracks[0].id, 0.0).wasOk(), "Beat importieren");
    check (session.startRecording (0.0, false).wasOk() && engine.isRecording(), "Aufnahme startet");
    juce::Thread::sleep (100);
    device.run (rate * 2);
    check (session.stopRecording().wasOk() && ! engine.isRecording(), "Aufnahme stoppt ohne Verlust");

    const auto& vocals = session.getSong().tracks[1];
    check (vocals.clips.size() == 1, "Die Aufnahme liegt als Clip auf der scharfen Spur");

    if (vocals.clips.size() == 1)
    {
        const auto& clip = vocals.clips[0];
        const auto take = readWav (clip.file);
        const int offset = -(int) std::llround (clip.fileStart * rate); // file frame at timeline zero
        const int frames = take.getNumSamples() - offset;
        check (offset == latency && frames > rate && juce::exactlyEqual (maxDifference (take, offset, beat, 0, juce::jmin (frames, beat.getNumSamples()), 0), 0.0f),
               "Latenz ist auf das Sample genau ausgeglichen");
        check (juce::exactlyEqual (clip.start, 0.0), "Der Clip beginnt beim Startpunkt");
    }

    session.undo();
    check (session.getSong().tracks[1].clips.empty(), "Aufnahme rueckgaengig");
    session.redo();
    check (session.getSong().tracks[1].clips.size() == 1, "Aufnahme wiederhergestellt");

    // Punch: only the range between the points is replaced, and the old take is heard until then.
    device.wired = false;
    const auto voice = makeNoise (1, rate * 3, 52);
    const auto before = session.getSong().tracks[1].clips[0];
    session.edit ([] (Song& s) { s.punch = true; s.punchIn = 0.5; s.punchOut = 1.0; s.tracks[0].mute = true; });
    check (session.startRecording (0.0, true).wasOk(), "Punch-Aufnahme startet");

    while (! engine.isReady())
        device.run (64); // nothing is captured before the new stream has arrived

    juce::Thread::sleep (50);
    const int already = (int) std::llround (engine.getPositionSeconds() * rate);
    const auto heard = device.run (rate + 24000, &voice, already);
    session.stopRecording();
    const auto oldTake = readWav (before.file);
    check (juce::exactlyEqual (maxDifference (heard, 300, oldTake, latency + already + 300, 10000), 0.0f)
             && juce::exactlyEqual (heard.getMagnitude (24000 - already, 24000), 0.0f)
             && heard.getMagnitude (48500 - already, 5000) > 0.1f, "Vor und nach dem Punch laeuft der alte Take, dazwischen nicht");

    auto clips = session.getSong().tracks[1].clips;
    std::sort (clips.begin(), clips.end(), [] (const auto& x, const auto& y) { return x.start < y.start; });
    check (clips.size() == 3 && juce::exactlyEqual (clips[1].start, 0.5) && juce::exactlyEqual (clips[1].end, 1.0)
             && juce::exactlyEqual (clips[0].end, 0.5) && juce::exactlyEqual (clips[2].start, 1.0), "Punch ersetzt genau den Bereich");

    if (clips.size() == 3)
    {
        const auto take = readWav (clips[1].file);
        const int offset = (int) std::llround ((clips[1].start - clips[1].fileStart) * rate);
        check (juce::exactlyEqual (maxDifference (take, offset, voice, 24000, 24000, 0), 0.0f), "Der Punch-Take sitzt samplegenau");
    }

    session.edit ([] (Song& s) { for (auto& t : s.tracks) t.armed = false; });
    check (session.startRecording (0.0, false).failed(), "Ohne scharfe Spur keine Aufnahme");
}

static void checkMetronome()
{
    const int rate = 48000;
    PlaybackEngine engine;
    engine.prepare (rate);
    Song song;
    song.bpm = 93.7;
    song.beatsPerBar = 3;
    engine.setSong (song);
    engine.setMetronome (true);
    engine.seek (-60.0 / song.bpm * 3.0);
    waitUntilReady (engine);
    engine.play();

    const int start = (int) std::llround (-60.0 / song.bpm * 3.0 * rate);
    const auto out = capture (engine, rate * 8);
    bool exact = true;
    int clicks = 0;

    for (int k = -3; ; ++k)
    {
        const int at = (int) std::llround (k * 60.0 / song.bpm * rate) - start;

        if (at + 2000 > out.getNumSamples())
            break;

        // Starts with a zero crossing: silent on the beat, audible one frame later.
        exact = exact && (at == 0 || juce::exactlyEqual (out.getMagnitude (at - 100, 101), 0.0f)) && std::abs (out.getSample (0, at + 1)) > 0.01f;
        ++clicks;
    }

    check (exact && clicks > 11, "Metronom klickt samplegenau, auch im Vorzaehler");
    engine.setMetronome (false);
    capture (engine, 4000);
    check (juce::exactlyEqual (capture (engine, rate).getMagnitude (0, rate), 0.0f), "Metronom aus ist still");
}

//==============================================================================
static void checkProject (const juce::File& folder)
{
    const auto audio = makeNoise (2, 44100 * 2, 61);
    const auto project = folder.getChildFile ("Projekt").getChildFile ("Mein Song" + Session::getExtension());
    project.getParentDirectory().createDirectory();
    auto firstEngine = std::make_unique<PlaybackEngine>();
    auto firstSession = std::make_unique<Session> (*firstEngine, folder.getChildFile ("Aufnahmen"));
    auto& session = *firstSession;
    const auto source = writeWav (folder, juce::String::fromUTF8 ("Bö's \"Beat\" & Co.wav").replaceCharacter ('"', '_'), audio, 44100.0);

    session.importAudio (source, 0, 1.0 / 3.0);
    session.edit ([] (Song& s)
    {
        s.bpm = 87.3;
        s.tracks[2].volume = -4.3f;
        s.tracks[2].pan = 0.3f;
        s.splitClip (s.tracks[2].clips[0].id, 1.23456789);
        s.tracks[2].clips[1].moveBy (0.1);
        s.tracks[2].name = juce::String::fromUTF8 ("Bäm <1>");
    });
    check (session.hasUnsavedChanges() && session.save (project).wasOk() && ! session.hasUnsavedChanges(), "Projekt speichern");
    check (session.getSong().tracks[2].clips[0].file.isAChildOf (project.getParentDirectory()) && source.existsAsFile(), "Audio ist ins Projekt kopiert, das Original bleibt");

    const auto exported = [&] (const Song& song, int bits)
    {
        const auto file = folder.getChildFile ("export.wav");
        file.deleteFile(); // a failed export must not be mistaken for a good one
        const auto report = exportSong (song, file, { 44100.0, bits }, [] (double) { return true; });
        check (report.result.wasOk() && report.missingFiles.isEmpty(), "Export");
        return readWav (file);
    };

    // Moving the whole folder has to be enough to take a project elsewhere.
    const auto original = session.getSong();
    const auto before = exported (original, 32);
    const auto elsewhere = folder.getChildFile ("Umgezogen");
    firstSession.reset(); // Windows does not move a folder while one of its files is open
    firstEngine.reset();
    check (project.getParentDirectory().moveFileTo (elsewhere) && source.deleteFile(), "Nach dem Schliessen ist keine Datei mehr gesperrt");

    PlaybackEngine engine;
    Session second (engine, folder.getChildFile ("Aufnahmen"));
    const bool opened = second.open (elsewhere.getChildFile (project.getFileName())).wasOk() && second.getMissingFiles().isEmpty();
    check (opened, "Verschobenes Projekt oeffnen");

    if (! opened)
        return;

    const auto after = exported (second.getSong(), 32);
    check (before.getNumSamples() == after.getNumSamples() && juce::exactlyEqual (maxDifference (before, 0, after, 0, before.getNumSamples()), 0.0f),
           "Geladenes Projekt klingt bitgleich");
    check (second.getSong().tracks[2].name == original.tracks[2].name && juce::exactlyEqual (second.getSong().bpm, 87.3), "Namen und Tempo bleiben");

    const auto text = folder.getChildFile ("kaputt.m4nu");
    text.replaceWithText ("das ist kein projekt");
    check (second.open (text).failed() && second.getSong().tracks.size() == 3, "Kaputtes Projekt wird abgelehnt, das offene bleibt");
    check (second.importAudio (text, 0, 0.0).failed(), "Kaputte Audiodatei wird abgelehnt");

    // The export is what you hear.
    engine.setSong (second.getSong());
    engine.seek (0.0);
    waitUntilReady (engine);
    engine.play();
    const auto heard = capture (engine, after.getNumSamples());
    check (juce::exactlyEqual (maxDifference (heard, 0, after, 0, after.getNumSamples()), 0.0f), "Export ist bitgleich mit der Wiedergabe");
    check (maxDifference (exported (second.getSong(), 24), 0, after, 0, after.getNumSamples()) < 2.0e-7f
             && maxDifference (exported (second.getSong(), 16), 0, after, 0, after.getNumSamples()) < 6.5e-5f, "Export in 16 und 24 Bit");

    // Undo all the way back and forward again.
    Session third (engine, folder.getChildFile ("Aufnahmen"));
    const auto name = [&] { return third.getSong().tracks[0].name; };

    for (int i = 0; i < 5; ++i)
        third.edit ([i] (Song& s) { s.tracks[0].name = juce::String (i); });

    for (int i = 0; i < 9; ++i)
        third.edit ([i] (Song& s) { s.tracks[0].volume = (float) -i; }, "volume");

    third.undo();
    check (juce::exactlyEqual (third.getSong().tracks[0].volume, 0.0f) && name() == "4", "Eine Reglerfahrt ist ein Undo-Schritt");

    while (third.canUndo())
        third.undo();

    check (name() == "Beat", "Undo bis zum Anfang");

    while (third.canRedo())
        third.redo();

    check (name() == "4" && juce::exactlyEqual (third.getSong().tracks[0].volume, -8.0f), "Redo bis zum Ende");
}

static void checkCompressedImport (const juce::File& folder)
{
   #if JUCE_USE_OGGVORBIS
    const auto ogg = folder.getChildFile ("beat.ogg");
    {
        std::unique_ptr<juce::OutputStream> stream = ogg.createOutputStream();
        const auto audio = makeSine (440.0, 44100.0, 44100);
        const auto writer = juce::OggVorbisAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                                                      .withSampleRate (44100.0).withNumChannels (2)
                                                                                      .withBitsPerSample (16).withQualityOptionIndex (8));
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }

    PlaybackEngine engine;
    Session session (engine, folder.getChildFile ("Aufnahmen"));
    check (session.importAudio (ogg, 0, 0.0).wasOk() && session.getSong().tracks[2].clips[0].file.hasFileExtension ("wav"),
           "Komprimierte Datei wird beim Import zu WAV");
   #endif
}

static void checkResampling (const juce::File& folder)
{
    const auto error = [&] (double fileRate, double deviceRate, double frequency)
    {
        PlaybackEngine engine;
        engine.prepare (deviceRate);
        engine.setSong (songWith (writeWav (folder, "sine.wav", makeSine (frequency, fileRate, (int) fileRate * 2), fileRate), 2.0));
        waitUntilReady (engine);
        engine.play();

        const int frames = (int) deviceRate;
        const auto expected = makeSine (frequency, deviceRate, frames);
        const auto out = capture (engine, frames);
        check (engine.getUnderrunCount() == 0, "Umrechnen haelt mit");
        return juce::Decibels::gainToDecibels (maxDifference (out, 2000, expected, 2000, frames - 4000) / 0.5f, -200.0f);
    };

    const auto report = [] (float dB, float limit, const char* what)
    {
        std::printf ("      Fehler %.1f dB\n", (double) dB);
        check (dB < limit, what);
    };

    report (error (44100.0, 48000.0, 997.0),   -90.0f, "44,1 auf 48 kHz, 997 Hz");
    report (error (44100.0, 48000.0, 15000.0), -80.0f, "44,1 auf 48 kHz, 15 kHz");
    report (error (48000.0, 44100.0, 997.0),   -90.0f, "48 auf 44,1 kHz, 997 Hz");
    report (error (96000.0, 44100.0, 15000.0), -80.0f, "96 auf 44,1 kHz, 15 kHz");

    // A 30 kHz tone cannot exist at 44.1 kHz. Whatever is left would be aliasing.
    PlaybackEngine engine;
    engine.prepare (44100.0);
    engine.setSong (songWith (writeWav (folder, "ultra.wav", makeSine (30000.0, 96000.0, 96000), 96000.0), 1.0));
    waitUntilReady (engine);
    engine.play();
    report (juce::Decibels::gainToDecibels (capture (engine, 30000).getMagnitude (2000, 26000) / 0.5f, -200.0f), -80.0f,
            "30 kHz aus 96-kHz-Datei erzeugt kein Aliasing");

    // A device that changes its rate mid-song must not move the playhead.
    engine.stop();
    engine.seek (0.4);
    waitUntilReady (engine);
    engine.prepare (48000.0);
    waitUntilReady (engine);
    check (std::abs (engine.getPositionSeconds() - 0.4) < 1.0e-4, "Neue Samplerate laesst die Position stehen");
}

/** 24 tracks in 64-frame blocks at the pace of a real device, while recording. */
static void checkRealtime (const juce::File& folder)
{
    const double rate = 48000.0;
    const int block = 64, blocks = (int) (rate * 5.0 / block), numTracks = 24;
    PlaybackEngine engine;
    Session session (engine, folder.getChildFile ("Aufnahmen"));
    engine.prepare (rate, 256);

    for (int i = 0; i < numTracks; ++i)
        session.importAudio (writeWav (folder, "spur" + juce::String (i) + ".wav", makeNoise (2, 44100 * 8, 100 + i), 44100.0), 0, 0.0);

    check (session.startRecording (0.0, false).wasOk(), "Aufnahme zu 24 Spuren startet");

    Buffer out (2, block);
    const auto in = makeNoise (1, block, 5);
    const float* inputs[] { in.getReadPointer (0) };
    const auto start = juce::Time::getMillisecondCounterHiRes();
    double busy = 0.0;

    for (int i = 0; i < blocks; ++i)
    {
        while (juce::Time::getMillisecondCounterHiRes() < start + i * 1000.0 * block / rate)
            juce::Thread::sleep (1);

        const auto before = juce::Time::getMillisecondCounterHiRes();
        inAudioCallback = true;
        engine.process (inputs, 1, 0, out.getWritePointer (0), out.getWritePointer (1), block);
        inAudioCallback = false;
        busy += juce::Time::getMillisecondCounterHiRes() - before;
    }

    std::printf ("      Audio-Thread-Last %.3f %%\n", 100.0 * busy / 5000.0);
    check (engine.getUnderrunCount() == 0 && engine.isPlaying(), "24 Spuren mit Umrechnen, 5 s in Echtzeit mit 64 Samples ohne Aussetzer");
    const auto result = session.stopRecording();
    check (result.wasOk() && session.getSong().tracks[1].clips.size() == 1, "Aufnahme dabei ohne Verlust");
}

int main()
{
    const juce::ScopedJuceInitialiser_GUI messageManager; // change messages need one
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getNonexistentChildFile ("m4nu-daw-check", {}, false);
    folder.createDirectory();
    std::printf ("Zeigergroesse: %d Bit\n", (int) sizeof (void*) * 8);

    checkExactPlayback (folder);
    checkSeekAndStop (folder);
    checkMixer (folder);
    checkClips (folder);
    checkResampling (folder);
    checkRecording (folder);
    checkMetronome();
    checkProject (folder);
    checkCompressedImport (folder);
    checkRealtime (folder);
    check (audioAllocations.load() == 0, "Der Audio-Thread belegt und loescht nie Speicher");

    folder.deleteRecursively();
    std::printf ("%s\n", failures == 0 ? "ALLES OK" : "FEHLER");
    return failures == 0 ? 0 : 1;
}
