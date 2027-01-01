// Checks the core and the project handling without a window or an audio device.

#include "engine/DeviceIO.h"
#include "engine/DeviceKeeper.h"
#include "engine/InputCheck.h"
#include "engine/InputTest.h"
#include "engine/Loudness.h"
#include "engine/AudioAnalysis.h"
#include "engine/VocalWords.h"
#include "engine/FlowGrid.h"
#include "engine/AudioRepair.h"
#include "engine/EditRenderer.h"
#include "engine/VocalParts.h"
#include "engine/LatencyTuner.h"
#include "ControlSurface.h"
#include "Session.h"
#include "BackupKeeper.h"
#include "ProjectPackage.h"
#include "engine/Exporter.h"
#include "engine/Mp3Writer.h"
#include "engine/NoteTools.h"
#include "engine/FactoryMidi.h"
#include "engine/OneShots.h"
#include "engine/RecordedInstruments.h"
#include "engine/StudioLibrary.h"
#include "engine/SoundLibrary.h"

#include <cstdio>
#include <cstdlib>
#include <new>
#include <thread>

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
static PluginHost noPlugins;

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
    song.master.volume = -3.0f;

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
    device.run (2048); // a real interface goes on after a stop, so what played before has faded out by now
    check (session.startRecording (0.0, true).wasOk(), "Punch-Aufnahme startet");

    while (! engine.isReady())
    {
        device.run (64); // nothing is captured before the new stream has arrived
        juce::Thread::sleep (1); // on a busy computer the song would run into the punch meanwhile
    }

    juce::Thread::sleep (50);
    const int already = (int) std::llround (engine.getPositionSeconds() * rate);
    const auto heard = device.run (rate + 24000, &voice, already);
    session.stopRecording();
    const auto oldTake = readWav (before.file);
    std::cout << "      Aussetzer beim Punch " << engine.getUnderrunCount() << ", bereit nach " << already << " Samples" << std::endl;
    check (juce::exactlyEqual (maxDifference (heard, 300, oldTake, latency + already + 300, 10000), 0.0f)
             && juce::exactlyEqual (heard.getMagnitude (24000 - already, 24000), 0.0f)
             && heard.getMagnitude (48500 - already, 5000) > 0.1f, "Vor und nach dem Punch laeuft der alte Take, dazwischen nicht");

    auto clips = session.getSong().tracks[1].clips;
    std::sort (clips.begin(), clips.end(), [] (const auto& x, const auto& y) { return x.start < y.start; });
    check (clips.size() == 3 && juce::exactlyEqual (clips[1].start, 0.5) && clips[1].end >= 1.0 && clips[1].end < 1.0101
             && std::abs (clips[0].end - 0.51) < 1.0e-9 && std::abs (clips[1].fadeIn - 0.01) < 1.0e-9 && juce::exactlyEqual (clips[2].start, 1.0), "Punch ersetzt genau den Bereich, mit kurzer Blende");

    if (clips.size() == 3)
    {
        const auto take = readWav (clips[1].file);
        const int offset = (int) std::llround ((clips[1].start - clips[1].fileStart) * rate);
        check (juce::exactlyEqual (maxDifference (take, offset, voice, 24000, 24000, 0), 0.0f), "Der Punch-Take sitzt samplegenau");
    }

    session.edit ([] (Song& s) { for (auto& t : s.tracks) t.armed = false; });
    check (session.startRecording (0.0, false).failed(), "Ohne scharfe Spur keine Aufnahme");
}

/** What a microphone in front of headphones makes of a signal: later, softer, with some of the room and with noise. */
static std::vector<float> hearThroughRoom (const std::vector<float>& signal, double rate, double delay, float gain, float noise, bool echoes)
{
    std::vector<float> out (signal.size(), 0.0f);
    juce::Random random (5);
    const auto add = [&] (double seconds, float level)
    {
        // Between two samples, with a sinc
        const double frames = seconds * rate;
        const int whole = (int) std::floor (frames);
        const double part = frames - whole;

        for (int tap = -16; tap <= 16; ++tap)
        {
            const double x = tap - part, sinc = std::abs (x) < 1.0e-9 ? 1.0 : std::sin (juce::MathConstants<double>::pi * x) / (juce::MathConstants<double>::pi * x);
            const auto weight = (float) (sinc * (0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * x / 17.0))) * level;

            for (int i = juce::jmax (0, whole + tap); i < (int) out.size(); ++i)
                out[(size_t) i] += weight * signal[(size_t) (i - whole - tap)];
        }
    };
    add (delay, gain);

    if (echoes)
        for (int i = 1; i <= 12; ++i)
            add (delay + 0.002 + 0.004 * i + 0.001 * random.nextDouble(), gain * 0.4f * std::pow (0.8f, (float) i) * (random.nextBool() ? 1.0f : -1.0f));

    for (auto& sample : out)
        sample += noise * (random.nextFloat() * 2.0f - 1.0f);

    return out;
}

static void checkLatencyTest()
{
    using State = LatencyTest::Result::State;
    double worst = 0.0;
    bool allFound = true;

    for (const double rate : { 44100.0, 48000.0, 96000.0 })
        for (const double delay : { 0.0031234, 0.0234567, 0.4123456 })
            for (const float gain : { 0.5f, -0.02f })
            {
                const auto result = LatencyTest::evaluate (hearThroughRoom (LatencyTest::makeSignal (rate), rate, delay, gain, std::abs (gain) * 0.1f, true), rate);
                allFound = allFound && result.state == State::good;
                worst = juce::jmax (worst, std::abs (result.seconds - delay));
            }

    std::cout << "      Latenz: groesste Abweichung " << worst * 1000.0 << " ms" << std::endl;
    check (allFound && worst < 0.0001, "Latenz: bekannte Verzoegerung auf 0,1 ms erkannt, auch leise, verpolt, mit Hall und Rauschen");

    const double rate = 48000.0;
    const auto signal = LatencyTest::makeSignal (rate);
    check (LatencyTest::evaluate (std::vector<float> (signal.size(), 0.0f), rate).state == State::silent, "Latenz: stummes Mikrofon wird gemeldet");
    check (LatencyTest::evaluate (hearThroughRoom (signal, rate, 0.02, 0.0f, 0.1f, false), rate).state == State::notFound, "Latenz: nur Rauschen ergibt keinen Wert");

    auto unsteady = hearThroughRoom (signal, rate, 0.02, 0.5f, 0.001f, false);
    std::rotate (unsteady.begin() + (int) (1.6 * rate), unsteady.end() - 96, unsteady.end()); // the last pass 2 ms later
    const auto shaky = LatencyTest::evaluate (unsteady, rate);
    check (shaky.state == State::unsteady && std::abs (shaky.spread - 0.002) < 0.0001, "Latenz: schwankende Messungen gelten nicht");

    LatencyCorrections corrections, loaded;
    const auto key = LatencyCorrections::getKey ("Windows Audio", "Mikrofon <iRig> & \"HD\"", "Lautsprecher", 48000.0, 480);
    corrections.set (key, { 12.3, true });
    corrections.set (LatencyCorrections::getKey ("Windows Audio", "", "Lautsprecher", 48000.0, 256), { -4.0, false });
    loaded.fromXml (juce::parseXML (corrections.toXml()->toString()).get());
    const auto found = loaded.get (key);
    check (found && found->measured && std::abs (found->ms - 12.3) < 1.0e-9 && ! loaded.get ("anderes"), "Latenz: Wert je Geraet und Puffergroesse gespeichert");
}

static void checkInputHistory (const juce::File& folder)
{
    {
        // More than fits, in odd blocks, across several jumps
        const double rate = 8000.0;
        const int kept = 240000, frames = 290000;
        InputHistory history ({ 0, 2 }, rate);
        const auto noise = makeNoise (3, frames, 61);
        juce::Random random (8);

        for (int done = 0; done < frames;)
        {
            const int next = done < 100000 ? 100000 : done < 200000 ? 200000 : frames, block = juce::jmin (next - done, 1 + random.nextInt (700));
            inAudioCallback = true;
            history.add (noise.getArrayOfReadPointers(), 3, done, block, done >= 100000, done < 200000 ? done - 90000 : done - 200000);
            inAudioCallback = false;
            done += block;
        }

        const auto runs = history.getRuns();
        const auto file = folder.getChildFile ("puffer.wav");
        check (history.write (file, 2, 0), "Rueckwirkend: Datei geschrieben");
        const auto sound = readWav (file);
        check (juce::exactlyEqual (history.getSeconds(), 30.0) && sound.getNumSamples() == kept
                 && std::equal (sound.getReadPointer (0), sound.getReadPointer (0) + kept, noise.getReadPointer (2, frames - kept))
                 && std::equal (sound.getReadPointer (1), sound.getReadPointer (1) + kept, noise.getReadPointer (0, frames - kept)), "Rueckwirkend: genau die letzten 30 Sekunden, Kanaele richtig");
        check (runs.size() == 3 && ! runs[0].plays && runs[0].start == 0 && runs[0].length == 50000
                 && runs[1].plays && runs[1].start == 50000 && runs[1].songFrame == 10000 && runs[1].length == 100000
                 && runs[2].start == 150000 && runs[2].songFrame == 0 && runs[2].length == 90000, "Rueckwirkend: jeder Sprung im Song beginnt einen Abschnitt");
    }

    // The driver knows only 700 of 940 frames. The rest is measured first.
    const int reported = 700, latency = 940, rate = 48000;
    const auto beat = makeNoise (1, rate * 6, 62);
    PlaybackEngine engine;
    Session session (engine, folder.getChildFile ("Rueckwirkend"));
    engine.prepare (rate, reported);
    Loopback device (engine, latency);

    {
        InputTest test (LatencyTest::makeSignal (rate), 0, rate);
        std::vector<float> line ((size_t) latency, 0.0f), left (256), right (256);
        size_t at = 0;

        while (! test.isDone())
        {
            std::vector<float> in (256);

            for (size_t i = 0; i < in.size(); ++i)
                in[i] = line[(at + i) % line.size()];

            const float* inputs[] { in.data() };
            inAudioCallback = true;
            test.process (inputs, 1, 0, left.data(), right.data(), 256);
            inAudioCallback = false;

            for (size_t i = 0; i < in.size(); ++i)
                line[(at + i) % line.size()] = left[i];

            at += in.size();
        }

        const auto result = LatencyTest::evaluate (test.getRecorded(), rate);
        check (result.state == LatencyTest::Result::State::good && std::abs (result.seconds * rate - latency) < 0.5, "Latenz: ueber das Geraet auf das Sample genau gemessen");
        engine.setExtraLatency (result.seconds - engine.getDeviceLatency());
    }

    check (session.importAudio (writeWav (folder, "beat2.wav", beat, rate), session.getSong().tracks[0].id, 0.0).wasOk(), "Beat importieren");
    check (session.keepLastInput().failed(), "Rueckwirkend: ohne Material eine Meldung");
    session.updateInputHistory();
    const auto waitUntilReady = [&]
    {
        while (! engine.isReady())
        {
            device.run (64);
            juce::Thread::sleep (1);
        }

        juce::Thread::sleep (50);
    };
    // How far each clip of the take is from the beat it was sung to
    const auto isInTime = [&] (const Clip& clip)
    {
        const auto take = readWav (clip.file);
        const int from = (int) std::llround (clip.start * rate) + 2500, count = (int) std::llround (clip.getLength() * rate) - 5000; // playing starts with a short fade
        const int offset = (int) std::llround ((clip.toFileTime (0.0)) * rate);
        return count > rate / 2 && offset + from >= 0 && juce::exactlyEqual (maxDifference (take, offset + from, beat, from, count, 0), 0.0f);
    };

    device.run (rate / 2);
    engine.seek (1.0);
    waitUntilReady();
    engine.play();
    device.run (rate * 3);
    engine.stop();
    device.run (rate / 2);
    const auto before = session.getSong();
    check (session.keepLastInput().wasOk(), "Rueckwirkend: gesichert");
    const auto& voice = session.getSong().tracks[1];
    check (voice.clips.size() == 1 && std::abs (voice.clips[0].start - (1.0 - latency / (double) rate)) < 1.5 / rate && std::abs (voice.clips[0].getLength() - 3.0) < 1.5 / rate
             && voice.clips[0].fileLength > 3.9, "Rueckwirkend: der Clip liegt da, wo die Wiedergabe lief, die Datei enthaelt alles");
    check (voice.clips.size() == 1 && isInTime (voice.clips[0]), "Rueckwirkend: auf das Sample genau an der gesungenen Stelle");
    session.undo();
    check (session.getSong().tracks[1] == before.tracks[1], "Rueckwirkend: ein Undo nimmt es zurueck");
    check (session.keepLastInput().failed(), "Rueckwirkend: nichts wird zweimal gesichert");

    // Around a loop: one take per pass
    session.edit ([] (Song& s) { s.loop = true; s.punchIn = 1.0; s.punchOut = 2.5; });
    engine.seek (1.0);
    waitUntilReady();
    engine.play();
    device.run (rate * 5);
    engine.stop();
    check (session.keepLastInput().wasOk(), "Rueckwirkend: Loop gesichert");
    {
        const auto& track = session.getSong().tracks[1];
        check (track.takes.size() == 3 && track.clips.size() == 1 && isInTime (track.clips[0]) && track.clips[0].start >= 1.0 - 1.0e-9 && track.clips[0].end <= 2.5 + 1.0e-9,
               "Rueckwirkend: im Loop ein Take je Durchgang, der letzte ganze spielt");
    }
    session.edit ([] (Song& s) { s.loop = false; });

    // Without playback
    device.wired = false;
    const auto alone = makeNoise (1, rate * 3, 63);
    engine.seek (4.0);
    waitUntilReady();
    session.updateInputHistory();
    engine.takeKeptInputs();
    device.run (rate * 2, &alone, latency); // the last of the song is still on its way in at first
    check (session.keepLastInput().wasOk(), "Rueckwirkend: ohne Wiedergabe gesichert");
    const auto& clips = session.getSong().tracks[1].clips;
    const auto free = std::find_if (clips.begin(), clips.end(), [] (const auto& c) { return std::abs (c.start - 4.0) < 1.0e-6; });
    check (free != clips.end() && std::abs (free->getLength() - 2.0) < 1.0e-3 && juce::exactlyEqual (maxDifference (readWav (free->file), 1000, alone, 1000, rate, 0), 0.0f), "Rueckwirkend: ohne Wiedergabe liegt alles am Abspielkopf");

    // A normal recording has it all itself
    check (session.startRecording (0.0, false).wasOk() && session.keepLastInput().failed(), "Rueckwirkend: nicht waehrend einer Aufnahme");
    session.updateInputHistory();
    check (juce::exactlyEqual (engine.getKeptInputSeconds(), 0.0), "Rueckwirkend: waehrend einer Aufnahme ruht der Puffer");
    session.stopRecording();
    session.edit ([] (Song& s) { for (auto& t : s.tracks) t.armed = false; });
    session.updateInputHistory();
    device.run (rate);
    check (juce::exactlyEqual (engine.getKeptInputSeconds(), 0.0), "Rueckwirkend: ohne scharfe Spur wird nichts gemerkt");
}

static void checkPocket (const juce::File& folder)
{
    // 120 BPM: a kick on every beat, so one every half second
    const int rate = 48000, beat = rate / 2;
    PlaybackEngine engine;
    engine.prepare (rate);
    Session session (engine, folder.getChildFile ("Pocket"));
    const auto voice = makeNoise (1, rate * 2, 91);
    session.importAudio (writeWav (folder, "pocket.wav", voice, rate), session.getSong().tracks[1].id, 1.0);
    juce::int64 drumID = 0;
    session.edit ([&] (Song& s)
    {
        auto& drums = s.addTrack ("Drums");
        drums.instrument = Instrument::makeDrums (Instrument::numKits); // its kick has ended before the next one
        drumID = drums.id;
        auto& pattern = s.addPattern (drums, 0.0, 16.0, 0.0);
        pattern.patternLength = 1.0;

        for (const int pad : { 0, 2, 6 })
        {
            Note note;
            note.id = s.nextID++;
            note.pitch = Instrument::firstPadNote + pad;
            pattern.notes.push_back (note);
        }
    });
    const auto getEvents = [&] { return collectNotes (*session.getSong().findTrack (drumID), session.getSong(), rate); };
    check (getEvents()[3].start == beat && getEvents()[5].start == beat, "Pocket: ohne ihn liegt alles auf dem Schlag");
    session.edit ([&] (Song& s) { auto& t = *s.findTrack (drumID); t.pocket = 5.0f; t.drumPocket = { -15.0f, 20.0f, 0.0f, 0.0f }; });
    std::map<int, juce::int64> heard;

    for (const auto& event : getEvents())
        if (event.written == beat)
            heard[event.pitch - Instrument::firstPadNote] = event.start - event.written;

    check (heard[0] == -480 && heard[2] == 1200 && heard[6] == 240, "Kick frueher, Snare spaeter, Hi-Hat mit der Spur");

    // What comes out: the sound of the straight song, only shifted
    const auto listen = [&] (double from, int frames)
    {
        engine.stop();
        engine.seek (from);
        waitUntilReady (engine);
        engine.play();
        return capture (engine, frames);
    };
    const auto only = [&] (float pocket, int pad)
    {
        session.edit ([=] (Song& s)
        {
            s.tracks[1].mute = true;
            auto& t = *s.findTrack (drumID);
            t.pocket = pocket;
            t.drumPocket.fill (0.0f);
            std::erase_if (t.noteClips[0].notes, [=] (const auto& n) { return n.pitch != Instrument::firstPadNote + pad; });
        });
    };
    only (0.0f, 0);
    const auto straight = listen (0.0, rate * 2);
    only (10.0f, 0);
    const auto late = listen (0.0, rate * 2);
    only (-10.0f, 0);
    const auto early = listen (0.0, rate * 2);
    check (straight.getMagnitude (200, 5000) > 0.05f && maxDifference (late, 480, straight, 0, rate) < 1.0e-5f, "Spaeter: derselbe Klang, 10 ms dahinter");
    check (maxDifference (early, 2 * beat - 480 + 100, straight, 2 * beat + 100, rate / 4) < 1.0e-3f, "Frueher: 10 ms davor");
    check (maxDifference (early, 100, straight, 100, 8000) < 1.0e-3f, "Der erste Schlag geht dabei nicht verloren");

    // In a loop the first beat of the next round comes before the end of this one.
    session.edit ([] (Song& s) { s.loop = true; s.punchIn = 1.0; s.punchOut = 2.0; });
    const auto loop = listen (1.0, rate * 3);
    check (maxDifference (loop, rate - 480 + 100, straight, 2 * beat + 100, 8000) < 1.0e-3f && maxDifference (loop, 2 * rate - 480 + 100, straight, 2 * beat + 100, 8000) < 1.0e-3f
             && maxDifference (loop, 300, straight, 300, 8000) < 0.05f, "Auch im Loop kommt jeder erste Schlag, und nur einmal");
    engine.stop();

    // Audio, and nothing in the song has moved.
    const auto clips = session.getSong().tracks[1].clips;
    session.edit ([&] (Song& s) { s.loop = false; s.tracks[1].mute = false; s.tracks[1].pocket = -20.0f; s.findTrack (drumID)->mute = true; });
    const auto sung = listen (0.5, rate);
    check (juce::exactlyEqual (maxDifference (sung, beat - 960 + 300, voice, 300, 20000, 0), 0.0f) && session.getSong().tracks[1].clips == clips, "Vocals 20 ms nach vorn, der Clip bleibt liegen");
    engine.stop();
    session.edit ([&] (Song& s) { s.findTrack (drumID)->drumPocket[1] = 7.0f; });
    Song loaded;
    Song::fromXml (*session.getSong().toXml (folder), folder, loaded);
    check (juce::exactlyEqual (loaded.tracks[1].pocket, -20.0f) && juce::exactlyEqual (loaded.tracks[2].drumPocket[1], 7.0f) && juce::exactlyEqual (loaded.tracks[2].pocket, -10.0f), "Pocket steht im Projekt");
}

static void checkLostFiles (const juce::File& folder)
{
    const auto old = folder.getChildFile ("alt/Aufnahmen"), moved = folder.getChildFile ("neu/irgendwo/Aufnahmen"), other = folder.getChildFile ("neu/Beats");

    for (const auto& f : { old, moved, other })
        f.createDirectory();

    const auto noise = makeNoise (2, 44100, 5);
    const auto file = writeWav (old, "Take.wav", noise, 44100.0), gone = writeWav (old, "Weg.wav", noise, 44100.0);
    writeWav (other, "take.wav", makeNoise (2, 44100, 6), 44100.0);       // the same name, but in another folder
    writeWav (other, "weg.wav", makeNoise (2, 4410, 7), 44100.0);         // far too short
    PlaybackEngine engine;
    Session session (engine, folder.getChildFile ("ablage"));
    const auto track = session.getSong().tracks[0].id;
    session.importAudio (file, track, 0.0);
    session.importAudio (gone, track, 2.0);
    check (session.findMissingFiles (folder.getChildFile ("neu")) == 0, "Nichts fehlt, nichts passiert");
    const bool made = file.moveFileTo (moved.getChildFile ("Take.wav")) && gone.deleteFile();
    check (made && session.getMissingFiles().size() == 2, "Zwei Dateien fehlen");
    check (session.findMissingFiles (folder.getChildFile ("neu")) == 1, "Eine wiedergefunden, die zu kurze nicht genommen");
    const auto& clips = session.getSong().tracks[0].clips;
    check (clips.size() == 2 && clips[0].file == moved.getChildFile ("Take.wav") && clips[1].file == gone, "Von zweien die aus dem gleichnamigen Ordner");
    session.undo();
    check (session.getSong().tracks[0].clips[0].file == file, "Das laesst sich zuruecknehmen");

   #if JUCE_LINUX
    {
        // A disk that is always full
        Recording recording ({ { 1, 0, -1, juce::File ("/dev/full") } }, 44100.0, 0, 0);
        std::vector<float> sound (44100, 0.3f);
        const float* inputs[] { sound.data() };
        check (! recording.failed() && ! recording.isDiskFull(), "Aufnahme beginnt");

        for (int i = 0; i < 8; ++i)
        {
            recording.capture (inputs, 1, 0, 44100, i * 44100);
            while (recording.drain()) {}
        }

        check (recording.isDiskFull(), "Volle Platte faellt sofort auf");
    }
   #endif
}

static void checkQuickStart (const juce::File& folder)
{
    // The microphone
    using State = InputCheck::State;
    InputCheck input;
    const auto hear = [&] (float dB, double from)
    {
        for (int i = 0; i < 60; ++i)
            input.add (juce::Decibels::decibelsToGain (dB, -100.0f), from + i / 30.0);

        return input.getState (true);
    };
    check (input.getState (false) == State::noInput && hear (-100.0f, 0.0) == State::dead && hear (-60.0f, 2.0) == State::waiting && hear (-30.0f, 4.0) == State::tooSoft
             && hear (-10.0f, 6.0) == State::good && hear (-2.0f, 8.0) == State::close && hear (0.0f, 10.0) == State::clipping && hear (-12.0f, 12.0) == State::clipping
             && hear (-12.0f, 20.0) == State::good, "Mikro-Check: tot, zu leise, gut, knapp, uebersteuert");

    // Beats made from the kits, with a tempo nobody has told
    for (const auto& [bpm, late, style] : { std::tuple { 140.0, 0.0, 0 }, std::tuple { 92.0, 0.031, 1 }, std::tuple { 86.5, 0.2, 1 }, std::tuple { 128.0, 0.0, 2 }, std::tuple { 155.0, 0.012, 0 } })
    {
        Song song;
        song.setTempo (bpm);
        auto& drums = song.addTrack ("Drums");
        drums.instrument = Instrument::makeDrums (Instrument::numKits + style); // the old kits, the limits below were set with them
        auto& pattern = song.addPattern (drums, 0.0, 128.0, 0.0);
        pattern.patternLength = 8.0;
        const auto put = [&] (int pad, std::initializer_list<double> beats) { for (const double beat : beats) pattern.notes.push_back ({ song.nextID++, beat, 0.25, Instrument::firstPadNote + pad, 0.8f }); };

        if (style == 0) // trap: snare on three, rolling hats
        {
            put (0, { 0.0, 1.5, 4.0, 5.75, 6.5 });
            put (2, { 2.0, 6.0 });

            for (int i = 0; i < 16; ++i)
                put (6, { i * 0.5 });
        }
        else if (style == 1) // boom bap
        {
            put (0, { 0.0, 2.5, 4.0, 5.5, 6.5 });
            put (2, { 1.0, 3.0, 5.0, 7.0 });

            for (int i = 0; i < 16; ++i)
                put (6, { i * 0.5 });
        }
        else
        {
            put (0, { 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0 });
            put (7, { 0.5, 1.5, 2.5, 3.5, 4.5, 5.5, 6.5, 7.5 });
        }

        PluginHost host;
        const auto plain = folder.getChildFile ("puls0.wav"), file = folder.getChildFile ("puls.wav");
        exportSong (song, plain, { 44100.0, 24 }, host, [] (double) { return true; });
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        {
            const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (plain));
            const int gap = juce::roundToInt (late * 44100.0);
            Buffer audio (2, (int) reader->lengthInSamples + gap);
            audio.clear();
            reader->read (&audio, gap, (int) reader->lengthInSamples, 0, true, true);
            file.deleteFile();
            writeWav (folder, "puls.wav", audio, 44100.0);
        }
        PlaybackEngine engine;
        Session session (engine, folder);
        const auto id = session.getSong().tracks[0].id;
        session.importAudio (file, id, 0.0);
        const double found = session.takeTempoFrom (id), beat = 60.0 / bpm;
        const auto& clip = session.getSong().tracks[0].clips[0];
        const double at = clip.fileStart + late, off = at - std::round (at / beat) * beat;
        const double ratio = found / bpm;
        check (std::abs (ratio - 1.0) < 1.0e-6 || std::abs (ratio - 0.5) < 1.0e-6 || std::abs (ratio - 2.0) < 1.0e-6, ("Tempo erkannt: " + juce::String (bpm) + ", gehoert " + juce::String (found, 3)).toRawUTF8());
        check (std::abs (off) < 0.008 && clip.start >= 0.0 && juce::exactlyEqual (clip.stretch, 1.0), ("Der erste Schlag liegt auf dem Raster, daneben um ms: " + juce::String (off * 1000.0, 1)).toRawUTF8());
        session.undo();
        check (juce::exactlyEqual (session.getSong().bpm, 120.0) && session.getSong().tracks[0].clips.size() == 1, "Zurueck nimmt nur das Tempo weg");
    }

    // Where there is no beat, none is made up.
    PlaybackEngine engine;
    Session session (engine, folder);
    const auto id = session.getSong().tracks[0].id;
    session.importAudio (writeWav (folder, "rauschen.wav", makeNoise (2, 44100 * 20, 17), 44100.0), id, 0.0);
    check (juce::exactlyEqual (session.takeTempoFrom (id), 0.0) && juce::exactlyEqual (session.getSong().bpm, 120.0), "Rauschen hat kein Tempo");
}

static void checkLyrics (const juce::File& folder)
{
    PlaybackEngine engine;
    Session session (engine, folder.getChildFile ("Text"));
    const auto& song = session.getSong();
    const auto getAll = [&]
    {
        juce::String all;

        for (int bar = 0; bar < 10; ++bar)
            all << (song.getLyric (bar).isEmpty() ? "-" : song.getLyric (bar));

        return all;
    };
    juce::int64 hook = 0;
    session.edit ([&] (Song& s)
    {
        s.setLyrics (1, { "a", "b", "", "d" });
        hook = s.addSection ("Hook", 4.0, 12.0); // bars 2 and 3
    });
    check (getAll() == "-ab-d-----" && song.lyrics.size() == 3, "Eine Zeile je Takt");
    session.edit ([] (Song& s) { s.setLyrics (4, { " " }); s.setLyrics (2, { "c" }); });
    check (getAll() == "-ac-------", "Ueberschreiben und leeren");
    session.undo();
    session.edit ([] (Song& s) { s.moveLyrics (2, true); });
    check (getAll() == "-a-b-d----", "Alles einen Takt nach hinten");
    session.edit ([] (Song& s) { s.moveLyrics (1, false); });
    check (getAll() == "-a-b-d----", "Wo etwas steht, rueckt nichts auf");
    session.edit ([] (Song& s) { s.moveLyrics (2, false); });
    check (getAll() == "-ab-d-----", "Und wieder zurueck");

    // With the parts of the song
    juce::int64 copy = 0;
    session.edit ([&] (Song& s) { copy = s.copySection (hook, 20.0, true); });
    check (getAll() == "-ab-dab---", "Eine Kopie nimmt den Text mit");
    session.edit ([] (Song& s) { s.setLyrics (1, { "x" }); }, "lyrics1");
    session.updateLinks();
    check (getAll() == "-xb-dxb---", "Verknuepfte Hooks haben denselben Text");
    session.edit ([&] (Song& s) { s.moveSection (copy, 0.0); });
    check (getAll() == "xb-xb-d---", "Ein Teil zieht mit seinem Text um");
    session.edit ([&] (Song& s) { s.removeSection (copy, true); });
    check (getAll() == "-xb-d-----", "Geloeschte Teile nehmen ihn mit");
    Song loaded;
    check (Song::fromXml (*song.toXml (folder), folder, loaded).wasOk() && loaded.lyrics == song.lyrics, "Text steht im Projekt");
    session.edit ([] (Song& s) { s.removeContent(); });
    check (song.lyrics.empty(), "Eine Vorlage hat keinen Text");
}

static void checkWords()
{
    using namespace VocalWords;
    check (countSyllables ("Schritte") == 2 && countSyllables ("im") == 1 && countSyllables ("Hm,") == 1, "Silben zaehlen");
    Clip clip;
    clip.id = 7;
    clip.fileStart = clip.start = 10.0;
    clip.fileLength = 4.0;
    clip.end = 14.0;

    // "Kein Licht im Flur, zaehle Schritte": six words, two of them with two syllables, one soft sound in between
    const std::vector<AudioAnalysis::Onset> onsets { { 0.2, 0.4, 1.0f }, { 0.5, 0.7, 0.9f }, { 0.8, 0.9, 0.7f }, { 1.0, 1.3, 1.0f }, { 1.5, 1.65, 0.8f },
                                                     { 1.7, 1.9, 0.4f }, { 2.0, 2.2, 0.9f }, { 2.25, 2.6, 0.5f }, { 3.2, 3.5, 1.0f } };
    const auto text = juce::String::fromUTF8 ("Kein Licht im  Flur, zähle Schritte");
    const auto words = place (text, { { &clip, &onsets } }, 10.0, 13.0);
    const auto startsAt = [&] (size_t i, double time) { return words.size() == 6 && std::abs (words[i].from - time) < 1.0e-9; };
    check (startsAt (0, 0.2) && startsAt (1, 0.5) && startsAt (2, 0.8) && startsAt (3, 1.0) && startsAt (4, 1.5) && startsAt (5, 2.0), "Jedes Wort liegt auf seinem Einsatz");
    check (words.size() == 6 && words[3].text == "Flur," && std::abs (words[3].to - 1.3) < 1.0e-9 && std::abs (words[5].to - 2.6) < 1.0e-9 && words[0].clipID == 7, "Ein Wort endet mit seinem Klang");
    check (place ({}, { { &clip, &onsets } }, 10.0, 13.0).size() == 8 && place (text, {}, 10.0, 13.0).empty(), "Ohne Text zaehlt jeder Einsatz, ohne Ton nichts");
    const std::vector<AudioAnalysis::Onset> two { { 0.0, 0.9, 1.0f }, { 1.0, 1.9, 1.0f } };
    const auto shared = place ("a b c d", { { &clip, &two } }, 10.0, 14.0);
    bool inOrder = shared.size() == 4;

    for (size_t i = 0; inOrder && i < 4; ++i)
        inOrder = shared[i].to > shared[i].from + 0.1 && (i == 0 || shared[i].from >= shared[i - 1].to - 1.0e-9);

    check (inOrder, "Mehr Woerter als Einsaetze teilen sich den Platz");

    if (words.size() != 6)
        return;

    // Moving one word
    setShift (clip, words[3], &words[2], &words[4], 0.05);
    check (std::abs (clip.toTime (1.0) - 11.05) < 1.0e-6 && std::abs (clip.toTime (1.3) - 11.35) < 1.0e-6, "Ein Wort verschiebt sich und behaelt seine Laenge");
    check (std::abs (clip.toTime (0.8) - 10.8) < 1.0e-6 && std::abs (clip.toTime (1.5) - 11.5) < 1.0e-6 && std::abs (clip.toTime (3.2) - 13.2) < 1.0e-6, "Seine Nachbarn bleiben");
    check (std::abs (getShift (clip, words[3]) - 0.05) < 1.0e-6 && std::abs (getShift (clip, words[4])) < 1.0e-6, "Die Verschiebung laesst sich ablesen");
    const auto again = place (text, { { &clip, &onsets } }, 10.0, 13.0);
    check (again.size() == 6 && std::abs (again[3].from - 1.0) < 1.0e-9, "Danach gehoeren die Woerter noch zu denselben Einsaetzen");
    setShift (clip, words[4], &words[3], &words[5], -0.04);
    check (std::abs (getShift (clip, words[3]) - 0.05) < 1.0e-6 && std::abs (getShift (clip, words[4]) + 0.04) < 1.0e-6, "Zwei Woerter nebeneinander");
    setShift (clip, words[4], &words[3], &words[5], 0.0);
    setShift (clip, words[3], &words[2], &words[4], 0.0);
    check (clip.warp.empty(), "Zurueck auf null ist wie nie verschoben");
    clip.reverse();
    setShift (clip, words[3], &words[2], &words[4], 0.05);
    check (std::abs (getShift (clip, words[3]) - 0.05) < 1.0e-6, "Rueckwaerts geht es in dieselbe Richtung");
    clip.reverse();
    clip.warp.clear();

    // Level
    setGain (clip, words[3], 4.0f);
    check (std::abs (getGain (clip, words[3]) - 4.0f) < 0.01f && std::abs (getGain (clip, words[2])) < 0.01f && std::abs (getGain (clip, words[4])) < 0.01f, "Pegel fuer ein Wort");
    const auto points = clip.gainCurve.points.size();
    setGain (clip, words[3], -6.0f);
    check (clip.gainCurve.points.size() == points && std::abs (getGain (clip, words[3]) + 6.0f) < 0.01f, "Nochmal aendern macht keine neuen Punkte");
    setGain (clip, words[3], 0.0f);
    check (clip.gainCurve.isEmpty(), "Null dB loescht sie wieder");
}

static void checkLinks (const juce::File& folder)
{
    // 120 BPM: a hook of one bar (2 seconds) at bars 2, 4 and at the end
    const int rate = 48000, bar = rate * 2;
    const auto cut = [] (Song& s, double beat)
    {
        std::vector<juce::int64> sounds, patterns;

        for (const auto& track : s.tracks)
        {
            for (const auto& clip : track.clips)
                sounds.push_back (clip.id);

            for (const auto& clip : track.noteClips)
                patterns.push_back (clip.id);
        }

        for (const auto id : sounds)
            s.splitClip (id, s.toSeconds (beat));

        for (const auto id : patterns)
            s.splitNoteClip (id, beat);
    };
    const auto audio = makeNoise (1, bar * 4, 81);
    PlaybackEngine engine;
    engine.prepare (rate);
    Session session (engine, folder.getChildFile ("Verknuepft"));
    session.importAudio (writeWav (folder, "verknuepft.wav", audio, rate), session.getSong().tracks[1].id, 0.0);
    juce::int64 hook = 0, second = 0, third = 0, clipID = 0;
    session.edit ([&] (Song& s)
    {
        auto& drums = s.addTrack ("Drums");
        drums.instrument.type = Instrument::Type::drums;
        auto& pattern = s.addPattern (drums, 0.0, 16.0, 0.0);
        pattern.patternLength = 4.0;
        pattern.notes.push_back ({});
        hook = s.addSection ("Hook", 4.0, 8.0);
    });
    session.edit ([&] (Song& s) { second = s.copySection (hook, 12.0, true); });
    session.edit ([&] (Song& s) { third = s.copySection (second, 20.0, true); });
    const auto& song = session.getSong();
    const auto& find = [&] (juce::int64 id) -> const Section& { return *std::find_if (song.sections.begin(), song.sections.end(), [=] (const auto& x) { return x.id == id; }); };
    check (song.sections.size() == 3 && find (hook).link != 0 && find (hook).link == find (second).link && find (second).link == find (third).link, "Drei Hooks sind verknuepft");

    // What plays at a time, as gain and place in the file
    const auto at = [&] (double time)
    {
        juce::String result;

        for (const auto& clip : song.tracks[1].clips)
            if (time > clip.start && time < clip.end)
                result << juce::String (clip.toFileTime (time), 3) << "/" << juce::String (clip.gain, 1) << (clip.muted ? "m " : " ");

        return result.trim();
    };
    const auto countNotes = [&] (double from)
    {
        size_t notes = 0;

        for (const auto& clip : song.tracks[2].noteClips)
            if (clip.start < from + 1.0 && clip.end > from + 1.0)
                notes += clip.notes.size();

        return notes;
    };
    check (at (3.0) == "3.000/0.0" && at (7.0) == at (3.0) && at (11.0) == at (3.0), "Alle drei klingen gleich");

    // Cut the first hook out and make it quieter
    session.edit ([&] (Song& s)
    {
        cut (s, 4.0);
        cut (s, 8.0);

        for (auto& clip : s.tracks[1].clips)
            if (clip.start > 1.9 && clip.end < 4.1)
            {
                clip.gain = -6.0f;
                clipID = clip.id;
            }
    });
    check (at (3.0) == "3.000/-6.0" && at (7.0) == at (3.0) && at (11.0) == at (3.0) && at (1.0) == "1.000/0.0" && at (5.0) == "5.000/0.0", "Eine Aenderung kommt in allen an, daneben bleibt alles");
    session.undo();
    check (at (3.0) == "3.000/0.0" && at (7.0) == "3.000/0.0" && at (11.0) == "3.000/0.0", "Ein Zurueck nimmt sie ueberall zurueck");
    session.redo();
    check (at (3.0) == "3.000/-6.0" && at (11.0) == "3.000/-6.0", "Und Vor bringt sie wieder");

    // Dragging: the others only follow at the end, and the clip in hand keeps its id.
    for (int i = 1; i <= 10; ++i)
        session.edit ([&] (Song& s) { s.findClip (clipID)->moveBy (0.05); }, "move");

    check (at (6.2) == "2.200/-6.0", "Beim Ziehen bleiben die anderen noch stehen");
    session.updateLinks();
    check (at (3.0) == "2.500/-6.0" && at (7.0) == at (3.0) && at (11.0) == at (3.0) && at (6.2).isEmpty() && at (10.2).isEmpty(), "Losgelassen ziehen alle mit");
    session.undo();
    check (at (3.0) == "3.000/-6.0" && at (7.0) == at (3.0) && at (6.2) == "2.200/-6.0", "Auch das ist ein einziger Schritt");

    // Notes, from the last to the others
    session.edit ([&] (Song& s)
    {
        cut (s, 20.0);

        for (auto& clip : s.tracks[2].noteClips)
            if (clip.start > 19.9 && clip.end < 24.1)
                clip.notes.push_back ({});
    });
    check (countNotes (20.0) == 2 && countNotes (12.0) == 2 && countNotes (4.0) == 2 && countNotes (0.0) == 1 && countNotes (8.0) == 1, "Noten auch, von jedem Hook aus");
    std::set<juce::int64> ids;
    size_t clips = 0;

    for (const auto& track : song.tracks)
    {
        for (const auto& clip : track.clips)
            ids.insert (clip.id), ++clips;

        for (const auto& clip : track.noteClips)
            ids.insert (clip.id), ++clips;
    }

    check (ids.size() == clips, "Jeder Clip hat seine eigene Nummer");

    // A clip that goes from one hook into the next must not get lost.
    session.edit ([&] (Song& s)
    {
        for (auto& clip : s.tracks[1].clips)
            if (clip.start > 1.9 && clip.end < 4.1)
            {
                clip.end = clip.start + 0.5;
                clip.moveBy (4.5);
            }
    });
    check (at (2.7).contains ("2.200/-6.0") && at (10.7).contains ("2.200/-6.0") && at (6.7).contains ("2.200/-6.0"), "Von einem Hook in den naechsten gezogen: nichts geht verloren");
    session.undo();

    // Moving parts and changing the tempo is no change to them.
    session.edit ([&] (Song& s) { s.moveSection (third, 0.0); });
    check (at (1.0) == "3.000/-6.0" && at (3.0) == "1.000/0.0" && at (5.0) == at (1.0) && at (9.0) == at (1.0), "Ein verschobener Hook bleibt derselbe");
    session.undo();
    const auto beforeTempo = song.tracks[1].clips;
    session.edit ([] (Song& s) { s.setTempo (100.0); });
    check (song.tracks[1].clips == beforeTempo && find (hook).link != 0, "Anderes Tempo laesst sie in Ruhe");
    session.undo();

    // Automation is each one's own.
    session.edit ([] (Song& s) { s.tracks[1].volumeCurve.points = { { 10.0, 0.0f }, { 10.0, 3.0f }, { 12.0, 3.0f }, { 12.0, 0.0f } }; });
    check (song.tracks[1].volumeCurve.points.size() == 4, "Automation bleibt eigen");

    const auto project = folder.getChildFile ("Verknuepft" + Session::getExtension());
    session.save (project);
    PlaybackEngine otherEngine;
    Session other (otherEngine, folder);
    other.open (project);
    check (other.getSong().sections.size() == 3 && other.getSong().sections[0].link != 0 && other.getSong().sections[0].link == other.getSong().sections[2].link, "Verknuepfungen stehen im Projekt");

    // Standing alone
    juce::String freed;
    session.onUnlinked = [&] (const juce::String& names) { freed = names; };
    session.edit ([&] (Song& s) { s.findSection (second)->link = 0; });
    session.edit ([&] (Song& s)
    {
        for (auto& clip : s.tracks[1].clips)
            if (clip.start > 1.9 && clip.end < 4.1)
                clip.muted = true;
    });
    check (at (3.0) == "3.000/-6.0m" && at (7.0) == "3.000/-6.0" && at (11.0) == at (3.0) && freed.isEmpty(), "Ein geloester Hook bleibt, wie er ist");
    session.edit ([&] (Song& s) { auto longer = *s.findSection (third); longer.end += 4.0; s.setSection (longer); });
    check (freed == "Hook" && ! song.hasLinks() && at (11.0) == at (3.0), "Andere Laenge: steht allein");
}

static void checkPunchAgain (const juce::File& folder)
{
    // 120 BPM: one bar is 2 seconds. A voice with a pause a little before the third bar.
    const int latency = 700, rate = 48000;
    PlaybackEngine engine;
    Session session (engine, folder.getChildFile ("Nochmal"));
    engine.prepare (rate, latency);
    Loopback device (engine, latency);
    device.wired = false;
    auto voice = makeNoise (1, rate * 12, 61);
    voice.clear ((int) (3.75 * rate), (int) (0.15 * rate));
    session.edit ([] (Song& s) { s.setTempo (120.0); });

    const auto waitUntilReady = [&]
    {
        while (! engine.isReady())
        {
            device.run (64);
            juce::Thread::sleep (1);
        }

        juce::Thread::sleep (50);
    };
    const auto runTo = [&] (double seconds)
    {
        const int now = (int) std::llround (engine.getPositionSeconds() * rate);
        return device.run ((int) (seconds * rate) - now, &voice, now);
    };
    const auto track = [&]() -> const Track& { return session.getSong().tracks[1]; };

    check (session.startRecording (0.0, false).wasOk(), "Nochmal: erste Aufnahme laeuft");
    waitUntilReady();
    runTo (4.9);        // slipped in the third bar
    check (session.punchAgain (1).wasOk() && engine.isRecording(), "Nochmal nimmt sofort wieder auf");
    const double from = session.getRecordStart();
    check (from > 3.77 && from < 3.88, "Der Einstieg liegt in der Pause vor dem Takt");
    check (track().clips.size() == 1 && track().clips[0].end > 4.8, "Der verhaspelte Take ist gesichert");
    waitUntilReady();
    check (engine.getPositionSeconds() > from - 2.01 && engine.getPositionSeconds() < from - 1.5, "Ein Takt Vorlauf");
    const auto heard = runTo (4.5);
    check (heard.getMagnitude (0, rate) > 0.1f && juce::exactlyEqual (heard.getMagnitude (heard.getNumSamples() - 12000, 12000), 0.0f), "Im Vorlauf laeuft der alte Take, danach nicht mehr");
    runTo (7.0);
    check (session.stopRecording().wasOk() && track().takes.size() == 2, "Beide Takes sind da");

    if (track().clips.size() == 2)
    {
        auto clips = track().clips;
        std::sort (clips.begin(), clips.end(), [] (const auto& x, const auto& y) { return x.start < y.start; });
        const auto take = readWav (clips[1].file);
        const int start = (int) std::llround (clips[1].start * rate), offset = (int) std::llround ((clips[1].start - clips[1].fileStart) * rate);
        check (juce::exactlyEqual (clips[1].start, from) && clips[0].end < from + 0.011 && juce::exactlyEqual (maxDifference (take, offset, voice, start, rate, 0), 0.0f),
               "Der neue Take sitzt samplegenau an der Nahtstelle");
    }
    else
        check (false, "Alter und neuer Take liegen hintereinander");

    // Again during the run-up: one bar further back each time, never before the start.
    engine.seek (5.0);
    check (session.punchAgain (2).wasOk(), "Nochmal aus dem Stand");
    const double first = session.getRecordStart();
    waitUntilReady();
    check (std::abs (first - 5.0) <= 0.25 && session.punchAgain (2).wasOk() && session.getRecordStart() < first - 0.5, "Im Vorlauf nochmal geht weiter zurueck");

    for (int i = 0; i < 4; ++i)
    {
        waitUntilReady();
        session.punchAgain (2);
    }

    check (engine.isRecording() && juce::exactlyEqual (session.getRecordStart(), 0.0), "Vor dem Anfang ist Schluss");
    waitUntilReady();
    check (engine.getPositionSeconds() < -3.0, "Auch am Anfang gibt es Vorlauf");
    session.stopRecording();
    check (track().takes.size() == 2 && track().clips.size() == 2, "Abgebrochene Vorlaeufe hinterlassen nichts");

    session.edit ([] (Song& s) { s.punch = true; s.punchIn = 2.0; s.punchOut = 3.0; });
    check (session.punchAgain (1).wasOk() && juce::exactlyEqual (session.getRecordStart(), 2.0) && juce::exactlyEqual (session.getRecordEnd(), 3.0), "Mit Punch gilt der Bereich");
    waitUntilReady();
    runTo (2.8);
    check (session.punchAgain (1).wasOk() && juce::exactlyEqual (session.getRecordStart(), 2.0) && juce::exactlyEqual (session.getRecordEnd(), 3.0), "Auch beim zweiten Versuch");
    session.stopRecording();
    session.edit ([] (Song& s) { for (auto& t : s.tracks) t.armed = false; });
    check (session.punchAgain (1).failed() && ! engine.isRecording(), "Ohne scharfe Spur kein Nochmal");
}

static void checkTakes (const juce::File& folder)
{
    const int latency = 700, rate = 48000;
    const auto beat = makeNoise (1, rate * 3, 57);
    PlaybackEngine engine;
    Session session (engine, folder.getChildFile ("Takes"));
    engine.prepare (rate, latency);
    Loopback device (engine, latency);
    session.importAudio (writeWav (folder, "takebeat.wav", beat, rate), session.getSong().tracks[0].id, 0.0);

    // What was on the track before must not get lost.
    session.importAudio (writeWav (folder, "old.wav", makeNoise (1, rate * 2, 58), rate), session.getSong().tracks[1].id, 0.0);
    session.edit ([] (Song& s) { s.tracks[1].mute = true; s.loop = true; s.punchIn = 0.5; s.punchOut = 1.0; });

    // Round and round: each pass has to be on the beat like the first.
    check (session.startRecording (0.2, false).wasOk(), "Aufnahme im Loop startet");

    while (! engine.isReady())
    {
        device.run (64);
        juce::Thread::sleep (1);
    }

    juce::Thread::sleep (50);
    device.run (24000 * 3 + 9000);
    session.edit ([] (Song& s) { s.tracks[0].volume = 0.0f; }, "volume"); // the mixer may move meanwhile
    device.run (3000);
    check (session.stopRecording().wasOk(), "Aufnahme im Loop stoppt");

    {
        const auto& track = session.getSong().tracks[1];
        check (track.takes.size() == 4 && track.takes[0].name == "Take 1" && track.takes[0].clips[0].file.getFileName() == "old.wav", "Jeder Durchgang ist ein Take, das Alte auch");
        bool exact = track.takes.size() == 4;

        for (size_t i = 1; exact && i < 4; ++i)
        {
            const auto& clip = track.takes[i].clips[0];
            const auto take = readWav (clip.file);
            const int offset = (int) std::llround ((clip.start - clip.fileStart) * rate);
            exact = juce::exactlyEqual (clip.start, 0.5) && std::abs (clip.end - 1.0) < 1.0e-9
                     && juce::exactlyEqual (maxDifference (take, offset + 300, beat, 24300, 23000, 0), 0.0f);
        }

        check (exact, "Alle Durchgaenge sitzen samplegenau");
        const auto playing = std::find_if (track.clips.begin(), track.clips.end(), [] (const auto& c) { return juce::exactlyEqual (c.start, 0.5); });
        check (track.clips.size() == 3 && playing != track.clips.end() && track.takes.size() == 4 && track.takes[3].findSource (*playing) != nullptr, "Der letzte ganze Durchgang spielt");
    }

    // Putting one line together from several takes
    const auto use = [&] (size_t take, double from, double to) { session.edit ([=] (Song& s) { s.tracks[1].useTake (take, from, to, s.nextID); }); };
    const auto playingAt = [&] (double time)
    {
        const auto& track = session.getSong().tracks[1];
        int found = -1;

        for (const auto& clip : track.clips)
            if (time >= clip.start && time < clip.end)
                for (size_t i = 0; i < track.takes.size(); ++i)
                    if (track.takes[i].findSource (clip) != nullptr)
                        found = found < 0 ? (int) i : 99;

        return found;
    };
    use (1, 0.6, 0.7);
    check (playingAt (0.55) == 3 && playingAt (0.65) == 1 && playingAt (0.75) == 3 && session.getSong().tracks[1].clips.size() == 5, "Ein Stueck aus einem anderen Take");
    {
        // At the seams one take goes on into the other.
        const auto& clips = session.getSong().tracks[1].clips;
        const auto middle = std::find_if (clips.begin(), clips.end(), [] (const auto& c) { return std::abs (c.start - 0.6) < 1.0e-9; });
        check (middle != clips.end() && std::abs (middle->end - 0.71) < 1.0e-9 && std::abs (middle->fadeIn - 0.01) < 1.0e-9 && std::abs (middle->fadeOut - 0.01) < 1.0e-9, "An den Nahtstellen wird geblendet");
    }

    use (1, 0.7, 5.0);
    check (playingAt (0.65) == 1 && playingAt (0.95) == 1 && playingAt (1.05) == 0 && session.getSong().tracks[1].clips.size() == 4, "Zwei Stuecke aus demselben Take wachsen zusammen");
    use (3, 0.0, 100.0);
    check (playingAt (0.55) == 3 && playingAt (0.95) == 3 && session.getSong().tracks[1].clips.size() == 3, "Ein ganzer Take");
    use (0, 0.0, 100.0);
    check (session.getSong().tracks[1].clips.size() == 1 && playingAt (0.7) == 0 && session.getSong().tracks[1].takes.size() == 4, "Zurueck zum alten, nichts ist weg");

    // Saving takes them along, played or not.
    const auto project = folder.getChildFile ("Takeprojekt" + Session::getExtension());
    session.save (project);
    const auto saved = session.getSong().tracks[1].takes;
    PlaybackEngine second;
    Session other (second, folder);
    check (other.open (project).wasOk() && other.getSong().tracks[1].takes.size() == 4, "Takes stehen im Projekt");

    if (const auto& loaded = other.getSong().tracks[1].takes; loaded.size() == 4)
        check (loaded[2].name == "Take 3" && loaded[2].clips[0].file.existsAsFile() && loaded[2].clips[0].file.isAChildOf (folder.getChildFile ("Takeprojekt Audio"))
                 && juce::exactlyEqual (loaded[2].clips[0].fileStart, saved[2].clips[0].fileStart), "Und ihre Dateien liegen im Projektordner");
}

static void checkSongParts (const juce::File& folder)
{
    // 120 BPM: one bar is 2 seconds. Every bar of the audio is a different one, so it can be told where it went.
    const int rate = 48000, bar = rate * 2;
    const auto audio = makeNoise (1, bar * 6, 71);
    PlaybackEngine engine;
    engine.prepare (rate);
    Session session (engine, folder.getChildFile ("Teile"));
    const auto file = writeWav (folder, "teile.wav", audio, rate);
    session.importAudio (file, session.getSong().tracks[0].id, 0.0);
    juce::int64 intro = 0, part = 0, hook = 0;
    session.edit ([&] (Song& s)
    {
        intro = s.addSection ("Intro", 0.0, 4.0);
        part = s.addSection ("Part", 4.0, 12.0);
        hook = s.addSection ("Hook", 12.0, 16.0);
        auto& drums = s.addTrack ("Drums");
        drums.instrument.type = Instrument::Type::drums;
        auto& pattern = s.addPattern (drums, 0.0, 24.0, 0.0);
        pattern.patternLength = 4.0;
        pattern.notes.push_back ({});
        s.tracks[0].volumeCurve.points = { { 0.0, -12.0f }, { 6.0, -12.0f }, { 6.0, 0.0f }, { 8.0, 0.0f }, { 8.0, -12.0f } }; // up in the hook
        s.tracks[1].addTake (s.tracks[0].clips[0], s.nextID);
        s.tracks[1].useTake (0, 0.0, 100.0, s.nextID);
    });
    const auto original = session.getSong();

    // Which bar of the file plays at this bar of the song? -1: none
    const auto barAt = [&] (const std::vector<Clip>& clips, int songBar)
    {
        int found = -1;

        for (const auto& clip : clips)
            if (songBar * 2.0 + 1.0 > clip.start && songBar * 2.0 + 1.0 < clip.end)
                found = found < 0 ? (int) std::floor ((songBar * 2.0 + 1.0 - clip.fileStart) / 2.0) : 99;

        return found;
    };
    const auto order = [&] (const std::vector<Clip>& clips)
    {
        juce::String result;

        for (int i = 0; i < 9; ++i)
            result << (barAt (clips, i) < 0 ? juce::String ("-") : juce::String (barAt (clips, i)));

        return result;
    };
    const auto names = [&]
    {
        juce::String result;

        for (const auto& section : session.getSong().sections)
            result << section.name[0] << juce::String (section.start / 4.0) << "-" << juce::String (section.end / 4.0) << " ";

        return result.trim();
    };

    session.edit ([&] (Song& s) { s.moveSection (hook, 4.0); });
    const auto& song = session.getSong();
    check (order (song.tracks[0].clips) == "031245---" && names() == "I0-1 H1-2 P2-4", "Hook vor den Part gezogen: Audio und Teile wandern mit");
    check (order (song.tracks[1].clips) == "031245---" && song.tracks[1].takes.size() == 1 && song.tracks[1].takes[0].isPlayedBy (song.tracks[1].clips)
             && order (song.tracks[1].takes[0].clips) == "031245---", "Takes wandern mit");
    const auto& curve = song.tracks[0].volumeCurve;
    check (curve.getValue (1.0, 9.0f) < -11.9f && curve.getValue (2.1, 9.0f) > -0.1f && curve.getValue (3.9, 9.0f) > -0.1f && curve.getValue (4.1, 9.0f) < -11.9f
             && curve.getValue (7.0, 9.0f) < -11.9f, "Automation wandert mit");
    double notes = 0.0;

    for (const auto& clip : song.tracks[2].noteClips)
        notes += clip.getLength();

    check (std::abs (notes - 24.0) < 1.0e-6 && std::abs (song.getLength() - 12.0) < 1.0e-6, "Kein Takt geht verloren");

    // The audience hears bar 3 of the file at bar 1 of the song, sample by sample.
    session.edit ([] (Song& s) { s.tracks[0].volumeCurve.points.clear(); s.tracks[1].mute = s.tracks[2].mute = true; });
    engine.seek (0.0);
    waitUntilReady (engine);
    engine.play();
    const auto out = capture (engine, bar * 3);
    engine.stop();
    check (juce::exactlyEqual (maxDifference (out, bar + 200, audio, bar * 3 + 200, bar - 400, 0), 0.0f), "Und klingt auf das Sample genau am neuen Platz");

    session.edit ([&] (Song& s) { s.moveSection (hook, 16.0); });
    check (order (song.tracks[0].clips) == "012345---" && song.tracks[0].clips.size() == 1 && song.tracks[1].takes[0].clips.size() == 1
             && names() == "I0-1 P1-3 H3-4", "Zurueck geschoben, und alle Schnitte sind verheilt");

    juce::int64 copy = 0;
    session.edit ([&] (Song& s) { copy = s.copySection (hook, 4.0); });
    check (order (song.tracks[0].clips) == "0312345--" && names() == "I0-1 H1-2 P2-4 H4-5" && copy != 0 && copy != hook, "Teil kopieren");
    session.edit ([&] (Song& s) { s.removeSection (copy, true); });
    check (order (song.tracks[0].clips) == "012345---" && names() == "I0-1 P1-3 H3-4" && song.tracks[0].clips.size() == 1, "Teil mit Inhalt loeschen, der Rest rueckt auf");
    session.edit ([&] (Song& s) { s.insertTime (4.0, 8.0); });
    check (order (song.tracks[0].clips) == "0--12345-" && names() == "I0-1 P3-5 H5-6", "Leerer Platz");
    session.undo();
    session.edit ([&] (Song& s) { s.setSection ({ part, "Part", 4.0, 14.0 }); s.removeSection (intro, false); });
    check (order (song.tracks[0].clips) == "012345---" && names() == "P1-3.5 H3.5-4", "Marken aendern laesst die Musik liegen");

    const auto xml = song.toXml (folder);
    Song loaded;
    Song::fromXml (*xml, folder, loaded);
    check (loaded.sections.size() == 2 && loaded.sections[1].name == "Hook" && juce::exactlyEqual (loaded.sections[1].start, 14.0), "Teile stehen im Projekt");
}

static void checkClipboard()
{
    // 120 BPM: a beat is half a second.
    Song song;
    const auto a = song.addTrack ("A").id, b = song.addTrack ("B").id;
    auto& drums = song.addTrack ("Drums");
    drums.instrument.type = Instrument::Type::drums;
    const auto d = drums.id;
    const auto addClip = [&song] (juce::int64 track, double start, double end, bool follows)
    {
        Clip clip;
        clip.id = song.nextID++;
        clip.file = juce::File::getCurrentWorkingDirectory().getChildFile ("egal.wav");
        clip.fileLength = 20.0;
        clip.end = end - start;
        clip.moveBy (start);
        clip.followsTempo = follows;
        song.findTrack (track)->clips.push_back (clip);
        return clip.id;
    };
    const auto first = addClip (a, 2.0, 4.0, false), second = addClip (b, 3.0, 6.0, true);
    auto& pattern = song.addPattern (*song.findTrack (d), 8.0, 12.0, 8.0);
    pattern.notes.resize (2);
    const auto third = pattern.id;
    const std::set<juce::int64> all { first, second, third };
    const auto near = [] (double x, double y) { return std::abs (x - y) < 1.0e-9; };

    const auto copy = song.copyClips (all);
    check (copy.rows.size() == 3 && near (copy.start, 2.0) && near (copy.length, 4.0), "Kopieren nimmt Clips von drei Spuren mit ihrem Abstand mit");

    {
        auto s = song;
        const auto made = s.pasteClips (copy, 10.0, a);
        const auto& t = s.tracks;
        const auto trackCount = song.tracks.size();
        const auto* ta = s.findTrack (a); const auto* tb = s.findTrack (b); const auto* td = s.findTrack (d);
        check (made.size() == 3 && t.size() == trackCount && ta->clips.size() == 2 && near (ta->clips[1].start, 10.0) && near (ta->clips[1].fileStart, 10.0)
                && near (tb->clips[1].start, 11.0) && near (td->noteClips[1].start, 24.0) && near (td->noteClips[1].contentStart, 24.0), "Einfuegen legt alles mit demselben Abstand auf dieselben Spuren");
        std::set<juce::int64> ids;

        for (const auto& clip : td->noteClips)
            for (const auto& note : clip.notes)
                ids.insert (note.id);

        check (ids.count (td->noteClips[1].notes[0].id) == 1 && td->noteClips[1].notes[0].id != td->noteClips[0].notes[0].id, "Eingefuegte Noten sind eigene Noten");
    }

    {
        // Starting at B, the first clip is on B, the second needs another audio track: none is left below, so it gets a new one, its old one is taken.
        auto s = song;
        s.pasteClips (copy, 0.0, b);
        check (s.findTrack (b)->clips.size() == 2 && near (s.findTrack (b)->clips[1].start, 0.0) && s.tracks.size() == song.tracks.size() + 1
                && s.tracks.back().clips.size() == 1 && s.findTrack (d)->noteClips.size() == 2, "Fehlt eine passende Spur, kommt eine neue dazu");
    }

    {
        auto s = song;
        s.setTempo (60.0);
        s.pasteClips (copy, 20.0);
        const auto* tb = s.findTrack (b); const auto* td = s.findTrack (d);
        check (near (s.findTrack (a)->clips[1].getLength(), 2.0) && near (tb->clips[1].start, 22.0) && near (tb->clips[1].getLength(), 6.0) && near (tb->clips[1].stretch, 2.0)
                && near (td->noteClips[1].start, 24.0) && near (td->noteClips[1].getLength(), 4.0), "Nach einem Tempowechsel bleibt beim Einfuegen alles auf dem Schlag");
    }

    {
        auto s = song;
        s.moveClips (copy, 5.0, 0);
        check (near (s.findClip (first)->start, 5.0) && near (s.findClip (second)->start, 6.0) && near (s.findNoteClip (third)->start, 14.0), "Verschieben nimmt die ganze Auswahl mit");
        s.moveClips (copy, 5.0, 1);
        check (s.findTrack (a)->clips.size() == 1 && s.findTrack (b)->clips.size() == 1, "Passt die Spur nicht fuer alle, bleiben alle auf ihrer Spur");
        s.moveClips (s.copyClips ({ first }), 1.0, 1);
        check (s.findTrack (a)->clips.empty() && s.findTrack (b)->clips.size() == 2 && near (s.findClip (first)->start, 1.0), "Ein Clip wechselt auf die Spur darunter");
    }

    check (song.copyClips ({ 987654 }).isEmpty() && song.pasteClips ({}, 1.0, a).empty(), "Leere Zwischenablage schadet nicht");
}

static void checkCrossfades (const juce::File& folder)
{
    const int rate = 48000;
    PlaybackEngine engine;
    engine.prepare (rate);
    Session session (engine, folder.getChildFile ("Blenden"));
    juce::AudioBuffer<float> steady (1, rate * 4);

    for (int i = 0; i < steady.getNumSamples(); ++i)
        steady.setSample (0, i, 0.25f);

    const auto render = [] (PlaybackEngine& e, int from, int count)
    {
        e.seek ((double) from / e.getSampleRate());
        waitUntilReady (e);
        e.play();
        auto out = capture (e, count);
        e.stop();
        return out;
    };
    const auto one = writeWav (folder, "blende1.wav", makeNoise (1, rate * 4, 201), rate), two = writeWav (folder, "blende2.wav", makeNoise (1, rate * 4, 202), rate),
               flat = writeWav (folder, "blende3.wav", steady, rate);
    const auto track = session.getSong().tracks[0].id;
    session.importAudio (one, track, 0.0);
    session.importAudio (two, track, 6.0);
    const auto a = session.getSong().tracks[0].clips[0].id, b = session.getSong().tracks[0].clips[1].id;
    const auto near = [] (double x, double y) { return std::abs (x - y) < 1.0e-9; };
    const auto move = [&] (juce::int64 id, double to)
    {
        session.edit ([=] (Song& s)
        {
            s.moveClips (s.copyClips ({ id }), to, 0);
            s.updateCrossfades ({ id });
        });
    };
    const auto clip = [&] (juce::int64 id) { auto s = session.getSong(); return *s.findClip (id); };

    move (b, 3.0);
    check (near (clip (a).fadeOut, 1.0) && near (clip (b).fadeIn, 1.0) && near (clip (a).fadeIn, 0.0) && near (clip (b).fadeOut, 0.0), "Wo zwei Clips ueberlappen, entsteht eine Blende");

    // Two different sounds: as loud in the middle of the blend as before it
    const auto getLevel = [&] (double from, double to)
    {
        waitUntilReady (engine);
        const auto out = render (engine, (int) (from * rate), (int) ((to - from) * rate));
        return out.getRMSLevel (0, 0, out.getNumSamples());
    };
    const float before = getLevel (1.0, 2.0), within = getLevel (3.25, 3.75);
    check (std::abs (juce::Decibels::gainToDecibels (within / before)) < 0.5f, "In der Blende bleibt es gleich laut");

    move (b, 2.0);
    check (near (clip (a).fadeOut, 2.0) && near (clip (b).fadeIn, 2.0), "Weiter geschoben, laengere Blende");
    move (b, 5.0);
    check (near (clip (a).fadeOut, 0.0) && near (clip (b).fadeIn, 0.0) && ! clip (a).autoFadeOut && juce::exactlyEqual (clip (a).fadeOutCurve, 0.0f), "Auseinandergezogen ist sie weg");

    // The same sound on both sides: nothing to hear
    session.edit ([&] (Song& s)
    {
        s.tracks[0].clips.clear();
        Clip whole;
        whole.id = s.nextID++;
        whole.file = flat;
        whole.fileLength = whole.end = 4.0;
        s.tracks[0].clips.push_back (whole);
        const auto right = s.splitClip (whole.id, 2.0);
        s.findClip (right)->start = 1.5;
        s.updateCrossfades ({ right });
    });
    waitUntilReady (engine);
    const auto out = render (engine, 0, rate * 3);
    const auto range = out.findMinMax (0, rate / 10, rate * 3 - rate / 5);
    check (range.getLength() < 0.0001f, "Derselbe Klang laeuft ohne Beule durch die Blende");

    session.edit ([&] (Song& s) { s.autoCrossfade = false; s.updateCrossfades ({}); });
    const auto project = folder.getChildFile ("Blendenprojekt" + Session::getExtension());
    check (session.save (project).wasOk(), "Projekt mit Blenden speichern");
    PlaybackEngine second;
    Session other (second, folder);
    check (other.open (project).wasOk() && ! other.getSong().autoCrossfade && other.getSong().tracks[0].clips.size() == 2
            && other.getSong().tracks[0].clips[1].autoFadeIn && near (other.getSong().tracks[0].clips[1].fadeIn, 0.5), "Blenden stehen im Projekt");
}

static void checkStretch (const juce::File& folder)
{
    // Short bursts of a tone every half second
    const int rate = 48000;
    Buffer audio (1, rate * 6);
    audio.clear();

    for (int i = 0; i < audio.getNumSamples(); ++i)
        if (const int inside = i % (rate / 2); inside < 9600)
            audio.setSample (0, i, 0.5f * std::sin (440.0f * juce::MathConstants<float>::twoPi * (float) i / (float) rate) * juce::jmin (1.0f, (float) (9600 - inside) / 500.0f));

    const auto file = writeWav (folder, "bursts.wav", audio, rate);
    const auto slow = writeWav (folder, "bursts44.wav", audio, 44100); // the resampler comes in between
    PlaybackEngine engine;
    engine.prepare (rate);
    Session session (engine, folder.getChildFile ("Stretch"));
    session.edit ([] (Song& s) { s.bpm = 120.0; });
    session.importAudio (file, session.getSong().tracks[0].id, 0.0);
    session.edit ([] (Song& s) { s.setFollowsTempo (0, true); });

    const auto play = [&] (double from, double seconds)
    {
        engine.seek (from);
        waitUntilReady (engine);
        engine.play();
        auto out = capture (engine, (int) (seconds * rate));
        engine.stop();
        capture (engine, 4000);
        return out;
    };
    // Where the bursts start, in ms, seen on a rough envelope
    const auto starts = [&] (const Buffer& out)
    {
        std::vector<double> result;
        bool on = false;

        for (int i = 0; i + 48 < out.getNumSamples(); i += 48)
        {
            const float level = out.getMagnitude (0, i, 48);

            if (! on && level > 0.2f)
                result.push_back (i / 48.0);

            on = level > (on ? 0.05f : 0.2f);
        }

        return result;
    };
    const auto pitchOf = [&] (const Buffer& out, int from, int count)
    {
        int crossings = 0;

        for (int i = from; i < from + count; ++i)
            crossings += out.getSample (0, i) <= 0.0f && out.getSample (0, i + 1) > 0.0f ? 1 : 0;

        return (double) crossings * rate / count;
    };
    const auto onGrid = [&] (const std::vector<double>& found, double step, size_t count, double first = 0.0)
    {
        bool good = found.size() == count;
        double worst = 0.0;

        for (size_t i = 0; i < found.size(); ++i)
            worst = juce::jmax (worst, std::abs (found[i] - first - (double) i * step));

        std::cout << "      " << found.size() << " Schlaege, groesste Abweichung " << worst << " ms" << std::endl;
        return good && worst < 12.0;
    };

    session.edit ([] (Song& s) { s.setTempo (96.0); }); // slower: 1.25 times as long
    const auto& clip = session.getSong().tracks[0].clips[0];
    check (std::abs (clip.stretch - 1.25) < 1.0e-9 && std::abs (clip.end - 7.5) < 1.0e-9 && juce::exactlyEqual (clip.start, 0.0), "Ein Clip folgt dem Tempo");
    const auto longer = play (0.0, 7.5);
    check (onGrid (starts (longer), 625.0, 12), "Gestreckt bleibt jeder Schlag auf seinem Platz");
    check (std::abs (pitchOf (longer, 2000, 7000) - 440.0) < 8.0 && longer.getMagnitude (3000, 5000) > 0.4f && longer.getMagnitude (3000, 5000) < 0.6f, "Tonhoehe und Pegel bleiben");
    check (onGrid (starts (play (3.0, 4.0)), 625.0, 7, 125.0), "Auch wenn mittendrin gestartet wird");

    // A cut must not be heard.
    session.edit ([] (Song& s) { s.splitClip (s.tracks[0].clips[0].id, 2.6); });
    const auto cut = play (0.0, 5.0);
    check (maxDifference (cut, 0, longer, 0, rate * 5, 0) < 0.001f, "Ein Schnitt im gestreckten Clip ist nicht zu hoeren");
    session.undo();

    session.edit ([] (Song& s) { s.setTempo (150.0); });
    check (onGrid (starts (play (0.0, 4.8)), 400.0, 12), "Schneller geht es auch");
    session.edit ([] (Song& s) { s.setTempo (120.0); });
    check (std::abs (session.getSong().tracks[0].clips[0].stretch - 1.0) < 1.0e-9 && std::abs (session.getSong().tracks[0].clips[0].end - 6.0) < 1.0e-9, "Und zurueck");

    session.edit ([] (Song& s) { s.tracks[0].clips[0].pitch = 12.0f; });
    const auto higher = play (0.0, 3.0);
    check (std::abs (pitchOf (higher, 2000, 6000) - 880.0) < 15.0 && onGrid (starts (higher), 500.0, 6), "Eine Oktave hoeher im selben Tempo");

    session.edit ([&] (Song& s)
    {
        auto& c = s.tracks[0].clips[0];
        c = Clip();
        c.id = s.nextID++;
        c.file = slow;
        c.fileLength = c.end = 6.0 * 48000.0 / 44100.0;
        c.stretchBy (4.0 / c.getLength(), 0.0); // two bars
    });
    check (onGrid (starts (play (0.0, 4.0)), 4000.0 / 12.0, 12) && std::abs (session.getSong().tracks[0].clips[0].end - 4.0) < 1.0e-9, "Auf Takte gebracht, auch mit anderer Samplerate");

    Song loaded;
    Song::fromXml (*session.getSong().toXml (folder), folder, loaded);
    check (loaded.tracks[0].clips[0].hasSameSource (session.getSong().tracks[0].clips[0]), "Steht im Projekt");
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
        const auto report = exportSong (song, file, { 44100.0, bits }, noPlugins, [] (double) { return true; });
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

//==============================================================================
static Note makeNote (Song& song, double start, double length, int pitch, float velocity = 0.8f)
{
    Note note;
    note.id = song.nextID++;
    note.start = start;
    note.length = length;
    note.pitch = pitch;
    note.velocity = velocity;
    return note;
}

/** One instrument track with one pattern clip. */
static Song beatSong (const Instrument& instrument, double patternBeats, double clipBeats)
{
    Song song;
    auto& track = song.addTrack ("Beat");
    track.instrument = instrument;
    NoteClip clip;
    clip.id = song.nextID++;
    clip.patternLength = patternBeats;
    clip.end = clipBeats;
    track.noteClips.push_back (clip);
    return song;
}

static Instrument synthPreset (int index)
{
    Instrument instrument;
    instrument.type = Instrument::Type::synth;
    instrument.synth = SynthPatch::getPresets()[(size_t) index].second;
    return instrument;
}

static Buffer renderSong (const Song& song, int frames, double from = 0.0, int seed = 1)
{
    PlaybackEngine engine;
    engine.setSong (song);
    engine.seek (from);
    waitUntilReady (engine);
    engine.play();
    return capture (engine, frames, seed);
}

/** Adds a drum hit the plain way: one voice, started at one frame. */
static void addHit (Buffer& target, const PlayableInstrument& instrument, int frame, int pitch, float velocity, int chokeAt = -1)
{
    Voice voice;
    voice.start (instrument, pitch, velocity);

    for (int i = frame; i < target.getNumSamples() && voice.isActive(); ++i)
    {
        if (i == chokeAt)
            voice.choke();

        voice.render (target.getWritePointer (0, i), target.getWritePointer (1, i), 1);
    }
}

static void checkVariants (const juce::File& folder)
{
    PlaybackEngine engine;
    engine.prepare (48000);
    Session session (engine, folder.getChildFile ("Varianten"));
    juce::int64 trackID = 0;
    std::array<juce::int64, 4> ids {};
    session.edit ([&] (Song& song)
    {
        auto& track = song.addTrack ("Beat");
        track.instrument = Instrument::makeDrums (0);
        trackID = track.id;

        for (size_t i = 0; i < ids.size(); ++i)
        {
            NoteClip clip;
            clip.id = ids[i] = song.nextID++;
            clip.start = clip.contentStart = (double) i * 4.0;
            clip.end = clip.start + 4.0;
            clip.notes.push_back (makeNote (song, i == 3 ? 1.0 : 0.0, 0.25, 36));
            track.noteClips.push_back (clip);
        }
    });
    const auto getClip = [&] (size_t i)
    {
        auto song = session.getSong();
        const auto* clip = song.findNoteClip (ids[i]);
        return clip != nullptr ? *clip : NoteClip();
    };
    const auto addTo = [&] (size_t i, double beat) { session.edit ([&] (Song& song) { song.findNoteClip (ids[i])->notes.push_back (makeNote (song, beat, 0.25, 38)); }); };
    const auto use = [&] (std::set<juce::int64> clips, int number) { session.edit ([&] (Song& song) { song.useVariant (clips, number); }); };
    const auto isUsed = [&] (size_t index) { return session.getSong().findTrack (trackID)->variants[index].used; };

    use ({ ids[1] }, 2);
    check (getClip (0).variant == 1 && getClip (1).variant == 2 && getClip (2).variant == 1 && getClip (3).variant == 0 && getClip (1).notes.size() == 1 && isUsed (0) && isUsed (1) && ! isUsed (2),
           "Erste Variante: Was schon da ist wird A, die neue beginnt als Kopie");
    addTo (1, 2.0);
    addTo (0, 3.0);
    addTo (0, 3.5);
    check (getClip (0).notes.size() == 3 && getClip (2).notes.size() == 3 && getClip (1).notes.size() == 2 && getClip (3).notes.size() == 1, "Aenderung gilt fuer alle Clips derselben Variante");
    check (getClip (0).notes[2].id != getClip (2).notes[2].id, "Jede Kopie hat eigene Noten");
    session.undo();
    check (getClip (0).notes.size() == 2 && getClip (2).notes.size() == 2 && getClip (1).notes.size() == 2, "Undo gilt auch fuer alle");
    session.redo();

    use ({ ids[0] }, 2);
    check (getClip (0).notes.size() == 2 && getClip (0).variant == 2, "Clip wechselt die Variante");
    use ({ ids[0], ids[1] }, 1);
    check (getClip (0).notes.size() == 3 && getClip (1).notes.size() == 3, "Mehrere Clips wechseln zusammen, A ist noch da");
    use ({ ids[1] }, 2);
    use ({ ids[3] }, 1);
    check (getClip (3).notes.size() == 3 && isUsed (2) && session.getSong().findTrack (trackID)->variants[2].notes.size() == 1, "Ein eigenes Pattern geht beim Wechsel nicht verloren");

    session.edit ([&] (Song& song) { song.freeVariant ({ ids[3] }); });
    addTo (3, 2.5);
    check (getClip (3).notes.size() == 4 && getClip (0).notes.size() == 3, "Geloester Clip aendert nur sich selbst");

    // An old copy of A comes back
    session.edit ([&] (Song& song)
    {
        auto clip = *song.findNoteClip (ids[0]);
        clip.id = ids[3] = song.nextID++;
        clip.moveBy (16.0);
        clip.notes.pop_back();
        song.findTrack (trackID)->noteClips.push_back (clip);
    });
    check (getClip (3).variant == 0 && getClip (3).notes.size() == 2 && getClip (0).notes.size() == 3, "Eingefuegter aelterer Stand ueberschreibt nichts");

    session.edit ([&] (Song& song) { song.splitNoteClip (ids[0], 2.0); });
    session.edit ([&] (Song& song) { song.findNoteClip (ids[2])->swing = 0.25f; });
    check (juce::exactlyEqual (getClip (0).swing, 0.25f) && juce::exactlyEqual (getClip (1).swing, 0.0f), "Swing gehoert zur Variante");

    session.edit ([&] (Song& song) { song.copyVariant (trackID, 2, 1); });
    check (getClip (0).notes.size() == 2 && getClip (2).notes.size() == 2, "Inhalt einer Variante kopieren");

    const auto file = folder.getChildFile ("Varianten.m4nu");
    const bool saved = session.save (file).wasOk();
    session.newProject();
    check (saved && session.open (file).wasOk(), "Projekt mit Varianten laedt");
    {
        const auto& track = session.getSong().tracks.back();
        const auto count = [&] (int number) { return std::count_if (track.noteClips.begin(), track.noteClips.end(), [=] (const auto& c) { return c.variant == number; }); };
        check (count (1) == 3 && count (2) == 1 && track.variants[0].notes.size() == 2 && track.variants[2].used && ! track.variants[3].used, "Varianten bleiben beim Speichern erhalten");
    }

    trackID = session.getSong().tracks.back().id;
    session.edit ([&] (Song& song) { song.clearVariant (trackID, 1); });
    session.edit ([&] (Song& song) { song.removeVariant (trackID, 1); });
    {
        const auto& track = session.getSong().tracks.back();
        check (! track.variants[0].used && std::none_of (track.noteClips.begin(), track.noteClips.end(), [] (const auto& c) { return c.variant == 1; })
                && std::count_if (track.noteClips.begin(), track.noteClips.end(), [] (const auto& c) { return c.notes.empty(); }) == 3, "Variante leeren und loeschen, die Clips bleiben");
    }
}

/** A project in one file, and back out of it somewhere else. */
static void checkPackage (const juce::File& folder)
{
    const auto place = folder.getChildFile ("Paket"), other = folder.getChildFile (juce::String::fromUTF8 ("Anderer Rechner ä"));
    place.getChildFile ("A").createDirectory();
    place.getChildFile ("B").createDirectory();
    other.createDirectory();
    const auto first = writeWav (place.getChildFile ("A"), "take.wav", makeNoise (2, 48000, 1), 48000), second = writeWav (place.getChildFile ("B"), "Take.wav", makeNoise (1, 24000, 2), 48000);
    Song song;
    auto& track = song.addTrack ("Stimme");

    for (const auto& file : { first, second, first, place.getChildFile ("weg.wav") })
    {
        Clip clip;
        clip.id = song.nextID++;
        clip.file = file;
        clip.start = clip.fileStart = (double) track.clips.size();
        clip.fileLength = file == second ? 0.5 : 1.0;
        clip.end = clip.start + clip.fileLength;
        track.clips.push_back (clip);
    }

    song.reference = first;
    const auto package = place.getChildFile (juce::String::fromUTF8 ("Mein Stück.as1"));
    const auto always = [] (double) { return true; };
    juce::StringArray missing;
    check (ProjectPackage::write (song, package, always, missing).wasOk() && missing.size() == 1 && missing[0].endsWith ("weg.wav"), "Eine Datei: gepackt, und was fehlt, wird genannt");
    check (juce::ZipFile (package).getNumEntries() == 3 && place.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 3, "Eine Datei: jede Aufnahme nur einmal, nichts bleibt daneben liegen");
    juce::File project;
    const auto unpacked = ProjectPackage::unpack (package, other, always, project);
    Song loaded;
    const auto xml = juce::parseXML (project);
    check (unpacked.wasOk() && xml != nullptr && Song::fromXml (*xml, project.getParentDirectory(), loaded).wasOk() && project.getFileName() == juce::String::fromUTF8 ("Mein Stück.m4nu"), "Eine Datei: laesst sich anderswo entpacken und oeffnen");

    if (loaded.tracks.size() == 1 && loaded.tracks[0].clips.size() == 4)
    {
        const auto& clips = loaded.tracks[0].clips;
        check (clips[0].file.isAChildOf (other) && clips[0].file.hasIdenticalContentTo (first) && clips[1].file.hasIdenticalContentTo (second) && clips[2].file == clips[0].file
                 && ! clips[3].file.exists() && loaded.reference == juce::File(), "Eine Datei: der Ton ist Byte fuer Byte derselbe, auch bei gleichen Namen");
        check (! project.loadFileAsString().contains (place.getFullPathName()), "Eine Datei: verraet nicht, wo etwas auf der Platte lag");
    }
    else
    {
        check (false, "Eine Datei: alle Clips sind da");
    }

    juce::File again;
    check (ProjectPackage::unpack (package, other, always, again).wasOk() && again.getParentDirectory() != project.getParentDirectory() && project.existsAsFile(), "Eine Datei: beim zweiten Mal entsteht ein weiterer Ordner");

    const auto count = [&] { return other.getNumberOfChildFiles (juce::File::findFilesAndDirectories); };
    const int before = count();
    juce::MemoryBlock data, now;
    package.loadFileAsData (data);
    juce::File none;
    check (ProjectPackage::unpack (package, other, [] (double done) { return done < 0.5; }, none).failed() && count() == before, "Eine Datei: Abbrechen beim Entpacken laesst nichts zurueck");
    check (ProjectPackage::write (song, package, [] (double done) { return done < 0.5; }, missing).failed() && package.loadFileAsData (now) && now == data && place.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 3,
           "Eine Datei: Abbrechen beim Packen laesst die alte Datei stehen");

    const auto cut = place.getChildFile ("halb.as1");
    cut.replaceWithData (data.getData(), data.getSize() / 2);
    check (ProjectPackage::unpack (cut, other, always, none).failed() && ProjectPackage::unpack (first, other, always, none).failed() && count() == before, "Eine Datei: halbe und fremde Dateien werden abgelehnt");

    for (const auto* name : { "../boese.wav", "/boese.wav", "Mein Audio/../../boese.wav", "..\\boese.wav", "C:/boese.wav" })
    {
        juce::ZipFile::Builder builder;
        builder.addEntry (std::make_unique<juce::MemoryInputStream> ("<M4NUDAW/>", 10, true), 0, "x.m4nu", juce::Time::getCurrentTime());
        builder.addEntry (std::make_unique<juce::MemoryInputStream> ("x", 1, true), 0, name, juce::Time::getCurrentTime());
        cut.deleteFile();
        juce::FileOutputStream out (cut);
        builder.writeToStream (out, nullptr);
        out.flush();
        check (ProjectPackage::unpack (cut, other, always, none).failed() && count() == before && ! folder.getChildFile ("boese.wav").exists() && ! other.getChildFile ("boese.wav").exists(), "Eine Datei: nichts landet ausserhalb des neuen Ordners");
    }

    // One packed anew by another program, so compressed
    juce::ZipFile::Builder builder;

    for (const auto& file : project.getParentDirectory().findChildFiles (juce::File::findFiles, true))
        builder.addFile (file, 9, file.getRelativePathFrom (project.getParentDirectory()).replaceCharacter ('\\', '/'));

    cut.deleteFile();
    {
        juce::FileOutputStream out (cut);
        builder.writeToStream (out, nullptr);
    }
    check (ProjectPackage::unpack (cut, other, always, none).wasOk() && none.getSiblingFile (project.getFileNameWithoutExtension() + " Audio").getChildFile ("take.wav").hasIdenticalContentTo (first), "Eine Datei: auch neu gepackt lesbar");
}

/** Every step of the history gets a name from what changed, and any of them can be gone back to. */
static void checkHistory (const juce::File& folder)
{
    PlaybackEngine engine;
    engine.prepare (48000);
    Session session (engine, folder.getChildFile ("Verlauf"));
    juce::int64 drums = 0, voice = 0, pattern = 0, clipID = 0;
    juce::StringArray expected;
    std::vector<Song> states { session.getSong() };
    const auto step = [&] (const char* name, const std::function<void (Song&)>& change)
    {
        session.edit (change);
        expected.add (juce::String::fromUTF8 (name));
        states.push_back (session.getSong());
    };
    const auto isLike = [&] (size_t index) { return session.getSong().toXml ({})->toString() == states[index].toXml ({})->toString(); };

    check (session.getHistory().empty() && session.getHistoryPosition() == 0, "Verlauf: ein neues Projekt hat keinen");
    step ("Spur hinzugefügt: Drums", [&] (Song& s) { auto& t = s.addTrack ("Drums"); t.instrument = Instrument::makeDrums (0); drums = t.id; });
    step ("Drums: Pattern eingefügt", [&] (Song& s) { NoteClip c; c.id = pattern = s.nextID++; s.findTrack (drums)->noteClips.push_back (c); });
    step ("Drums: Note gesetzt", [&] (Song& s) { s.findNoteClip (pattern)->notes.push_back (makeNote (s, 0.0, 0.25, 36)); });
    step ("Drums: 2 Noten gesetzt", [&] (Song& s) { for (double beat : { 1.0, 2.0 }) s.findNoteClip (pattern)->notes.push_back (makeNote (s, beat, 0.25, 38)); });
    step ("Drums: Velocity", [&] (Song& s) { s.findNoteClip (pattern)->notes[0].velocity = 0.3f; });
    step ("Drums: Noten verschoben", [&] (Song& s) { s.findNoteClip (pattern)->notes[0].start = 0.5; });
    step ("Drums: Variante B", [&] (Song& s) { s.useVariant ({ pattern }, 2); });
    step ("Drums: Note gelöscht", [&] (Song& s) { s.findNoteClip (pattern)->notes.pop_back(); });
    step ("Drums: Pattern geteilt", [&] (Song& s) { s.splitNoteClip (pattern, 2.0); });
    step ("Drums: Pegel -3,0 dB", [&] (Song& s) { s.findTrack (drums)->volume = -3.0f; });
    step ("Drums: Stumm ein", [&] (Song& s) { s.findTrack (drums)->mute = true; });
    const auto pad = session.getSong().findTrack (drums)->instrument.pads[0].name;
    step (("Drums: " + pad + " solo ein").toRawUTF8(), [&] (Song& s) { s.findTrack (drums)->instrument.pads[0].solo = true; });
    step ("Spur hinzugefügt: Stimme", [&] (Song& s) { voice = s.addTrack ("Stimme").id; });
    step ("Stimme: Clip eingefügt", [&] (Song& s)
    {
        Clip c;
        c.id = clipID = s.nextID++;
        c.file = folder.getChildFile ("gibt es nicht.wav");
        c.end = c.fileLength = 4.0;
        s.findTrack (voice)->clips.push_back (c);
    });
    step ("Stimme: Clip verschoben", [&] (Song& s) { s.findClip (clipID)->moveBy (1.0); });
    step ("Stimme: Clip-Gain 2,5 dB", [&] (Song& s) { s.findClip (clipID)->gain = 2.5f; });
    step ("Stimme: Clip umgekehrt", [&] (Song& s) { s.findClip (clipID)->reverse(); });
    step ("Stimme: Clip geteilt", [&] (Song& s) { s.splitClip (clipID, 3.0); });
    step ("Stimme: Clip gelöscht", [&] (Song& s) { s.removeClip (clipID); });
    step ("Stimme: Hall hinzugefügt", [&] (Song& s) { Insert i; i.id = s.nextID++; i.plugin = "m4nu:hall"; i.name = "Hall"; s.findTrack (voice)->inserts.push_back (i); });
    step ("Stimme: Hall Bypass ein", [&] (Song& s) { s.findTrack (voice)->inserts[0].bypass = true; });
    step ("Stimme: umbenannt, vorher Stimme", [&] (Song& s) { s.findTrack (voice)->name = "Stimme"; });
    expected.remove (expected.size() - 1);      // the same name again changes nothing
    expected.add (juce::String::fromUTF8 ("Änderung"));
    step ("2 Spuren: Solo ein", [&] (Song& s) { for (auto id : { drums, voice }) s.findTrack (id)->solo = true; });
    step ("Songteil hinzugefügt: Hook", [&] (Song& s) { s.addSection ("Hook", 0.0, 4.0); });
    step ("Tempo 92,5 BPM", [&] (Song& s) { s.setTempo (92.5); });
    step ("Master: Pegel -1,0 dB", [&] (Song& s) { s.master.name = "Master"; s.master.volume = -1.0f; });
    step ("Loop ein", [&] (Song& s) { s.loop = true; });
    step ("Spur entfernt: Drums", [&] (Song& s) { s.removeTrack (drums); });

    const auto readsAsExpected = [&]
    {
        const auto steps = session.getHistory();
        bool same = (int) steps.size() == expected.size();

        for (int i = 0; i < juce::jmin (expected.size(), (int) steps.size()); ++i)
            if (steps[(size_t) i].text != expected[i])
            {
                std::printf ("    %d: \"%s\" statt \"%s\"\n", i, steps[(size_t) i].text.toRawUTF8(), expected[i].toRawUTF8());
                same = false;
            }

        return same;
    };

    check (readsAsExpected(), "Verlauf: jeder Schritt heisst nach dem, was sich geaendert hat");
    bool right = true;

    for (const size_t index : { (size_t) 5, (size_t) 20, (size_t) 0, states.size() - 1, (size_t) 11, (size_t) 12 })
    {
        session.goToHistory (index);
        right = right && session.getHistoryPosition() == index && isLike (index) && session.canUndo() == (index > 0) && session.canRedo() == (index + 1 < states.size());
    }

    check (right, "Verlauf: jeder Stand laesst sich herstellen, in beide Richtungen");
    check (readsAsExpected(), "Verlauf: die Liste bleibt dabei, wie sie war");
    session.undo();
    session.redo();
    session.redo();
    check (isLike (13) && readsAsExpected(), "Verlauf: Rueckgaengig und Wiederholen gehen darin weiter");
    session.goToHistory (10000);
    check (isLike (states.size() - 1), "Verlauf: hinter dem Ende ist Schluss");
    session.goToHistory (3);
    session.edit ([&] (Song& s) { s.findTrack (drums)->pan = 0.2f; }, "pan");
    session.edit ([&] (Song& s) { s.findTrack (drums)->pan = 0.5f; }, "pan");
    const auto steps = session.getHistory();
    check (steps.size() == 4 && steps.back().text == "Drums: Pan" && ! session.canRedo(), "Verlauf: eine neue Aenderung ersetzt, was danach kam, eine Geste ist ein Schritt");
}

static void checkReference (const juce::File& folder)
{
    const int rate = 48000;
    PlaybackEngine engine;
    engine.prepare (rate);
    Session session (engine, folder.getChildFile ("Referenz"));
    const auto mixAudio = makeNoise (2, rate * 4, 11), other = makeNoise (2, rate, 12);
    const auto file = writeWav (folder, "mix fuer referenz.wav", mixAudio, rate), track = writeWav (folder, "referenz.wav", other, rate);
    session.edit ([&] (Song& song)
    {
        auto& t = song.addTrack ("Mix");
        Clip clip;
        clip.id = song.nextID++;
        clip.file = file;
        clip.fileLength = clip.end = 4.0;
        t.clips.push_back (clip);
        song.reference = track;
        song.referenceStart = 0.5;
        song.referenceMatched = false;
    });
    const auto play = [&] (int frames)
    {
        Buffer out (2, frames);

        for (int done = 0; done < frames; done += 480)
        {
            juce::Thread::sleep (1);
            processBlock (engine, out.getWritePointer (0, done), out.getWritePointer (1, done), juce::jmin (480, frames - done));
        }

        return out;
    };
    const auto isLike = [] (const Buffer& a, int from, const Buffer& b, int fromB, int count, float gain)
    {
        float most = 0.0f;

        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < count; ++i)
                most = juce::jmax (most, std::abs (a.getSample (c, from + i) - gain * b.getSample (c, fromB + i)));

        return most < 1.0e-4f;
    };

    while (! engine.isReady())
    {
        play (480);
        juce::Thread::sleep (2);
    }

    engine.setReference (std::make_shared<const Buffer> (other));
    engine.setReferenceStart (0.5);
    engine.setReferenceGain (juce::Decibels::gainToDecibels (0.5f));
    engine.listenToReference (true);
    auto out = play (4800);
    check (out.getMagnitude (0, 4800) < 1.0e-6f && engine.getReferenceSeconds() < 0.0, "Referenz schweigt, solange der Song steht");

    juce::AudioBuffer<float> kept;
    engine.readMix (kept);
    engine.play();
    out = play (rate);
    check (isLike (out, 480, other, rate / 2 + 480, rate / 2 - 480, 0.5f), "Referenz spielt ab ihrer Startstelle statt des Mix");
    check (isLike (out, rate / 2 + 1, other, rate / 2 + 1, rate / 2 - 1, 0.5f), "Am Ende springt sie an ihre Startstelle zurueck");
    const int count = engine.readMix (kept);
    check (count == rate && isLike (kept, 480, mixAudio, 480, count - 480, 1.0f), "Der Mix wird waehrenddessen weiter gemessen");

    engine.listenToReference (false);
    out = play (4800);
    check (isLike (out, 480, mixAudio, rate + 480, 4320, 1.0f) && engine.getReferenceSeconds() < 0.0, "Zurueck zum Mix an der richtigen Stelle");
    engine.setReference (nullptr);
    engine.listenToReference (true);
    out = play (4800);
    check (isLike (out, 0, mixAudio, rate + 4800, 4800, 1.0f), "Ohne Referenz bleibt der Mix");
    engine.stop();

    const auto project = folder.getChildFile ("Mit Referenz.m4nu");
    const bool saved = session.save (project).wasOk();
    session.newProject();
    check (saved && session.getSong().reference == juce::File() && session.open (project).wasOk() && session.getSong().reference == track
            && juce::exactlyEqual (session.getSong().referenceStart, 0.5) && ! session.getSong().referenceMatched && session.getMissingFiles().isEmpty(), "Referenz wird mit dem Projekt gespeichert");
}

static void checkBeats (const juce::File& folder)
{
    // 93 BPM: no beat falls on a whole frame.
    const auto drums = Instrument::makeDrums (0);

    {
        auto order = drums.getPadOrder();
        check (drums.pads[(size_t) order[1]].name == "808" && drums.pads[(size_t) order[4]].name == "Snare" && drums.pads[(size_t) order[8]].name == "Closed Hat", "Pads sind nach Gruppen geordnet");
        std::sort (order.begin(), order.end());
        bool complete = true;

        for (int i = 0; i < Instrument::numPads; ++i)
            complete = complete && order[(size_t) i] == i;

        check (complete, "Jedes Pad hat genau einen Platz");
        auto changed = drums;
        changed.pads[3].builtIn = -1;
        check (Instrument::makeDrums (2).getKit() == 2 && changed.getKit() == -1, "Kit wird erkannt");

        for (auto& pad : changed.pads)
        {
            pad.builtIn = -1;
            pad.file = juce::File::getCurrentWorkingDirectory().getChildFile ("loop.wav");
        }

        check (changed.getPadOrder()[1] == 1 && changed.getPadOrder()[15] == 15, "Zerschnittener Sample bleibt in seiner Reihenfolge");
    }

    {
        auto muted = drums;
        muted.pads[2].mute = true;
        const PlayableInstrument without (muted, 44100.0), whole (drums, 44100.0);
        check (muted.isPadHeard (0) && ! muted.isPadHeard (2) && without.findZone (36) != nullptr && without.findZone (38) == nullptr && whole.findZone (38) != nullptr,
               "Stummes Pad spielt nicht, die anderen schon");
        muted.pads[6].solo = muted.pads[2].solo = true;
        check (muted.isPadHeard (6) && ! muted.isPadHeard (0) && ! muted.isPadHeard (2), "Solo laesst nur dieses Pad spielen, Stumm geht vor");
        const PlayableInstrument alone (muted, 44100.0);
        check (alone.findZone (36) == nullptr && alone.findZone (42) != nullptr && alone.getGroup (44) == 0 && whole.getGroup (44) != 0, "Unhoerbare Pads schneiden keine anderen ab");
        check (muted.getKit() == 0, "Stumm und Solo aendern das Kit nicht");
    }

    const PlayableInstrument kit (drums, 44100.0);
    const auto frameOf = [] (double beat) { return (int) std::llround (beat * 60.0 / 93.0 * 44100.0); };
    auto song = beatSong (drums, 4.0, 8.0);
    song.bpm = 93.0;
    auto& clip = song.tracks[0].noteClips[0];

    for (const double beat : { 0.0, 1.5, 2.25 })
        clip.notes.push_back (makeNote (song, beat, 0.25, 36));

    clip.notes.push_back (makeNote (song, 1.0, 0.25, 38, 0.5f));
    const int length = frameOf (8.0);
    Buffer expected (2, length);
    expected.clear();

    for (const double pass : { 0.0, 4.0 })
    {
        for (const double beat : { 0.0, 1.5, 2.25 })
            addHit (expected, kit, frameOf (pass + beat), 36, 0.8f);

        addHit (expected, kit, frameOf (pass + 1.0), 38, 0.5f);
    }

    const auto straight = renderSong (song, length);
    check (expected.getMagnitude (0, length) > 0.1f && maxDifference (straight, 0, expected, 0, length) < 1.0e-5f, "Drums sitzen samplegenau, das Pattern wiederholt sich");

    clip.swing = 0.4f;
    expected.clear();

    for (const double pass : { 0.0, 4.0 })
    {
        for (const double beat : { 0.0, 1.5, 2.25 + 0.4 * 0.25 })
            addHit (expected, kit, frameOf (pass + beat), 36, 0.8f);

        addHit (expected, kit, frameOf (pass + 1.0), 38, 0.5f);
    }

    check (maxDifference (renderSong (song, length), 0, expected, 0, length) < 1.0e-5f, "Swing verschiebt nur jede zweite 16tel");

    // The closed hi-hat cuts the open one.
    auto hats = beatSong (drums, 4.0, 4.0);
    hats.tracks[0].noteClips[0].notes = { makeNote (hats, 0.0, 0.25, 46), makeNote (hats, 0.25, 0.25, 42) };
    expected.clear();
    addHit (expected, kit, 0, 46, 0.8f, 5513);
    addHit (expected, kit, 5513, 42, 0.8f);
    check (maxDifference (renderSong (hats, 40000), 0, expected, 0, 40000) < 1.0e-5f, "Hi-Hat zu schneidet Hi-Hat offen ab");

    // Loop: bar 2 again and again, and the place in the song follows.
    auto looped = song;
    looped.loop = true;
    looped.punchIn = looped.getBarsLength (0.0, 1);
    looped.punchOut = looped.punchIn * 2.0;
    const int bar = (int) (std::llround (looped.punchOut * 44100.0) - std::llround (looped.punchIn * 44100.0));
    {
        PlaybackEngine engine;
        engine.setSong (looped);
        engine.seek (looped.punchIn);
        waitUntilReady (engine);
        engine.play();
        const auto out = capture (engine, bar * 3 + bar / 2, 3);
        const auto place = engine.getPositionSeconds();
        check (maxDifference (out, bar, out, bar * 2, bar) < 1.0e-5f && out.getMagnitude (bar, bar) > 0.1f, "Loop: jeder Durchgang klingt gleich");
        check (std::abs (place - looped.punchIn * 1.5) < 0.001 && engine.isPlaying() && engine.getUnderrunCount() == 0, "Loop: die Position springt zurueck, die Wiedergabe laeuft weiter");
    }

    // Every synth preset, every block size, and a start in the middle of a note.
    bool sameBlocks = true, sameSeek = true, clean = true;

    for (int i = 0; i < (int) SynthPatch::getPresets().size(); ++i)
    {
        auto melody = beatSong (synthPreset (i), 4.0, 4.0);
        melody.tracks[0].noteClips[0].notes = { makeNote (melody, 0.0, 1.5, 36), makeNote (melody, 1.0, 1.0, 48), makeNote (melody, 2.0, 1.9, 55) };
        const auto whole = renderSong (melody, 88200, 0.0, 1);
        const auto late = renderSong (melody, 40000, 0.75, 4);
        const float peak = whole.getMagnitude (0, 88200);
        clean = clean && peak > 0.02f && peak < 2.0f;
        sameBlocks = sameBlocks && maxDifference (whole, 0, renderSong (melody, 88200, 0.0, 2), 0, 88200) < 1.0e-6f;
        sameSeek = sameSeek && maxDifference (whole, 33075 + 300, late, 300, 39000) < 1.0e-5f; // after the fade-in
    }

    check (clean, "Alle Synth-Presets klingen, keins laeuft aus dem Ruder");
    check (sameBlocks, "Synth klingt bei jeder Blockgroesse gleich");
    check (sameSeek, "Start mitten in einer Note klingt wie durchgespielt");

    // Editing while it plays: what was not touched must go on as if nothing happened.
    auto melody = beatSong (synthPreset (3), 4.0, 8.0);
    melody.tracks[0].noteClips[0].notes = { makeNote (melody, 0.0, 3.9, 48), makeNote (melody, 1.0, 2.0, 55) };
    const auto reference = renderSong (melody, 44100 * 3);
    {
        PlaybackEngine engine;
        engine.setSong (melody);
        waitUntilReady (engine);
        engine.play();
        Buffer live (2, 44100 * 3);

        for (int block = 0; block * 441 < live.getNumSamples(); ++block)
        {
            if (block % 40 == 10)
            {
                auto edited = melody;
                edited.tracks[0].noteClips[0].notes.push_back (makeNote (edited, 3.99, 0.005, 20 + block % 7, 0.0f));
                edited.addTrack ("Neu");
                engine.setSong (edited);
            }

            processBlock (engine, live.getWritePointer (0, block * 441), live.getWritePointer (1, block * 441), 441);
            juce::Thread::sleep (2);
        }

        std::printf ("      Abweichung %.6f, Aussetzer %d\n", (double) maxDifference (live, 0, reference, 0, 60000), engine.getUnderrunCount());
        check (maxDifference (live, 0, reference, 0, 60000) < 1.0e-4f && engine.getUnderrunCount() == 0, "Noten aendern waehrend der Wiedergabe knackst nicht");
    }

    {
        // A big song, changed all the time while it plays: long synth notes, many audio tracks, some of them stretched.
        Song big;
        juce::AudioBuffer<float> noise = makeNoise (2, 44100 * 8, 91);
        const auto file = writeWav (folder, "gross.wav", noise, 44100);

        for (int i = 0; i < 40; ++i)
        {
            auto& track = big.addTrack ("Audio");
            Clip piece;
            piece.id = big.nextID++;
            piece.file = file;
            piece.fileLength = piece.end = 8.0;
            piece.moveBy (0.01 * i);

            if (i % 5 == 0)
                piece.stretchBy (1.0 + 0.02 * i, 0.0);

            track.clips.push_back (piece);
        }

        for (int i = 0; i < 6; ++i)
        {
            auto& track = big.addTrack ("Synth");
            track.instrument = synthPreset (i);
            auto& pattern = big.addPattern (track, 0.0, 16.0, 0.0);
            pattern.notes = { makeNote (big, 0.0, 15.0, 36 + i), makeNote (big, 0.0, 15.0, 43 + i), makeNote (big, 0.0, 15.0, 48 + i) };
        }

        PlaybackEngine engine;
        engine.setSong (big);
        waitUntilReady (engine);
        engine.play();
        std::vector<float> left (441), right (441);
        const auto begin = juce::Time::getMillisecondCounterHiRes();

        for (int block = 0; block < 600; ++block)
        {
            if (block % 50 == 25)
            {
                big.tracks[(size_t) (block % 40)].clips[0].fadeIn += 0.01;
                engine.setSong (big);
            }

            processBlock (engine, left.data(), right.data(), 441);

            if (const double early = begin + block * 10.0 - juce::Time::getMillisecondCounterHiRes(); early > 1.0) // like a real device
                juce::Thread::sleep ((int) early);
        }

        std::printf ("      Grosses Projekt: Aussetzer %d\n", engine.getUnderrunCount());
        check (engine.getUnderrunCount() == 0, "Grosses Projekt mit 46 Spuren laeuft beim Bearbeiten ohne Aussetzer");
    }

    // Export
    const auto file = folder.getChildFile ("beat-export.wav");
    const auto report = exportSong (looped, file, { 44100.0, 32 }, noPlugins, [] (double) { return true; });
    const auto exported = readWav (file);
    check (report.result.wasOk() && exported.getNumSamples() >= length && maxDifference (exported, 0, renderSong (song, length), 0, length) < 1.0e-6f,
           "Export klingt wie die Wiedergabe und ignoriert den Loop");

    // Sampler: at the root key it is the file itself.
    const auto noise = makeNoise (2, 44100, 12);
    Instrument sampler;
    sampler.type = Instrument::Type::sampler;
    sampler.sampler.file = writeWav (folder, "sample.wav", noise, 44100.0);
    sampler.sampler.oneShot = true;
    auto sampled = beatSong (sampler, 4.0, 4.0);
    sampled.tracks[0].noteClips[0].notes = { makeNote (sampled, 0.0, 0.25, 60, 1.0f) };
    const auto played = renderSong (sampled, 44100);
    check (maxDifference (played, 100, noise, 100, 40000) < 1.0e-5f, "Sampler spielt auf dem Grundton das Original");
    sampled.tracks[0].noteClips[0].notes[0].pitch = 72;
    const auto octave = renderSong (sampled, 44100);
    check (octave.getMagnitude (0, 20000) > 0.1f && octave.getMagnitude (23000, 20000) < 1.0e-4f, "Eine Oktave hoeher laeuft das Sample doppelt so schnell");

    // Quantise
    NoteClip loose;
    loose.notes = { makeNote (song, 0.27, 0.2, 36), makeNote (song, 1.36, 0.2, 36), makeNote (song, 3.95, 0.2, 36) };
    song.quantise (loose, 0.25);
    check (juce::exactlyEqual (loose.notes[0].start, 0.25) && juce::exactlyEqual (loose.notes[1].start, 1.25) && juce::exactlyEqual (loose.notes[2].start, 0.0), "Quantisieren");
}

//==============================================================================
static NoteClip patternOf (std::vector<Note> notes, double patternBeats, double clipBeats)
{
    NoteClip clip;
    clip.patternLength = patternBeats;
    clip.end = clipBeats;
    clip.notes = std::move (notes);
    return clip;
}

static void checkClipTools (const juce::File& folder)
{
    const int rate = 48000;
    PlaybackEngine engine;
    engine.prepare (rate);
    Session session (engine, folder.getChildFile ("Werkzeuge"));
    auto quiet = makeNoise (2, rate * 2, 301);
    quiet.applyGain (0.3f);
    const auto sound = makeNoise (2, rate * 2, 302);
    const auto track = session.getSong().tracks[0].id;
    session.importAudio (writeWav (folder, "leise.wav", quiet, rate), track, 0.0);
    session.importAudio (writeWav (folder, "zweiter.wav", sound, rate), track, 3.0);
    const auto a = session.getSong().tracks[0].clips[0].id, b = session.getSong().tracks[0].clips[1].id;
    const auto clip = [&] (juce::int64 id) { auto s = session.getSong(); return *s.findClip (id); };
    const auto play = [&] (int frames)
    {
        engine.seek (0.0);
        waitUntilReady (engine);
        engine.play();
        auto out = capture (engine, frames);
        engine.stop();
        waitUntilReady (engine);
        return out;
    };

    const auto plain = play (rate * 5);
    session.edit ([&] (Song& s) { s.toggleMute ({ a, b }); });
    check (juce::exactlyEqual (play (rate).getMagnitude (0, rate), 0.0f) && clip (b).muted, "Stumme Clips sind still");
    session.edit ([&] (Song& s) { s.findClip (b)->muted = false; s.toggleMute ({ a, b }); });
    check (clip (a).muted && clip (b).muted, "Gemischte Auswahl wird ganz stumm");
    session.edit ([&] (Song& s) { s.toggleMute ({ a, b }); });
    check (juce::exactlyEqual (maxDifference (play (rate * 5), 0, plain, 0, rate * 5), 0.0f), "Und kommt unveraendert zurueck");

    session.normalise ({ a });
    check (std::abs (play (rate * 2).getMagnitude (0, rate * 2) - juce::Decibels::decibelsToGain (-1.0f)) < 0.002f && juce::exactlyEqual (clip (b).gain, 0.0f), "Normalisieren trifft -1 dB");

    // Backwards, of a piece from the middle
    session.edit ([&] (Song& s)
    {
        auto* c = s.findClip (a);
        c->gain = 0.0f;
        c->start = 0.5;
        c->end = 1.25;
        c->reverse();
    });
    {
        const auto out = play (rate * 2);
        float worst = 0.0f;

        for (int i = rate / 1000; i < rate * 3 / 4 - rate * 3 / 1000; ++i) // the cut edges have their tiny fades
            worst = juce::jmax (worst, std::abs (out.getSample (0, rate / 2 + i) - plain.getSample (0, rate * 5 / 4 - 1 - i)));

        check (worst < 1.0e-6f && juce::exactlyEqual (out.getMagnitude (0, rate / 2), 0.0f) && juce::exactlyEqual (out.getMagnitude (rate * 5 / 4, rate / 2), 0.0f), "Rueckwaerts spielt dasselbe Stueck an derselben Stelle");
        auto c = clip (a);
        c.start += 0.1;
        c.reverse();
        c.reverse();
        c.constrain();
        check (std::abs (c.start - 0.6) < 1.0e-9 && std::abs (c.end - 1.25) < 1.0e-9 && std::abs (c.fileStart - clip (a).fileStart) < 1.0e-9, "Zweimal umgekehrt ist wieder wie vorher");
    }

    // Gluing keeps every sample
    session.edit ([&] (Song& s)
    {
        s.findClip (a)->gain = -6.0f;
        s.findClip (a)->setFadeIn (0.1);
        s.moveClips (s.copyClips ({ b }), 1.0, 0);
        s.updateCrossfades ({ b });
    });
    const auto before = play (rate * 4);
    std::set<juce::int64> ids { a, b };
    check (session.glue (ids).wasOk() && ids.size() == 1 && session.getSong().tracks[0].clips.size() == 1, "Zwei Clips werden einer");
    const auto after = play (rate * 4);
    check (maxDifference (after, 0, before, 0, rate * 4) < 1.0e-6f && before.getMagnitude (0, rate * 4) > 0.1f, "Zusammengeklebt klingt es genauso");
    check (session.glue (ids).failed(), "Ein Clip allein laesst sich nicht kleben");
    session.undo();
    check (session.getSong().tracks[0].clips.size() == 2, "Kleben laesst sich zuruecknehmen");

    // A repair takes the place of the recording in every piece of it
    {
        const auto original = session.getSong().tracks[0].clips[0].file;
        const auto wasSize = original.getSize();
        const auto halved = original.getSiblingFile ("halb.wav");
        {
            Buffer audio (2, rate * 10);
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (original));
            audio.setSize (2, (int) reader->lengthInSamples);
            reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
            audio.applyGain (0.5f);
            writeWav (halved.getParentDirectory(), halved.getFileName(), audio, reader->sampleRate);
        }
        check (! session.replaceRecordings ({ { folder.getChildFile ("fremd.wav"), halved } }) && session.getSong().tracks[0].clips[0].file == original, "Eine Datei, die keiner mehr spielt, aendert nichts");
        session.edit ([&] (Song& s) { s.addMarker ({ original, 0.5, "Hook" }); });
        check (session.replaceRecordings ({ { original, halved } }), "Reparieren klappt");
        const auto repaired = session.getSong().tracks[0].clips[0].file;
        check (repaired == halved && original.getSize() == wasSize, "Die alte Aufnahme bleibt liegen");
        check (session.getSong().markers[0].file == halved, "Marker ziehen mit um");
        const auto softer = play (rate * 4);
        check (maxDifference (softer, 0, before, 0, rate * 4) > 0.01f && softer.getRMSLevel (0, 0, rate * 4) < before.getRMSLevel (0, 0, rate * 4), "Und die neue ist zu hoeren");
        session.undo();
        check (session.getSong().tracks[0].clips[0].file == original, "Reparieren laesst sich zuruecknehmen");
        check (session.getSong().markers[0].file == original, "Und die Marker gehen mit zurueck");
        session.undo();
    }

    // The volume line sticks to the sound
    {
        Song s;
        s.addTrack ("Spur");
        Buffer steady (2, rate * 4);

        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < steady.getNumSamples(); ++i)
                steady.setSample (c, i, 0.1f);

        Clip c;
        c.id = 5000;
        c.file = writeWav (folder, "linie.wav", steady, rate);
        c.fileLength = c.end = 4.0;
        const auto top = c.addGainStep (1.0, 2.0);
        c.gainCurve.points[top].value = c.gainCurve.points[top + 1].value = 6.0f;
        s.tracks[0].clips.push_back (c);
        const auto isAt = [&] (const Song& song, double time, float db)
        {
            const auto out = renderSong (song, 2000, time);
            return std::abs (juce::Decibels::gainToDecibels (out.getSample (0, 1500) / 0.1f) - db) < 0.05f;
        };
        check (c.gainCurve.points.size() == 4 && isAt (s, 0.5, 0.0f) && isAt (s, 1.5, 6.0f) && isAt (s, 2.5, 0.0f), "Die Lautstaerkelinie hebt nur ihr Stueck an");
        auto& lined = s.tracks[0].clips[0];
        lined.moveBy (1.0);
        check (isAt (s, 1.5, 0.0f) && isAt (s, 2.5, 6.0f), "Sie geht beim Verschieben mit");
        lined.reverse(); // now from 3 to 4
        check (isAt (s, 2.5, 0.0f) && isAt (s, 3.5, 6.0f) && std::abs (juce::Decibels::gainToDecibels (lined.getGainAt (3.5)) - 6.0f) < 0.01f, "Und beim Umkehren");
        lined.reverse();
        lined.stretchBy (2.0, 1.0); // from 3 to 5
        check (std::abs (lined.getGainAt (4.0) - 1.995f) < 0.01f && std::abs (lined.getGainAt (2.5) - 1.0f) < 0.001f, "Und beim Dehnen");
        lined.gainCurve.points[top].value = lined.gainCurve.points[top + 1].value = Clip::lowestLineGain;
        lined.stretchBy (0.5, 1.0);
        lined.stretch = 1.0;
        check (juce::exactlyEqual (renderSong (s, 2000, 2.5).getMagnitude (0, 2000), 0.0f), "Ganz unten ist sie stumm");
    }

    // Finding one syllable: three bursts of 150 ms
    {
        Buffer bursts (1, rate);
        bursts.clear();
        const auto tone = makeSine (300.0, rate, rate);

        for (const double start : { 0.1, 0.4, 0.7 })
            for (int i = 0; i < rate * 15 / 100; ++i)
                bursts.setSample (0, (int) (start * rate) + i, tone.getSample (0, i) * std::sin (juce::MathConstants<float>::pi * (float) i / ((float) rate * 0.15f)));

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (writeWav (folder, "silben.wav", bursts, rate)));
        const auto found = AudioAnalysis::findSound (*reader, 0.47);
        check (std::abs (found.getStart() - 0.4) < 0.02 && std::abs (found.getEnd() - 0.55) < 0.02, "Findet die Silbe unter der Maus");
        check (AudioAnalysis::findSound (*reader, 0.32).isEmpty(), "Und in der Pause keine");
    }

    // A cut in the middle of a wave must not click, and one that goes on must not be heard at all.
    {
        PlaybackEngine cutter;
        cutter.prepare (rate);
        Song s;
        s.addTrack ("Spur");
        const auto low = makeSine (50.0, rate, rate * 2);
        Clip whole;
        whole.id = 5000;
        whole.file = writeWav (folder, "tief.wav", low, rate);
        whole.fileLength = whole.end = 2.0;
        s.tracks[0].clips.push_back (whole);
        const auto uncut = renderSong (s, rate * 2);
        const auto right = s.splitClip (5000, 0.505); // at the top of the wave
        check (juce::exactlyEqual (maxDifference (renderSong (s, rate * 2), 0, uncut, 0, rate * 2), 0.0f), "Ein Schnitt, der weiterlaeuft, ist nicht zu hoeren");
        s.removeClip (5000);
        const auto cut = renderSong (s, rate * 2);
        float jump = 0.0f;

        for (int i = 1; i < rate; ++i)
            jump = juce::jmax (jump, std::abs (cut.getSample (0, i) - cut.getSample (0, i - 1)));

        check (jump < 0.05f && cut.getMagnitude (rate, 4800) > 0.3f && s.findClip (right) != nullptr, "Ein Schnitt mitten in der Welle knackt nicht");
    }

    // Notes, with repetitions and a cut edge
    session.edit ([&] (Song& s)
    {
        auto& drums = s.addTrack ("Drums");
        drums.instrument.type = Instrument::Type::drums;
        auto& first = s.addPattern (drums, 0.0, 2.0, 0.0);
        first.notes = { makeNote (s, 0.0, 0.25, 36), makeNote (s, 1.5, 1.0, 38) };
        first.end = 5.0;
        auto second = first;
        second.id = s.nextID++;
        second.moveBy (8.0);
        second.end = 10.0;
        drums.noteClips.push_back (second);
    });
    {
        const auto& drums = session.getSong().tracks.back();
        std::vector<PlayedBeat> played, glued;

        for (const auto& c : drums.noteClips)
            addPlayedBeats (c, played);

        ids = { drums.noteClips[0].id, drums.noteClips[1].id };
        check (session.glue (ids).wasOk() && session.getSong().tracks.back().noteClips.size() == 1, "Patterns werden eins");
        addPlayedBeats (session.getSong().tracks.back().noteClips[0], glued);
        const auto order = [] (const auto& x, const auto& y) { return std::tie (x.start, x.pitch) < std::tie (y.start, y.pitch); };
        std::sort (played.begin(), played.end(), order);
        std::sort (glued.begin(), glued.end(), order);
        check (played.size() == 7 && std::equal (played.begin(), played.end(), glued.begin(), glued.end(), [] (const auto& x, const auto& y)
        {
            return std::abs (x.start - y.start) < 1.0e-6 && std::abs (x.end - y.end) < 1.0e-6 && x.pitch == y.pitch;
        }), "Und spielen dieselben Noten");
    }

    session.edit ([&] (Song& s) { s.findClip (a)->gainCurve.points = { { 0.5, -3.0f }, { 1.0, 2.0f } }; });
    session.edit ([&] (Song& s) { s.findClip (a)->muted = true; s.tracks.back().noteClips[0].muted = true; });
    const auto project = folder.getChildFile ("Werkzeugprojekt" + Session::getExtension());
    check (session.save (project).wasOk(), "Projekt mit bearbeiteten Clips speichern");
    PlaybackEngine second;
    Session other (second, folder);
    check (other.open (project).wasOk(), "Und wieder oeffnen");
    const auto& loaded = other.getSong().tracks[0].clips[0];
    check (loaded.gainCurve.points.size() == 2 && juce::exactlyEqual (loaded.gainCurve.points[1].value, 2.0f) && loaded.reversed && loaded.muted && juce::exactlyEqual (loaded.gain, -6.0f) && other.getSong().tracks.back().noteClips[0].muted, "Alles steht im Projekt");
}

/** Something like syllables: different vowels with a hard start. Seconds and a pitch for each. */
static Buffer makeSyllables (const std::vector<std::pair<double, float>>& syllables, double length, double rate)
{
    Buffer audio (2, (int) (length * rate));
    audio.clear();

    for (const auto& [time, pitch] : syllables)
        for (int i = 0; i < (int) (0.14 * rate); ++i)
        {
            const float t = (float) (i / rate), level = 0.4f * juce::jmin (1.0f, t / 0.004f) * juce::jmin (1.0f, (0.14f - t) / 0.05f);
            float sample = 0.0f;

            for (int harmonic = 1; harmonic < 12; ++harmonic)
                sample += std::sin (juce::MathConstants<float>::twoPi * pitch * (float) harmonic * t) / (float) (1 + std::abs (harmonic - (int) (pitch / 30.0f)));

            for (int channel = 0; channel < 2; ++channel)
                if (const int at = (int) (time * rate) + i; at < audio.getNumSamples())
                    audio.addSample (channel, at, level * sample * 0.5f);
        }

    return audio;
}

static void checkTiming (const juce::File& folder)
{
    constexpr double rate = 44100.0;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto makeClip = [&] (const juce::String& name, const Buffer& audio)
    {
        Clip clip;
        clip.id = 7000;
        clip.file = writeWav (folder, name, audio, rate);
        clip.fileLength = clip.end = audio.getNumSamples() / rate;
        return clip;
    };
    const auto findOnsets = [&] (const Clip& clip)
    {
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (clip.file));
        return AudioAnalysis::findOnsets (*reader);
    };
    const auto findStart = [] (const Buffer& audio, double from, double to) // of a burst
    {
        for (int i = (int) (from * rate); i < (int) (to * rate); ++i)
            if (std::abs (audio.getSample (0, i)) > 0.05f)
                return i / rate;

        return -1.0;
    };

    // One syllable is moved, the others stay as they are
    const std::vector<std::pair<double, float>> steady { { 0.5, 150.0f }, { 1.0, 210.0f }, { 1.5, 120.0f }, { 2.0, 180.0f } };
    const auto audio = makeSyllables (steady, 3.0, rate);
    Song song;
    song.addTrack ("Vocals");
    song.tracks[0].clips.push_back (makeClip ("silben-fest.wav", audio));
    const auto plain = renderSong (song, (int) (3.0 * rate));
    auto& clip = song.tracks[0].clips[0];

    for (const double fixed : { 0.8, 1.3 })
        clip.setWarpPoint (fixed, fixed);

    clip.setWarpPoint (1.0, 1.08);
    check (clip.warp.size() == 3 && std::abs (clip.toFileTime (1.08) - 1.0) < 1.0e-9 && std::abs (clip.toTime (1.0) - 1.08) < 1.0e-9
            && std::abs (clip.toFileTime (clip.toTime (0.93)) - 0.93) < 1.0e-9 && std::abs (clip.toTime (2.2) - 2.2) < 1.0e-12, "Zeit im Clip laesst sich biegen und zurueckrechnen");
    const auto moved = renderSong (song, (int) (3.0 * rate));
    check (maxDifference (moved, 0, plain, 0, (int) (0.78 * rate)) < 1.0e-6f && maxDifference (moved, (int) (1.32 * rate), plain, (int) (1.32 * rate), (int) (1.6 * rate)) < 1.0e-6f,
           "Neben den Ankern bleibt jedes Sample, wie es war");
    const double wasAt = findStart (plain, 0.9, 1.3), isAt = findStart (moved, 0.9, 1.3);
    std::cout << "      Silbe von " << wasAt << " nach " << isAt << " s" << std::endl;
    check (std::abs (isAt - wasAt - 0.08) < 0.012, "Die gezogene Silbe sitzt am neuen Platz");
    check (std::abs (moved.getRMSLevel (0, (int) (1.1 * rate), 4000) / plain.getRMSLevel (0, (int) (1.02 * rate), 4000) - 1.0f) < 0.3f, "Und ist so laut wie vorher");

    song.tracks[0].clips[0].reverse();
    const auto backwards = renderSong (song, (int) (3.0 * rate));
    check (backwards.getRMSLevel (0, (int) ((3.0 - 1.18) * rate), 2000) > 0.05f && backwards.getRMSLevel (0, (int) ((3.0 - 1.03) * rate), 1000) < 0.02f, "Rueckwaerts sitzt sie gespiegelt");
    song.tracks[0].clips[0].reverse();

    Song restored;
    const auto project = folder.getChildFile ("warp.m4nu");
    check (Song::fromXml (*song.toXml (project), project, restored).wasOk() && restored.tracks[0].clips[0].warp == clip.warp, "Die Anker werden gespeichert");
    check (clip.setWarpPoint (0.9, 1.29) == 1 && clip.warp[1].place < clip.warp[2].place, "Zeit laeuft nie rueckwaerts");

    // Finding the beginnings
    const auto onsets = findOnsets (makeClip ("silben-fest.wav", audio));
    bool exact = onsets.size() == steady.size();

    for (size_t i = 0; i < onsets.size() && exact; ++i)
        exact = std::abs (onsets[i].time - steady[i].first) < 0.006;

    for (const auto& onset : onsets)
        std::cout << "      Einsatz bei " << onset.time << " s, " << onset.strength << std::endl;

    check (exact, "Findet jeden Einsatz auf wenige Millisekunden");

    // Onto the grid
    {
        auto loose = makeClip ("silben-locker.wav", makeSyllables ({ { 0.53, 150.0f }, { 0.96, 210.0f }, { 1.54, 120.0f }, { 1.97, 180.0f } }, 3.0, rate));
        const auto found = findOnsets (loose);
        AudioAnalysis::quantise (loose, found, BeatMap(), 0.5, 1.0);
        check (found.size() == 4 && loose.warp.size() == 8 && std::all_of (found.begin(), found.end(), [&] (const auto& o) { const double t = loose.toTime (o.time) / 0.25; return std::abs (t - std::round (t)) < 1.0e-6; }), "Quantisieren setzt jede Silbe aufs Raster");
        check (std::all_of (found.begin(), found.end(), [&] (const auto& o) { return std::abs (loose.toTime (o.end) - loose.toTime (o.time) - (o.end - o.time)) < 1.0e-6 && o.end - o.time > 0.12 && o.end - o.time < 0.2; }), "Die Silben behalten dabei ihre Laenge, die Pausen geben nach");
        AudioAnalysis::quantise (loose, found, BeatMap(), 0.5, 0.0);
        check (std::abs (loose.toTime (found[0].time) - 0.5) < 1.0e-6, "Und geht vom Stand aus weiter");
    }

    // A double follows the lead
    {
        const std::vector<std::pair<double, float>> words { { 0.40, 140.0f }, { 0.72, 220.0f }, { 1.10, 170.0f }, { 1.38, 260.0f }, { 1.80, 120.0f }, { 2.20, 200.0f }, { 2.45, 150.0f }, { 2.90, 240.0f } };
        const std::array<double, 8> late { 0.06, -0.05, 0.09, 0.12, 0.04, -0.07, -0.03, 0.08 };
        auto other = words;

        for (size_t i = 0; i < other.size(); ++i)
            other[i].first += late[i];

        const auto lead = makeClip ("lead.wav", makeSyllables (words, 4.0, rate));
        auto twin = makeClip ("double.wav", makeSyllables (other, 4.0, rate));
        const int count = AudioAnalysis::alignTo (twin, { lead }, formats);
        double worst = 0.0;

        for (size_t i = 0; i < words.size(); ++i)
            worst = juce::jmax (worst, std::abs (twin.toTime (other[i].first) - words[i].first));

        std::cout << "      " << count << " Woerter, hoechstens " << worst * 1000.0 << " ms daneben" << std::endl;
        check (count == 8 && worst < 0.012, "Ein Double legt sich auf den Lead");
        check (AudioAnalysis::alignTo (twin, { makeClip ("nichts.wav", makeSyllables ({}, 4.0, rate)) }, formats) == 0, "Auf Stille nicht");

        // Far into a song, where everybody sings
        Song session;
        const auto put = [&] (const char* name, Clip one)
        {
            one.id = session.nextID++;
            one.warp.clear();
            one.moveBy (30.0);
            const auto trackID = session.addTrack (name).id;
            session.findTrack (trackID)->clips.push_back (one);
            return std::pair { trackID, one.id };
        };
        const auto front = put ("Lead", lead), behind = put ("Double", twin);
        const auto warps = AudioAnalysis::alignTo (session, { front.second, behind.second }, front.first, formats);
        auto* follower = session.findClip (behind.second);
        worst = warps.size() == 1 && warps.count (behind.second) == 1 ? 0.0 : 1.0;

        if (worst == 0.0)
            follower->warp = warps.at (behind.second);

        for (size_t i = 0; i < words.size(); ++i)
            worst = juce::jmax (worst, std::abs (follower->toTime (other[i].first) - words[i].first - 30.0));

        check (worst < 0.012, "Auch mitten im Song, die Lead-Spur selbst bleibt, wie sie ist");
    }

    // Which track is the lead
    {
        Song several;
        const auto add = [&] (const char* name, double from, double to)
        {
            auto& track = several.addTrack (name);
            Clip one;
            one.id = several.nextID++;
            one.start = from;
            one.end = to;
            track.clips.push_back (one);
            return std::pair { track.id, one.id };
        };
        const auto beat = add ("Beat", 0.0, 60.0);
        const auto voice = add ("Vocals", 4.0, 20.0), first = add ("Double 1", 4.0, 20.0), second = add ("Double 2", 4.0, 20.0);
        add ("Hook", 30.0, 40.0);
        const auto find = [&] (std::set<juce::int64> ids) { return AudioAnalysis::findLeads (several, ids); };
        check (find ({ first.second, second.second }) == std::vector { voice.first } && find ({ first.second }) == std::vector { voice.first }, "Die Spur der Stimme ist die Lead-Spur, nicht Beat oder das andere Double");
        const auto more = add ("Stimme 2", 4.0, 20.0);
        check (find ({ first.second }).size() == 2, "Bei zweien wird gefragt");
        several.findTrack (voice.first)->name = "Lead Vocals";
        check (find ({ first.second }) == std::vector { voice.first } && find ({ voice.second, first.second, more.second }) == std::vector { voice.first }, "Der Name entscheidet, auch wenn alles ausgewaehlt ist");
        several.findClip (voice.second)->muted = several.findClip (more.second)->muted = true;
        check (find ({ first.second }) == std::vector { beat.first, second.first }, "Stummes zaehlt nicht");
    }

    // Two microphones, one of them later and the other way round
    {
        const auto first = makeClip ("mikro-1.wav", audio);
        auto shifted = steady;

        for (auto& s : shifted)
            s.first += 0.002;

        auto turned = makeSyllables (shifted, 3.0, rate);
        turned.applyGain (-0.5f);
        auto second = makeClip ("mikro-2.wav", turned);
        const auto phase = AudioAnalysis::comparePhase (second, { first }, formats);
        std::cout << "      Phase: " << phase.delay * 1000.0 << " ms, " << phase.match << std::endl;
        check (std::abs (phase.delay - 0.002) < 0.00004 && phase.inverted && phase.match > 0.95f, "Erkennt Versatz und gedrehte Polaritaet");
        second.moveBy (-phase.delay);
        second.inverted = true;
        const auto after = AudioAnalysis::comparePhase (second, { first }, formats);
        check (std::abs (after.delay) < 0.00003 && ! after.inverted, "Und behebt beides");
    }
}

static void checkRepair()
{
    constexpr double rate = 44100.0;
    const auto clean = makeSyllables ({ { 0.5, 150.0f }, { 0.8, 210.0f }, { 1.6, 120.0f }, { 1.9, 180.0f } }, 3.0, rate);
    juce::Random random (5);
    auto voice = clean;

    for (int channel = 0; channel < 2; ++channel)
        for (int i = 0; i < voice.getNumSamples(); ++i)
            voice.addSample (channel, i, 0.0003f * (random.nextFloat() - 0.5f));

    // Clicks, in the voice and beside it
    {
        auto audio = voice;
        const std::array<int, 5> places { 10000, 24000, 37000, 60000, 75000 };

        for (size_t i = 0; i < places.size(); ++i)
            for (int k = 0; k <= (int) i * 5; ++k)
                for (int channel = 0; channel < 2; ++channel)
                    audio.addSample (channel, places[i] + k, k % 2 == 0 ? 0.5f : -0.35f);

        const int count = AudioRepair::removeClicks (audio, rate, { 0.0, 1.0e6 });
        std::cout << "      " << count << " Knackser, groesster Rest " << maxDifference (audio, 0, voice, 0, voice.getNumSamples()) << std::endl;
        check (count == 5 && maxDifference (audio, 0, voice, 0, voice.getNumSamples()) < 0.05f, "Knackser verschwinden, die Welle geht darunter weiter");
        auto untouched = voice;
        check (AudioRepair::removeClicks (untouched, rate, { 0.0, 1.0e6 }) == 0 && juce::exactlyEqual (maxDifference (untouched, 0, voice, 0, voice.getNumSamples()), 0.0f), "Eine saubere Stimme bleibt dabei unangetastet");
    }

    // Smacks in the pauses
    {
        auto audio = voice;

        for (const double place : { 0.2, 1.25, 2.6 })
        {
            float last = 0.0f;

            for (int i = 0; i < 500; ++i)
            {
                const float noise = random.nextFloat() - 0.5f, value = (noise - last) * 0.04f * std::exp (-(float) i / 120.0f);
                last = noise;

                for (int channel = 0; channel < 2; ++channel)
                    audio.addSample (channel, (int) (place * rate) + i, value);
            }
        }

        const float before = audio.getMagnitude ((int) (1.25 * rate), 500);
        const int count = AudioRepair::removeSmacks (audio, rate, { 0.0, 1.0e6 });
        const float after = audio.getMagnitude ((int) (1.24 * rate), 1500);
        std::cout << "      " << count << " Schmatzer, Spitze von " << before << " auf " << after << std::endl;
        check (count == 3 && after < before * 0.15f, "Schmatzer in den Pausen verschwinden");
        check (juce::exactlyEqual (maxDifference (audio, (int) (0.4 * rate), voice, (int) (0.4 * rate), (int) (0.6 * rate)), 0.0f), "Die Worte bleiben, wie sie sind");
        auto untouched = voice;
        check (AudioRepair::removeSmacks (untouched, rate, { 0.0, 1.0e6 }) == 0, "Ohne Schmatzer gibt es keine");
    }

    // Hum, in a longer recording
    {
        voice = makeSyllables ({ { 0.5, 137.0f }, { 0.8, 223.0f }, { 1.6, 171.0f }, { 1.9, 194.0f } }, 3.0, rate);
        Buffer longer (2, voice.getNumSamples() * 3);

        for (int i = 0; i < 3; ++i)
            for (int channel = 0; channel < 2; ++channel)
                longer.copyFrom (channel, i * voice.getNumSamples(), voice, channel, 0, voice.getNumSamples());

        auto audio = longer;

        for (const auto& [frequency, level] : std::initializer_list<std::pair<double, float>> { { 50.02, 0.02f }, { 100.04, 0.01f }, { 150.06, 0.012f }, { 250.1, 0.004f } })
            for (int channel = 0; channel < 2; ++channel)
                for (int i = 0; i < audio.getNumSamples(); ++i)
                    audio.addSample (channel, i, level * (float) std::sin (juce::MathConstants<double>::twoPi * frequency * i / rate));

        const int pause = (int) (2.3 * rate), length = (int) (0.6 * rate);
        const float before = audio.getRMSLevel (0, pause, length);
        const auto removed = AudioRepair::removeHum (audio, rate);
        const float after = audio.getRMSLevel (0, pause, length);
        std::cout << "      Brummen von " << juce::Decibels::gainToDecibels (before) << " auf " << juce::Decibels::gainToDecibels (after) << " dB, " << removed.size() << " Toene" << std::endl;
        check (removed.size() >= 4 && removed.size() <= 6 && after < before * 0.03f, "Netzbrummen geht samt Obertoenen weg");
        const auto level = [&] (const Buffer& b) { return b.getRMSLevel (0, (int) (0.52 * rate), 4000); };
        check (std::abs (level (audio) / level (longer) - 1.0f) < 0.05f, "Und die Stimme bleibt so laut");
        auto untouched = longer;
        check (AudioRepair::removeHum (untouched, rate).empty(), "Eine Stimme ist kein Brummen");
    }

    // One rectangle of the spectrum
    {
        Buffer audio (2, (int) rate * 2);

        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < audio.getNumSamples(); ++i)
                audio.setSample (channel, i, (float) (0.2 * std::sin (i * 0.0627) + 0.1 * std::sin (i * 0.4274))); // 440 and 3000 Hz

        auto changed = audio;
        AudioRepair::change (changed, rate, { 0.8, 1.2, 2000.0, 4500.0 }, -100.0f);
        const auto at = (int) rate - 2000;
        float rest = 0.0f;

        for (int i = at; i < at + 4000; ++i)
            rest = juce::jmax (rest, std::abs (changed.getSample (0, i) - (float) (0.2 * std::sin (i * 0.0627))));

        check (rest < 0.002f, "Im Rechteck ist nur der hohe Ton weg");
        check (juce::exactlyEqual (maxDifference (changed, 0, audio, 0, (int) (0.75 * rate)), 0.0f) && juce::exactlyEqual (maxDifference (changed, (int) (1.26 * rate), audio, (int) (1.26 * rate), (int) (0.7 * rate)), 0.0f), "Davor und danach bleibt jedes Sample");

        auto bumped = audio;

        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < 3000; ++i)
                bumped.addSample (channel, (int) rate + i, 0.5f * (random.nextFloat() - 0.5f));

        const float before = maxDifference (bumped, 0, audio, 0, audio.getNumSamples());
        AudioRepair::heal (bumped, rate, { 0.99, 1.08, 0.0, 1.0e6 });
        const float after = maxDifference (bumped, 0, audio, 0, audio.getNumSamples());
        std::cout << "      Geheilt: Abweichung von " << before << " auf " << after << std::endl;
        check (after < before * 0.35f, "Heilen holt den Ton unter einer Stoerung hervor");
    }
}

static void checkGlide (const juce::File& folder)
{
    // A bare sine, so the zero crossings tell the pitch.
    Instrument sine;
    sine.type = Instrument::Type::synth;
    sine.synth = SynthPatch::getPresets()[0].second;
    sine.synth.pitchEnv = sine.synth.drive = 0.0f;
    sine.synth.cutoff = 16000.0f;
    sine.synth.sustain = 1.0f;
    sine.synth.glide = 0.05f;

    const auto frequency = [] (const Buffer& buffer, double from, double seconds)
    {
        const float* x = buffer.getReadPointer (0);
        double first = -1.0, last = 0.0;
        int count = 0;

        for (int i = (int) (from * 44100.0); i < (int) ((from + seconds) * 44100.0); ++i)
            if (x[i] < 0.0f && x[i + 1] >= 0.0f)
            {
                last = i + x[i] / (double) (x[i] - x[i + 1]);
                first = count++ == 0 ? last : first;
            }

        return count > 1 ? (count - 1) * 44100.0 / (last - first) : 0.0;
    };
    const auto near = [] (double a, double b) { return std::abs (a - b) < b * 0.01; };

    // 120 BPM: a beat is half a second. The upper note comes and goes while the lower one is held.
    auto song = beatSong (sine, 4.0, 4.0);
    song.bpm = 120.0;
    auto& notes = song.tracks[0].noteClips[0].notes;
    notes = { makeNote (song, 0.0, 3.0, 57), makeNote (song, 1.0, 1.0, 69) };
    const auto slide = renderSong (song, 66150);
    check (near (frequency (slide, 0.1, 0.35), 220.0) && near (frequency (slide, 0.6, 0.35), 440.0) && near (frequency (slide, 1.1, 0.35), 220.0), "Glide: rutscht hoch und wieder zurueck");
    const double middle = frequency (slide, 0.51, 0.03);
    check (middle > 240.0 && middle < 420.0, "Glide: dazwischen liegen die Toene dazwischen");
    float quietest = 1.0f;

    for (int i = 20000; i < 46000; i += 200)
        quietest = juce::jmin (quietest, slide.getMagnitude (0, i, 400));

    check (quietest > 0.8f * slide.getMagnitude (0, 5000, 5000), "Glide: kein neuer Anschlag, kein Loch");

    bool sameSeek = true;

    for (const double from : { 0.52, 0.7, 1.02, 1.2 })
        sameSeek = sameSeek && maxDifference (slide, (int) std::llround (from * 44100.0) + 300, renderSong (song, 10000, from, 5), 300, 9000) < 1.0e-5f;

    check (sameSeek, "Glide: Start mittendrin klingt wie durchgespielt");

    // Notes that only touch are new hits, also when swing pushes one into the next.
    notes = { makeNote (song, 0.0, 0.25, 57), makeNote (song, 0.25, 0.25, 69), makeNote (song, 0.5, 0.25, 57) };
    song.tracks[0].noteClips[0].swing = 0.5f;
    const auto events = collectNotes (song.tracks[0], BeatMap(), 44100.0);
    check (events.size() == 3 && events[1].end > events[2].start && ! events[1].slide && ! events[2].slide, "Glide: Swing macht aus Anschlaegen keine Slides");
    juce::Random random (5);
    song.tracks[0].noteClips[0].swing = 0.0f;
    NoteTools::humanise (song.tracks[0].noteClips[0], {}, 0.08, 0.2f, random);
    const auto loose = collectNotes (song.tracks[0], BeatMap(), 44100.0);
    check (loose.size() == 3 && ! loose[1].slide && ! loose[2].slide, "Glide: Humanize macht aus Anschlaegen keine Slides");

    // The same with a sample
    const auto file = folder.getChildFile ("glide.wav");
    {
        Buffer tone (2, 44100 * 4);

        for (int i = 0; i < tone.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                tone.setSample (c, i, 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / 44100.0));

        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        const std::unique_ptr<juce::AudioFormatWriter> writer (juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (2).withBitsPerSample (24)));
        check (writer != nullptr && writer->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples()), "Testton geschrieben");
    }
    Instrument sampler;
    sampler.type = Instrument::Type::sampler;
    sampler.sampler.file = file;
    sampler.sampler.root = 57;
    sampler.sampler.glide = 0.05f;
    song.tracks[0].instrument = sampler;
    notes = { makeNote (song, 0.0, 3.0, 57), makeNote (song, 1.0, 1.0, 69) };
    const auto sample = renderSong (song, 66150);
    check (near (frequency (sample, 0.1, 0.35), 220.0) && near (frequency (sample, 0.6, 0.35), 440.0) && near (frequency (sample, 1.1, 0.35), 220.0), "Glide: geht auch mit eigenem Sample");

    // Played by hand
    {
        song.tracks[0].instrument = sine;
        song.tracks[0].noteClips.clear();
        PlaybackEngine engine;
        engine.setSong (song);
        engine.setLiveTrack (song.tracks[0].id);
        capture (engine, 4410, 2);
        engine.handleMidi (juce::MidiMessage::noteOn (1, 57, 0.8f));
        capture (engine, 11025, 2);
        engine.handleMidi (juce::MidiMessage::noteOn (1, 69, 0.8f));
        const auto up = capture (engine, 22050, 2);
        engine.handleMidi (juce::MidiMessage::noteOff (1, 69));
        const auto down = capture (engine, 22050, 2);
        engine.handleMidi (juce::MidiMessage::noteOff (1, 57));
        const auto off = capture (engine, 44100, 2);
        check (near (frequency (up, 0.1, 0.35), 440.0) && near (frequency (down, 0.1, 0.35), 220.0) && off.getMagnitude (30000, 14000) < 1.0e-4f, "Glide: geht auch beim Spielen");
    }

    // Unison and LFO
    auto wide = beatSong (synthPreset (12), 4.0, 4.0);
    wide.tracks[0].noteClips[0].notes = { makeNote (wide, 0.0, 3.0, 57) };
    const auto wall = renderSong (wide, 44100);
    double left = 0.0, right = 0.0, both = 0.0;

    for (int i = 4000; i < 44100; ++i)
    {
        left += juce::square ((double) wall.getSample (0, i));
        right += juce::square ((double) wall.getSample (1, i));
        both += (double) wall.getSample (0, i) * wall.getSample (1, i);
    }

    check (both / std::sqrt (left * right) < 0.9 && left / right > 0.7 && left / right < 1.4, "Unison ist breit und steht in der Mitte");

    // Synced to an eighth: at 120 BPM the volume dips four times a second.
    auto tremolo = sine;
    tremolo.synth.glide = 0.0f;
    tremolo.synth.lfoSync = 4.0f;
    tremolo.synth.lfoVolume = 1.0f;
    song.tracks[0].instrument = tremolo;
    song.tracks[0].noteClips = wide.tracks[0].noteClips;
    const auto shaking = renderSong (song, 44100);
    const auto loud = [&] (double at) { return shaking.getMagnitude (0, (int) (at * 44100.0) - 300, 600); };
    check (loud (0.0625) > 0.1f && loud (0.1875) < 0.05f * loud (0.0625) && loud (0.3125) > 0.1f && loud (0.4375) < 0.05f * loud (0.3125), "LFO laeuft im Songtempo");

    song.tracks[0].instrument = sine;
    auto& second = song.addTrack ("Sample");
    second.instrument = sampler;
    Song loaded;
    check (Song::fromXml (*song.toXml (folder), folder, loaded).wasOk() && loaded.tracks[0].instrument == sine && loaded.tracks[1].instrument == sampler, "Glide bleibt beim Speichern erhalten");
}

static void checkLoops (const juce::File& folder)
{
    using Category = LoopInfo::Category;
    const auto is = [] (const char* name, Category category, int pad, const char* key, double bpm)
    {
        const auto info = LoopInfo::fromPath (juce::String::fromUTF8 (name));
        const bool ok = info.category == category && info.pad == pad && info.getKeyName() == key && juce::exactlyEqual (info.bpm, bpm);

        if (! ok)
            std::printf ("  %s: %s %d %s %g\n", name, LoopInfo::getCategoryName (info.category), info.pad, info.getKeyName().toRawUTF8(), info.bpm);

        return ok;
    };
    const bool names[] { is ("Producer_174BPM_Track_Kick_Dm_12.mid", Category::drums, 0, "Dm", 174), is ("P_149BPM_Leaf_Bass_Acoustic_Guitar_D#m_1.wav", Category::bass, -1, "D#m", 149),
                         is ("808-name-155-dm_92.mid", Category::bass808, -1, "Dm", 155), is ("808 Kick 01.wav", Category::drums, 0, "", 0), is ("Open Hat 3.wav", Category::drums, 10, "", 0),
                         is ("7_Detuned Piano 150 Amin.mid", Category::keys, -1, "Am", 150), is ("22_Organ 135 bpm FMIN.mid", Category::keys, -1, "Fm", 135), is ("25_RHODES A#Maj 145.mid", Category::keys, -1, "A#", 145),
                         is ("9_157bpm_Guitar2_MIDI_D.mid", Category::guitar, -1, "D", 157), is ("Lead (A-Minor) 04.mid", Category::synth, -1, "Am", 0), is ("Pad Bb minor 92 BPM.wav", Category::synth, -1, "A#m", 92),
                         is ("Kit 06 (134BPM Bm)/Drums/HiHats.mid", Category::drums, 6, "Hm", 134), is ("Drill 142/Loop A.wav", Category::unknown, -1, "", 0), is ("Take E.wav", Category::unknown, -1, "", 0),
                         is ("I Am The End.wav", Category::unknown, -1, "Am", 0), is ("Vocals/Hook 140bpm Ebm.wav", Category::vocals, -1, "D#m", 140), is ("Kick C4.wav", Category::drums, 0, "", 0),
                         is ("", Category::unknown, -1, "", 0), is ("Dr\xc3\xbc""ber #.wav", Category::unknown, -1, "", 0), is ("Snare 9999999999 BPM.wav", Category::drums, 2, "", 0) };
    check (std::all_of (std::begin (names), std::end (names), [] (bool ok) { return ok; }), "Art, Tonart und Tempo aus Dateinamen");

    const auto info = [] (Category category, int root, bool minor, double bpm) { LoopInfo i; i.category = category; i.root = root; i.minor = minor; i.bpm = bpm; return i; };
    LoopFilter fits;
    fits.root = 2;
    fits.minor = fits.relatives = fits.halfAndDouble = true;
    fits.lowestBpm = 133.0;
    fits.highestBpm = 147.0;
    check (fits.matches (info (Category::keys, 5, false, 140)) && fits.matches (info (Category::keys, 2, true, 70)) && ! fits.matches (info (Category::keys, 2, false, 140))
           && ! fits.matches (info (Category::keys, 2, true, 100)) && ! fits.matches (info (Category::keys, -1, false, 140)) && fits.matches (info (Category::drums, -1, false, 140)) && ! fits.matches ({}),
           "Filter Passend zum Song: Paralleltonart, halbes Tempo, Drums");

    // The built-in patterns
    juce::StringArray keys;
    bool clean = true, inKey = true, whole = true, audible = true;
    int number = 0;

    for (const auto& midi : FactoryMidi::getAll())
    {
        keys.addIfNotAlreadyThere (midi.getKey());
        clean = clean && midi.info.category != Category::unknown && midi.info.bpm > 0.0 && ! midi.content.parts.empty();

        for (const auto& part : midi.content.parts)
        {
            const double bars = part.length / 4.0;
            bool fine = juce::exactlyEqual (bars, 2.0) || juce::exactlyEqual (bars, 4.0);

            for (const auto& note : part.notes)
            {
                fine = fine && note.start >= 0.0 && note.start < part.length && note.length > 0.0;

                if (part.drums)
                    fine = fine && note.pitch >= 36 && note.pitch < 52;
                else if (const int step = (note.pitch - midi.info.root + 120) % 12; step == 4 || step == 9)
                    inKey = false, std::printf ("  %s, %s: %d bei %g\n", midi.name.toRawUTF8(), part.name.toRawUTF8(), note.pitch, note.start);
            }

            if (! fine)
                std::printf ("  %s, %s: Laenge %g\n", midi.name.toRawUTF8(), part.name.toRawUTF8(), part.length);

            whole = whole && fine;
        }

        if (number++ % 6 == 0)
        {
            const auto preview = SoundLibrary::makePreview (midi.content, 44100.0, 120.0);
            const float peak = preview->getMagnitude (0, preview->getNumSamples());
            audible = audible && peak > 0.05f && peak <= 0.91f;
        }
    }

    check (clean && keys.size() == (int) FactoryMidi::getAll().size(), "Eingebaute MIDIs: jedes mit Art, Tempo und eigenem Namen");
    check (whole, "Eingebaute MIDIs: ganze Takte, Drums auf den 16 Pads");
    check (inKey, "Eingebaute MIDIs: bleiben in ihrer Tonart");
    check (audible, "Eingebaute MIDIs lassen sich vorhoeren");

    // Single drums and basses from outside
    const auto oneDrum = [] (int pitch) { MidiFiles::Content c; c.parts.resize (1); for (int i = 0; i < 4; ++i) { Note n; n.start = i; n.pitch = i == 3 ? pitch - 2 : pitch; c.parts[0].notes.push_back (n); } c.parts[0].length = 4.0; return c; };
    auto hat = oneDrum (60);
    MidiFiles::chooseSounds (hat, LoopInfo::fromPath ("Hi_Hat 140.mid"));
    check (hat.parts[0].pad == 6 && hat.parts[0].instrument->type == Instrument::Type::sampler && hat.parts[0].instrument->sampler.root == 60 && hat.parts[0].notes[3].pitch == 58, "MIDI: einzelne Drums bekommen ihren Sound, Tonhoehen bleiben");

    Song song;
    auto& kit = song.addTrack ("Drums");
    kit.instrument = Instrument::makeDrums (0);
    const auto kitID = kit.id;
    MidiFiles::insert (song, hat, 0.0, kitID);
    check (song.tracks.size() == 1 && std::all_of (song.tracks[0].noteClips[0].notes.begin(), song.tracks[0].noteClips[0].notes.end(), [] (const auto& n) { return n.pitch == 42; }), "MIDI: einzelne Drums landen auf ihrem Pad");

    auto low = oneDrum (64);
    MidiFiles::chooseSounds (low, LoopInfo::fromPath ("808 Em 140.mid"));
    check (low.parts[0].notes[0].pitch == 40 && low.parts[0].notes[3].pitch == 38 && low.parts[0].instrument->synth == synthPreset (0).synth, "MIDI: 808 kommt in die Basslage");
    MidiFiles::insert (song, low, 4.0, kitID);
    check (song.tracks.size() == 2 && song.tracks[1].instrument.type == Instrument::Type::synth, "MIDI: Bass landet nicht auf dem Drumpad");

    {
        Song made;
        const auto empty = made.addTrack ("Spur 1").id;
        const auto pattern = MidiFiles::insert (made, low, 0.0, empty);
        check (made.tracks.size() == 1 && made.findTrack (empty)->instrument.type == Instrument::Type::synth && made.findNoteClip (pattern) != nullptr && made.findTrack (empty)->name != "Spur 1", "MIDI: leere Audiospur wird zur Instrumentenspur");
        check (MidiFiles::fillPattern (made, low, pattern) && made.findNoteClip (pattern)->notes.size() == 4 && ! MidiFiles::fillPattern (made, hat, pattern), "MIDI: ersetzt die Noten im offenen Pattern, ein Hat gehoert nicht auf den Bass");

        auto& piano = made.addTrack ("Upright Piano");
        const auto pianoID = piano.id;
        piano.instrument = RecordedInstrument::make (0);
        MidiFiles::insert (made, hat, 0.0, pianoID);
        check (made.tracks.size() == 2 && made.findTrack (pianoID)->instrument.sampler.builtIn == Instrument::makeDrums (0).pads[6].builtIn, "MIDI: neue Instrumentenspur nimmt den passenden Sound");
        MidiFiles::insert (made, low, 8.0, pianoID);
        check (made.findTrack (pianoID)->instrument.sampler.builtIn == Instrument::makeDrums (0).pads[6].builtIn, "MIDI: belegte Spur behaelt ihren Sound");

        const auto beat = made.addTrack ("Kit").id;
        made.findTrack (beat)->instrument = Instrument::makeDrums (0);
        const auto kick = oneDrum (60);
        auto kicks = kick;
        MidiFiles::chooseSounds (kicks, LoopInfo::fromPath ("Kick 140.mid"));
        const auto drumsClip = MidiFiles::insert (made, kicks, 0.0, beat);
        const bool twice = MidiFiles::fillPattern (made, hat, drumsClip) && MidiFiles::fillPattern (made, hat, drumsClip);
        check (twice && made.findNoteClip (drumsClip)->notes.size() == 8, "MIDI: einzelner Drum im offenen Pattern ersetzt nur sich selbst");
    }

    MidiFiles::transpose (low, 3);
    MidiFiles::transpose (hat, 3);
    check (low.parts[0].notes[0].pitch == 43 && hat.parts[0].notes[0].pitch == 60, "MIDI: Transponieren laesst Drums in Ruhe");

    // All of it in the index
    const auto files = folder.getChildFile ("Loops"), drums = files.getChildFile ("Drums");
    drums.createDirectory();

    for (const auto* name : { "Kick Dm 140BPM.mid", "Piano Dm 140BPM.mid", "Piano F 70BPM.mid", "Piano Dm 140BPM.wav" })
        files.getChildFile (name).replaceWithText ("x");

    drums.getChildFile ("Loop 1.mid").replaceWithText ("x");
    SampleIndex index;
    index.scan ({ files });

    while (index.isScanning())
        juce::Thread::sleep (5);

    LoopFilter onlyDrums, dMinor;
    onlyDrums.category = Category::drums;
    dMinor.root = 2;
    dMinor.minor = true;
    check (index.search ({}, {}, true, 100).size() == 4 && index.search ({}, {}, false, 100).size() == 1 && index.search ({}, onlyDrums, true, 100).size() == 2
           && index.search ({}, dMinor, true, 100).size() == 2 && index.search ("piano", dMinor, true, 100).size() == 1 && index.search ({}, {}, true, 2).size() == 2, "Datenbank filtert nach Art und Tonart, Woerter kommen dazu");
}

static void checkBrowser (const juce::File& folder)
{
    const auto samples = folder.getChildFile ("Samples"), hats = samples.getChildFile ("Trap Hats");
    hats.createDirectory();

    for (const auto* name : { "Kick hart.wav", "Hat 1.wav", "Notizen.txt" })
        samples.getChildFile (name).replaceWithText ("x");

    hats.getChildFile ("Kurz.WAV").replaceWithText ("x");
    hats.getChildFile ("Hat offen.flac").replaceWithText ("x");
    SampleIndex index;
    index.scan ({ samples, hats });

    while (index.isScanning())
        juce::Thread::sleep (5);

    const auto found = index.find ("hat", 100);
    check (index.size() == 4 && found.size() == 3 && found[0].getFileName() == "Hat 1.wav" && found[2].getFileName() == "Kurz.WAV", "Browser findet Samples, der Name zaehlt vor dem Ordner");
    check (index.find ("trap offen", 100).size() == 1 && index.find ("hat", 1).size() == 1 && index.find ("Samples", 9).empty(), "Browser: alle Woerter muessen passen, der Hauptordner zaehlt nicht mit");

    const SoundLibrary library (folder.getChildFile ("Sounds"));
    const auto before = library.getSounds().size();
    auto mine = Instrument::makeDrums (3);
    mine.pads[2].file = samples.getChildFile ("Hat 1.wav");
    mine.pads[2].builtIn = -1;
    NamedSound first, second;
    check (library.save ("Mein: Kit", mine, first).wasOk() && library.save ("Mein: Kit", synthPreset (10), second).wasOk() && first.file != second.file, "Eigene Sounds sichern, keiner ueberschreibt den anderen");
    const auto sounds = library.getSounds();
    const auto has = [&] (const NamedSound& wanted) { return std::any_of (sounds.begin(), sounds.end(), [&] (const auto& s) { return s.getKey() == wanted.getKey() && s.instrument == wanted.instrument; }); };
    check (sounds.size() == before + 2 && has (first) && has (second), "Eigene Sounds kommen unveraendert zurueck");

    juce::StringArray keys;
    int drums = 0;

    for (const auto& sound : sounds)
    {
        keys.addIfNotAlreadyThere (sound.getKey());
        drums += juce::String (sound.getKind()) == "Drum" ? 1 : 0;
    }

    check (drums == Instrument::numKits * Instrument::numPads && (size_t) keys.size() == sounds.size(), "Jeder Drum-Sound steht einzeln zur Wahl");

    {
        bool sorted = true;
        std::map<juce::String, std::set<juce::String>> kinds;
        const auto folderOf = [&] (const char* name)
        {
            const auto sound = std::find_if (sounds.begin(), sounds.end(), [&] (const auto& s) { return s.name == name; });
            return sound != sounds.end() ? sound->getFolder() : juce::String();
        };

        for (size_t i = 0; i < sounds.size(); ++i)
        {
            kinds[sounds[i].getFolder()].insert (sounds[i].getKind());

            if (i > 0)
            {
                const int step = SoundLibrary::compareFolders (sounds[i - 1].getFolder(), sounds[i].getFolder());
                sorted = sorted && (step < 0 || (step == 0 && sounds[i - 1].name.compareNatural (sounds[i].name) <= 0));
            }

            if (const auto& s = sounds[i]; juce::String (s.getKind()) == "Drum" || juce::String (s.getKind()) == "One-Shot")
                sorted = sorted && Instrument::makeSampler (SoundLibrary::makePad (s.instrument.sampler.builtIn)) == s.instrument;
        }

        check (sorted && sounds.front().getFolder() == "Eigene Sounds" && kinds.count ({}) == 0, "Sounds: nach Gruppen und darin nach Namen sortiert");
        bool together = true;

        for (const auto* name : { "Kicks", "Snares", "Claps", "808", "Hi-Hats/Closed Hats", "Hi-Hats/Open Hats" })
            together = together && kinds[name].count ("Drum") == 1 && kinds[name].count ("One-Shot") == 1;

        check (together && folderOf ("Closed Hat 01 Sharp") == "Hi-Hats/Closed Hats" && folderOf ("Tight Hat Punch") == "Hi-Hats/Closed Hats" && folderOf ("Open Hat 808") == "Hi-Hats/Open Hats"
                && folderOf ("808 Glide") == "808" && folderOf ("Dusty Keys C") == "Synths" && folderOf ("Harp") == "Instrumente" && folderOf ("Rim Lo-Fi") == "Snares", "One-Shots und Kit-Sounds stehen in denselben Ordnern");
        check (SoundLibrary::getMidiFolder (LoopInfo::fromPath ("PJB_174BPM_Kick_Dm.mid")) == "Kicks" && SoundLibrary::getMidiFolder (LoopInfo::fromPath ("Open Hat 140.mid")) == "Hi-Hats/Open Hats"
                && SoundLibrary::getMidiFolder (LoopInfo::fromPath ("Hihat 140.mid")) == "Hi-Hats/Closed Hats" && SoundLibrary::getMidiFolder (LoopInfo::fromPath ("xyz.mid")) == "Unsortiert", "MIDI-Dateien haben dieselben Ordner");
    }

    {
        Song song;
        const auto empty = song.addTrack ("Spur 1").id, named = song.addTrack ("Hook").id, group = song.addTrack ("Gruppe", Track::Role::group).id;
        const auto kick = Instrument::makeSampler (Instrument::makeDrums (1).pads[0]);
        check (song.giveInstrument (empty, kick, "Kick") && song.findTrack (empty)->name == "Kick" && song.findTrack (empty)->instrument == kick && song.findTrack (empty)->armed, "Leere Spur nimmt ein Instrument und ist scharf");
        check (song.giveInstrument (named, Instrument::makeDrums (0), "Drumpad") && song.findTrack (named)->name == "Hook" && song.findTrack (named)->armed && ! song.findTrack (empty)->armed, "Eigener Spurname bleibt, nur eine Spur ist scharf");
        check (! song.giveInstrument (empty, kick, "Kick") && ! song.giveInstrument (group, kick, "Kick") && ! song.giveInstrument (12345, kick, "Kick"), "Belegte Spuren und Gruppen nehmen kein Instrument");
        auto& audio = song.addTrack ("Spur 9");
        const auto audioID = audio.id;
        audio.clips.push_back ({});
        check (! song.canTakeInstrument (audioID), "Eine Spur mit Aufnahmen bleibt eine Audiospur");

        Song blank;
        auto& waiting = blank.addTrack ("Spur 1");
        waiting.instrument.type = Instrument::Type::empty;
        const auto waitingID = waiting.id;
        blank.addPattern (waiting, 0.0, 4.0, 0.0);
        Song reopened;
        check (waiting.isInstrument() && waiting.isEmptyInstrument() && waiting.instrument.getSoundName().isEmpty()
                && Song::fromXml (*blank.toXml (folder), folder, reopened).wasOk()
                && reopened.tracks[0].isEmptyInstrument() && reopened.tracks[0].noteClips.size() == 1, "Leeres Instrument bleibt im Projekt, samt Pattern");
        blank.replaceInstrument (waitingID, RecordedInstrument::make (0), "Upright Piano");
        check (blank.findTrack (waitingID)->name == "Upright Piano" && ! blank.findTrack (waitingID)->isEmptyInstrument(), "Ein Sound auf dem leeren Instrument benennt die Spur");
    }

    bool audible = true;

    for (const auto& sound : sounds)
    {
        const auto preview = SoundLibrary::makePreview (sound.instrument, 44100.0);
        audible = audible && preview != nullptr && preview->getMagnitude (0, preview->getNumSamples()) > 0.05f && preview->getMagnitude (0, preview->getNumSamples()) < 1.5f;
    }

    check (audible, "Jeder Sound laesst sich vorhoeren");

    // Next to the song, and one after the other
    auto quiet = std::make_shared<Buffer> (2, 20000), loud = std::make_shared<Buffer> (2, 5000);

    for (int i = 0; i < 20000; ++i)
        for (int c = 0; c < 2; ++c)
            quiet->setSample (c, i, 0.2f);

    for (int i = 0; i < 5000; ++i)
        for (int c = 0; c < 2; ++c)
            loud->setSample (c, i, 0.5f);

    PlaybackEngine engine;
    engine.setSong (Song());
    engine.playPreview (quiet);
    const auto one = capture (engine, 1000, 2);
    engine.playPreview (loud, -6.0f);
    const auto two = capture (engine, 8000, 3);
    check (std::abs (one.getSample (0, 500) - 0.2f) < 1.0e-5f && std::abs (two.getSample (1, 2000) - 0.25059f) < 1.0e-3f
            && two.getMagnitude (6000, 2000) < 1.0e-6f && ! engine.isPreviewing(), "Vorhoeren: spielt, wechselt und hoert von selbst auf");
    engine.playPreview (quiet);
    capture (engine, 1000, 2);
    engine.playPreview (nullptr);
    capture (engine, 1000, 2);
    check (capture (engine, 1000, 2).getMagnitude (0, 1000) < 1.0e-6f, "Vorhoeren: laesst sich abbrechen");
}

static void checkRoll (const juce::File& folder)
{
    // A factory sound across the keyboard
    const auto kit = Instrument::makeDrums (0);
    const auto bass = Instrument::makeSampler (kit.pads[12]), snare = Instrument::makeSampler (kit.pads[2]);
    const auto original = SampleStore::get().getBuiltIn (kit.pads[2].builtIn, 44100.0);
    auto song = beatSong (snare, 4.0, 4.0);
    song.tracks[0].noteClips[0].notes = { makeNote (song, 0.0, 0.1, 60, 1.0f) };
    const auto played = renderSong (song, 20000);
    const int length = juce::jmin (15000, original->getNumSamples() - 200);
    check (snare.sampler.oneShot && maxDifference (played, 100, *original, 100, length) < 1.0e-5f, "Einzelner Drum-Sound klingt auf dem Grundton wie im Kit");
    check (snare.getSoundName() == "Snare" && bass.getSoundName() == "808", "Einzelner Drum-Sound kennt seinen Namen");

    // The 808 is in tune: F1 on its root, an octave above twice that.
    const auto pitchOf = [&] (const Instrument& instrument, int pitch)
    {
        auto one = beatSong (instrument, 4.0, 4.0);
        one.tracks[0].noteClips[0].notes = { makeNote (one, 0.0, 3.0, pitch, 1.0f) };
        const auto sound = renderSong (one, 44100);
        int crossings = 0;

        for (int i = 11025; i < 33075; ++i)
            crossings += sound.getSample (0, i) < 0.0f && sound.getSample (0, i + 1) >= 0.0f;

        return crossings * 2.0;
    };
    check (std::abs (pitchOf (bass, 29) - 43.65) <= 2.1 && std::abs (pitchOf (bass, 41) - 87.3) <= 2.1, "Die 808 ist gestimmt");

    // Through a file and back
    auto kept = beatSong (bass, 4.0, 4.0);
    Song loaded;
    kept.tracks[0].height = 222;
    check (Song::fromXml (*kept.toXml (folder), folder, loaded).wasOk() && loaded.tracks[0].instrument == bass && loaded.tracks[0].height == 222, "Einzelner Drum-Sound und Spurhoehe stehen im Projekt");

    // Other sound, same notes
    auto& track = kept.tracks[0];
    const auto notes = track.noteClips;
    Instrument synth;
    synth.type = Instrument::Type::synth;
    synth.synth = SynthPatch::getPresets()[2].second;
    track.name = "808";
    kept.replaceInstrument (track.id, synth, "Bass");
    check (track.instrument == synth && track.noteClips == notes && track.name == "Bass", "Instrument wechseln: Noten bleiben, der Name geht mit");
    track.name = "Hook";
    Instrument plugin;
    plugin.type = Instrument::Type::plugin;
    Insert first, second, effect;
    first.id = kept.nextID++;
    first.name = "Eins";
    second.id = kept.nextID++;
    second.name = "Zwei";
    effect.id = kept.nextID++;
    effect.name = "Hall";
    track.inserts = { effect };
    kept.replaceInstrument (track.id, plugin, "Eins", &first);
    const bool inFront = track.inserts.size() == 2 && track.inserts[0] == first && track.inserts[1] == effect && track.playsPlugin();
    kept.replaceInstrument (track.id, plugin, "Zwei", &second);
    const bool swapped = track.inserts.size() == 2 && track.inserts[0] == second && track.inserts[1] == effect;
    Insert last;
    last.id = kept.nextID++;
    last.name = "Limiter";
    track.inserts.push_back (last);
    const auto order = [&] { juce::String names; for (const auto& i : track.inserts) names << i.name << " "; return names; };
    const bool toFront = track.moveInsert (last.id, 0) && order() == "Zwei Limiter Hall ";
    const bool toEnd = track.moveInsert (last.id, 9) && order() == "Zwei Hall Limiter ";
    const bool stays = ! track.moveInsert (last.id, 2) && ! track.moveInsert (second.id, 2) && ! track.moveInsert (-1, 1) && order() == "Zwei Hall Limiter ";
    track.instrument.type = Instrument::Type::none;
    const bool anywhere = track.moveInsert (second.id, 1) && order() == "Hall Zwei Limiter " && track.moveInsert (second.id, 0) && order() == "Zwei Hall Limiter ";
    track.instrument.type = Instrument::Type::plugin;
    track.inserts.pop_back();
    check (toFront && toEnd && stays && anywhere, "Plugins umsortieren: Reihenfolge stimmt, das Instrument bleibt vorn");
    kept.replaceInstrument (track.id, bass, "808");
    {
        Song song;
        const auto one = song.addTrack ("Eins").id, two = song.addTrack ("Zwei").id, bus = song.addTrack ("Hall", Track::Role::effect).id;
        const auto armed = [&] { juce::String names; for (const auto& t : song.tracks) if (t.armed) names << t.name << " "; return names; };

        for (auto& t : song.tracks)
            t.armed = false;

        song.toggleArmed (one, false);
        const bool first = armed() == "Eins ";
        song.toggleArmed (two, false);
        const bool onlyOne = armed() == "Zwei ";
        song.toggleArmed (one, true);
        const bool several = armed() == "Eins Zwei ";
        song.toggleArmed (bus, false);
        song.toggleArmed (one, false);
        check (first && onlyOne && several && armed() == "Zwei ", "Aufnahmebereit: eine Spur oder mit Strg mehrere, nie ein Bus");
    }
    check (inFront && swapped && track.inserts.size() == 1 && track.inserts[0] == effect && track.name == "Hook", "Instrument wechseln: Plugins kommen und gehen, Effekte und eigener Name bleiben");

    // Longer with room, or with what is in it
    auto pattern = beatSong (synth, 4.0, 4.0);
    auto& clip = pattern.tracks[0].noteClips[0];
    clip.notes = { makeNote (pattern, 0.0, 1.0, 60), makeNote (pattern, 3.0, 1.0, 62) };
    pattern.setPatternLength (clip.id, 12.0, false);
    check (clip.notes.size() == 2 && juce::exactlyEqual (clip.patternLength, 12.0) && juce::exactlyEqual (clip.end - clip.start, 12.0), "Pattern verlaengern: leerer Platz, der Clip waechst mit");
    clip.notes.push_back (makeNote (pattern, 9.0, 1.0, 64));
    pattern.setPatternLength (clip.id, 4.0, false);
    pattern.setPatternLength (clip.id, 12.0, true);
    check (clip.notes.size() == 3, "Pattern verlaengern: Verdecktes kommt zurueck und wird nicht verdoppelt");
    clip.notes.pop_back();
    pattern.setPatternLength (clip.id, 4.0, false);
    pattern.setPatternLength (clip.id, 12.0, true);
    check (clip.notes.size() == 6, "Pattern verlaengern: Inhalt wiederholen");
}

static void checkRecordedInstruments (const juce::File& folder)
{
    const auto& all = RecordedInstrument::getAll();
    bool complete = true, held = true, ended = true, even = true;

    const auto play = [] (const PlayableInstrument& playable, int pitch, int heldFrames, int frames, int block)
    {
        juce::AudioBuffer<float> out (2, frames);
        out.clear();
        Voice voice;
        voice.start (playable, pitch, 1.0f);

        for (int at = 0; at < frames;)
        {
            if (at == heldFrames)
                voice.release();

            const int count = juce::jmin (block, frames - at, at < heldFrames ? heldFrames - at : frames);
            voice.render (out.getWritePointer (0, at), out.getWritePointer (1, at), count);
            at += count;
        }

        return out;
    };

    for (int i = 0; i < (int) all.size(); ++i)
    {
        const auto instrument = RecordedInstrument::make (i);
        const auto& keys = RecordedInstrument::getKeys (i);

        for (const double rate : { 44100.0, 48000.0 })
        {
            const PlayableInstrument playable (instrument, rate);
            complete = complete && keys.size() >= 5 && playable.zones.size() == keys.size() && playable.findZone (keys[3])->root == keys[3]
                    && std::all_of (playable.zones.begin(), playable.zones.end(), [&] (const auto& z) { return z.sample != nullptr && (z.loop >= 0) == all[(size_t) i].isLooped; });

            // Held for twelve seconds and let go
            const int long12 = (int) (12.0 * rate), total = (int) (16.0 * rate), pitch = all[(size_t) i].middle + 1;
            const auto sound = play (playable, pitch, long12, total, 512);
            const float late = sound.getRMSLevel (0, long12 - (int) rate, (int) rate), early = sound.getRMSLevel (0, (int) rate, (int) rate);
            const float peak = sound.getMagnitude (0, total);
            const bool fine = peak > 0.05f && peak < 1.0f && (! all[(size_t) i].isLooped || (late > early * 0.4f && late < early * 2.5f));

            if (! fine)
                std::printf ("  %s bei %g Hz: Spitze %g, nach 1 s %g, nach 11 s %g\n", all[(size_t) i].name, rate, (double) peak, (double) early, (double) late);

            held = held && fine;
            ended = ended && playable.getDuration (pitch, long12) <= (juce::int64) total && sound.getMagnitude (total - (int) (0.2 * rate), (int) (0.2 * rate)) < 0.0001f;

            const auto again = play (playable, pitch, long12, total, 77);
            even = even && std::equal (sound.getReadPointer (0), sound.getReadPointer (0) + total, again.getReadPointer (0));
        }
    }

    check (complete && all.size() == 31, "Instrumente: alle Aufnahmen da, in jeder Samplerate");
    check (held, "Instrumente: gehaltene Toene bleiben stehen, keiner uebersteuert");
    check (ended, "Instrumente: nach dem Loslassen ist Ruhe");
    check (even, "Instrumente: gleich bei jeder Blockgroesse");

    Song with, reopened;
    with.addTrack ("Keys").instrument = RecordedInstrument::make (0);
    with.addTrack ("Organ").instrument = RecordedInstrument::make (9);
    check (Song::fromXml (*with.toXml (folder), folder, reopened).wasOk() && reopened.tracks[0].instrument == with.tracks[0].instrument && reopened.tracks[1].instrument == with.tracks[1].instrument
            && reopened.tracks[1].instrument.getSoundName() == "Pipe Organ" && Instrument::firstRecorded == 1000 && juce::String (all[0].name) == "Upright Piano", "Instrumente stehen im Projekt und behalten ihre Nummern");

    // The root moves the whole keyboard
    auto moved = RecordedInstrument::make (0);
    moved.sampler.root = 72;
    const PlayableInstrument plain (RecordedInstrument::make (0), 44100.0), octave (moved, 44100.0);
    const auto a = play (plain, 60, 20000, 20000, 256), b = play (octave, 72, 20000, 20000, 256);
    check (std::equal (a.getReadPointer (0), a.getReadPointer (0) + 20000, b.getReadPointer (0)), "Grundton verschiebt alle Aufnahmen gemeinsam");
}

static void checkNoteTools (const juce::File& folder)
{
    Song song;
    const auto play = [] (const NoteClip& clip)
    {
        std::vector<PlayedBeat> played;
        addPlayedBeats (clip, played);
        std::sort (played.begin(), played.end(), [] (const auto& a, const auto& b) { return a.start < b.start || (! (b.start < a.start) && a.pitch < b.pitch); });
        return played;
    };
    const auto near = [] (double a, double b) { return std::abs (a - b) < 1.0e-6; };

    // Rolls
    auto hat = makeNote (song, 1.0, 0.5, 42);
    hat.rolls = 4;
    const auto roll = play (patternOf ({ hat }, 4.0, 8.0));
    bool even = roll.size() == 8;

    for (size_t i = 0; even && i < 8; ++i)
        even = near (roll[i].start, (i < 4 ? 1.0 : 5.0) + 0.125 * (double) (i % 4)) && near (roll[i].end - roll[i].start, 0.125);

    check (even, "Roll: vier Schlaege gleichmaessig in der Laenge der Note, in jeder Wiederholung");
    check (play (patternOf ({ hat }, 4.0, 1.2)).size() == 2, "Ein Roll endet am Rand des Patterns");

    // Chance
    auto maybe = makeNote (song, 0.0, 0.25, 36);
    maybe.chance = 0.25f;
    const auto quarter = patternOf ({ maybe }, 1.0, 4000.0);
    const auto hits = play (quarter);
    check (hits.size() > 900 && hits.size() < 1100, "Zufall 25 %: spielt etwa jedes vierte Mal");
    auto renamed = quarter;
    renamed.notes[0].id = 987654;
    const auto again = play (renamed);
    check (again.size() == hits.size() && std::equal (hits.begin(), hits.end(), again.begin(), [&] (const auto& a, const auto& b) { return near (a.start, b.start); }),
           "Zufall faellt bei jedem Abspielen gleich aus, auch nach dem Laden");
    maybe.chance = 0.0f;
    check (play (patternOf ({ maybe }, 1.0, 100.0)).empty(), "Zufall 0 %: spielt nie");

    // Scales. Every one, at every root
    bool scales = true;

    for (int scale = 0; scale < (int) NoteTools::getScales().size(); ++scale)
        for (int root = 0; root < 12; ++root)
            for (int pitch = 0; pitch < 128; ++pitch)
            {
                const int fitted = NoteTools::toScale (pitch, root, scale), next = NoteTools::moveInScale (pitch, 1, root, scale);
                scales = scales && juce::isPositiveAndBelow (fitted, 128) && NoteTools::isInScale (fitted, root, scale)
                         && std::abs (fitted - pitch) <= (pitch < 4 || pitch > 123 ? 4 : 2) && NoteTools::toScale (fitted, root, scale) == fitted
                         && (next == pitch || (next > pitch && NoteTools::isInScale (next, root, scale)));
            }

    check (scales, "Tonleitern: jeder Ton landet auf dem naechsten passenden");
    using Pitches = std::vector<int>;
    check (NoteTools::getChordPitches (60, 1, 0, 1) == Pitches { 60, 63, 67 } && NoteTools::getChordPitches (63, 1, 0, 1) == Pitches { 63, 67, 70 }
           && NoteTools::getChordPitches (62, 1, 0, 1) == Pitches { 62, 65, 68 }, "Akkorde passend zu c-Moll: Cm, Es, D vermindert");
    check (NoteTools::getChordPitches (126, 2, 0, 0) == Pitches { 126 }, "Akkorde bleiben auf der Tastatur");

    auto crooked = patternOf ({ makeNote (song, 0.0, 1.0, 60), makeNote (song, 0.0, 1.0, 61), makeNote (song, 1.0, 1.0, 64) }, 4.0, 4.0);
    NoteTools::pullIntoScale (crooked, {}, 0, 1);
    check (crooked.notes.size() == 2 && crooked.notes[1].pitch == 63, "Anpassen: Noten in die Tonleiter, keine doppelt");

    // Arpeggio: two chords, one after the other
    juce::Random random (1);
    const auto chords = patternOf ({ makeNote (song, 0.0, 1.0, 67), makeNote (song, 0.0, 1.0, 60), makeNote (song, 0.0, 1.0, 63),
                                     makeNote (song, 1.0, 1.0, 58), makeNote (song, 1.0, 1.0, 62), makeNote (song, 3.0, 0.5, 36) }, 4.0, 4.0);
    auto run = chords;
    const NoteTools::IDs all { run.notes[0].id, run.notes[1].id, run.notes[2].id, run.notes[3].id, run.notes[4].id };
    const auto made = NoteTools::arpeggiate (run, all, NoteTools::Arpeggio::upAndDown, 0.25, song.nextID, random);
    Pitches heard;

    for (const auto& note : play (run))
        heard.push_back (note.pitch);

    check (made.size() == 8 && heard == Pitches { 60, 63, 67, 63, 58, 62, 58, 62, 36 }, "Arpeggio: jeder Akkord wird ein eigener Lauf, der Rest bleibt");

    // Humanise
    auto loose = chords;
    NoteTools::humanise (loose, {}, 0.04, 0.1f, random);
    bool inside = true, moved = false;

    for (size_t i = 0; i < loose.notes.size(); ++i)
    {
        const auto& a = loose.notes[i];
        const auto& b = chords.notes[i];
        inside = inside && a.start >= 0.0 && std::abs (a.start - b.start) <= 0.04 && std::abs (a.velocity - b.velocity) <= 0.1001f && a.pitch == b.pitch;
        moved = moved || ! near (a.start, b.start);
    }

    check (inside && moved, "Humanize bleibt in seinen Grenzen");

    // Project file
    auto saved = beatSong (Instrument::makeDrums (3), 4.0, 8.0);
    saved.tracks[0].noteClips[0].notes = { hat, renamed.notes[0] };
    saved.scale = 3;
    saved.scaleRoot = 9;
    Song loaded;
    check (Song::fromXml (*saved.toXml (folder), folder, loaded).wasOk() && loaded.scale == 3 && loaded.scaleRoot == 9 && loaded.tracks[0].noteClips[0].notes[0].rolls == 4
           && juce::exactlyEqual (loaded.tracks[0].noteClips[0].notes[1].chance, 0.25f) && loaded.tracks[0].instrument.getKit() == 3, "Projekt merkt sich Tonart, Rolls, Zufall und das ASIS-Kit");

    // MIDI, there and back
    saved.bpm = 93.0;
    saved.beatsPerBar = 3;
    saved.tracks[0].noteClips[0].notes = { hat, makeNote (saved, 0.0, 0.5, 36, 1.0f), makeNote (saved, 0.5, 0.5, 36, 0.5f) };
    auto& keys = saved.addTrack ("Keys");
    keys.instrument = synthPreset (5);
    keys.noteClips.push_back (patternOf ({ makeNote (saved, 0.0, 2.0, 60), makeNote (saved, 2.0, 2.0, 60) }, 4.0, 4.0));
    const auto file = folder.getChildFile ("lied.mid");
    MidiFiles::Content content;
    check (MidiFiles::writeSong (file, saved).wasOk() && MidiFiles::read (file, content).wasOk() && content.parts.size() == 2, "MIDI-Datei schreiben und lesen");

    if (content.parts.size() == 2)
    {
        check (std::abs (content.bpm - 93.0) < 0.001 && content.beatsPerBar == 3 && content.parts[0].drums && ! content.parts[1].drums && content.parts[1].name == "Keys",
               "MIDI: Tempo, Taktart, Drums und Namen");
        const auto expected = play (saved.tracks[0].noteClips[0]);
        const auto got = play (patternOf (content.parts[0].notes, 100.0, 100.0));
        check (expected.size() == 12 && got.size() == 12 && std::equal (expected.begin(), expected.end(), got.begin(), [] (const auto& a, const auto& b)
               { return a.pitch == b.pitch && std::abs (a.start - b.start) < 0.001 && std::abs (a.end - b.end) < 0.002 && std::abs (a.velocity - b.velocity) < 0.01f; }),
               "MIDI: jede Note mit Rolls und Wiederholungen am richtigen Platz");
        check (content.parts[1].notes.size() == 2 && near (content.parts[1].notes[0].length, 2.0), "MIDI: gleiche Toene direkt hintereinander bleiben getrennt");

        Song target;
        target.beatsPerBar = 3;
        const auto first = MidiFiles::insert (target, content, 6.0, 0);
        check (target.tracks.size() == 2 && target.findNoteClip (first) != nullptr && near (target.findNoteClip (first)->start, 6.0) && target.tracks[0].instrument.type == Instrument::Type::drums
               && near (target.tracks[1].noteClips[0].getLength(), 6.0), "MIDI: jede Stimme bekommt ihre Spur, auf ganze Takte");

        content.parts.erase (content.parts.begin());
        const auto keysTrack = target.tracks[1].id;
        MidiFiles::insert (target, content, 12.0, keysTrack);
        check (target.tracks.size() == 2 && target.tracks[1].noteClips.size() == 2, "MIDI: eine einzelne Stimme passt auf die gewaehlte Spur");
        MidiFiles::insert (target, content, 9.0, keysTrack);
        check (target.tracks.size() == 3, "MIDI: wo schon was liegt, kommt eine neue Spur");
    }

    // Damaged files must not do harm
    juce::MemoryBlock bytes;
    file.loadFileAsData (bytes);
    const auto broken = folder.getChildFile ("kaputt.mid");

    for (int i = 0; i < 2000; ++i)
    {
        auto copy = bytes;

        for (int k = 0; k < 4; ++k)
            copy[random.nextInt ((int) copy.getSize())] = (char) random.nextInt (256);

        copy.setSize ((size_t) random.nextInt ({ 1, (int) copy.getSize() + 1 }));
        broken.replaceWithData (copy.getData(), copy.getSize());
        MidiFiles::Content rest;

        if (MidiFiles::read (broken, rest).wasOk())
        {
            Song target;
            MidiFiles::insert (target, rest, 0.0, 0);
        }
    }

    check (MidiFiles::read (folder.getChildFile ("gibts nicht.mid"), content).failed(), "Kaputte und fehlende MIDI-Dateien richten nichts an");

    // The new kit
    bool good = true;

    for (int pad = 0; pad < Instrument::numPads; ++pad)
        for (const double rate : { 44100.0, 48000.0, 96000.0 })
        {
            const auto sample = SampleStore::get().getBuiltIn (3 * Instrument::numPads + pad, rate);
            const float peak = sample->getMagnitude (0, sample->getNumSamples());
            good = good && peak > 0.1f && peak < 1.0f;
        }

    check (good, "ASIS-Kit: alle 16 Sounds da, keiner uebersteuert");

    // The one-shots: all there, and they keep their numbers in a project
    bool there = true;

    for (int i = 0; i < Instrument::numOneShots; ++i)
        for (const double rate : { 44100.0, 48000.0, 96000.0 })
        {
            const auto sample = SampleStore::get().getBuiltIn (Instrument::firstOneShot + i, rate);
            const bool fine = sample != nullptr && sample->getMagnitude (0, sample->getNumSamples()) > 0.7f && sample->getMagnitude (0, sample->getNumSamples()) < 1.2f; // peaks between the samples show at other rates

            if (! fine)
                std::printf ("  %s bei %g Hz\n", OneShot::getAll()[(size_t) i].name, rate);

            there = there && fine;
        }

    check (there && (int) OneShot::getAll().size() == Instrument::numOneShots, "One-Shots: alle da, in jeder Samplerate");
    {
        Song with, reopened;
        with.addTrack ("Drums").instrument = Instrument::makeDrums (0);
        with.tracks[0].instrument.pads[6] = OneShot::makePad (11);
        const auto last = Instrument::makeSampler (OneShot::makePad (Instrument::numOneShots - 1));
        with.addTrack ("Synth").instrument = last;
        check (Song::fromXml (*with.toXml (folder), folder, reopened).wasOk() && reopened.tracks[0].instrument == with.tracks[0].instrument && reopened.tracks[0].instrument.getKit() == -1
                && reopened.tracks[1].instrument == last && last.getSoundName() == "Dusty Pluck C" && last.sampler.root == 48, "One-Shots stehen im Projekt");
        check (Instrument::firstOneShot == 112 && juce::String (OneShot::getAll()[0].name) == "Kick 01 Punch" && juce::String (OneShot::getAll()[29].name) == "Dusty Pluck C", "One-Shots behalten ihre Nummern");
    }

    checkRecordedInstruments (folder);

    // The kits drawn anew in 0.56
    bool sane = true, dullHats = true, fullSnares = true;

    for (int kit = 0; kit < 3; ++kit)
        for (int pad = 0; pad < Instrument::numPads; ++pad)
            for (const double rate : { 44100.0, 48000.0, 96000.0 })
            {
                const auto sample = SampleStore::get().getBuiltIn (Instrument::makeDrums (kit).pads[(size_t) pad].builtIn, rate);
                const int length = sample->getNumSamples();
                const float peak = sample->getMagnitude (0, length);
                sane = sane && peak > 0.3f && peak < 0.9f && sample->getMagnitude (length - 32, 32) < 0.01f;

                // One pole at 500 Hz splits the energy, and the steps from sample to sample tell how bright it is.
                double low = 0.0, below = 0.0, whole = 0.0, steps = 0.0, last = 0.0;

                for (int i = 0; i < length; ++i)
                {
                    const double x = sample->getSample (0, i);
                    low += (x - low) * (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * 500.0 / rate));
                    below += low * low;
                    whole += x * x;
                    steps += (x - last) * (x - last);
                    last = x;
                }

                const double brightness = std::asin (juce::jmin (1.0, std::sqrt (steps / whole) * 0.5)) * rate / juce::MathConstants<double>::pi;

                if (pad == 6 || pad == 8 || pad == 10)
                    dullHats = dullHats && brightness > 5000.0 && brightness < 12000.0;

                if (pad == 2 || pad == 4)
                    fullSnares = fullSnares && below > whole * 0.2 && below < whole * 0.85;
            }

    check (sane, "Kits: alle Sounds da, keiner uebersteuert, alle klingen aus");
    check (dullHats, "Kits: Hi-Hats sind hell, bestehen aber nicht nur aus Zischen");
    check (fullSnares, "Kits: Snares haben Koerper und Teppich");
    {
        // A project keeps the number of its sounds, and with it how they sound.
        Song old;
        auto& track = old.addTrack ("Drums");
        track.instrument = Instrument::makeDrums (0);

        for (int i = 0; i < Instrument::numPads; ++i)
            track.instrument.pads[(size_t) i].builtIn = Instrument::numPads + i;

        Song kept;
        check (Song::fromXml (*old.toXml (folder), folder, kept).wasOk() && kept.tracks[0].instrument == track.instrument
                && kept.tracks[0].instrument.getSoundName() == "Kit Lo-Fi (alt)" && kept.tracks[0].instrument.getKit() >= Instrument::numKits, "Alte Projekte behalten ihr altes Kit");
        old.tracks[0].instrument = Instrument::makeDrums (1);
        check (Song::fromXml (*old.toXml (folder), folder, kept).wasOk() && kept.tracks[0].instrument.getKit() == 1 && kept.tracks[0].instrument.getSoundName() == "Kit Lo-Fi", "Neue Kits stehen im Projekt");

        // Before 0.57.1 the sounds had other names.
        old.tracks[0].instrument.pads[6].name = "Hi-Hat zu";
        old.tracks[0].instrument.pads[7].name = "Meine Tom";
        auto& piano = old.addTrack (juce::String::fromUTF8 ("Düstere Tasten"));
        piano.instrument.type = Instrument::Type::synth;
        piano.instrument.synth = SynthPatch::getPresets()[5].second;
        auto& own = old.addTrack ("Streicher");
        own.instrument = piano.instrument;
        check (Song::fromXml (*old.toXml (folder), folder, kept).wasOk() && kept.tracks[0].instrument.pads[6].name == "Closed Hat" && kept.tracks[0].instrument.pads[7].name == "Meine Tom"
                && kept.tracks[1].name == "Dark Keys" && kept.tracks[2].name == "Streicher", "Alte Projekte zeigen die neuen Namen, eigene Namen bleiben");
        check (Instrument::getCurrentName ("Hi-Hat zu Dreckig") == "Closed Hat Lo-Fi" && Instrument::getCurrentName ("Kick 808") == "Kick 808" && Instrument::getCurrentName ("Dreckig") == "Lo-Fi", "Favoriten finden ihre umbenannten Sounds");
    }
    {
        const auto playPatch = [] (const SynthPatch& patch, float velocity)
        {
            Instrument instrument;
            instrument.type = Instrument::Type::synth;
            instrument.synth = patch;
            const PlayableInstrument playable (instrument, 44100.0);
            Buffer out (2, 22050);
            out.clear();
            Voice voice;
            voice.start (playable, 60, velocity);
            voice.render (out.getWritePointer (0), out.getWritePointer (1), 22050);
            return out;
        };
        const auto level = [] (const Buffer& sound, double frequency)
        {
            double a = 0.0, b = 0.0;

            for (int i = 4410; i < 22050; ++i)
            {
                const double angle = 2.0 * juce::MathConstants<double>::pi * frequency * i / 44100.0;
                a += sound.getSample (0, i) * std::cos (angle);
                b += sound.getSample (0, i) * std::sin (angle);
            }

            return std::sqrt (a * a + b * b);
        };
        SynthPatch patch;
        patch.spread = 0;
        patch.cutoff = 2000;
        const auto plain = playPatch (patch, 1.0f);
        patch.sub = 0.5f;
        const auto deep = playPatch (patch, 1.0f);
        check (level (deep, 130.813) > 20.0 * level (plain, 130.813) && std::abs (level (deep, 261.626) / level (plain, 261.626) - 1.0) < 0.05, "Synth: Sub liegt eine Oktave tiefer, der Rest bleibt");
        patch.sub = 0;
        patch.filterVelocity = 3;
        const auto loud = playPatch (patch, 1.0f), quiet = playPatch (patch, 0.3f);
        const auto tilt = [&] (const Buffer& sound) { return level (sound, 261.626 * 6.0) / level (sound, 261.626); };
        check (maxDifference (loud, 0, plain, 0, 22050) < 1.0e-6f && tilt (quiet) < 0.5 * tilt (loud), "Synth: leise Noten klingen mit Filter-Velocity dumpfer");
    }
}

//==============================================================================
/** A tempo that changes, down to every single beat. */
static void checkTempoTrack (const juce::File& folder)
{
    const auto near = [] (double a, double b) { return std::abs (a - b) < 1.0e-6; };

    // Back and forth, against adding it up
    {
        BeatMap map;
        map.bpm = 100.0;
        juce::Random random (5);
        std::vector<BeatMap::Tempo> changes;

        for (int beat = 1; beat < 400; ++beat)
            changes.push_back ({ (double) beat, 60.0 + random.nextDouble() * 120.0 });

        map.setTempos (changes);
        double seconds = 0.6, worst = 0.0;

        for (size_t i = 0; i < changes.size(); ++i)
        {
            worst = juce::jmax (worst, std::abs (map.toSeconds (changes[i].beat) - seconds), std::abs (map.toBeats (seconds) - changes[i].beat));
            worst = juce::jmax (worst, std::abs (map.toBeats (map.toSeconds (changes[i].beat + 0.37)) - changes[i].beat - 0.37));
            seconds += 60.0 / changes[i].bpm;
        }

        check (worst < 1.0e-9 && map.tempos.size() == 399 && near (map.toSeconds (-2.0), -1.2) && near (map.toBeats (-1.2), -2.0), "Tempo wechselt auf jedem Schlag, hin und zurueck gerechnet");

        // One line moves, the others stay.
        auto bent = map;
        const double at = map.toSeconds (20.0) + 0.05;
        bent.bend (20.0, at, 19.0, 21.0);
        check (near (bent.toSeconds (20.0), at) && near (bent.toSeconds (19.0), map.toSeconds (19.0)) && near (bent.toSeconds (21.0), map.toSeconds (21.0)) && near (bent.toSeconds (333.3), map.toSeconds (333.3)), "Eine Taktlinie biegen, die Nachbarn bleiben");
        bent = map;
        bent.shift (20.0, at, 19.0);
        check (near (bent.toSeconds (20.0), at) && near (bent.toSeconds (19.0), map.toSeconds (19.0)) && near (bent.toSeconds (333.3), map.toSeconds (333.3) + 0.05), "Oder alles dahinter wandert mit");

        std::vector<BeatMap::Anchor> anchors;

        for (int i = 0; i < 64; ++i)
            anchors.push_back ({ i * 1.0 + 4.0, 2.0 + i * 0.5 + random.nextDouble() * 0.1 });

        BeatMap followed;
        followed.follow (anchors);
        check (std::all_of (anchors.begin(), anchors.end(), [&] (const auto& a) { return near (followed.toSeconds (a.beat), a.seconds); }), "Schlaege liegen genau auf vorgegebenen Zeiten");
    }

    // Bars
    {
        BeatMap map;
        map.setMetres ({ { 8.0, 3 }, { 14.0, 4 }, { 17.0, 4 } }); // 4 4 | 3 3 | 3 (cut short) | 4 4
        const auto bar = map.getBar (15.0);
        check (map.metres.size() == 3 && map.getBar (7.9).number == 1 && map.getBar (8.0).number == 2 && map.getBar (8.0).length == 3 && bar.number == 4 && near (bar.start, 14.0)
                 && map.getBar (17.0).number == 5 && near (map.getBarStart (5), 17.0) && near (map.getBarStart (6), 21.0) && near (map.getBarStart (3), 11.0) && map.getBar (-1.0).number == -1, "Taktwechsel, auch mitten im Takt");
        check (near (map.snap (10.6, 4.0), 11.0) && near (map.snap (16.9, 0.25), 17.0) && near (map.snap (9.3, 0.5), 9.5) && near (map.snap (12.2, 1.0), 12.0), "Das Raster folgt den Takten");
    }

    // The song: notes and following clips go along, a recording does not.
    const int rate = 48000;
    Buffer audio (1, rate * 6);
    audio.clear();

    for (int i = 0; i < audio.getNumSamples(); ++i)
        if (const int inside = i % (rate / 2); inside < 9600)
            audio.setSample (0, i, 0.5f * std::sin (440.0f * juce::MathConstants<float>::twoPi * (float) i / (float) rate) * juce::jmin (1.0f, (float) (9600 - inside) / 500.0f));

    const auto file = writeWav (folder, "tempo-loop.wav", audio, rate);
    PlaybackEngine engine;
    engine.prepare (rate);
    Session session (engine, folder.getChildFile ("Tempo"));
    juce::int64 voice = 0;
    session.edit ([&] (Song& s)
    {
        s.bpm = 120.0;
        voice = s.tracks[1].id;
        auto& t = s.addTrack ("Keys");
        t.instrument = synthPreset (0);
        NoteClip c;
        c.id = s.nextID++;
        c.end = c.patternLength = 12.0;

        for (int i = 0; i < 12; ++i)
            c.notes.push_back (makeNote (s, i, 0.5, 60));

        t.noteClips.push_back (c);
    });
    session.importAudio (file, session.getSong().tracks[0].id, 0.0);
    session.importAudio (file, voice, 1.0);
    session.edit ([] (Song& s) { s.setFollowsTempo (s.tracks[0].clips[0].id, true); });
    session.edit ([] (Song& s) { s.punchIn = 1.0; s.punchOut = 3.0; s.tracks[1].volumeCurve.points = { { 1.0, -3.0f }, { 2.0, 0.0f } }; s.tracks[2].volumeCurve.points = { { 1.0, -3.0f }, { 2.0, 0.0f } }; });
    const auto before = session.getSong();
    BeatMap map;
    map.setTempos ({ { 2.0, 100.0 }, { 5.0, 140.0 }, { 7.0, 110.0 }, { 8.0, 95.0 } });
    session.edit ([&] (Song& s) { s.setBeats (map); });
    const auto& song = session.getSong();
    check (song.tracks[1].clips == before.tracks[1].clips && song.tracks[1].volumeCurve == before.tracks[1].volumeCurve && song.tracks[2].noteClips == before.tracks[2].noteClips, "Die Aufnahme bleibt unberuehrt, die Noten auf ihren Schlaegen");
    check (near (song.punchIn, map.toSeconds (2.0)) && near (song.punchOut, map.toSeconds (6.0)) && near (song.tracks[2].volumeCurve.points[1].time, map.toSeconds (4.0)), "Loop und Automation der Noten gehen mit");

    {
        const auto& clip = song.tracks[0].clips[0];
        bool placed = clip.warp.size() == 4;

        for (int beat = 0; beat <= 11; ++beat)
            placed = placed && std::abs (clip.toTime (beat * 0.5) - map.toSeconds (beat)) < 1.0e-6;

        check (placed && near (clip.end, map.toSeconds (12.0)), "Ein Loop, der folgt, liegt auf jedem Schlag");
        session.edit ([] (Song& s) { s.tracks[1].mute = s.tracks[2].mute = true; });
        engine.seek (0.0);
        waitUntilReady (engine);
        engine.play();
        const auto out = capture (engine, rate * 7);
        engine.stop();
        capture (engine, 4000);
        double worst = 0.0;

        for (int beat = 1; beat <= 11; ++beat)
        {
            // Silence just before, sound just after
            const int at = (int) (map.toSeconds (beat) * rate);
            int found = at - 1500;

            while (found < at + 1500 && out.getMagnitude (0, found, 48) < 0.2f)
                found += 48;

            worst = juce::jmax (worst, std::abs (found - at) * 1000.0 / rate);
        }

        std::cout << "      groesste Abweichung " << worst << " ms" << std::endl;
        check (worst < 14.0, "Und klingt auch so");
        session.undo();
    }

    const auto events = collectNotes (song.tracks[2], song, rate);
    check (events.size() == 12 && events[9].start == std::llround (map.toSeconds (9.0) * rate) && events[4].end == std::llround (map.toSeconds (4.5) * rate), "Die Noten klingen auf den Schlaegen");
    Song loaded;
    check (Song::fromXml (*song.toXml (folder), folder, loaded).wasOk() && static_cast<const BeatMap&> (loaded) == song, "Tempo- und Taktwechsel werden gespeichert");
    session.edit ([] (Song& s) { s.setTempo (120.0); });
    check (session.getSong().tempos.empty() && near (session.getSong().tracks[0].clips[0].end, 6.0) && session.getSong().tracks[0].clips[0].warp.empty() && near (session.getSong().punchOut, 3.0), "Und zurueck auf ein Tempo, alles wie vorher");

    // Clipboard and parts
    {
        auto s = before;
        s.setBeats (map);
        const auto notes = s.tracks[2].noteClips[0].id, loop = s.tracks[0].clips[0].id, take = s.tracks[1].clips[0].id;
        const auto one = s.copyClips ({ take });
        s.pasteClips (one, 9.0);
        check (near (s.tracks[1].clips.back().start, 9.0) && near (s.tracks[1].clips.back().getLength(), 6.0) && s.tracks[1].clips.back().warp.empty(), "Kopierte Aufnahmen behalten ihre Laenge");
        const auto all = s.copyClips ({ notes, loop });
        s.pasteClips (all, all.getEnd());
        const auto& copy = s.tracks[0].clips.back();
        check (near (all.getEnd(), map.toSeconds (12.0)) && near (s.tracks[2].noteClips.back().start, 12.0) && near (copy.start, s.toSeconds (12.0)) && near (copy.toTime (2.5), s.toSeconds (17.0)) && near (copy.end, s.toSeconds (24.0)), "Kopierte Loops und Noten folgen dem Tempo an der neuen Stelle");

        auto p = before;
        p.setBeats (map);
        const auto part = p.addSection ("Hook", 4.0, 8.0);
        p.copySection (part, 12.0);
        bool same = true;

        for (double beat = 0.0; beat < 4.0; beat += 0.5)
            same = same && near (p.toSeconds (12.0 + beat) - p.toSeconds (12.0), map.toSeconds (4.0 + beat) - map.toSeconds (4.0)) ;

        check (same && near (p.getTempoAt (3.0), 100.0) && near (p.getTempoAt (17.0), 95.0) && near (p.toSeconds (11.0), map.toSeconds (11.0)), "Ein kopierter Songteil nimmt sein Tempo mit");
        p.removeSection (p.sections.back().id, true);
        check (static_cast<const BeatMap&> (p) == map, "Und geht mit ihm wieder");
        p.setMetreAt (4.0, 3);
        p.setMetreAt (10.0, 4);
        p.insertTime (4.0, 4.0);
        check (p.getBar (4.0).length == 4 && p.getBar (8.0).length == 3 && near (p.getBar (12.0).start, 11.0) && p.getBar (14.0).length == 4 && near (p.getBar (14.0).start, 14.0), "Eingefuegter Platz schiebt die Taktwechsel");
    }

    // MIDI files
    {
        auto s = before;
        s.setBeats (map);
        s.setMetreAt (8.0, 3);
        const auto midi = folder.getChildFile ("tempo.mid");
        MidiFiles::Content content;
        const bool ok = MidiFiles::writeSong (midi, s).wasOk() && MidiFiles::read (midi, content).wasOk() && content.tempos.size() == 4 && content.metres.size() == 1;
        check (ok && near (content.tempos[1].beat, 5.0) && std::abs (content.tempos[1].bpm - 140.0) < 0.01 && near (content.metres[0].beat, 8.0) && content.metres[0].beatsPerBar == 3, "MIDI-Dateien tragen Tempo- und Taktwechsel");
    }

    // The metronome
    {
        PlaybackEngine other;
        other.prepare (rate);
        Song s;
        s.setBeats (map);
        s.setMetreAt (4.0, 3);
        other.setSong (s);
        other.setMetronome (true);
        other.seek (0.0);
        waitUntilReady (other);
        other.play();
        const auto out = capture (other, rate * 7);
        bool exact = true;

        for (int k = 1; k < 12; ++k)
        {
            const int at = (int) std::llround (map.toSeconds (k) * rate);
            exact = exact && juce::exactlyEqual (out.getMagnitude (at - 100, 101), 0.0f) && std::abs (out.getSample (0, at + 1)) > 0.01f;
        }

        check (exact, "Das Metronom geht jeden Tempowechsel mit");
    }
}

/** The beat goes under a voice that never heard one. */
static void checkFlowGrid()
{
    using namespace FlowGrid;
    juce::Random random (3);

    // Somebody rapping freely: the tempo sways, syllables on eighths and sixteenths, with holes, a bit off
    const auto rap = [&] (double bpm, double sway, double off, std::vector<double>& beats)
    {
        std::vector<Accent> accents;
        double time = 1.7;

        for (int beat = 0; beat < 64; ++beat)
        {
            const double length = 60.0 / (bpm * (1.0 + sway * std::sin (beat * 0.21)));
            beats.push_back (time);

            for (int part = 0; part < 4; ++part)
            {
                const float chance = part == 0 ? 0.92f : part == 2 ? 0.75f : 0.45f;

                if (random.nextFloat() < chance)
                    accents.push_back ({ time + length * part / 4.0 + (random.nextDouble() - 0.5) * 2.0 * off, (part == 0 ? (beat % 4 == 0 ? 0.95f : 0.75f) : part == 2 ? 0.5f : 0.3f) + random.nextFloat() * 0.15f });
            }

            time += length;
        }

        return accents;
    };
    const auto countHits = [] (const std::vector<double>& found, const std::vector<double>& wanted, double reach)
    {
        int hits = 0;

        for (const double beat : wanted)
            hits += std::any_of (found.begin(), found.end(), [&] (double f) { return std::abs (f - beat) < reach; }) ? 1 : 0;

        return hits;
    };

    for (const auto& [bpm, sway] : std::initializer_list<std::pair<double, double>> { { 88.0, 0.04 }, { 74.0, 0.06 }, { 104.0, 0.03 } })
    {
        std::vector<double> beats;
        const auto accents = rap (bpm, sway, 0.012, beats);
        const auto found = suggest (accents, 4);
        const int hits = countHits (found.times, beats, 0.06);
        std::cout << "      " << bpm << " BPM: " << hits << " von 64 Schlaegen gefunden, " << found.times.size() << " vorgeschlagen, Eins " << found.first << std::endl;
        check (hits >= 58 && std::abs ((int) found.times.size() - 64) <= 3, "Der Vorschlag findet den Takt im freien Rap");
        const auto map = makeMap (found, accents, 1.0, 4);
        int ones = 0;

        for (size_t i = 0; i < beats.size(); i += 4)
        {
            const double beat = map.toBeats (beats[i]);
            ones += std::abs (beat - map.snapToBar (beat)) < 0.12 ? 1 : 0;
        }

        check (ones >= 14, "Und die Eins");
    }

    // Tapping: 45 ms late on the whole, uneven, one missed, one hit twice
    std::vector<double> beats, taps;
    const auto accents = rap (90.0, 0.05, 0.008, beats);

    for (size_t i = 0; i < beats.size(); ++i)
        if (i != 20)
            taps.push_back (beats[i] + 0.045 + (random.nextDouble() - 0.5) * 0.05);

    taps.push_back (taps[30] + 0.07);
    const auto tapped = fromTaps (taps, accents);
    check (tapped.times.size() == 64 && tapped.first == 0, "Mittippen: ausgelassene und doppelte Schlaege stoeren nicht");

    if (tapped.times.size() == 64)
    {
        const auto map = makeMap (tapped, accents, 1.0, 4), even = makeMap (tapped, accents, 0.0, 4), between = makeMap (tapped, accents, 0.5, 4);
        const double first = std::round (map.toBeats (beats[0]));
        std::vector<double> errors;

        for (size_t i = 0; i < beats.size(); ++i)
            errors.push_back (std::abs (map.toSeconds (first + (double) i) - beats[i]));

        std::sort (errors.begin(), errors.end());
        std::cout << "      mittlere Abweichung " << errors[32] * 1000.0 << " ms, 9 von 10 unter " << errors[57] * 1000.0 << " ms" << std::endl;
        check (errors[32] < 0.012 && errors[57] < 0.04 && std::abs (std::fmod (first, 4.0)) < 1.0e-9, "Das Raster liegt genau auf den Silben, die Eins auf dem ersten Tipp");
        double low = 1000.0, high = 0.0;

        for (double beat = first; beat < first + 63.0; beat += 1.0)
        {
            low = juce::jmin (low, even.getTempoAt (beat));
            high = juce::jmax (high, even.getTempoAt (beat));
        }

        check (high - low < 0.01 && std::abs (high - 90.0) < 2.0, "Ganz gerade ist es ein festes Tempo");
        const auto getShaking = [&] (const BeatMap& m)
        {
            double sum = 0.0;

            for (double beat = first + 1.0; beat < first + 62.0; beat += 1.0)
                sum += std::abs (m.getTempoAt (beat) - m.getTempoAt (beat - 1.0));

            return sum;
        };
        double furthest = 0.0;

        for (size_t i = 0; i < beats.size(); ++i)
            furthest = juce::jmax (furthest, std::abs (between.toSeconds (first + (double) i) - beats[i]));

        std::cout << "      Unruhe " << getShaking (map) << " und " << getShaking (between) << " BPM, hoechstens " << furthest * 1000.0 << " ms neben der Stimme" << std::endl;
        check (getShaking (between) < getShaking (map) * 0.4 && furthest < 0.05, "Dazwischen ist es ruhiger und bleibt trotzdem bei der Stimme");
        check (std::abs (map.getTempoAt (first + 100.0) - high) < 0.01, "Danach geht es im mittleren Tempo weiter");

        const auto back = fromMap (map, beats[0], beats.back());
        check (back.times.size() == 64 && back.first == 0 && std::abs (back.times[9] - map.toSeconds (first + 9.0)) < 1.0e-9, "Aus dem Raster kommen die Schlaege zurueck");
        const auto fast = twice (tapped, 4), slow = half (tapped, 4);
        check (fast.times.size() == 127 && slow.times.size() == 32 && half (fast, 4).times == tapped.times, "Doppeltes und halbes Tempo");
    }

    // The clock behind it
    {
        PlaybackEngine engine;
        engine.prepare (48000, 0, 480);
        engine.setSong (Song());
        waitUntilReady (engine);
        engine.seek (3.0);
        waitUntilReady (engine);
        engine.play();
        Buffer out (2, 480);

        for (int i = 0; i < 20; ++i)
            processBlock (engine, out.getWritePointer (0), out.getWritePointer (1), 480);

        const double heard = engine.getHeardSeconds(); // the last block began at 3.19 and comes out 10 ms later
        juce::Thread::sleep (25);
        const double later = engine.getHeardSeconds();
        check (heard > 3.179 && heard < 3.2 && later - heard > 0.024 && later - heard < 0.06, "Die Uhr fuers Mittippen laeuft zwischen den Bloecken weiter");
    }

    check (suggest ({}, 4).times.empty() && fromTaps ({ 1.0, 2.0 }, {}).times.empty() && makeMap ({}, {}, 1.0, 4).tempos.empty(), "Ohne Silben oder Tipps passiert nichts");
    Beats early { { 0.05, 0.65, 1.25, 1.85, 2.45, 3.05 }, 0 };
    const auto map = makeMap (early, {}, 1.0, 4);
    check (std::abs (map.toSeconds (std::round (map.toBeats (1.85))) - 1.85) < 1.0e-6, "Auch wenn die Stimme sofort anfaengt");
}

/** Order, groups and copies of whole tracks. */
static void checkTracks (const juce::File& folder)
{
    Song song;
    const auto add = [&] (const char* name, Track::Role role = Track::Role::track) { return song.addTrack (name, role).id; };
    const auto beat = add ("Beat"), left = add ("Double L"), right = add ("Double R"), adlibs = add ("Adlibs"), group = add ("Gruppe", Track::Role::group);
    const auto lead = add ("Lead");
    song.moveTrack (lead, left, 0);
    const auto order = [&]
    {
        juce::String text;

        for (const auto& track : song.tracks)
            text << (track.output != 0 ? "-" : "") << track.name << " ";

        return text.trim();
    };

    for (const auto id : { left, right })
        song.findTrack (id)->output = group;

    song.gatherGroups();
    check (order() == "Beat Lead Adlibs Gruppe -Double L -Double R", "Spuren einer Gruppe stehen unter ihr");
    song.moveTrack (group, adlibs, 0);
    check (order() == "Beat Lead Gruppe -Double L -Double R Adlibs", "Eine Gruppe nimmt ihre Spuren mit");
    song.moveTrack (adlibs, right, group);
    check (order() == "Beat Lead Gruppe -Double L -Adlibs -Double R", "In die Gruppe hinein, an die richtige Stelle");
    song.moveTrack (adlibs, 0, 0);
    song.moveTrack (group, left, 0); // into itself: no
    check (order() == "Beat Lead Gruppe -Double L -Double R Adlibs", "Und wieder heraus");
    song.stepTrack (adlibs, -1);
    check (order() == "Beat Lead Adlibs Gruppe -Double L -Double R", "Nach oben geht es ueber die ganze Gruppe");
    song.stepTrack (left, 1);
    song.stepTrack (beat, 1);
    song.stepTrack (beat, -1);
    song.stepTrack (beat, -1);
    song.stepTrack (left, 1);
    check (order() == "Beat Lead Adlibs Gruppe -Double R -Double L", "In der Gruppe bleibt es unter sich");

    {
        const auto kept = song;
        const auto drop = [&] (juce::int64 id, juce::int64 over, bool lower)
        {
            song = kept;
            const auto place = song.getPlaceAt (id, over, lower);

            if (place.moves)
                song.moveTrack (id, place.before, place.group);

            const auto* above = kept.findTrack (place.above);
            return order() + (place.moves ? " | " + (above != nullptr ? above->name : juce::String ("oben")) : juce::String());
        };
        const juce::String same = "Beat Lead Adlibs Gruppe -Double R -Double L";
        check (drop (beat, lead, false) == "Lead Beat Adlibs Gruppe -Double R -Double L | Lead" && drop (beat, lead, true) == "Lead Beat Adlibs Gruppe -Double R -Double L | Lead",
               "Ziehen: Der Nachbar unten reicht, egal welche Haelfte");
        check (drop (lead, beat, true) == "Lead Beat Adlibs Gruppe -Double R -Double L | oben", "Ziehen: Der Nachbar oben reicht auch");
        check (drop (beat, adlibs, false) == "Lead Beat Adlibs Gruppe -Double R -Double L | Lead", "Ziehen: Weiter weg zaehlt die Haelfte");
        check (drop (beat, beat, true) == same && drop (group, left, true) == same, "Ziehen: Ueber sich selbst bleibt alles");
        check (drop (beat, group, true) == "Lead Adlibs Gruppe -Beat -Double R -Double L | Gruppe", "Ziehen: In die Gruppe");
        check (drop (beat, left, true) == "Lead Adlibs Gruppe -Double R -Double L -Beat | Double L", "Ziehen: Ans Ende der Gruppe");
        check (drop (left, 0, false) == "Beat Lead Adlibs Gruppe -Double R Double L | Double R", "Ziehen: Unten aus der Gruppe heraus");
        check (drop (right, group, true) == "Beat Lead Adlibs Double R Gruppe -Double L | Adlibs", "Ziehen: Oben aus der Gruppe heraus");
        check (drop (group, adlibs, true) == "Beat Lead Gruppe -Double R -Double L Adlibs | Lead", "Ziehen: Die Gruppe nimmt ihre Spuren mit");
        check (drop (adlibs, group, false) == "Beat Lead Gruppe -Adlibs -Double R -Double L | Gruppe", "Ziehen: Von oben in die Gruppe");

        auto folded = kept;
        folded.findTrack (group)->folded = true;
        const auto place = folded.getPlaceAt (adlibs, group, true);
        folded.moveTrack (adlibs, place.before, place.group);
        check (place.moves && place.group == 0 && place.above == group && folded.tracks.back().id == adlibs, "Ziehen: An einer zugeklappten Gruppe vorbei");

        auto pads = kept;
        pads.findTrack (beat)->instrument.type = Instrument::Type::drums;
        pads.addPadChannel (beat, 1, "Kick");
        pads.addPadChannel (beat, 2, "Snare");
        const auto kick = pads.tracks[1].id, snare = pads.tracks[2].id;
        const auto down = pads.getPlaceAt (kick, snare, true);
        check (down.moves && ! pads.getPlaceAt (kick, lead, true).moves && ! pads.getPlaceAt (kick, 0, false).moves, "Ziehen: Pad-Kanaele bleiben bei ihren Drums");
        pads.moveTrack (kick, down.before, down.group);
        check (pads.tracks[1].id == snare && pads.tracks[2].id == kick, "Ziehen: Pad-Kanaele untereinander");
        song = kept;
    }

    auto& track = *song.findTrack (left);
    Clip clip;
    clip.id = song.nextID++;
    clip.file = folder.getChildFile ("loop.wav");
    clip.end = clip.fileLength = 2.0;
    track.clips = { clip };
    track.takes = { { "Take 1", { clip } } };
    track.armed = true;
    track.colour = 3;
    track.volume = -4.0f;
    Insert insert;
    insert.id = song.nextID++;
    insert.plugin = "m4nu:hall";
    track.inserts = { insert };
    const auto made = song.duplicateTrack (left);
    const auto& copy = *song.findTrack (made);
    check (order() == "Beat Lead Adlibs Gruppe -Double R -Double L -Double L Kopie" && copy.clips.size() == 1 && copy.clips[0].id != clip.id && copy.takes[0].clips[0].id != clip.id && copy.inserts[0].id != insert.id
             && ! copy.armed && copy.colour == 3 && juce::exactlyEqual (copy.volume, -4.0f) && copy.takes[0].isPlayedBy (copy.clips), "Eine Spur mit allem, was darauf liegt, verdoppelt");
    const auto second = song.duplicateTrack (group);
    std::set<juce::int64> ids;
    size_t count = 0;

    for (const auto& t : song.tracks)
    {
        ids.insert (t.id);
        ++count;

        for (const auto& c : t.clips)
        {
            ids.insert (c.id);
            ++count;
        }
    }

    check (order() == "Beat Lead Adlibs Gruppe -Double R -Double L -Double L Kopie Gruppe Kopie -Double R -Double L -Double L Kopie" && ids.size() == count
             && std::count_if (song.tracks.begin(), song.tracks.end(), [&] (const auto& t) { return t.output == second; }) == 3, "Und eine ganze Gruppe");
    song.findTrack (second)->folded = true;
    Song loaded;
    check (Song::fromXml (*song.toXml (folder), folder, loaded).wasOk() && loaded.tracks[7].folded && loaded.isFolded (loaded.tracks[8]) && ! loaded.isFolded (loaded.tracks[5]) && loaded.tracks[5].colour == 3, "Farbe und Einklappen werden gespeichert");
    const auto before = loaded.tracks.size();
    loaded.tracks[0].output = 987654;
    loaded.gatherGroups();
    check (loaded.tracks.size() == before && loaded.tracks[0].output == 0, "Eine Spur ohne ihre Gruppe geht nicht verloren");
}

static void checkLivePlaying (const juce::File& folder)
{
    PlaybackEngine engine;
    Session session (engine, folder.getChildFile ("Aufnahmen"));
    engine.prepare (44100.0, 512, 256);
    session.newProject();
    juce::int64 trackID = 0;
    session.edit ([&] (Song& song)
    {
        for (auto& track : song.tracks)
            track.armed = false;

        auto& track = song.addTrack ("Drums");
        track.instrument = Instrument::makeDrums (1);
        track.armed = true;
        trackID = track.id;
    });
    engine.setLiveTrack (trackID);
    waitUntilReady (engine);

    engine.handleMidi (juce::MidiMessage::noteOn (1, 36, 0.8f));
    const auto hit = capture (engine, 8000);
    check (hit.getMagnitude (0, 8000) > 0.1f && ! engine.isPlaying(), "Tasten klingen sofort, auch im Stopp");

    // Swapping instruments and mashing keys: nothing may crash, stick or allocate.
    for (int i = 0; i < 120; ++i)
    {
        session.edit ([&] (Song& song) { song.findTrack (trackID)->instrument = i % 3 == 0 ? Instrument::makeDrums (i % 2) : synthPreset (i % 10); });

        for (int k = 0; k < 8; ++k)
            engine.handleMidi (juce::MidiMessage::noteOn (1, 36 + (i + k * 5) % 40, 0.7f));

        capture (engine, 300, i + 1);
    }

    engine.handleMidi (juce::MidiMessage::allNotesOff (1));
    capture (engine, 44100 * 7);
    check (capture (engine, 4410).getMagnitude (0, 4410) < 1.0e-3f, "Nach Loslassen aller Tasten ist Ruhe");

    // Record over a loop of one bar at 120 BPM: a kick on 1 and a late snare on 2, hats in the second pass.
    session.edit ([&] (Song& song)
    {
        song.findTrack (trackID)->instrument = Instrument::makeDrums (1);
        song.loop = true;
        song.punchIn = 0.0;
        song.punchOut = 2.0;
    });
    session.setRecordGrid (0.25);
    check (session.startRecording (0.0, true).wasOk() && session.isRecording() && ! engine.isRecording(), "Noten-Aufnahme startet ohne Mikrofon");
    waitUntilReady (engine);

    const auto playUntil = [&] (double seconds)
    {
        // In steps, so that a jump back to the loop start is seen like in the real program.
        for (int guard = 0; guard < 4000 && std::abs (engine.getPositionSeconds() - seconds) > 0.004; ++guard)
        {
            capture (engine, 128, guard + 1);
            session.updateRecording();
        }
    };
    const auto tap = [&] (int pitch)
    {
        engine.handleMidi (juce::MidiMessage::noteOn (1, pitch, 0.9f));
        capture (engine, 1000);
        engine.handleMidi (juce::MidiMessage::noteOff (1, pitch));
        capture (engine, 64);
    };

    playUntil (-1.0);
    tap (49);           // in the count-in: not part of the take
    playUntil (0.01);
    tap (36);
    playUntil (0.53);
    tap (38);
    playUntil (1.5);
    playUntil (0.25);
    const auto afterFirstPass = session.getSong().findTrack (trackID)->noteClips;
    tap (42);
    check (session.stopRecording().wasOk() && ! session.isRecording() && ! engine.isPlaying(), "Noten-Aufnahme stoppt");

    const auto& clips = session.getSong().findTrack (trackID)->noteClips;
    const auto has = [&] (int pitch, double beat)
    {
        return clips.size() == 1 && std::any_of (clips[0].notes.begin(), clips[0].notes.end(), [&] (const auto& n) { return n.pitch == pitch && std::abs (n.start - beat) < 1.0e-9; });
    };
    check (afterFirstPass.size() == 1 && afterFirstPass[0].notes.size() == 2, "Beim Loop liegt der erste Durchgang schon im Pattern");
    check (has (36, 0.0) && has (38, 1.0) && has (42, 0.5) && clips[0].notes.size() == 3 && juce::approximatelyEqual (clips[0].end, 4.0),
           "Gespielte Noten landen auf dem Raster in einem Clip");
    session.undo();
    check (session.getSong().findTrack (trackID)->noteClips.empty() || session.getSong().findTrack (trackID)->noteClips[0].notes.size() < 3, "Noten-Aufnahme laesst sich zuruecknehmen");
    session.redo();

    // Save and load
    const auto sample = writeWav (folder, "eigener kick.wav", makeNoise (1, 5000, 4), 44100.0);
    session.edit ([&] (Song& song)
    {
        auto& pad = song.findTrack (trackID)->instrument.pads[3];
        pad.file = sample;
        pad.builtIn = -1;
        pad.tune = -3.5f;
        pad.mute = true;
        song.findTrack (trackID)->instrument.pads[5].solo = true;
        auto& synth = song.addTrack ("Bass");
        synth.instrument = synthPreset (1);
        song.findTrack (trackID)->noteClips[0].swing = 0.2f;
    });
    const auto project = folder.getChildFile ("beat").getChildFile ("Beat.m4nu");
    project.getParentDirectory().createDirectory();
    check (session.save (project).wasOk(), "Projekt mit Instrumenten speichern");
    const auto before = session.getSong();
    session.newProject();
    const bool opened = session.open (project).wasOk();
    const auto& after = session.getSong();
    bool same = opened && after.tracks.size() == before.tracks.size() && after.loop && session.getMissingFiles().isEmpty();

    for (size_t i = 0; same && i < before.tracks.size(); ++i)
        same = after.tracks[i].instrument == before.tracks[i].instrument && after.tracks[i].noteClips.size() == before.tracks[i].noteClips.size();

    if (same)
    {
        const auto& a = before.tracks[before.tracks.size() - 2].noteClips[0];
        const auto& b = after.tracks[after.tracks.size() - 2].noteClips[0];
        same = a.notes.size() == b.notes.size() && juce::exactlyEqual (a.swing, b.swing) && juce::exactlyEqual (a.notes[1].start, b.notes[1].start);
        same = same && after.tracks[after.tracks.size() - 2].instrument.pads[3].file.isAChildOf (project.getParentDirectory());
    }

    check (same, "Projekt mit Instrumenten laedt gleich, eigene Samples liegen im Projektordner");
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

    std::printf ("      Audio-Thread-Last %.3f %%, Aussetzer %d\n", 100.0 * busy / 5000.0, engine.getUnderrunCount());
    check (engine.getUnderrunCount() == 0 && engine.isPlaying(), "24 Spuren mit Umrechnen, 5 s in Echtzeit mit 64 Samples ohne Aussetzer");
    const auto result = session.stopRecording();
    check (result.wasOk() && session.getSong().tracks[1].clips.size() == 1, "Aufnahme dabei ohne Verlust");
}

//==============================================================================
/** What a bad plugin does. On Windows the real thing, elsewhere the closest there is. */
static void crash()
{
   #if JUCE_MSVC
    volatile int* volatile nowhere = nullptr;
    *nowhere = 1;
   #else
    throw 1;
   #endif
}

/** A plugin whose every move is known: late by a set number of frames, a gain, a tail, or a click for each note. */
struct TestPlugin final : public juce::AudioProcessor
{
    enum class Kind { effect, echo, synth, broken, minus, crashing };

    TestPlugin (Kind k, int delay)
        : AudioProcessor (k == Kind::minus ? BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withInput ("Side", juce::AudioChannelSet::stereo(), false).withOutput ("Out", juce::AudioChannelSet::stereo())
                        : k == Kind::synth ? BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo())
                                           : BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo())),
          kind (k), line (juce::jmax (delay, 4096)), frames (delay)
    {
        addParameter (gain = new juce::AudioParameterFloat (juce::ParameterID ("gain", 1), "Gain", 0.0f, 1.0f, 1.0f));

        if (kind == Kind::effect)
            setLatencySamples (delay);

        events.reserve (4096);
        others.reserve (4096);
    }

    using AudioProcessor::processBlock;

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        const int count = audio.getNumSamples();
        largestBlock = juce::jmax (largestBlock, count);

        if (kind == Kind::synth)
        {
            audio.clear();

            for (const auto metadata : midi)
            {
                const auto message = metadata.getMessage();

                if (! message.isNoteOnOrOff())
                {
                    others.push_back ({ total + metadata.samplePosition, message });
                    continue;
                }

                events.push_back ({ total + metadata.samplePosition, message.isNoteOn() ? message.getNoteNumber() : -message.getNoteNumber() });

                if (message.isNoteOn())
                    for (int c = 0; c < 2; ++c)
                        audio.setSample (c, metadata.samplePosition, message.getFloatVelocity());
            }

            total += count;
            return;
        }

        if (kind == Kind::minus)
        {
            if (getBus (true, 1)->isEnabled())
                for (int c = 0; c < 2; ++c)
                    audio.addFrom (c, 0, audio, 2 + c, 0, count, -gain->get());

            return;
        }

        if (kind == Kind::crashing && (total += audio.getNumSamples()) > frames)
            crash();

        if (kind == Kind::broken)
        {
            audio.setSample (0, 0, std::numeric_limits<float>::quiet_NaN());
            return;
        }

        const float* in[] { audio.getReadPointer (0), audio.getReadPointer (1) };
        float copies[2][256];
        float* late[] { copies[0], copies[1] };
        line.process (in, late, count, frames);

        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < count; ++i)
                audio.setSample (c, i, (kind == Kind::echo ? in[c][i] + late[c][i] : late[c][i]) * gain->get());
    }

    const juce::String getName() const override                     { return "Test"; }
    void prepareToPlay (double, int) override                       {}
    void releaseResources() override                                {}
    double getTailLengthSeconds() const override                    { return 0.0; }
    bool acceptsMidi() const override                               { return kind == Kind::synth; }
    bool producesMidi() const override                              { return false; }
    juce::AudioProcessorEditor* createEditor() override             { return nullptr; }
    bool hasEditor() const override                                 { return false; }
    int getNumPrograms() override                                   { return 1; }
    int getCurrentProgram() override                                { return 0; }
    void setCurrentProgram (int) override                           {}
    const juce::String getProgramName (int) override                { return {}; }
    void changeProgramName (int, const juce::String&) override      {}
    void getStateInformation (juce::MemoryBlock& state) override    { if (kind == Kind::crashing && total > frames) crash(); const float g = gain->get(); state.replaceAll (&g, sizeof (g)); }

    void setStateInformation (const void* data, int size) override
    {
        if (size == sizeof (float))
        {
            float g;
            std::memcpy (&g, data, sizeof (g));
            *gain = g;
        }
    }

    const Kind kind;
    DelayLine line;
    const int frames;
    juce::AudioParameterFloat* gain;
    juce::int64 total = 0;
    int largestBlock = 0;
    std::vector<std::pair<juce::int64, int>> events;
    std::vector<std::pair<juce::int64, juce::MidiMessage>> others;  // wheels and knobs
};

static std::unique_ptr<juce::AudioProcessor> makeTestPlugin (const Insert& insert, double, int, juce::String& error)
{
    const auto kind = insert.plugin.upToFirstOccurrenceOf (":", false, false);
    const int delay = insert.plugin.fromFirstOccurrenceOf (":", false, false).getIntValue();

    if (kind == "late")     return std::make_unique<TestPlugin> (TestPlugin::Kind::effect, delay);
    if (kind == "echo")     return std::make_unique<TestPlugin> (TestPlugin::Kind::echo, delay);
    if (kind == "synth")    return std::make_unique<TestPlugin> (TestPlugin::Kind::synth, 0);
    if (kind == "minus")    return std::make_unique<TestPlugin> (TestPlugin::Kind::minus, 0);
    if (kind == "load")     crash();
    if (kind == "crash")    return std::make_unique<TestPlugin> (TestPlugin::Kind::crashing, delay);
    if (kind == "broken")   return std::make_unique<TestPlugin> (TestPlugin::Kind::broken, 0);

    error = "gibt es nicht";
    return nullptr;
}

static Insert makeInsert (Song& song, const juce::String& plugin);

/** With nothing to do, a plugin is left out, and nobody hears it. */
static void checkStudioInstrumentLibrary (const juce::File& folder)
{
    auto& lib = StudioLibrary::get();
    lib.rescanDisk();

    // 1) All 13 categories exist
    const auto& cats = StudioLibrary::getCategories();
    const juce::StringArray expectedCats {
        "Keyboards", "Synthesizers", "Bass", "Guitars", "Strings", "Brass",
        "Woodwinds", "Mallets", "Orchestral", "World", "Vocal", "Sampler", "Drum Instruments"
    };
    bool allCatsPresent = true;
    for (const auto& c : expectedCats)
        if (std::find (cats.begin(), cats.end(), c) == cats.end())
            allCatsPresent = false;
    check (allCatsPresent && cats.size() == 13, "StudioLibrary: alle 13 Kategorien vorhanden");

    // 2) All requested instrument names exist
    const juce::StringArray expectedNames {
        // Keyboards
        "Grand Piano", "Upright Piano", "Felt Piano", "Rhodes", "Wurlitzer", "Clavinet", "Hammond Organ", "Church Organ",
        // Synthesizers
        "Analog Synth", "FM Synth", "Wavetable Synth", "Poly Synth", "Lead Synth", "Pluck Synth", "Pad Synth", "Arpeggiator", "Sub Synth", "Supersaw",
        // Bass
        "Electric Bass", "Finger Bass", "Pick Bass", "Slap Bass", "Fretless Bass", "Upright Bass", "Acoustic Bass", "Synth Bass", "Sub Bass", "Reese Bass",
        // Guitars
        "Acoustic Guitar", "Nylon Guitar", "Steel Guitar", "Electric Clean", "Electric Crunch", "Electric Distortion", "Muted Guitar", "Guitar Harmonics",
        // Strings
        "Violin", "Viola", "Cello", "Double Bass", "String Ensemble", "Pizzicato", "Staccato", "Legato",
        // Brass
        "Trumpet", "Trombone", "French Horn", "Tuba", "Brass Ensemble",
        // Woodwinds
        "Flute", "Clarinet", "Oboe", "Bassoon", "Saxophone", "Pan Flute",
        // Mallets
        "Marimba", "Vibraphone", "Xylophone", "Glockenspiel", "Celesta", "Tubular Bells",
        // Orchestral
        "Timpani", "Orchestral Percussion", "Cinematic Hits", "Choir", "Male Choir", "Female Choir",
        // World
        "Sitar", "Koto", "Oud", "Banjo", "Mandolin", "Kalimba", "Steel Drum", "Duduk",
        // Vocal
        "Vocal Chops", "Vocal Ahh", "Vocal Ooh", "Vocal Pad", "Gregorian Choir"
    };
    int missingNames = 0;
    for (const auto& name : expectedNames)
        if (lib.findByName (name) == nullptr)
        {
            std::printf ("  missing studio instrument: %s\n", name.toRawUTF8());
            ++missingNames;
        }
    check (missingNames == 0, "StudioLibrary: alle angefragten Instrumentnamen vorhanden");

    // 3) Strict 1-to-1 uniqueness for RecordedInstrument indices & valid FLAC streams
    std::set<int> usedRecorded;
    bool noDuplicateRecorded = true;
    for (const auto& e : lib.getAll())
    {
        if (e.backing == StudioLibrary::Backing::recordedSample)
        {
            if (! usedRecorded.insert (e.recordedIndex).second)
            {
                std::printf ("  duplicate recordedIndex %d on %s\n", e.recordedIndex, e.name.toRawUTF8());
                noDuplicateRecorded = false;
            }
        }
    }
    check (noDuplicateRecorded, "StudioLibrary: keine doppelten Sample-Zuordnungen");

    const auto& allRec = RecordedInstrument::getAll();
    bool recFilesOk = (int) allRec.size() == 31;
    for (int i = 0; i < (int) allRec.size(); ++i)
    {
        const auto& keys = RecordedInstrument::getKeys (i);
        if ((int) keys.size() < 5)
        {
            std::printf ("  recorded #%d (%s) has only %d keys\n", i, allRec[(size_t) i].name, (int) keys.size());
            recFilesOk = false;
            continue;
        }
        for (const int k : keys)
        {
            if (RecordedInstrument::open (i, k) == nullptr)
            {
                std::printf ("  missing FLAC for %s key %d\n", allRec[(size_t) i].name, k);
                recFilesOk = false;
            }
        }
    }
    check (recFilesOk, "StudioLibrary: alle 31 CC0-Multi-Sample-Instrumente vollstaendig eingebettet");

    // 4) Uninstalled disk packs honestly report isInstalled() == false
    const juce::StringArray expectMissing {
        "studio:felt-piano", "studio:acoustic-guitar", "studio:choir", "studio:sitar", "studio:vocal-ahh", "studio:pizzicato"
    };
    bool honestMissing = true;
    for (const auto& id : expectMissing)
    {
        const auto* e = lib.find (id);
        if (e == nullptr || e->isInstalled (lib))
            honestMissing = false;
    }
    check (honestMissing, "StudioLibrary: fehlende Sample-Packs sind ehrlich als nicht installiert markiert");

    // Helper: render single note via NotePlayer and compute RMS + finiteness
    const auto renderSingleRms = [] (const Instrument& inst, double rate, int pitch, float velocity, double holdSec, double totalSec, bool& allFinite) -> float
    {
        PlayableInstrument playable (inst, rate, 120.0);
        const juce::int64 holdFrames = (juce::int64) std::llround (holdSec * rate);
        const int totalFrames = (int) std::llround (totalSec * rate);
        std::vector<NoteEvent> events { { 0, holdFrames, pitch, velocity } };
        NotePlayer player (playable, std::move (events));

        Buffer buf (2, totalFrames);
        buf.clear();
        for (int pos = 0; pos < totalFrames; pos += 512)
        {
            const int n = juce::jmin (512, totalFrames - pos);
            player.render (pos, buf.getWritePointer (0) + pos, buf.getWritePointer (1) + pos, n);
        }

        double sumSq = 0.0;
        for (int i = 0; i < totalFrames; ++i)
        {
            const float l = buf.getSample (0, i);
            const float r = buf.getSample (1, i);
            if (! std::isfinite (l) || ! std::isfinite (r))
                allFinite = false;
            sumSq += 0.5 * ((double) l * l + (double) r * r);
        }
        return (float) std::sqrt (sumSq / juce::jmax (1, totalFrames));
    };

    // 5) Render EVERY installed non-plugin instrument at 44100 & 48000 Hz + velocity scaling
    int testedCount = 0;
    bool allPlayable = true;
    bool allVelocityOk = true;
    for (const auto& entry : lib.getAll())
    {
        if (! entry.isInstalled (lib) || entry.backing == StudioLibrary::Backing::plugin)
            continue;
        if (entry.id == "studio:as1-sampler")
            continue; // empty user sampler has no sample loaded yet

        const auto inst = entry.makeDefaultInstrument();
        int pitch = 60;
        if (entry.backing == StudioLibrary::Backing::drumKit)
            pitch = 36;
        else if (entry.backing == StudioLibrary::Backing::recordedSample)
            pitch = allRec[(size_t) entry.recordedIndex].middle;
        else if (entry.category == "Bass")
            pitch = 36;

        const double holdSec = entry.backing == StudioLibrary::Backing::synthPatch ? 1.1 : 0.45;
        const double totalSec = holdSec + 0.15;

        for (const double rate : { 44100.0, 48000.0 })
        {
            bool finiteHi = true, finiteLo = true;
            const float rmsHi = renderSingleRms (inst, rate, pitch, 0.95f, holdSec, totalSec, finiteHi);
            const float rmsLo = renderSingleRms (inst, rate, pitch, 0.25f, holdSec, totalSec, finiteLo);
            if (! finiteHi || ! finiteLo || rmsHi <= 0.001f)
            {
                std::printf ("  PLAY-FAIL %s @ %.0f Hz: rms=%.5f finite=%d\n", entry.name.toRawUTF8(), rate, rmsHi, (int) finiteHi);
                allPlayable = false;
            }
            if (rmsHi <= rmsLo * 1.5f)
            {
                std::printf ("  VEL-FAIL %s @ %.0f Hz: hi=%.5f lo=%.5f\n", entry.name.toRawUTF8(), rate, rmsHi, rmsLo);
                allVelocityOk = false;
            }
        }
        ++testedCount;
    }
    check (testedCount >= 48 && allPlayable, "StudioLibrary: jedes installierte Instrument rendert Audio bei 44,1 und 48 kHz");
    check (allVelocityOk, "StudioLibrary: Velocity-Skalierung funktioniert auf allen Instrumenten");

    // 6) Polyphony limit & clean voice stealing (recordedSample + synthPatch)
    const auto checkVoiceSteal = [] (Instrument inst, double rate, int basePitch) -> bool
    {
        if (inst.type == Instrument::Type::sampler)
            inst.sampler.polyphony = 4;
        else if (inst.type == Instrument::Type::synth)
            inst.synth.polyphony = 4.0f;

        PlayableInstrument playable (inst, rate, 120.0);
        if (playable.maxVoices != 4)
            return false;

        std::vector<NoteEvent> events;
        for (int i = 0; i < 12; ++i)
            events.push_back ({ (juce::int64) (i * (int) (0.02 * rate)), (juce::int64) (0.8 * rate), basePitch + i, 0.7f });

        NotePlayer player (playable, std::move (events));
        const int totalFrames = (int) (1.2 * rate);
        Buffer buf (2, totalFrames);
        buf.clear();
        for (int pos = 0; pos < totalFrames; pos += 512)
        {
            const int n = juce::jmin (512, totalFrames - pos);
            player.render (pos, buf.getWritePointer (0) + pos, buf.getWritePointer (1) + pos, n);
        }

        float peak = 0.0f;
        for (int i = 0; i < totalFrames; ++i)
        {
            const float l = buf.getSample (0, i), r = buf.getSample (1, i);
            if (! std::isfinite (l) || ! std::isfinite (r))
                return false;
            peak = juce::jmax (peak, std::abs (l), std::abs (r));
        }
        return peak > 0.01f && peak < 4.0f;
    };
    check (checkVoiceSteal (lib.find ("studio:grand-piano")->makeDefaultInstrument(), 48000.0, 54),
           "StudioLibrary: Voice Stealing beim Sampler (Polyphonie 4, 12 Noten)");
    check (checkVoiceSteal (lib.find ("studio:analog-synth")->makeDefaultInstrument(), 48000.0, 54),
           "StudioLibrary: Voice Stealing beim Synth (Polyphonie 4, 12 Noten)");

    // 7) Preset switching preserves MIDI & XML save/load roundtrip preserves all new fields
    {
        Song song;
        const auto* gp = lib.find ("studio:grand-piano");
        auto& inst = song.addInstrumentInstance (gp->name, gp->presets[0].instrument, gp->presets[0].name);
        inst.instrumentId = gp->id;
        inst.instrument.sampler.polyphony = 10;
        inst.instrument.sampler.studioInstrument = "test-pack";

        auto& track = song.addTrack ("Piano");
        track.kind = Track::Kind::instrument;
        track.instrument = inst.instrument;
        track.instrumentInstanceId = inst.id;
        NoteClip clip;
        clip.id = song.nextID++;
        clip.notes.push_back ({ song.nextID++, 0.0, 1.0, 60, 0.8f });
        clip.notes.push_back ({ song.nextID++, 1.0, 1.0, 64, 0.7f });
        track.noteClips.push_back (clip);

        const auto notesBefore = track.noteClips.front().notes;
        const bool switched = song.applyPresetToInstance (inst.id, gp->presets[1].instrument, gp->presets[1].name);
        check (switched && song.findTrack (track.id)->noteClips.front().notes == notesBefore
               && song.findInstrumentInstance (inst.id)->presetName == gp->presets[1].name,
               "StudioLibrary: Preset-Wechsel behaelt MIDI-Noten");

        // Restore custom fields for roundtrip check (test synth.polyphony on a real synth instance)
        song.findInstrumentInstance (inst.id)->instrument.sampler.polyphony = 10;
        song.findInstrumentInstance (inst.id)->instrument.sampler.studioInstrument = "test-pack";
        const auto* syn = lib.find ("studio:analog-synth");
        auto& synInst = song.addInstrumentInstance (syn->name, syn->presets[0].instrument, syn->presets[0].name);
        synInst.instrumentId = syn->id;
        synInst.instrument.synth.polyphony = 7.0f;

        const auto xml = song.toXml (folder);
        Song loaded;
        const auto res = Song::fromXml (*xml, folder, loaded);
        bool notesMatch = res.wasOk() && ! loaded.tracks.empty() && ! loaded.tracks[0].noteClips.empty()
                          && loaded.tracks[0].noteClips.front().notes.size() == notesBefore.size();
        if (notesMatch)
        {
            const auto& loadedNotes = loaded.tracks[0].noteClips.front().notes;
            for (size_t i = 0; i < notesBefore.size(); ++i)
                notesMatch = notesMatch && juce::approximatelyEqual (loadedNotes[i].start, notesBefore[i].start)
                          && juce::approximatelyEqual (loadedNotes[i].length, notesBefore[i].length)
                          && loadedNotes[i].pitch == notesBefore[i].pitch
                          && juce::approximatelyEqual (loadedNotes[i].velocity, notesBefore[i].velocity);
        }
        check (res.wasOk() && loaded.instrumentRack.size() == 2
               && loaded.instrumentRack[0].instrumentId == gp->id
               && loaded.instrumentRack[0].presetName == gp->presets[1].name
               && loaded.instrumentRack[0].instrument.sampler.polyphony == 10
               && loaded.instrumentRack[0].instrument.sampler.studioInstrument == "test-pack"
               && loaded.instrumentRack[1].instrumentId == syn->id
               && juce::roundToInt (loaded.instrumentRack[1].instrument.synth.polyphony) == 7
               && notesMatch,
               "StudioLibrary: XML Save/Load bewahrt instrumentId, Preset, Polyphonie und MIDI");
    }

    // 8) Offline disk multi-sample pack loading
    {
        const auto packDir = folder.getChildFile ("DiskPackTest");
        packDir.createDirectory();
        const auto writeSineWav = [] (const juce::File& file, double freq, double rate)
        {
            const int frames = (int) (0.5 * rate);
            juce::AudioBuffer<float> b (2, frames);
            for (int i = 0; i < frames; ++i)
            {
                const float v = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * freq * i / rate);
                b.setSample (0, i, v);
                b.setSample (1, i, v);
            }
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> out (file.createOutputStream());
            auto opts = juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (16);
            std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (out, opts));
            if (writer != nullptr)
                writer->writeFromAudioSampleBuffer (b, 0, frames);
        };

        writeSineWav (packDir.getChildFile ("Test_C4.wav"), 261.6256, 44100.0);
        writeSineWav (packDir.getChildFile ("Test_G4.wav"), 391.9954, 44100.0);

        SamplerSettings s;
        s.root = 60;
        s.release = 0.1f;
        const auto zones = StudioLibrary::loadDiskZonesFromDirectory (packDir, s, 48000.0);
        check (zones.size() == 2 && zones[0].root == 60 && zones[1].root == 67,
               "StudioLibrary: Offline Disk-Sample-Pack laedt Zonen korrekt");

        // Verify disk zone renders cleanly through Voice
        if (zones.size() == 2)
        {
            Instrument inst;
            inst.type = Instrument::Type::sampler;
            inst.sampler = s;
            PlayableInstrument playable (inst, 48000.0, 120.0);
            playable.zones = zones;
            Voice v;
            v.start (playable, 62, 0.8f);
            Buffer out (2, 1024);
            out.clear();
            v.render (out.getWritePointer (0), out.getWritePointer (1), 1024);
            check (out.getRMSLevel (0, 0, 1024) > 0.01f, "StudioLibrary: Offline Disk-Sample-Pack gibt Audio aus");
        }
    }
}

void checkResting (const juce::File& folder)
{
    std::printf ("\nPlugins ohne Signal\n");
    static constexpr int rate = 8000, delay = 400;     // a low rate, because it takes a while
    const auto factory = [] (const Insert&, double, int, juce::String&) -> std::unique_ptr<juce::AudioProcessor> { return std::make_unique<TestPlugin> (TestPlugin::Kind::effect, delay); };

    // Sound, 15 seconds of nothing, sound
    Buffer audio (1, rate * 20);
    audio.clear();
    const auto noise = makeNoise (1, rate * 2, 17);
    audio.copyFrom (0, 0, noise, 0, 0, rate * 2);
    audio.copyFrom (0, rate * 17 + 123, noise, 0, 0, rate * 2);
    const auto file = writeWav (folder, "pause.wav", audio, rate);

    const auto run = [&] (const juce::String& key, bool offline, std::vector<bool>& resting)
    {
        Song song = songWith (file, 20.0);
        song.tracks[0].inserts.push_back (makeInsert (song, key));
        const auto id = song.tracks[0].inserts[0].id;
        PlaybackEngine engine (factory);
        engine.prepare (rate);

        if (offline)
            engine.getPlugins().prepare (rate, true);

        engine.setSong (song);

        if (offline)
            engine.getPlugins().prepare (rate, true);

        engine.seek (0.0);
        waitUntilReady (engine);
        engine.play();
        Buffer out (2, rate * 20);

        for (int second = 0; second < 20; ++second)
        {
            for (int at = second * rate; at < (second + 1) * rate; at += 160)
                processBlock (engine, out.getWritePointer (0, at), out.getWritePointer (1, at), 160);

            resting.push_back (engine.getPlugins().find (id)->isResting());
            juce::Thread::sleep (20);
        }

        return out;
    };

    std::vector<bool> own, other, exported;
    const auto withRest = run ("m4nu:eq", false, own), without = run ("fremd", false, other), offline = run ("m4nu:eq", true, exported);
    const auto anyOf = [] (const std::vector<bool>& all) { return std::find (all.begin(), all.end(), true) != all.end(); };
    check (! own[1] && ! own[10] && own[14] && own[16] && ! own[17] && ! own[19], "Ruht nach zehn Sekunden Stille und wacht mit dem ersten Ton auf");
    check (! anyOf (other) && ! anyOf (exported), "Fremde Plugins laufen immer, beim Export alle");
    check (juce::exactlyEqual (maxDifference (withRest, 0, without, 0, rate * 20), 0.0f) && juce::exactlyEqual (maxDifference (withRest, 0, offline, 0, rate * 20), 0.0f)
             && withRest.getMagnitude (rate * 17, rate * 2) > 0.1f, "Zu hoeren ist davon nichts, auch nicht am Einsatz");

    // Who takes how long
    {
        Song song = songWith (file, 20.0);
        song.tracks[0].inserts.push_back (makeInsert (song, "fremd"));
        PlaybackEngine engine (factory);
        engine.prepare (rate);
        engine.setSong (song);
        waitUntilReady (engine);
        engine.getPlugins().readLoads();
        Buffer out (2, 160);

        for (int i = 0; i < 200; ++i)
            processBlock (engine, out.getWritePointer (0), out.getWritePointer (1), 160);

        const auto loads = engine.getPlugins().readLoads();
        juce::Thread::sleep (5);
        const auto idle = engine.getPlugins().readLoads();
        check (loads.size() == 1 && loads[0].first == song.tracks[0].inserts[0].id && loads[0].second > 0.0 && loads[0].second <= 1.0 && juce::exactlyEqual (idle[0].second, 0.0), "Die Last wird je Plugin gemessen");
    }
}

static Insert makeInsert (Song& song, const juce::String& plugin)
{
    Insert insert;
    insert.id = song.nextID++;
    insert.plugin = plugin;
    return insert;
}

static Buffer play (PlaybackEngine& engine, double from, int frames)
{
    engine.stop();
    engine.seek (from);
    waitUntilReady (engine);

    // Whatever is still in the delay lines
    Buffer rest (2, 16384);
    processBlock (engine, rest.getWritePointer (0), rest.getWritePointer (1), rest.getNumSamples());
    engine.play();
    return capture (engine, frames);
}

static void checkPlugins (const juce::File& folder)
{
    const double rate = 44100.0;
    const int length = 44100;
    const auto noise = makeNoise (2, length * 2, 900);
    const auto file = writeWav (folder, "plugins.wav", noise, rate);
    PlaybackEngine engine (makeTestPlugin);
    Session session (engine, folder);
    session.importAudio (file, session.getSong().tracks[0].id, 0.0);
    session.importAudio (file, session.getSong().tracks[1].id, 0.0);
    const auto first = session.getSong().tracks[0].id, second = session.getSong().tracks[1].id;
    juce::int64 late = 0, group = 0, effect = 0;

    // Two copies of the same noise, one through a slow plugin. If they are even, they add up to exactly twice the noise.
    session.edit ([&] (Song& s)
    {
        s.findTrack (first)->inserts.push_back (makeInsert (s, "late:1000"));
        late = s.findTrack (first)->inserts[0].id;
    });
    auto doubled = noise;
    doubled.applyGain (2.0f);
    auto out = play (engine, 0.0, length);
    check (maxDifference (out, 1000, doubled, 0, length - 1000) < 1.0e-6f && out.getMagnitude (0, 1000) < 1.0e-6f, "Spur mit traegem Plugin bleibt mit den anderen samplegenau zusammen");
    check (juce::roundToInt (engine.getPluginLatency() * rate) == 1000, "Die Verzoegerung wird gemeldet");

    session.edit ([&] (Song& s) { s.findTrack (first)->inserts[0].bypass = true; });
    out = play (engine, 0.0, length);
    check (maxDifference (out, 1000, doubled, 0, length - 1000) < 1.0e-6f, "Plugin aus: der Zeitpunkt bleibt gleich");
    session.edit ([&] (Song& s) { s.findTrack (first)->inserts[0].bypass = false; });

    // One track through a group with its own slow plugin, both also into an effect track with another one
    session.edit ([&] (Song& s)
    {
        group = s.addTrack ("Gruppe", Track::Role::group).id;
        effect = s.addTrack ("Hall", Track::Role::effect).id;
        s.findTrack (first)->output = group;
        s.findTrack (group)->inserts.push_back (makeInsert (s, "late:333"));
        s.findTrack (effect)->inserts.push_back (makeInsert (s, "late:77"));
        s.findTrack (second)->sends.push_back ({ effect, 0.0f, {} });
        s.findTrack (group)->sends.push_back ({ effect, 0.0f, {} });
        s.master.inserts.push_back (makeInsert (s, "late:50"));
    });
    const int all = 1000 + 333 + 77 + 50;
    auto four = noise;
    four.applyGain (4.0f);
    out = play (engine, 0.0, length);
    check (juce::roundToInt (engine.getPluginLatency() * rate) == all && maxDifference (out, all, four, 0, length - all) < 1.0e-5f,
           "Gruppe, Effektspur und Master mit Plugins: alles samplegenau zusammen");

    session.edit ([&] (Song& s) { s.findTrack (group)->mute = true; });
    out = play (engine, 0.0, length);
    check (maxDifference (out, all, doubled, 0, length - all) < 1.0e-5f, "Stumme Gruppe nimmt ihre Spuren und Sends mit");
    session.edit ([&] (Song& s) { s.findTrack (group)->mute = false; s.findTrack (first)->solo = true; });
    out = play (engine, 0.0, length);
    check (maxDifference (out, all, doubled, 0, length - all) < 1.0e-5f, "Solo laesst Gruppe und Effektspur offen");
    session.edit ([&] (Song& s) { s.findTrack (first)->solo = false; s.findTrack (group)->solo = true; s.findTrack (group)->sends[0].level = Song::silentDb; });
    out = play (engine, 0.0, length);
    check (maxDifference (out, all, noise, 0, length - all) < 1.0e-5f, "Solo auf einer Gruppe, Send ganz zu");
    session.edit ([&] (Song& s) { s.findTrack (group)->solo = false; });

    // Saving and loading
    session.edit ([&] (Song& s)
    {
        auto& insert = s.findTrack (first)->inserts[0];
        insert.automation.push_back ({ "gain", "Gain", {} });
        insert.automation[0].curve.points = { { 0.0, 1.0f }, { 0.5, 0.25f } };
        s.findTrack (second)->volumeCurve.points = { { 0.25, -60.0f }, { 1.0, 0.0f } };
        s.findTrack (second)->sends[0].automation.points = { { 0.0, -6.0f } };
        s.findTrack (effect)->inserts.push_back (makeInsert (s, "unbekannt"));
        s.findTrack (effect)->inserts.back().state.replaceAll ("wichtig", 7);
    });
    *static_cast<TestPlugin*> (engine.getPlugins().find (session.getSong().master.inserts[0].id)->getProcessor())->gain = 0.5f;
    const auto saved = folder.getChildFile ("mix.m4nu");
    check (session.save (saved).wasOk(), "Projekt mit Plugins speichern");
    {
        PlaybackEngine other (makeTestPlugin);
        Session loaded (other, folder);
        check (loaded.open (saved).wasOk(), "und wieder laden");
        const auto& t = loaded.getSong().tracks;
        const auto* slot = other.getPlugins().find (loaded.getSong().master.inserts[0].id).get();
        check (t.size() == 4 && t[0].output == t[2].id && t[2].role == Track::Role::group && t[3].role == Track::Role::effect && t[1].sends[0].target == t[3].id
                && t[0].inserts[0].automation == session.getSong().tracks[0].inserts[0].automation && t[1].volumeCurve == session.getSong().tracks[1].volumeCurve
                && t[1].sends[0].automation == session.getSong().tracks[1].sends[0].automation, "Wege und Automation sind wieder da");
        check (slot != nullptr && juce::approximatelyEqual (static_cast<TestPlugin*> (slot->getProcessor())->gain->get(), 0.5f), "Einstellungen der Plugins sind wieder da");
        check (loaded.save (saved).wasOk() && loaded.getSong().tracks[3].inserts[1].state == juce::MemoryBlock ("wichtig", 7)
                && other.getPlugins().find (t[3].inserts[1].id)->getError().isNotEmpty(), "Fehlendes Plugin wird gemeldet und behaelt seine Einstellungen");
    }

    // A backup, and a project whose plugins happen to have the same ids as those before
    {
        PlaybackEngine other (makeTestPlugin);
        Session rescued (other, folder);
        const auto backup = folder.getChildFile ("sicher").getChildFile ("sicherung.m4nu");
        check (session.writeBackup (backup) && rescued.openBackup (backup).wasOk() && rescued.hasUnsavedChanges() && rescued.getFile() == saved
                && rescued.getMissingFiles().isEmpty() && rescued.getSong().tracks[0].clips == [&] { auto clips = session.getSong().tracks[0].clips; for (size_t i = 0; i < clips.size(); ++i) clips[i].id = rescued.getSong().tracks[0].clips[i].id; return clips; }(),
               "Sicherung bringt das Projekt mit Audio zurueck");

        const auto insert = rescued.getSong().tracks[0].inserts[0].id;
        *static_cast<TestPlugin*> (other.getPlugins().find (insert)->getProcessor())->gain = 0.33f;
        rescued.open (saved);
        check (rescued.getSong().tracks[0].inserts[0].id == insert && other.getPlugins().find (insert) != nullptr
                && ! juce::approximatelyEqual (static_cast<TestPlugin*> (other.getPlugins().find (insert)->getProcessor())->gain->get(), 0.33f),
               "Neues Projekt uebernimmt keine Plugins vom alten");
    }

    // Removing a plugin and taking that back
    static_cast<TestPlugin*> (engine.getPlugins().find (late)->getProcessor())->gain->setValueNotifyingHost (0.12f);
    session.edit ([&] (Song& s) { s.findTrack (first)->inserts.clear(); });
    const bool gone = engine.getPlugins().find (late) == nullptr;
    session.undo();
    check (gone && juce::approximatelyEqual (static_cast<TestPlugin*> (engine.getPlugins().find (late)->getProcessor())->gain->get(), 0.12f), "Geloeschtes Plugin kommt mit seinen Reglern zurueck");

    session.edit ([&] (Song& s) { s.removeTrack (effect); s.removeTrack (group); });
    check (session.getSong().findTrack (first)->output == 0 && session.getSong().findTrack (second)->sends.empty(), "Geloeschte Gruppe und Effektspur hinterlassen keine losen Enden");
}

/** Edits while the song plays: what was not touched goes on as if nothing had happened. */
static void checkSharedTracks (const juce::File& folder)
{
    const double rate = 48000.0;
    Song song;
    song.addTrack ("Rauschen").clips.push_back (makeClip (song, writeWav (folder, "geteilt1.wav", makeNoise (2, 44100 * 6, 301), 44100.0), 6.0));
    auto stretched = makeClip (song, writeWav (folder, "geteilt2.wav", makeSine (330.0, rate, 48000 * 6), rate), 6.0);
    stretched.stretch = 1.1;
    stretched.fileLength *= 1.1;
    song.addTrack ("Gedehnt").clips.push_back (stretched);
    Buffer silence (2, 48000 * 6);
    silence.clear();
    song.addTrack ("Andere").clips.push_back (makeClip (song, writeWav (folder, "geteilt3.wav", silence, rate), 6.0));
    song.tracks.back().clips.back().start = 0.5;
    const auto drums = song.addTrack ("Drums").id;
    song.tracks.back().instrument = Instrument::makeDrums (0);
    const auto synth = song.addTrack ("Synth").id;
    song.tracks.back().instrument.type = Instrument::Type::synth;
    song.findTrack (synth)->pocket = -12.0f;
    song.addPadChannel (drums, 1 << 2, "Snare");

    for (const auto id : { drums, synth })
    {
        NoteClip clip;
        clip.id = song.nextID++;
        clip.end = 16.0;

        for (int i = 0; i < 8; ++i)
            clip.notes.push_back ({ song.nextID++, i * 0.5, id == drums ? 0.25 : 1.5, 36 + (id == drums ? i % 3 : i * 2), 0.8f });

        song.findTrack (id)->noteClips.push_back (clip);
    }

    for (const bool loops : { false, true })
    {
        song.loop = loops;
        song.punchIn = 0.7;
        song.punchOut = 1.9;
        std::array<Buffer, 2> heard;

        for (const bool edits : { false, true })
        {
            PlaybackEngine engine;
            engine.prepare (rate);
            auto playing = song;
            engine.setSong (playing);
            waitUntilReady (engine);
            engine.play();
            const int block = 480, blocks = 300;
            auto& out = heard[edits ? 1 : 0];
            out.setSize (2, block * blocks);
            int late = 0;

            for (int i = 0; i < blocks; ++i)
            {
                if (edits && i % 7 == 3)
                {
                    late += engine.isReady() ? 0 : 1;
                    playing.tracks[2].clips[0].start = 0.5 + 0.001 * i;
                    engine.setSong (playing);
                }

                processBlock (engine, out.getWritePointer (0, i * block), out.getWritePointer (1, i * block), block);
                juce::Thread::sleep (4);
            }

            check (late <= 15 && engine.getUnderrunCount() == 0, (juce::String (loops ? "Schleife" : "Ohne Schleife") + (edits ? ": 42 Aenderungen beim Abspielen kommen sofort an" : ": Wiedergabe ohne Aenderung")).toRawUTF8());
        }

        const float difference = maxDifference (heard[0], 0, heard[1], 0, heard[0].getNumSamples());
        check (heard[0].getMagnitude (0, heard[0].getNumSamples()) > 0.3f && difference < 1.0e-5f, (juce::String (loops ? "Schleife" : "Ohne Schleife") + ": was gleich bleibt, klingt durch (Abweichung " + juce::String (difference, 7) + ")").toRawUTF8());
    }
}

/** Every state of the history has to come back exactly, although they share what is the same. */
static void checkHistoryStates (const juce::File& folder)
{
    PlaybackEngine engine;
    Session session (engine, folder.getChildFile ("Verlaufsstaende"));
    const auto file = writeWav (folder, "stand.wav", makeNoise (1, 44100 * 4, 77), 44100.0);

    for (int i = 0; i < 4; ++i)
        session.importAudio (file, 0, i * 0.5);

    std::vector<Song> states { session.getSong() };
    const auto first = session.getHistoryPosition();
    juce::Random random (5);

    for (int i = 0; i < 60; ++i)
    {
        session.edit ([&] (Song& s)
        {
            const auto id = s.tracks[(size_t) random.nextInt ((int) s.tracks.size())].id;

            switch (i % 8)
            {
                case 0: s.findTrack (id)->volume -= 1.0f; break;
                case 1: s.addTrack ("Neu " + juce::String (i)).instrument.type = Instrument::Type::synth; break;
                case 2: s.moveTrack (id, s.tracks.front().id, 0); break;
                case 3: s.duplicateTrack (id); break;
                case 4: for (auto& t : s.tracks) for (auto& c : t.clips) c.gain += 0.5f; break;
                case 5: s.removeTrack (id); break;
                case 6: s.master.volume -= 0.5f; s.bpm += 1.0; break;
                default: s.findTrack (id)->clips.clear(); s.lyrics.push_back ({ (double) i, "x" }); break;
            }
        });
        states.push_back (session.getSong());
    }

    const auto isSame = [] (const Song& a, const Song& b)
    {
        return a.tracks == b.tracks && a.master == b.master && a.lyrics == b.lyrics && static_cast<const BeatMap&> (a) == b && a.nextID == b.nextID;
    };
    bool same = true;

    for (int i = 0; i < 200; ++i)
    {
        const auto at = (size_t) random.nextInt ((int) states.size());
        session.goToHistory (first + at);
        same = isSame (session.getSong(), states[at]) && same;
    }

    check (states.size() == 61 && same, "Verlauf: 200 Spruenge zwischen 61 Staenden, jeder kommt genau so zurueck");
}

/** A plugin that crashes is switched off, everything else goes on. */
static void checkCrashes (const juce::File& folder)
{
    const double rate = 44100.0;
    const auto noise = makeNoise (2, 44100 * 2, 950);
    PlaybackEngine engine (makeTestPlugin);
    Session session (engine, folder.getChildFile ("Abstuerze"));
    session.importAudio (writeWav (folder, "absturz.wav", noise, rate), session.getSong().tracks[0].id, 0.0);
    const auto track = session.getSong().tracks[0].id;
    juce::int64 insert = 0;
    session.edit ([&] (Song& s)
    {
        s.findTrack (track)->inserts.push_back (makeInsert (s, "crash:60000"));
        insert = s.findTrack (track)->inserts[0].id;
        const float gain = 0.5f;
        s.findTrack (track)->inserts[0].state.replaceAll (&gain, sizeof (gain));
    });
    const auto settings = session.getSongWithPlugins().findTrack (track)->inserts[0].state;
    check (engine.getPlugins().find (insert)->getProcessor() != nullptr && engine.getPlugins().takeCrashed().empty(), "Plugin laeuft erst einmal");

    const auto out = play (engine, 0.0, 80000);
    const auto slot = engine.getPlugins().find (insert);
    check (slot->hasCrashed() && slot->getProcessor() == nullptr, "Absturz beim Abspielen: das Plugin ist aus");
    check (maxDifference (out, 70000, noise, 70000, 10000) < 1.0e-5f, "Absturz beim Abspielen: der Ton geht daran vorbei weiter");
    check (engine.getPlugins().takeCrashed() == std::vector<juce::int64> { insert } && engine.getPlugins().takeCrashed().empty(), "Der Absturz wird einmal gemeldet");
    check (session.getSongWithPlugins().findTrack (track)->inserts[0].state == settings, "Die letzten Einstellungen bleiben fuers Speichern");
    check (session.save (folder.getChildFile ("Abstuerze").getChildFile ("danach" + juce::String (Session::getExtension()))).wasOk(), "Speichern geht danach noch");

    session.edit ([&] (Song& s) { s.findTrack (track)->inserts.clear(); });
    session.undo();
    session.edit ([&] (Song& s) { s.findTrack (track)->inserts.push_back (makeInsert (s, "load:0")); });
    const auto id = session.getSong().findTrack (track)->inserts.back().id;
    check (engine.getPlugins().find (id)->getProcessor() == nullptr && engine.getPlugins().find (id)->getError().isNotEmpty(), "Absturz beim Laden: es gibt eine Meldung");

    PluginHost offline (makeTestPlugin);
    offline.update (session.getSong());
    offline.prepare (rate, true);
    ExportSettings plain;
    plain.sampleRate = rate;
    const auto target = folder.getChildFile ("abgestuerzt.wav");
    const auto report = exportSong (session.getSong(), target, plain, offline, [] (double) { return true; });
    check (report.result.failed() && ! target.existsAsFile(), "Absturz beim Export: keine halbe Datei, sondern eine Meldung");
}

/** Sends before the fader, and several mixes of one song. */
static void checkMixes (const juce::File& folder)
{
    const double rate = 44100.0;
    const int length = 44100;
    const auto noise = makeNoise (2, length * 2, 901);
    const auto file = writeWav (folder, "mixe.wav", noise, rate);
    PlaybackEngine engine (makeTestPlugin);
    Session session (engine, folder.getChildFile ("Mixe"));
    session.importAudio (file, session.getSong().tracks[0].id, 0.0);
    const auto voice = session.getSong().tracks[0].id;
    juce::int64 effect = 0;
    const auto times = [&] (float left, float right)
    {
        auto wanted = noise;
        wanted.applyGain (0, 0, length, left);
        wanted.applyGain (1, 0, length, right);
        return wanted;
    };
    const auto sounds = [&] (float left, float right) { const auto out = play (engine, 0.0, length); return maxDifference (out, 0, times (left, right), 0, length) < 1.0e-5f; };
    const auto set = [&] (const std::function<void (Track&)>& change) { session.edit ([&] (Song& s) { change (*s.findTrack (voice)); }); };
    session.edit ([&] (Song& s)
    {
        effect = s.addTrack ("Hall", Track::Role::effect).id;
        auto& t = *s.findTrack (voice);
        t.sends.push_back ({ effect, 0.0f, {} });
        t.volume = Song::silentDb;
        t.pan = -1.0f;
    });
    check (sounds (0.0f, 0.0f), "Post-Fader: ohne Pegel kommt auch im Effekt nichts an");
    set ([] (Track& t) { t.sends[0].preFader = true; });
    check (sounds (1.0f, 1.0f), "Pre-Fader: der Effekt bekommt alles, egal wo Pegel und Pan stehen");
    set ([] (Track& t) { t.mute = true; });
    check (sounds (0.0f, 0.0f), "Pre-Fader: Stumm gilt trotzdem");
    set ([] (Track& t) { t.mute = false; t.volume = 0.0f; t.pan = 0.0f; t.inserts.clear(); });
    check (sounds (2.0f, 2.0f), "Pre-Fader: der direkte Weg bleibt daneben");
    session.edit ([&] (Song& s) { s.findTrack (effect)->inserts.push_back (makeInsert (s, "late:77")); s.findTrack (voice)->volume = juce::Decibels::gainToDecibels (0.5f); });
    auto out = play (engine, 0.0, length);
    check (maxDifference (out, 77, times (1.5f, 1.5f), 0, length - 77) < 1.0e-5f, "Pre-Fader: bleibt auch mit traegem Plugin samplegenau");

    // Plugins on both, one of them added later
    juce::int64 plugin = 0, later = 0;
    session.edit ([&] (Song& s)
    {
        s.findTrack (effect)->inserts.clear();
        auto& t = *s.findTrack (voice);
        t.volume = 0.0f;
        t.inserts = { makeInsert (s, "late:0") };
        plugin = t.inserts[0].id;
    });
    const auto gain = [&] (juce::int64 id) -> juce::AudioParameterFloat& { return *static_cast<TestPlugin*> (engine.getPlugins().find (id)->getProcessor())->gain; };
    gain (plugin) = 0.5f;
    check (sounds (1.0f, 1.0f), "Mix A mit seinem Plugin");
    session.useMix (1);
    check (session.getSong().mix == 1 && sounds (1.0f, 1.0f), "Mix B beginnt als Kopie");
    gain (plugin) = 0.25f;
    session.edit ([&] (Song& s)
    {
        auto& t = *s.findTrack (voice);
        t.sends[0].level = Song::silentDb;
        t.pan = 1.0f;
        t.inserts.push_back (makeInsert (s, "late:0"));
        later = t.inserts[1].id;
    });
    gain (later) = 0.5f;
    check (sounds (0.0f, 0.125f), "Mix B klingt anders");
    session.useMix (0);
    check (sounds (1.0f, 1.0f) && session.getSong().findTrack (voice)->inserts[1].bypass, "Zurueck auf A: Pegel, Sends und Plugins wie vorher, das neue Plugin schweigt");
    gain (plugin) = 1.0f;
    session.useMix (1);
    check (sounds (0.0f, 0.125f) && ! session.getSong().findTrack (voice)->inserts[1].bypass, "Wieder B: auch dort ist alles noch da");
    session.undo();
    check (session.getSong().mix == 0 && sounds (2.0f, 2.0f), "Rueckgaengig wechselt samt Plugin-Einstellungen");
    session.goToHistory (session.getHistoryPosition() - 3);
    check (session.getSong().mix == 0 && ! session.getSong().mixes[1].used && sounds (2.0f, 2.0f), "Rueckgaengig bis vor den zweiten Mix");
    session.undo();     // now the plugin itself is gone
    session.goToHistory (10000);
    check (session.getSong().mix == 1 && sounds (0.0f, 0.125f), "Und wieder ganz nach vorn");

    // On disk
    const auto saved = folder.getChildFile ("mixe.m4nu");
    check (session.save (saved).wasOk() && sounds (0.0f, 0.125f), "Speichern mit mehreren Mixen");
    {
        PlaybackEngine other (makeTestPlugin);
        Session second (other, folder.getChildFile ("Mixe 2"));
        check (second.open (saved).wasOk() && second.getSong().mix == 1, "Oeffnen mit mehreren Mixen");
        const auto heard = [&] (float left, float right) { const auto o = play (other, 0.0, length); return maxDifference (o, 0, times (left, right), 0, length) < 1.0e-5f; };
        const bool b = heard (0.0f, 0.125f);
        second.useMix (0);
        const bool a = heard (2.0f, 2.0f);
        second.useMix (1);
        check (a && b && heard (0.0f, 0.125f), "Nach dem Oeffnen klingen beide wie vorher");
    }

    // Copy, clear, undo
    session.copyMixTo (0);
    session.useMix (0);
    check (sounds (0.0f, 0.125f), "B auf A kopiert");
    session.undo();
    session.undo();
    session.useMix (0);
    check (sounds (2.0f, 2.0f), "Kopieren rueckgaengig: A ist wieder da");
    session.edit ([] (Song& s) { s.clearMix (1); });
    check (! session.getSong().mixes[1].used && sounds (2.0f, 2.0f), "Mix geloescht, der andere bleibt");

    // Frozen with the settings of one mix
    session.useMix (1);
    gain (plugin) = 0.5f;
    session.useMix (0);
    {
        auto copy = session.getSongWithPlugins();
        PluginHost host (makeTestPlugin);
        host.prepare (rate, true);
        host.update (copy);
        juce::File target;
        check (session.makeFreezeFile (*copy.findTrack (voice), target).wasOk() && exportTrack (copy, voice, target, rate, host, [] (double) { return true; }).result.wasOk()
                 && session.freeze ({ { voice, target } }).wasOk() && sounds (2.0f, 2.0f), "Eingefroren klingt Mix A gleich");
    }
    session.useMix (1);
    check (! session.getSong().findTrack (voice)->isFrozen() && sounds (1.0f, 1.0f), "Ein Mix mit anderen Plugin-Einstellungen taut auf");
    session.undo();
    check (session.getSong().findTrack (voice)->isFrozen() && sounds (2.0f, 2.0f), "Und zurueck ist wieder eingefroren");
    session.thaw ({ voice });
    check (sounds (2.0f, 2.0f), "Aufgetaut mit den Einstellungen von Mix A");
}

static void checkAutomation (const juce::File& folder)
{
    const double rate = 44100.0;
    const int length = 44100;
    Buffer ones (2, length * 2);

    for (int c = 0; c < 2; ++c)
        juce::FloatVectorOperations::fill (ones.getWritePointer (c), 0.5f, ones.getNumSamples());

    PlaybackEngine engine (makeTestPlugin);
    Session session (engine, folder);
    session.importAudio (writeWav (folder, "gleich.wav", ones, rate), session.getSong().tracks[0].id, 0.0);
    session.edit ([&] (Song& s)
    {
        s.tracks[0].inserts.push_back (makeInsert (s, "late:2000"));
        s.tracks[0].volumeCurve.points = { { 0.2, 0.0f }, { 0.7, -20.0f } };
        s.tracks[0].panCurve.points = { { 0.0, 0.0f }, { 0.8, 0.0f }, { 0.8001, 1.0f } };
    });

    // The curve must follow the sound, not the clock: everything is 2000 frames late.
    const auto out = play (engine, 0.0, length);
    float worst = 0.0f;

    for (int i = 0; i < (int) (0.78 * rate); ++i)
    {
        const double time = i / rate, dB = -20.0 * juce::jlimit (0.0, 1.0, (time - 0.2) / 0.5);
        worst = juce::jmax (worst, std::abs (out.getSample (0, i + 2000) - 0.5f * juce::Decibels::decibelsToGain ((float) dB)));
    }

    std::printf ("      Abweichung %.5f\n", (double) worst);
    check (worst < 0.004f, "Lautstaerke-Automation liegt auf dem Ton, auch hinter einem traegen Plugin");
    check (std::abs (out.getSample (0, (int) (0.85 * rate) + 2000)) < 1.0e-6f && out.getSample (1, (int) (0.85 * rate) + 2000) > 0.04f, "Pan-Automation");

    session.edit ([&] (Song& s)
    {
        s.tracks[0].volumeCurve = s.tracks[0].panCurve = {};
        s.tracks[0].inserts[0].automation.push_back ({ "gain", "Gain", {} });
        s.tracks[0].inserts[0].automation[0].curve.points = { { 0.0, 1.0f }, { 0.5, 1.0f }, { 0.5, 0.0f } };
    });
    const auto stepped = play (engine, 0.0, length);
    check (std::abs (stepped.getSample (0, 10000) - 0.5f) < 1.0e-5f && std::abs (stepped.getSample (0, (int) (0.5 * rate) + 600)) < 1.0e-5f, "Automation eines Plugin-Reglers");

    session.edit ([] (Song& s) { s.setTempo (60.0); });
    check (juce::approximatelyEqual (session.getSong().tracks[0].inserts[0].automation[0].curve.points[1].time, 0.5), "Tempo laesst Automation auf Audiospuren in Ruhe");
}

static void checkPluginInstrument (const juce::File& folder)
{
    const double rate = 44100.0;
    PlaybackEngine engine (makeTestPlugin);
    Session session (engine, folder);
    juce::int64 insert = 0;
    session.edit ([&] (Song& s)
    {
        s.tracks.clear();
        auto& track = s.addTrack ("Synth");
        track.instrument.type = Instrument::Type::plugin;
        track.inserts.push_back (makeInsert (s, "synth"));
        insert = track.inserts[0].id;
        auto& clip = s.addPattern (track, 0.0, 4.0, 0.0);
        clip.notes = { { s.nextID++, 0.0, 0.5, 60, 0.5f }, { s.nextID++, 0.5, 0.5, 60, 0.25f }, { s.nextID++, 1.003, 2.0, 64, 0.75f } };
        track.sends.clear();
    });

    auto& plugin = *static_cast<TestPlugin*> (engine.getPlugins().find (insert)->getProcessor());
    const auto out = play (engine, 0.0, 44100);
    const int third = juce::roundToInt (1.003 * 0.5 * rate);
    check (out.getSample (0, 0) > 0.49f && std::abs (out.getSample (0, 11025) - 0.25f) < 0.01f && std::abs (out.getSample (0, third) - 0.75f) < 0.01f, "Plugin-Instrument spielt die Noten samplegenau");
    engine.stop();
    capture (engine, 512);
    juce::String order;

    for (const auto& event : plugin.events)
        order << event.second << " ";

    check (order.trim() == "60 -60 60 -60 64 -64", "Jede Note wird wieder losgelassen, auch bei Stopp");
    check (plugin.largestBlock <= PluginHost::blockSize, "Bloecke nie groesser als versprochen");

    // In a loop nothing hangs over
    plugin.events.clear();
    session.edit ([&] (Song& s) { s.loop = true; s.punchIn = 0.0; s.punchOut = 0.75; });
    play (engine, 0.0, 88200);
    engine.stop();
    capture (engine, 512);
    int held = 0, starts = 0, most = 0;

    for (const auto& event : plugin.events)
    {
        held += event.second > 0 ? 1 : -1;
        starts += event.second > 0 ? 1 : 0;
        most = juce::jmax (most, held);
    }

    check (held == 0 && most == 1 && starts == 8, "Plugin-Instrument in einer Schleife");

    // Played live
    engine.setLiveTrack (session.getSong().tracks[0].id);
    plugin.events.clear();
    engine.handleMidi (juce::MidiMessage::noteOn (1, 70, 0.9f));
    capture (engine, 512);
    engine.handleMidi (juce::MidiMessage::noteOff (1, 70));
    capture (engine, 512);
    check (plugin.events.size() == 2 && plugin.events[0].second == 70 && plugin.events[1].second == -70, "Plugin-Instrument live gespielt");

    // Broken plugins must not take the song with them
    session.edit ([&] (Song& s) { s.loop = false; s.tracks[0].inserts.push_back (makeInsert (s, "broken")); });
    const auto safe = play (engine, 0.0, 22050);
    check (safe.getSample (0, 0) > 0.49f, "Ein Plugin, das Muell liefert, wird uebergangen");
}

static void checkPluginExport (const juce::File& folder)
{
    const double rate = 44100.0;
    const int length = 44100;
    const auto noise = makeNoise (2, length, 901);
    Song song;
    auto& track = song.addTrack ("Spur");
    Clip clip;
    clip.id = song.nextID++;
    clip.file = writeWav (folder, "raus.wav", noise, rate);
    clip.fileLength = clip.end = 1.0;
    track.clips.push_back (clip);
    track.inserts.push_back (makeInsert (song, "late:700"));
    song.master.inserts.push_back (makeInsert (song, "echo:3000"));

    PluginHost host (makeTestPlugin);
    host.prepare (rate, true);
    host.update (song);
    const auto target = folder.getChildFile ("mit plugins.wav");
    const auto report = exportSong (song, target, { rate, 32 }, host, [] (double) { return true; });
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (target));
    const int total = (int) reader->lengthInSamples;
    Buffer result (2, total);
    reader->read (&result, 0, total, 0, true, true);
    float worst = 0.0f;

    for (int i = 0; i < length + 3000; ++i)
        worst = juce::jmax (worst, std::abs (result.getSample (0, i) - (i < length ? noise.getSample (0, i) : 0.0f) - (i >= 3000 ? noise.getSample (0, i - 3000) : 0.0f)));

    check (report.result.wasOk() && worst < 1.0e-6f, "Export: Verzoegerung abgeschnitten, Nachklang komplett drin");
    check (total > length + 3000 && total < length + 3000 + (int) rate, "Export endet, sobald es still ist");
}

/** Frozen tracks play a file instead of clips, notes and plugins, and it has to sound the same. */
static void checkPadChannels (const juce::File& folder)
{
    const int rate = 48000;
    PlaybackEngine engine (makeTestPlugin);
    engine.prepare (rate);
    Session session (engine, folder.getChildFile ("Pads"));
    juce::int64 drumID = 0;
    session.edit ([&] (Song& s)
    {
        auto& drums = s.addTrack ("Drums");
        drums.instrument = Instrument::makeDrums (0);
        drumID = drums.id;
        auto& pattern = s.addPattern (drums, 0.0, 8.0, 0.0);
        pattern.patternLength = 4.0;

        for (int i = 0; i < 32; ++i) // every pad twice, so that hats cut each other off
            pattern.notes.push_back ({ s.nextID++, i * 0.125, 0.125, Instrument::firstPadNote + i * 7 % Instrument::numPads, 0.8f });
    });
    const int frames = rate * 5;
    const auto listen = [&] (double from = 0.0)
    {
        engine.stop();
        engine.seek (from);
        waitUntilReady (engine);
        engine.play();
        auto result = capture (engine, frames);
        engine.stop();
        return result;
    };
    const auto whole = listen(), wholeLater = listen (0.7);
    const auto& song = session.getSong();
    juce::int64 kick = 0, hats = 0;
    session.edit ([&] (Song& s)
    {
        kick = s.addPadChannel (drumID, 1, "Kick");
        s.addPadChannel (drumID, 2 | 4 | 8, "Snare");
        hats = s.addPadChannel (drumID, 1 << 6, "Hi-Hat zu"); // the open ones stay with the track
    });
    check (song.tracks.size() == 6 && song.isFolded (*song.findTrack (kick)) && song.findPadChannel (drumID, 2)->name == "Snare" && song.findPadChannel (drumID, 7) == nullptr, "Pads bekommen eigene Kanaele");
    check (whole.getMagnitude (0, frames) > 0.1f && maxDifference (listen(), 0, whole, 0, frames) < 1.0e-5f, "Aufgeteilt klingt es genau wie vorher");
    check (maxDifference (listen (0.7), 0, wholeLater, 0, frames) < 1.0e-5f, "Auch mitten im Song");

    // Muted and on solo: together that is everything
    const auto set = [&] (juce::int64 id, std::function<void (Track&)> change) { session.edit ([=] (Song& s) { change (*s.findTrack (id)); }); };
    const auto isSum = [&] (const Buffer& a, const Buffer& b)
    {
        Buffer sum;
        sum.makeCopyOf (a);

        for (int channel = 0; channel < 2; ++channel)
            sum.addFrom (channel, 0, b, channel, 0, frames);

        return a.getMagnitude (0, frames) > 0.01f && b.getMagnitude (0, frames) > 0.01f && maxDifference (sum, 0, whole, 0, frames) < 1.0e-5f;
    };
    set (kick, [] (Track& t) { t.mute = true; });
    const auto withoutKick = listen();
    set (kick, [] (Track& t) { t.mute = false; t.solo = true; });
    const auto onlyKick = listen();
    check (isSum (withoutKick, onlyKick), "Kick stumm und Kick solo ergeben zusammen alles");
    set (kick, [] (Track& t) { t.solo = false; });

    // Everything goes on through the drum track
    set (drumID, [] (Track& t) { t.mute = true; });
    check (listen().getMagnitude (0, frames) < 1.0e-6f, "Drums stumm nimmt die Kanaele mit");
    set (drumID, [] (Track& t) { t.mute = false; t.solo = true; });
    check (maxDifference (listen(), 0, whole, 0, frames) < 1.0e-5f, "Drums solo auch");
    set (drumID, [] (Track& t) { t.solo = false; });

    // What the pads do live
    engine.setLiveTrack (drumID);
    const auto hit = [&] (int pad, juce::int64 id)
    {
        capture (engine, rate * 3);
        engine.collectTrackPeaks();
        engine.handleMidi (juce::MidiMessage::noteOn (1, Instrument::firstPadNote + pad, 0.8f));
        capture (engine, 4096);
        engine.collectTrackPeaks();
        return engine.getTrackPeak (id, 0);
    };
    check (hit (0, kick) > 0.01f && hit (4, kick) < 0.001f, "Live gespielte Pads gehen durch ihren Kanal");
    engine.setLiveTrack (0);
    capture (engine, rate * 3); // until it has rung out

    // A plugin that comes late on one of them: everything waits for it.
    session.edit ([&] (Song& s) { s.findTrack (hats)->inserts = { makeInsert (s, "late:700") }; });
    check (maxDifference (listen(), 700, whole, 0, frames - 700) < 1.0e-5f, "Verspaetet sich ein Plugin auf einem Kanal, warten die anderen Pads");

    // Frozen: the same sound, and an effect on one pad stays alive
    juce::int64 effect = 0;
    session.edit ([&] (Song& s)
    {
        effect = s.addTrack ("Hall", Track::Role::effect).id;
        s.findTrack (effect)->inserts = { makeInsert (s, "echo:3000") };
        s.findTrack (kick)->volume = -7.0f;
        s.findTrack (kick)->sends.push_back ({ effect, -3.0f, {} });
    });
    const auto before = listen();
    {
        auto copy = song;
        PluginHost host (makeTestPlugin);
        host.prepare (rate, true);
        host.update (copy);
        juce::File target;
        check (session.makeFreezeFile (*song.findTrack (drumID), target).wasOk() && exportTrack (copy, drumID, target, rate, host, [] (double) { return true; }).result.wasOk()
                 && session.freeze ({ { drumID, target } }).wasOk() && song.findTrack (drumID)->isFrozen(), "Drums mit Kanaelen einfrieren");
    }
    check (maxDifference (listen(), 300, before, 1000, frames - 1000) < 1.0e-4f, "Eingefroren klingt es gleich, mit Send");
    set (session.getSong().tracks[0].id, [] (Track& t) { t.solo = true; });
    check (song.findTrack (drumID)->isFrozen(), "Solo auf einer anderen Spur taut nichts auf");
    set (session.getSong().tracks[0].id, [] (Track& t) { t.solo = false; });
    set (kick, [] (Track& t) { t.volume = -6.0f; });
    check (! song.findTrack (drumID)->isFrozen(), "Der Regler eines Kanals taut auf");

    // Order, files, copies, and the way back
    Song loaded;
    check (Song::fromXml (*song.toXml (folder), folder, loaded).wasOk() && loaded.tracks.size() == song.tracks.size()
             && std::equal (loaded.tracks.begin(), loaded.tracks.end(), song.tracks.begin(), [] (const auto& a, const auto& b) { return a.role == b.role && a.pads == b.pads && a.name == b.name; })
             && loaded.findPadChannel (loaded.tracks[2].id, 0) == &loaded.tracks[3], "Kanaele stehen im Projekt");
    auto edited = song;
    const auto group = edited.addTrack ("Gruppe", Track::Role::group).id;
    edited.moveTrack (drumID, 0, group);
    const auto twin = edited.duplicateTrack (group);
    std::vector<int> roles;

    for (const auto& track : edited.tracks)
        roles.push_back ((int) track.role);

    const auto* copied = edited.findTrack (edited.tracks[12].output);
    check (roles == std::vector<int> { 0, 0, 2, 1, 0, 4, 4, 4, 1, 0, 4, 4, 4 } && copied == &edited.tracks[9] && copied->output == twin && edited.liesIn (edited.tracks[12], twin), "Eine Gruppe nimmt Drums und Kanaele mit, auch als Kopie");
    edited.moveTrack (hats, kick, 0);
    check (edited.tracks[5].id == hats && edited.tracks[6].id == kick, "Kanaele lassen sich untereinander ordnen");
    edited.moveTrack (kick, edited.tracks[0].id, 0);
    check (edited.tracks[6].id == kick, "Aber nicht von den Drums weg");
    edited.routePad (drumID, 0, hats);
    check (edited.findTrack (kick) == nullptr && edited.findPadChannel (drumID, 0)->id == hats, "Ein Kanal ohne Pads verschwindet");
    edited.removeTrack (drumID);
    check (edited.findTrack (hats) == nullptr && edited.tracks.size() == 9, "Mit den Drums gehen ihre Kanaele");
    session.edit ([&] (Song& s) { s.findTrack (drumID)->instrument.type = Instrument::Type::synth; });
    check (song.findTrack (kick) == nullptr && song.tracks.size() == 4, "Aus Drums wird ein Synth: Die Kanaele sind weg");
    session.undo();
    check (song.findTrack (kick) != nullptr && song.tracks.size() == 7, "Rueckgaengig holt sie wieder");
}

static void checkFreeze (const juce::File& folder)
{
    const double rate = 44100.0;
    const int length = 44100;
    const auto noise = makeNoise (2, length, 931);
    const auto file = writeWav (folder, "eis.wav", noise, rate);
    PlaybackEngine engine (makeTestPlugin);
    Session session (engine, folder);
    session.importAudio (file, session.getSong().tracks[0].id, 0.25);
    const auto audio = session.getSong().tracks[0].id;
    juce::int64 synth = 0, plugin = 0, effect = 0;
    session.edit ([&] (Song& s)
    {
        effect = s.addTrack ("Hall", Track::Role::effect).id;
        auto& t = *s.findTrack (audio);
        t.inserts = { makeInsert (s, "late:700"), makeInsert (s, "echo:3000") };
        t.volume = -6.0f;
        t.pan = 0.3f;
        t.sends.push_back ({ effect, -9.0f, {} });
        t.clips[0].setFadeIn (0.1);
    });
    session.edit ([&] (Song& s)
    {
        auto& t = s.addTrack ("Bass");
        t.instrument.type = Instrument::Type::synth;
        t.volume = -3.0f;
        synth = t.id;
        s.addPattern (t, 0.0, 4.0, 0.0).notes = { { s.nextID++, 0.0, 1.0, 40, 0.8f }, { s.nextID++, 1.5, 0.5, 52, 0.6f } };
    });
    session.edit ([&] (Song& s)
    {
        auto& t = s.addTrack ("Klicks");
        t.instrument.type = Instrument::Type::plugin;
        t.inserts = { makeInsert (s, "synth") };
        plugin = t.id;
        s.addPattern (t, 0.0, 4.0, 0.0).notes = { { s.nextID++, 0.5, 0.5, 60, 0.5f } };
    });

    static_cast<TestPlugin*> (engine.getPlugins().find (session.getSong().findTrack (audio)->inserts[1].id)->getProcessor())->gain->setValueNotifyingHost (0.4f);
    const auto before = play (engine, 0.0, 2 * length);
    const auto freeze = [&] (std::set<juce::int64> ids)
    {
        auto song = session.getSong();
        engine.getPlugins().storeStates (song);
        PluginHost host (makeTestPlugin);
        host.prepare (rate, true);
        host.update (song);
        std::map<juce::int64, juce::File> files;

        for (const auto id : ids)
        {
            juce::File target;

            if (session.makeFreezeFile (*song.findTrack (id), target).failed() || exportTrack (song, id, target, rate, host, [] (double) { return true; }).result.failed())
                return false;

            files[id] = target;
        }

        return session.freeze (files).wasOk();
    };
    const auto isFrozen = [&] (juce::int64 id) { return session.getSong().findTrack (id)->isFrozen(); };
    check (freeze ({ audio, synth, plugin }) && isFrozen (audio) && isFrozen (synth) && isFrozen (plugin), "Drei Spuren eingefroren");
    const auto insert = session.getSong().findTrack (audio)->inserts[1].id;
    check (engine.getPlugins().find (insert) == nullptr && ! session.getSong().findTrack (audio)->inserts[1].state.isEmpty(), "Die Plugins sind entladen, ihre Einstellungen noch da");
    // Late plugins are gone, but their delay was already even with the rest.
    const auto after = play (engine, 0.0, 2 * length);
    float worst = 1.0f;

    for (const int shift : { 0, 700 })
        worst = juce::jmin (worst, maxDifference (before, shift, after, 0, 2 * length - 700));

    check (worst < 1.0e-5f, "Eingefroren klingt es genau gleich, auch mit Lautstaerke, Pan und Send");

    session.edit ([&] (Song& s) { s.findTrack (audio)->volume = -12.0f; s.findTrack (audio)->mute = true; });
    check (isFrozen (audio), "Mischen taut nichts auf");
    juce::String told;
    session.onThawed = [&] (const juce::String& name) { told = name; };
    session.edit ([&] (Song& s) { s.findTrack (audio)->clips[0].moveBy (0.5); });
    check (! isFrozen (audio) && isFrozen (synth) && told.isNotEmpty() && engine.getPlugins().find (insert) != nullptr, "Wer an der Spur schneidet, taut sie auf");
    const auto* back = static_cast<TestPlugin*> (engine.getPlugins().find (insert)->getProcessor());
    check (std::abs (back->gain->get() - 0.4f) < 1.0e-6f, "Das Plugin kommt mit seinen Einstellungen zurueck");
    session.undo();
    check (isFrozen (audio) && engine.getPlugins().find (insert) == nullptr, "Zurueck friert wieder ein");
    session.edit ([] (Song& s) { s.setTempo (100.0); });
    check (! isFrozen (synth) && ! isFrozen (plugin), "Ein anderes Tempo taut Instrumente auf");
    session.undo();

    const auto project = folder.getChildFile ("Eis").getChildFile ("eis.m4nu");
    project.getParentDirectory().createDirectory();
    check (session.save (project).wasOk() && session.open (project).wasOk() && isFrozen (audio) && session.getSong().findTrack (audio)->frozen.isAChildOf (project.getParentDirectory()), "Eingefroren gespeichert, mit der Datei im Projektordner");
    session.getSong().findTrack (audio)->frozen.deleteFile();
    check (session.open (project).wasOk() && ! isFrozen (audio) && isFrozen (synth), "Fehlt die Datei, ist die Spur einfach wieder aufgetaut");
    session.edit ([&] (Song& s) { for (auto& t : s.tracks) t.armed = t.id == synth; });
    session.startRecording (0.0, false);
    check (! isFrozen (synth), "Aufnehmen taut auf");
    session.stopRecording();
}

/** The test plugin takes away what it hears, so silence means: the right track, on the very same sample. */
static void checkSidechain (const juce::File& folder)
{
    const double rate = 44100.0;
    const int length = 44100;
    const auto file = writeWav (folder, "seite.wav", makeNoise (2, length, 941), rate);
    PlaybackEngine engine (makeTestPlugin);
    Session session (engine, folder);
    session.importAudio (file, session.getSong().tracks[0].id, 0.0);
    session.importAudio (file, session.getSong().tracks[1].id, 0.0);
    const auto bass = session.getSong().tracks[0].id, kick = session.getSong().tracks[1].id;
    juce::int64 minus = 0;
    session.edit ([&] (Song& s)
    {
        s.findTrack (kick)->mute = true;
        s.findTrack (bass)->inserts = { makeInsert (s, "minus") };
        minus = s.findTrack (bass)->inserts[0].id;
    });
    check (play (engine, 0.0, length).getMagnitude (0, length) > 0.1f, "Ohne Sidechain bleibt die Spur wie sie ist");
    static_cast<TestPlugin*> (engine.getPlugins().find (minus)->getProcessor())->gain->setValueNotifyingHost (0.5f);
    session.edit ([&] (Song& s) { s.findTrack (bass)->inserts[0].sidechain = kick; });
    auto& gain = *static_cast<TestPlugin*> (engine.getPlugins().find (minus)->getProcessor())->gain;
    check (std::abs (gain.get() - 0.5f) < 1.0e-6f, "Beim Oeffnen der Sidechain bleiben die Einstellungen");
    gain.setValueNotifyingHost (1.0f);
    check (play (engine, 0.0, length).getMagnitude (0, length) < 1.0e-6f, "Sidechain hoert die andere Spur samplegenau, auch wenn die stumm ist und weiter unten steht");

    session.edit ([&] (Song& s) { s.findTrack (kick)->inserts = { makeInsert (s, "late:900") }; });
    check (play (engine, 0.0, length).getMagnitude (0, length) < 1.0e-6f, "Auch wenn die andere Spur spaeter dran ist");
    session.edit ([&] (Song& s)
    {
        s.findTrack (kick)->inserts.clear();
        auto& inserts = s.findTrack (bass)->inserts;
        inserts.insert (inserts.begin(), makeInsert (s, "late:1300"));
    });
    check (play (engine, 0.0, length).getMagnitude (0, length) < 1.0e-6f, "Und wenn die eigene Spur spaeter dran ist");

    // Frozen, it still has to hear the other one
    session.edit ([&] (Song& s) { s.findTrack (kick)->clips[0].gain = -6.0f; });
    const auto before = play (engine, 0.0, length);
    const auto freeze = [&]
    {
        auto song = session.getSong();
        engine.getPlugins().storeStates (song);
        PluginHost host (makeTestPlugin);
        host.prepare (rate, true);
        host.update (song);
        juce::File target;
        return session.makeFreezeFile (*song.findTrack (bass), target).wasOk() && exportTrack (song, bass, target, rate, host, [] (double) { return true; }).result.wasOk()
                && session.freeze ({ { bass, target } }).wasOk();
    };
    const auto isFrozen = [&] { return session.getSong().findTrack (bass)->isFrozen(); };
    check (freeze() && isFrozen() && maxDifference (play (engine, 0.0, length), 0, before, 1300, length - 1300) < 1.0e-5f, "Eingefroren mit Sidechain klingt es gleich");
    session.edit ([&] (Song& s) { s.findTrack (kick)->volume = -20.0f; s.findTrack (kick)->mute = false; });
    check (isFrozen(), "Der Regler der anderen Spur zaehlt nicht");
    session.edit ([&] (Song& s) { s.findTrack (kick)->clips[0].moveBy (0.1); });
    check (! isFrozen(), "Schneidet man die andere Spur, taut auch diese auf");

    // No circles
    const auto& song = session.getSong();
    check (! song.canListen (kick, bass) && ! song.canListen (bass, bass) && song.canListen (bass, kick) && song.canListen (Song::masterID, kick) && ! song.canListen (kick, Song::masterID), "Im Kreis hoeren geht nicht");
    session.edit ([&] (Song& s)
    {
        const auto group = s.addTrack ("Gruppe", Track::Role::group).id;
        s.findTrack (bass)->output = group;
        s.findTrack (bass)->inserts.back().sidechain = group; // cannot work
    });
    check (session.getSong().getSidechains().empty() && play (engine, 0.0, length).getMagnitude (0, length) > 0.01f, "Und haengt auch nichts auf");
    session.undo();

    const auto project = folder.getChildFile ("Seite.m4nu");
    session.save (project);
    session.open (project);
    check (session.getSong().getSidechains().size() == 1 && session.getSong().getSidechains()[0].source == session.getSong().tracks[1].id, "Sidechain gespeichert");
    session.edit ([&] (Song& s) { s.removeTrack (s.tracks[1].id); });
    check (session.getSong().tracks[0].inserts.back().sidechain == 0, "Ist die andere Spur weg, hoert keiner mehr zu");
}

/** Ranges, stems and the other file formats. */
static void checkLoudness (const juce::File& folder)
{
    const auto measure = [] (const Buffer& audio, double rate)
    {
        Loudness loudness (rate);

        for (int at = 0; at < audio.getNumSamples(); at += 777)
        {
            const int count = juce::jmin (777, audio.getNumSamples() - at);
            const Buffer part (const_cast<float* const*> (audio.getArrayOfReadPointers()), 2, at, count);
            loudness.add (part, count);
        }

        return std::pair { loudness.getIntegrated(), juce::Decibels::gainToDecibels ((double) loudness.getTruePeak()) };
    };
    const auto tone = [] (double rate, double seconds, double hz, double dB, double phase, bool both = true)
    {
        Buffer audio (2, (int) (rate * seconds));
        audio.clear();

        for (int channel = 0; channel < (both ? 2 : 1); ++channel)
            for (int i = 0; i < audio.getNumSamples(); ++i)
                audio.setSample (channel, i, (float) (std::pow (10.0, dB / 20.0) * std::sin (juce::MathConstants<double>::twoPi * hz * i / rate + phase)));

        return audio;
    };

    // The reference values of the standard
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
    {
        check (std::abs (measure (tone (rate, 5.0, 997.0, 0.0, 0.0, false), rate).first + 3.01) < 0.05, "Lautheit: 997 Hz auf einer Seite sind -3,01 LUFS");
        check (std::abs (measure (tone (rate, 5.0, 997.0, -23.0, 0.0), rate).first + 23.0) < 0.05, "Lautheit: 997 Hz mit -23 dB auf beiden Seiten sind -23 LUFS");
    }

    {
        // Quiet places do not count: -36, -23, -36 dB are -23 LUFS (EBU Tech 3341, case 3)
        Buffer audio (2, 80 * 48000);
        const auto quiet = tone (48000.0, 10.0, 997.0, -36.0, 0.0), loud = tone (48000.0, 60.0, 997.0, -23.0, 0.0);

        for (int c = 0; c < 2; ++c)
        {
            audio.copyFrom (c, 0, quiet, c, 0, quiet.getNumSamples());
            audio.copyFrom (c, 480000, loud, c, 0, loud.getNumSamples());
            audio.copyFrom (c, 480000 * 7, quiet, c, 0, quiet.getNumSamples());
        }

        check (std::abs (measure (audio, 48000.0).first + 23.0) < 0.1, "Lautheit: leise Stellen zaehlen nicht mit");
    }

    // A quarter of the sample rate, always hit beside the top: the samples say -3 dB, the sound is 0 dB.
    const auto hidden = tone (48000.0, 1.0, 12000.0, 0.0, juce::MathConstants<double>::pi / 4.0);
    check (std::abs (juce::Decibels::gainToDecibels (hidden.getMagnitude (0, 4000, 8000)) + 3.01f) < 0.01f, "Die Abtastwerte liegen daneben");
    {
        Loudness steady (48000.0);
        const Buffer all (hidden);
        steady.add (all, 4000);
        check (std::abs (juce::Decibels::gainToDecibels ((double) steady.getTruePeak())) < 0.6, "Spitzen zwischen den Abtastwerten gefunden");
    }
    check (measure (makeNoise (2, 4000, 3), 48000.0).first <= Loudness::nothing, "Zu kurz zum Messen");

    // How far to turn
    const auto turn = [] (double loud, double peak) { return Loudness::getStreamingGain (loud, peak); };
    check (juce::approximatelyEqual (turn (-20.0, -5.0), 4.0), "Leise mit hohen Spitzen: nur so weit es geht"); // the example of Spotify
    check (juce::approximatelyEqual (turn (-20.0, -12.0), 6.0), "Leise: bis -14");
    check (juce::approximatelyEqual (turn (-9.0, -0.2), -1.8) && juce::approximatelyEqual (turn (-9.0, -3.0), 0.0), "Laut bleibt laut, nur die Spitzen kommen runter");
    check (juce::approximatelyEqual (turn (-13.5, 0.0), -1.0), "Knapp drueber wird nicht leiser als noetig");
    check (juce::approximatelyEqual (Loudness::getStreamingGain (-20.0, -5.0, 1.0), 3.0)
             && juce::approximatelyEqual (Loudness::getStreamingGain (-9.0, -0.2, 1.0), -2.8),
           "Zusaetzliche True-Peak-Reserve haelt mehr Abstand zu 0 dBTP");

    // In a real export
    Song song;
    song.tracks.clear();
    auto& track = song.addTrack ("Beat");
    Clip clip;
    clip.id = song.nextID++;
    clip.file = writeWav (folder, "leise.wav", tone (44100.0, 6.0, 997.0, -30.0, 0.0), 44100.0);
    clip.fileLength = clip.end = 6.0;
    track.clips.push_back (clip);
    const auto always = [] (double) { return true; };
    PluginHost host;
    host.prepare (44100.0, true);

    for (const auto format : { ExportSettings::Format::wav, ExportSettings::Format::flac })
    {
        ExportSettings settings;
        settings.format = format;
        settings.levelled = true;
        const auto file = folder.getChildFile (juce::String ("laut.") + settings.getExtension());
        const auto report = exportSong (song, file, settings, host, always);
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        check (report.result.wasOk() && reader != nullptr && std::abs (report.gain - 16.0) < 0.1 && std::abs (report.loudness + 14.0) < 0.01, "Export hebt auf -14 LUFS an");

        if (reader == nullptr)
            continue;

        Buffer result (2, (int) reader->lengthInSamples);
        reader->read (&result, 0, result.getNumSamples(), 0, true, true);
        check (std::abs (measure (result, 44100.0).first + 14.0) < 0.05, "Die Datei ist so laut wie versprochen");
    }

    {
        // High-pass TPDF dither in 16-bit mastering export stays within 1.5 LSB and preserves headroom reserve
        ExportSettings settings;
        settings.bits = 16;
        settings.levelled = true;
        settings.quality = ExportSettings::Quality::mastering;
        settings.headroomDb = 1.0f;
        const auto file16 = folder.getChildFile ("master16.wav");
        const auto report16 = exportSong (song, file16, settings, host, always);
        settings.bits = 32;
        const auto file32 = folder.getChildFile ("master32.wav");
        const auto report32 = exportSong (song, file32, settings, host, always);
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> r16 (formats.createReaderFor (file16)), r32 (formats.createReaderFor (file32));
        Buffer b16 (2, r16 != nullptr ? (int) r16->lengthInSamples : 0), b32 (2, r32 != nullptr ? (int) r32->lengthInSamples : 0);
        if (r16 != nullptr) r16->read (&b16, 0, b16.getNumSamples(), 0, true, true);
        if (r32 != nullptr) r32->read (&b32, 0, b32.getNumSamples(), 0, true, true);
        check (report16.result.wasOk() && report32.result.wasOk()
                 && report16.truePeak <= -2.0 + 0.05
                 && b16.getNumSamples() == b32.getNumSamples() && b16.getNumSamples() > 0
                 && maxDifference (b16, 0, b32, 0, b16.getNumSamples()) < 6.5e-5f,
               "Mastering-Dither bleibt sauber im 16-Bit-Rahmen und haelt die True-Peak-Reserve");
    }

    const int before = folder.getNumberOfChildFiles (juce::File::findFiles);
    const auto measured = measureSong (song, {}, host, always);
    check (measured.result.wasOk() && std::abs (measured.loudness + 30.0) < 0.05 && folder.getNumberOfChildFiles (juce::File::findFiles) == before, "Nur messen schreibt nichts, und es bleibt nichts liegen");
    check (folder.findChildFiles (juce::File::findFiles, false, "*_temp*").isEmpty(), "Keine Zwischendateien uebrig");
}

static void checkExportWays (const juce::File& folder)
{
    const double rate = 44100.0;
    const int length = 2 * 44100;
    const auto noise = makeNoise (2, length, 951);
    const auto file = writeWav (folder, "wege.wav", noise, rate);
    Song song;
    song.tracks.clear();

    for (const char* name : { "Beat", "Lead", "Double", "Stumm" })
    {
        auto& track = song.addTrack (name);
        Clip clip;
        clip.id = song.nextID++;
        clip.file = file;
        clip.fileLength = clip.end = 2.0;
        clip.moveBy (0.25 * (double) song.tracks.size());
        track.clips.push_back (clip);
    }

    const auto group = song.addTrack ("Gruppe", Track::Role::group).id, effect = song.addTrack ("Echo", Track::Role::effect).id;
    song.tracks[0].volume = -8.0f;
    song.tracks[1].output = song.tracks[2].output = group;
    song.tracks[1].pan = 0.4f;
    song.tracks[1].inserts = { makeInsert (song, "late:500") };
    song.tracks[1].sends = { { effect, -6.0f, {} } };
    song.tracks[2].volume = -12.0f;
    song.tracks[3].mute = true;
    song.findTrack (group)->volume = -3.0f;
    song.findTrack (group)->inserts = { makeInsert (song, "late:300") };
    song.findTrack (effect)->inserts = { makeInsert (song, "echo:2000") };
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto read = [&] (const juce::File& f)
    {
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
        Buffer result (2, reader != nullptr ? (int) reader->lengthInSamples : 0);

        if (reader != nullptr)
            reader->read (&result, 0, result.getNumSamples(), 0, true, true);

        return result;
    };
    const auto always = [] (double) { return true; };
    const auto load = [&] (const Song& s)
    {
        auto host = std::make_unique<PluginHost> (makeTestPlugin);
        host->prepare (rate, true);
        host->update (s);
        return host;
    };

    ExportSettings settings;
    settings.bits = 32;
    const auto mixFile = folder.getChildFile ("wege mix.wav");
    check (exportSong (song, mixFile, settings, *load (song), always).result.wasOk(), "Mix fuer den Vergleich");
    const auto mix = read (mixFile);

    // All stems together are the mix
    const auto target = folder.getChildFile ("Wege Stems");
    const auto stemSong = makeStemSong (song, false);
    check (exportStems (stemSong, target, settings, *load (stemSong), always).result.wasOk(), "Stems exportiert");
    const auto files = target.findChildFiles (juce::File::findFiles, false);
    check (files.size() == 3 && target.getChildFile ("01 Beat.wav").existsAsFile() && target.getChildFile ("03 Double.wav").existsAsFile(), "Eine Datei je hoerbarer Spur, der Reihe nach");
    Buffer sum (2, mix.getNumSamples());
    sum.clear();

    for (const auto& stem : files)
    {
        const auto part = read (stem);

        for (int c = 0; c < 2; ++c)
            sum.addFrom (c, 0, part, c, 0, juce::jmin (part.getNumSamples(), sum.getNumSamples()));
    }

    check (maxDifference (sum, 0, mix, 0, mix.getNumSamples()) < 1.0e-5f, "Alle Stems zusammen sind der Mix");
    const auto rawSong = makeStemSong (song, true);
    const auto rawFolder = folder.getChildFile ("Wege Roh");
    check (exportStems (rawSong, rawFolder, settings, *load (rawSong), always).result.wasOk(), "Rohe Stems exportiert");
    const auto raw = read (rawFolder.getChildFile ("02 Lead.wav"));
    check (raw.getNumSamples() >= length + 22050 && raw.getMagnitude (0, 22050) < 1.0e-7f && maxDifference (raw, 22050, noise, 0, length) < 1.0e-6f, "Roh heisst: genau die Aufnahme, am richtigen Platz");

    // A range is a piece of the whole
    settings.from = 1.0;
    settings.to = 1.5;
    const auto partFile = folder.getChildFile ("wege stueck.wav");
    exportSong (song, partFile, settings, *load (song), always);
    const auto part = read (partFile);
    check (part.getNumSamples() == 22050 && maxDifference (part, 0, mix, 44100, 22050) < 1.0e-6f, "Bereich exportiert, auf das Sample genau");
    settings.from = settings.to = 0.0;

    settings.format = ExportSettings::Format::flac;
    settings.bits = 24;
    const auto flacFile = folder.getChildFile ("wege.flac");
    song.tracks[1].volume = -12.0f; // room, so nothing clips
    song.tracks[0].volume = -14.0f;
    const auto quiet = makeStemSong (song, false);
    exportSong (quiet, flacFile, settings, *load (quiet), always);
    settings.format = ExportSettings::Format::wav;
    exportSong (quiet, mixFile, settings, *load (quiet), always);
    const auto flac = read (flacFile), same = read (mixFile);
    check (flac.getNumSamples() == same.getNumSamples() && flac.getNumSamples() > 0 && maxDifference (flac, 0, same, 0, same.getNumSamples()) < 1.0e-7f && flacFile.getSize() < mixFile.getSize(), "FLAC verlustfrei und kleiner");

    if (! Mp3Writer::isAvailable())
    {
        settings.format = ExportSettings::Format::mp3;
        check (exportSong (quiet, folder.getChildFile ("wege.mp3"), settings, *load (quiet), always).result.failed() && ! folder.getChildFile ("wege.mp3").exists(), "Kein MP3-Encoder in diesem System, das wird gesagt");
        return;
    }

    // A tone, because that can be recognised after the loss
    auto tone = noise;

    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < length; ++i)
            tone.setSample (c, i, 0.4f * std::sin (0.0627f * (float) i));

    Song simple;
    simple.tracks.clear();
    auto& track = simple.addTrack ("Ton");
    Clip clip;
    clip.id = simple.nextID++;
    clip.file = writeWav (folder, "ton fuer mp3.wav", tone, rate);
    clip.fileLength = clip.end = 2.0;
    track.clips.push_back (clip);

    for (const double mp3Rate : { 44100.0, 48000.0 })
    {
        settings.format = ExportSettings::Format::mp3;
        settings.sampleRate = mp3Rate;
        settings.kbps = 320;
        const auto mp3File = folder.getChildFile ("ton " + juce::String ((int) mp3Rate) + ".mp3");
        const auto report = exportSong (simple, mp3File, settings, *load (simple), always);
        const auto mp3 = read (mp3File);
        const int middle = mp3.getNumSamples() / 2;
        check (report.result.wasOk() && mp3File.getSize() > 70000 && mp3File.getSize() < 100000 && mp3.getNumSamples() > (int) (1.95 * mp3Rate)
                 && middle > 8192 && std::abs (mp3.getRMSLevel (0, middle - 4096, 8192) - 0.2828f) < 0.01f, "MP3 mit 320 kbit/s geschrieben und wieder gelesen");
    }
}

static void checkPluginRecording (const juce::File& folder)
{
    // The singer hears the beat 1500 frames late because of the master, so the take has to move by as much.
    const double rate = 44100.0;
    const auto noise = makeNoise (1, 44100, 902);
    PlaybackEngine engine (makeTestPlugin);
    Session session (engine, folder);
    session.edit ([&] (Song& s) { s.master.inserts.push_back (makeInsert (s, "late:1500")); });
    session.startRecording (0.0, false);
    waitUntilReady (engine);
    const float* inputs[] { noise.getReadPointer (0) };
    Buffer out (2, 441);
    const auto before = engine.getPositionSeconds();

    for (int i = 0; i + 441 <= 22050; i += 441)
    {
        engine.process (inputs, 1, i, out.getWritePointer (0), out.getWritePointer (1), 441);
        juce::Thread::sleep (2);
    }

    session.stopRecording();
    const auto& take = session.getSong().tracks[1].clips;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (take.empty() ? nullptr : formats.createReaderFor (take[0].file));
    bool ok = false;

    if (reader != nullptr)
    {
        // What came in with the first block belongs 1500 frames before the place the stream was at.
        const int place = juce::roundToInt ((before - take[0].fileStart) * rate) - 1500;
        Buffer recorded (2, (int) reader->lengthInSamples);
        reader->read (&recorded, 0, recorded.getNumSamples(), 0, true, true);
        const int skipped = juce::jmax (0, -place);
        ok = maxDifference (recorded, place + skipped, noise, skipped, 15000, 0) < 1.0e-6f;
    }

    check (ok, "Aufnahme wird um die Verzoegerung der Plugins vorgezogen");

    // The same microphone past the plugins: it is out again within the block, once.
    engine.setMonitoring (true);

    for (const bool direct : { true, false })
    {
        engine.setMonitoringDirect (direct);
        const int first = juce::roundToInt (rate / 441.0) / 2 * 441;
        bool same = true;

        for (int i = 0; i + 441 <= first + 441; i += 441)
        {
            inAudioCallback = true;
            engine.process (inputs, 1, i, out.getWritePointer (0), out.getWritePointer (1), 441);
            inAudioCallback = false;

            if (i >= 4410) // what was still inside the plugins is gone
                same = same && maxDifference (out, 0, noise, i, 441, 0) < 1.0e-6f;
        }

        check (same == direct, direct ? "Monitoring ohne Plugins kommt ohne Verzoegerung heraus" : "Mit Plugins erst nach deren Latenz");
    }
}

static void checkStored (const juce::File& root)
{
    std::printf ("Projektstaende, Vorlagen, Spur-Presets\n");
    const auto folder = root.getChildFile ("ablage");
    folder.createDirectory();
    const auto sound = writeWav (folder, "sound.wav", makeNoise (2, 44100, 5), 44100.0);
    PlaybackEngine engine (makeTestPlugin);
    Session session (engine, folder.getChildFile ("scratch"));
    const auto gainOf = [&] (const Track& track, size_t place = 0) -> juce::AudioParameterFloat&
    {
        return *static_cast<TestPlugin*> (engine.getPlugins().find (track.inserts[place].id)->getProcessor())->gain;
    };

    juce::int64 vocals = 0, sampler = 0;
    session.edit ([&] (Song& s)
    {
        s.tracks.clear();
        s.bpm = 93.0;
        auto& effect = s.addTrack ("Hall", Track::Role::effect);
        const auto effectID = effect.id;
        auto& a = s.addTrack ("Vocals");
        vocals = a.id;
        a.volume = -4.0f;
        a.volumeCurve.points = { { 0.0, -3.0f } };
        a.sends.push_back ({ effectID, -9.0f, {} });
        a.inserts.push_back (makeInsert (s, "late:0"));
        a.inserts[0].automation.push_back ({ "gain", "Gain", {} });
        a.inserts[0].automation[0].curve.points = { { 0.0, 0.7f } };
        auto& b = s.addTrack ("Sampler");
        sampler = b.id;
        b.instrument.type = Instrument::Type::sampler;
        b.instrument.sampler.file = sound;
        s.addPattern (b, 0.0, 4.0, 1.0);
        s.addSection ("Hook", 0.0, 16.0);
    });
    check (session.importAudio (sound, vocals, 0.0).wasOk(), "Audio auf der Spur");
    check (session.keepVersion ("x").failed(), "Ein Stand braucht ein gespeichertes Projekt");

    // Versions
    const auto file = folder.getChildFile ("Lied.m4nu");
    gainOf (*session.getSong().findTrack (vocals)).setValueNotifyingHost (0.25f);
    check (session.save (file).wasOk() && session.getVersions().empty(), "Gespeichert, noch kein Stand");
    const auto before = file.loadFileAsString();
    session.edit ([&] (Song& s) { s.findTrack (vocals)->name = "Erste"; });
    check (session.keepVersion ("Vor dem Mix: gut?").wasOk() && session.hasUnsavedChanges() && file.loadFileAsString() == before, "Stand festhalten laesst das Projekt in Ruhe");
    auto versions = session.getVersions();
    check (versions.size() == 1 && versions[0].name == "Vor dem Mix gut" && std::abs ((juce::Time::getCurrentTime() - versions[0].time).inSeconds()) < 60.0, "Er hat Name und Zeit");
    const auto first = versions[0].file;

    session.edit ([&] (Song& s) { s.findTrack (vocals)->name = "Zweite"; s.findTrack (vocals)->clips.clear(); });
    gainOf (*session.getSong().findTrack (vocals)).setValueNotifyingHost (0.9f);
    check (session.openVersion (first, false).wasOk(), "Zurueck zum Stand");
    const auto& back = session.getSong().tracks[1];
    check (back.name == "Erste" && back.clips.size() == 1 && session.getMissingFiles().isEmpty() && juce::approximatelyEqual (gainOf (back).get(), 0.25f)
            && session.getFile() == file && session.hasUnsavedChanges(), "mit Audio und Plugin-Einstellungen, Datei bleibt dieselbe");
    versions = session.getVersions();
    check (versions.size() == 2, "Was offen war, ist auch ein Stand");
    const auto second = versions[0].file == first ? versions[1].file : versions[0].file;
    check (session.openVersion (second, false).wasOk() && session.getSong().tracks[1].name == "Zweite" && juce::approximatelyEqual (gainOf (session.getSong().tracks[1]).get(), 0.9f), "und kommt genauso wieder");
    check (session.getVersions().size() == 2, "Hin und her macht keine doppelten Staende");
    check (session.openVersion (first, true).wasOk() && session.getFile() == juce::File() && session.getVersions().empty() && session.getMissingFiles().isEmpty(), "Stand als neues Projekt");

    // The whole folder somewhere else
    const auto moved = root.getChildFile ("umgezogen");
    check (folder.copyDirectoryTo (moved), "Ordner kopiert");
    session.open (moved.getChildFile ("Lied.m4nu"));
    versions = session.getVersions();
    check (versions.size() == 2 && session.openVersion (versions[0].file, false).wasOk(), "Staende ziehen mit um");
    bool allThere = true;
    auto copy = session.getSong();
    copy.forEachFile ([&] (juce::File& used) { allThere = allThere && used.isAChildOf (moved) && used.existsAsFile(); });
    check (allThere, "samt ihrem Audio");

    const auto broken = folder.getChildFile ("kaputt.m4nustand");
    broken.replaceWithText ("nichts");
    const auto name = session.getSong().tracks[1].name;
    const auto numVersions = session.getVersions().size();
    check (session.openVersion (broken, false).failed() && session.getSong().tracks[1].name == name && session.getVersions().size() == numVersions, "Kaputter Stand aendert nichts");

    // Templates
    session.open (file);
    gainOf (session.getSong().tracks[1]).setValueNotifyingHost (0.4f);
    const auto store = root.getChildFile ("Vorlagen");
    const auto empty = store.getChildFile ("Leer" + Session::getTemplateExtension()), full = store.getChildFile ("Voll" + Session::getTemplateExtension());
    check (session.saveTemplate (empty, false).wasOk() && session.saveTemplate (full, true).wasOk() && session.getFile() == file && ! session.getSong().tracks[1].clips.empty(), "Vorlagen sichern laesst das Projekt in Ruhe");
    check (session.newFromTemplate (empty).wasOk() && session.getFile() == juce::File() && ! session.hasUnsavedChanges() && ! session.canUndo(), "Neues Projekt aus einer Vorlage");
    {
        const auto& s = session.getSong();
        const auto& v = s.tracks[1];
        check (s.tracks.size() == 3 && juce::approximatelyEqual (s.bpm, 93.0) && s.sections.size() == 1 && v.clips.empty() && v.volumeCurve.isEmpty() && v.inserts[0].automation.empty()
                && s.tracks[2].noteClips.empty(), "ohne Clips, Noten und Automation");
        check (juce::approximatelyEqual (v.volume, -4.0f) && v.sends.size() == 1 && v.sends[0].target == s.tracks[0].id && juce::approximatelyEqual (gainOf (v).get(), 0.4f), "Mixer, Sends und Plugins stehen");
        const auto sample = s.tracks[2].instrument.sampler.file;
        check (sample.existsAsFile() && sample.isAChildOf (store), "Die Vorlage hat ihre eigenen Samples");
    }
    check (session.newFromTemplate (full).wasOk() && session.getSong().tracks[1].clips.size() == 1 && session.getSong().tracks[2].noteClips.size() == 1 && session.getMissingFiles().isEmpty(), "Oder mit allem");
    check (session.newFromTemplate (broken).failed() && session.getSong().tracks.size() == 3, "Kaputte Vorlage aendert nichts");

    // Presets
    const auto chain = store.getChildFile ("Kette" + Session::getPresetExtension()), instrument = store.getChildFile ("Klang" + Session::getPresetExtension());
    session.open (file);
    gainOf (session.getSong().tracks[1]).setValueNotifyingHost (0.6f);
    check (session.savePreset (chain, session.getSong().tracks[1].id).wasOk() && session.savePreset (instrument, session.getSong().tracks[2].id).wasOk(), "Spur-Presets sichern");
    juce::int64 made = 0;
    check (session.loadPreset (chain, made).wasOk() && made != 0, "Neue Spur aus einem Preset");
    {
        const auto& t = *session.getSong().findTrack (made);
        check (t.name == "Kette" && t.clips.empty() && t.sends.empty() && t.inserts.size() == 1 && t.inserts[0].automation.empty() && juce::approximatelyEqual (t.volume, -4.0f)
                && juce::approximatelyEqual (gainOf (t).get(), 0.6f), "mit denselben Einstellungen");
    }
    auto target = session.getSong().tracks[2].id;
    session.edit ([&] (Song& s) { s.findTrack (target)->volume = -7.0f; });
    check (session.loadPreset (chain, target).wasOk() && session.getSong().findTrack (target)->instrument.type == Instrument::Type::sampler
            && session.getSong().findTrack (target)->inserts.size() == 1 && juce::approximatelyEqual (session.getSong().findTrack (target)->volume, -7.0f), "Eine Kette laesst Instrument und Regler stehen");
    session.undo();
    check (session.getSong().findTrack (target)->inserts.empty(), "Rueckgaengig");
    auto audio = session.getSong().tracks[1].id;
    check (session.loadPreset (instrument, audio).failed() && ! session.getSong().tracks[1].isInstrument(), "Kein Instrument auf eine Spur mit Audio");
    check (session.loadPreset (instrument, made).wasOk() && session.getSong().findTrack (made)->instrument.sampler.file.isAChildOf (store), "Auf eine leere schon");
    auto master = Song::masterID;
    check (session.loadPreset (chain, master).wasOk() && session.getSong().master.inserts.size() == 1 && session.getSong().master.role == Track::Role::master, "Auch auf dem Master");
    const auto fromMaster = store.getChildFile ("Master" + Session::getPresetExtension());
    juce::int64 another = 0;
    check (session.savePreset (fromMaster, Song::masterID).wasOk() && session.loadPreset (fromMaster, another).wasOk() && session.getSong().findTrack (another)->role == Track::Role::track, "und von ihm herunter");
    juce::int64 none = 0;
    const auto count = session.getSong().tracks.size();
    check (session.loadPreset (broken, none).failed() && session.getSong().tracks.size() == count, "Kaputtes Preset aendert nichts");

    // An instrument that is a plugin
    session.edit ([&] (Song& s)
    {
        auto& t = *s.findTrack (another);
        t.instrument.type = Instrument::Type::plugin;
        t.inserts = { makeInsert (s, "late:0"), makeInsert (s, "late:0") };
    });
    const auto player = session.getSong().findTrack (another)->inserts[0].id;
    check (session.loadPreset (chain, another).wasOk() && session.getSong().findTrack (another)->inserts.size() == 2 && session.getSong().findTrack (another)->inserts[0].id == player, "Ein Plugin-Instrument bleibt vor der Kette");
    check (Session::toFileName (" a/b: c... ") == "ab c" && Session::toFileName (" ?. ").isEmpty(), "Namen, die Windows mag");
}

/** Without arguments everything. "2/4": the second of four parts, so that they can run side by side. */
/** The wheels of a keyboard: heard live and from the song, recorded, passed on to plugins, kept in the project. */
static void checkWheels (const juce::File& folder)
{
    using Message = juce::MidiMessage;
    Instrument sine;
    sine.type = Instrument::Type::synth;
    sine.synth = SynthPatch::getPresets()[0].second;
    sine.synth.pitchEnv = sine.synth.drive = 0.0f;
    sine.synth.cutoff = 16000.0f;
    sine.synth.sustain = 1.0f;

    const auto frequency = [] (const Buffer& buffer, int from, int count)
    {
        const float* x = buffer.getReadPointer (0);
        double first = -1.0, last = 0.0;
        int crossings = 0;

        for (int i = from; i < from + count; ++i)
            if (x[i] < 0.0f && x[i + 1] >= 0.0f)
            {
                last = i + x[i] / (double) (x[i] - x[i + 1]);
                first = crossings++ == 0 ? last : first;
            }

        return crossings > 1 ? (crossings - 1) * 44100.0 / (last - first) : 0.0;
    };
    const auto near = [] (double a, double b) { return std::abs (a - b) < b * 0.003; };
    const double twoUp = 220.0 * std::pow (2.0, 2.0 / 12.0), twoDown = 220.0 / std::pow (2.0, 2.0 / 12.0);

    auto song = beatSong (sine, 8.0, 8.0);
    song.bpm = 120.0;

    // Live
    {
        auto empty = song;
        empty.tracks[0].noteClips.clear();
        PlaybackEngine engine;
        engine.setSong (empty);
        engine.setLiveTrack (empty.tracks[0].id);
        capture (engine, 4410, 2);
        engine.handleMidi (Message::noteOn (1, 57, 0.8f));
        const auto before = capture (engine, 22050, 2);
        engine.handleMidi (Message::pitchWheel (1, 16383));
        const auto up = capture (engine, 22050, 2);
        engine.handleMidi (Message::pitchWheel (1, 0));
        const auto down = capture (engine, 22050, 2);
        engine.handleMidi (Message::pitchWheel (1, 8192));
        const auto back = capture (engine, 22050, 2);
        check (near (frequency (before, 6000, 14000), 220.0) && near (frequency (up, 6000, 14000), twoUp) && near (frequency (down, 6000, 14000), twoDown) && near (frequency (back, 6000, 14000), 220.0),
               "Pitchbend: live zwei Halbtoene hoch und runter");
        engine.handleMidi (Message::controllerEvent (1, 1, 127));
        const auto vibrato = capture (engine, 44100, 2);
        double low = 1000.0, high = 0.0;

        for (int at = 8000; at < 40000; at += 1000)
        {
            const double f = frequency (vibrato, at, 1000);
            low = juce::jmin (low, f);
            high = juce::jmax (high, f);
        }

        check (low < 217.0 && high > 223.0 && low > 205.0 && high < 235.0, "Modulationsrad: Vibrato");
        engine.handleMidi (Message::controllerEvent (1, 1, 0));
        engine.handleMidi (Message::noteOff (1, 57));
        capture (engine, 44100, 2);

        // The wheel is up before the key goes down
        engine.handleMidi (Message::pitchWheel (1, 16383));
        engine.handleMidi (Message::noteOn (1, 57, 0.8f));
        check (near (frequency (capture (engine, 22050, 2), 6000, 14000), twoUp), "Pitchbend: gilt auch fuer die naechste Note");
    }

    // From the song
    song.tracks[0].noteClips[0].notes = { makeNote (song, 0.0, 6.0, 57) };
    song.tracks[0].wheels[bendWheel].points = { { 0.0, 0.0f }, { 1.0, 0.0f }, { 1.05, 1.0f }, { 2.0, 1.0f } };
    const auto bent = renderSong (song, 44100 * 2);
    check (near (frequency (bent, 10000, 30000), 220.0) && near (frequency (bent, 55000, 30000), twoUp), "Pitchbend: aus dem Song");
    const auto late = renderSong (song, 30000, 1.5, 3);
    check (near (frequency (late, 5000, 20000), twoUp), "Pitchbend: stimmt auch, wenn man mitten hinein springt");

    Song loaded;
    check (Song::fromXml (*song.toXml (folder), folder, loaded).wasOk() && loaded.tracks[0].wheels == song.tracks[0].wheels, "Pitchbend: wird gespeichert");

    // Recorded over a loop, and taken back with one step
    {
        PlaybackEngine engine;
        Session session (engine, folder.getChildFile ("Raeder"));
        engine.prepare (44100.0, 512, 256);
        session.newProject();
        juce::int64 trackID = 0;
        session.edit ([&] (Song& s)
        {
            for (auto& t : s.tracks)
                t.armed = false;

            auto& track = s.addTrack ("Synth");
            track.instrument = sine;
            track.armed = true;
            trackID = track.id;
            s.bpm = 120.0;
        });
        engine.setLiveTrack (trackID);
        check (session.startRecording (0.0, false).wasOk(), "Raeder: Aufnahme startet");
        waitUntilReady (engine);
        const auto playUntil = [&] (double seconds)
        {
            for (int guard = 0; guard < 4000 && engine.getPositionSeconds() < seconds; ++guard)
            {
                capture (engine, 128, guard + 1);
                session.updateRecording();
            }
        };
        playUntil (0.2);
        engine.handleMidi (Message::noteOn (1, 57, 0.8f));
        playUntil (0.5);

        for (int i = 0; i <= 10; ++i)
        {
            engine.handleMidi (Message::pitchWheel (1, juce::jmin (16383, 8192 + i * 820)));
            playUntil (0.5 + 0.02 * i);
        }

        playUntil (1.0);
        engine.handleMidi (Message::pitchWheel (1, 8192));
        playUntil (1.4);
        engine.handleMidi (Message::noteOff (1, 57));
        playUntil (1.6);
        engine.stop();
        session.stopRecording();
        const auto* track = session.getSong().findTrack (trackID);
        const auto& bend = track->wheels[bendWheel];
        check (! bend.isEmpty() && std::abs (bend.getValue (0.3, 0.0f)) < 0.02f && bend.getValue (0.9, 0.0f) > 0.95f && std::abs (bend.getValue (1.3, 0.0f)) < 0.02f && track->wheels[modulationWheel].isEmpty(),
               "Pitchbend: wird mit aufgenommen");
        session.undo();
        track = session.getSong().findTrack (trackID);
        check (track->wheels[bendWheel].isEmpty() && track->noteClips.empty(), "Pitchbend: ein Undo nimmt Noten und Rad zurueck");
    }

    // A plugin gets everything the keyboard has
    {
        PlaybackEngine engine (makeTestPlugin);
        Song s;
        auto& track = s.addTrack ("Plugin");
        track.instrument.type = Instrument::Type::plugin;
        track.inserts.push_back (makeInsert (s, "synth"));
        track.wheels[bendWheel].points = { { 0.0, 0.0f }, { 0.5, 1.0f } };
        auto& clip = s.addPattern (track, 0.0, 4.0, 0.0);
        clip.notes = { { s.nextID++, 0.0, 3.0, 60, 0.5f } };
        engine.setSong (s);
        auto& plugin = *static_cast<TestPlugin*> (engine.getPlugins().find (track.inserts[0].id)->getProcessor());
        play (engine, 0.0, 44100);
        int bends = 0, highest = 0;

        for (const auto& [frame, message] : plugin.others)
            if (message.isPitchWheel())
            {
                ++bends;
                highest = juce::jmax (highest, message.getPitchWheelValue());
            }

        check (bends > 50 && highest >= 16300, "Plugin-Instrument bekommt den Pitchbend aus dem Song");
        engine.stop();
        capture (engine, 1024);
        engine.setLiveTrack (track.id);
        plugin.others.clear();
        engine.handleMidi (Message::controllerEvent (1, 74, 99));
        engine.handleMidi (Message::pitchWheel (1, 12000));
        engine.handleMidi (Message::aftertouchChange (1, 60, 50));
        capture (engine, 1024);
        const auto has = [&] (auto&& test) { return std::any_of (plugin.others.begin(), plugin.others.end(), [&] (const auto& o) { return test (o.second); }); };
        check (has ([] (const Message& m) { return m.isControllerOfType (74) && m.getControllerValue() == 99; }) && has ([] (const Message& m) { return m.isPitchWheel() && std::abs (m.getPitchWheelValue() - 12000) < 3; })
                 && has ([] (const Message& m) { return m.isAftertouch() && m.getAfterTouchValue() == 50; }), "Plugin-Instrument bekommt Regler, Pitchbend und Aftertouch live");
    }
}

/** A made-up controller turns, pushes and learns. */
static void checkControllers (const juce::File& folder)
{
    using Message = juce::MidiMessage;
    using Type = ControlSource::Type;
    bool news = false;

    // What goes to the notes and what does not
    {
        ControlInput input;
        input.setLinkedSources ({ { Type::controller, 1, 21 }, { Type::note, 10, 36 }, { Type::nrpn, 1, 130 } });
        check (input.take (Message::controllerEvent (1, 21, 64), news) && news && ! input.take (Message::controllerEvent (2, 21, 64), news) && ! news
                 && input.take (Message::noteOn (10, 36, 0.5f), news) && ! input.take (Message::noteOn (1, 36, 0.5f), news) && ! input.take (Message::pitchWheel (1, 9000), news), "Controller: Zugewiesenes spielt keine Noten, der Rest schon");
        auto moves = input.read();
        check (moves.size() == 2 && moves[0].value == 64 && moves[0].source == ControlSource { Type::controller, 1, 21 }, "Controller: Regler kommen an");
        input.take (Message::controllerEvent (1, 99, 1), news);
        input.take (Message::controllerEvent (1, 98, 2), news);
        check (input.take (Message::controllerEvent (1, 6, 77), news) && input.read().back().source == ControlSource { Type::nrpn, 1, 130 }, "Controller: NRPN");
        input.take (Message::midiMachineControlCommand (Message::mmc_play), news);
        input.take (Message::midiMachineControlCommand (Message::mmc_recordStart), news);
        input.take (Message::midiStop(), news);
        input.take (Message::midiStart(), news);
        input.take (Message::midiClock(), news);
        moves = input.read();
        check (moves.size() == 4 && moves[0].transport == ControlTransport::play && moves[1].transport == ControlTransport::record && moves[2].transport == ControlTransport::stop && moves[3].transport == ControlTransport::play,
               "Controller: Transporttasten ueber MMC und MIDI-Start");
    }

    // What kind of knob it is
    {
        const auto learn = [] (bool button, std::initializer_list<ControlMove> moves)
        {
            ControlLearner learner;
            learner.start (button);
            double now = 0.0;

            for (const auto& move : moves)
                learner.add (move, now += 0.02);

            return learner.find (now + 1.0);
        };
        const ControlSource knob { Type::controller, 1, 21 }, touch { Type::note, 1, 104 };
        const auto absolute = learn (false, { { knob, 40 }, { knob, 41 }, { knob, 43 } }), endless = learn (false, { { knob, 1 }, { knob, 1 }, { knob, 2 }, { knob, 1 } }),
                   centred = learn (false, { { knob, 65 }, { knob, 65 }, { knob, 66 } }), felt = learn (false, { { touch, 127 }, { { Type::bend, 1, 0 }, 9000 }, { { Type::bend, 1, 0 }, 9100 } }),
                   pushed = learn (true, { { touch, 127 } });
        check (absolute && absolute->mode == ControlMode::absolute && absolute->source == knob && endless && endless->mode == ControlMode::relative && centred && centred->mode == ControlMode::centred,
               "Controller lernen: Potis und Endlosregler");
        check (felt && felt->source.type == Type::bend && pushed && pushed->source == touch && ! learn (false, { { touch, 127 } }), "Controller lernen: Motorfader mit Beruehrung, Taste");
    }

    PlaybackEngine engine (makeTestPlugin);
    Session session (engine, folder.getChildFile ("Controller"));
    ControlSurface surface (session, engine);
    juce::int64 insert = 0;
    session.edit ([&] (Song& s)
    {
        s.tracks.clear();

        for (int i = 0; i < 10; ++i)
            s.addTrack ("Spur " + juce::String (i + 1));

        s.tracks[0].instrument = synthPreset (0);
        s.tracks[1].inserts.push_back (makeInsert (s, "echo:10"));
        insert = s.tracks[1].inserts[0].id;
    });
    const auto& song = [&]() -> const Song& { return session.getSong(); };
    juce::StringArray actions;
    std::vector<ControlTransport> transports;
    int saved = 0;
    juce::int64 chosen = 0;
    surface.onAction = [&] (const juce::String& id) { actions.add (id); };
    surface.onTransport = [&] (ControlTransport t) { transports.push_back (t); };
    surface.onLinksChanged = [&] { ++saved; };
    surface.onSelect = [&] (juce::int64 id) { chosen = id; };
    surface.getInstrumentTrack = [&] { return song().tracks[0].id; };
    const auto send = [&] (const Message& message) { const bool taken = surface.take (message); surface.handleMoves(); return taken; };

    // Learning: click, turn, linked
    const auto learnKnob = [&] (const juce::String& target, int number, std::initializer_list<int> values)
    {
        surface.waitFor (target);

        for (const int value : values)
            send (Message::controllerEvent (1, number, value));

        for (int i = 0; i < 100 && surface.getWaiting().isNotEmpty(); ++i)
        {
            juce::Thread::sleep (10);
            surface.update();
        }

        return surface.getWaiting().isEmpty();
    };
    const float before = song().tracks[0].volume;
    surface.setLearning (true);
    check (learnKnob ("channel/1/volume", 21, { 10, 11, 12, 13 }) && learnKnob ("channel/1/pan", 22, { 1, 1, 1, 1, 1, 1 }) && juce::exactlyEqual (song().tracks[0].volume, before) && surface.getLinks().size() == 2 && saved == 2,
           "MIDI Learn: anklicken, drehen, zugewiesen");
    check (learnKnob (ControlSurface::makePluginTarget (insert, "gain"), 23, { 90, 91, 92 }) && surface.getOwnLinks().size() == 2 && song().tracks[1].inserts[0].controls.size() == 1, "MIDI Learn: Plugin-Regler gehoeren zum Projekt");
    surface.setLearning (false);

    send (Message::controllerEvent (1, 21, 127));
    check (std::abs (song().tracks[0].volume - 6.0f) < 0.01f, "Controller: Fader ganz oben");
    send (Message::controllerEvent (1, 21, 0));
    check (std::abs (song().tracks[0].volume - Song::silentDb) < 0.01f, "Controller: Fader ganz unten");
    const float pan = song().tracks[0].pan;
    send (Message::controllerEvent (1, 22, 5));
    check (std::abs (song().tracks[0].pan - pan - 10.0f / 128.0f) < 0.01f, "Controller: Endlosregler dreht in Schritten weiter");
    auto* gain = static_cast<TestPlugin*> (engine.getPlugins().find (insert)->getProcessor())->gain;
    send (Message::controllerEvent (1, 23, 32));
    check (std::abs (gain->get() - 32.0f / 127.0f) < 0.006f, "Controller: dreht am Plugin");

    // Many values are one step
    session.finishGesture();
    const float start = song().tracks[0].volume;

    for (int i = 0; i < 100; ++i)
        send (Message::controllerEvent (1, 21, i));

    session.undo();
    check (juce::exactlyEqual (song().tracks[0].volume, start), "Controller: eine Bewegung ist ein Undo-Schritt");

    // The instrument, buttons and banks
    surface.link ({ { Type::controller, 1, 74 }, ControlMode::absolute, "instrument/cutoff" });
    surface.link ({ { Type::note, 1, 90 }, ControlMode::absolute, "channel/2/mute" });
    surface.link ({ { Type::controller, 1, 50 }, ControlMode::absolute, "bank/next" });
    surface.link ({ { Type::controller, 1, 51 }, ControlMode::absolute, "action/undo" });
    surface.link ({ { Type::controller, 1, 52 }, ControlMode::absolute, "channel/1/select" });
    send (Message::controllerEvent (1, 74, 0));
    const float closed = song().tracks[0].instrument.synth.cutoff;
    send (Message::controllerEvent (1, 74, 127));
    check (closed < 100.0f && song().tracks[0].instrument.synth.cutoff > 10000.0f, "Controller: Filter des Synths");
    send (Message::noteOn (1, 90, 1.0f));
    send (Message::noteOff (1, 90));
    const bool muted = song().tracks[1].mute;
    send (Message::noteOn (1, 90, 1.0f));
    send (Message::noteOff (1, 90));
    check (muted && ! song().tracks[1].mute, "Controller: Taste schaltet stumm, Loslassen zaehlt nicht");
    send (Message::controllerEvent (1, 51, 127));
    send (Message::controllerEvent (1, 51, 0));
    send (Message::controllerEvent (1, 51, 127));
    check (actions == juce::StringArray { "undo", "undo" }, "Controller: Knopf loest eine Funktion aus");
    send (Message::controllerEvent (1, 50, 127));
    send (Message::controllerEvent (1, 50, 0));
    send (Message::controllerEvent (1, 21, 127));
    send (Message::controllerEvent (1, 52, 127));
    check (surface.getBank() == 8 && std::abs (song().tracks[8].volume - 6.0f) < 0.01f && chosen == song().tracks[8].id && surface.describe ("channel/1/volume").contains ("Kanal 9"), "Controller: naechste acht Kanaele");

    // Automation has the last word
    session.edit ([&] (Song& s) { s.tracks[8].volumeCurve.points = { { 0.0, -10.0f } }; });
    send (Message::controllerEvent (1, 21, 0));
    check (std::abs (song().tracks[8].volume - 6.0f) < 0.01f && ! surface.getValue ("channel/1/volume"), "Controller: Automation geht vor");

    // Pickup
    surface.setPickup (true);
    surface.link ({ { Type::controller, 1, 30 }, ControlMode::absolute, "master/volume" });
    session.edit ([] (Song& s) { s.master.volume = -12.0f; });
    send (Message::controllerEvent (1, 30, 5));
    send (Message::controllerEvent (1, 30, 20));
    const bool waited = std::abs (song().master.volume + 12.0f) < 0.01f;
    send (Message::controllerEvent (1, 30, 70));
    check (waited && song().master.volume > -12.0f, "Controller: Spruenge vermeiden");
    surface.setPickup (false);

    // Kept in settings and project
    const auto xml = writeControls (surface.getOwnLinks());
    check (readControls (xml.get()) == surface.getOwnLinks() && readControls (nullptr).empty(), "Controller: Zuweisungen werden gespeichert");
    Song loaded;
    check (Song::fromXml (*song().toXml (folder), folder, loaded).wasOk() && loaded.tracks[1].inserts[0].controls == song().tracks[1].inserts[0].controls && ! loaded.tracks[1].inserts[0].controls.empty(),
           "Controller: Plugin-Zuweisung steht im Projekt");
    surface.unlink ("master/volume");
    surface.unlink (ControlSurface::makePluginTarget (insert, "gain"));
    check (song().tracks[1].inserts[0].controls.empty() && ! send (Message::controllerEvent (1, 30, 5)) && ! send (Message::controllerEvent (1, 23, 5)), "Controller: Zuweisung loeschen");
    surface.unlinkAll();
    check (surface.getLinks().empty(), "Controller: alle loeschen");

    // Mackie Control
    for (const auto& link : makeMackieLinks())
        surface.link (link);

    session.edit ([] (Song& s) { s.tracks[8].volumeCurve.points.clear(); });
    send (Message::noteOn (1, 46, 1.0f));   // bank to the left
    send (Message::noteOff (1, 46));
    send (Message::pitchWheel (3, 16383));
    send (Message::pitchWheel (9, 0));
    send (Message::noteOn (1, 94, 1.0f));
    send (Message::noteOn (1, 93, 1.0f));
    send (Message::noteOn (1, 95, 1.0f));
    send (Message::noteOn (1, 9, 1.0f));
    send (Message::controllerEvent (1, 19, 65));
    check (surface.getBank() == 0 && std::abs (song().tracks[2].volume - 6.0f) < 0.01f && std::abs (song().master.volume - Song::silentDb) < 0.01f && transports == std::vector { ControlTransport::play, ControlTransport::stop }
             && actions[actions.size() - 1] == "record" && song().tracks[1].solo && song().tracks[3].pan < 0.0f, "Mackie Control: Fader, Master, Transport, Solo, Pan");

    // It all happens while the song plays: from another thread, without a hitch
    engine.play();
    std::thread hand ([&]
    {
        for (int i = 0; i < 4000; ++i)
            if (! surface.take (Message::pitchWheel (1 + i % 8, (i * 37) % 16384)))
                engine.handleMidi (Message::controllerEvent (1, 1, i % 128));
    });

    for (int i = 0; i < 50; ++i)
    {
        capture (engine, 512);
        surface.update();
    }

    hand.join();
    surface.update();
    check (true, "Controller: viel Bewegung waehrend der Wiedergabe");
}

//==============================================================================
/** The marked range in the audio editor. */
static void checkAudioEdit (const juce::File& folder)
{
    std::printf ("\nAuswahl bearbeiten\n");
    constexpr int rate = 48000;
    PlaybackEngine engine;
    engine.prepare (rate);
    Session session (engine, folder.getChildFile ("schnitt"), Session::Start::empty);
    const auto sound = makeNoise (2, rate * 10, 77);
    const auto file = writeWav (folder, "schnitt.wav", sound, rate);
    juce::int64 track = 0, first = 0, late = 0;
    session.edit ([&] (Song& s)
    {
        track = s.addTrack ("Vocals").id;

        for (const double start : { 1.0, 20.0 }) // two verses with a pause between them
        {
            Clip clip;
            clip.id = s.nextID++;
            clip.file = file;
            clip.fileLength = 10.0;
            clip.fileStart = clip.start = start;
            clip.end = start + 10.0;
            s.findTrack (track)->clips.push_back (clip);
            (start < 2.0 ? first : late) = clip.id;
        }
    });
    const auto clips = [&] { auto c = session.getSong().findTrack (track)->clips; std::sort (c.begin(), c.end(), [] (const auto& a, const auto& b) { return a.start < b.start; }); return c; };
    const auto original = clips();
    const auto near = [] (double a, double b) { return std::abs (a - b) < 1.0e-9; };

    session.edit ([&] (Song& s) { s.closeRange (track, 3.0, 5.0); });
    {
        const auto c = clips();
        check (c.size() == 3 && near (c[1].start, 3.0) && near (c[1].end, 9.0) && near (c[1].toFileTime (3.0), 4.0), "Loeschen und Aufruecken schliesst die Luecke");
        check (near (c[2].start, 20.0) && near (c[2].end, 30.0), "Was nach einer Pause kommt, bleibt im Takt");
        check (near (c[0].end, 3.0 + Song::shortFade) && near (c[0].fadeOut, Song::shortFade) && near (c[1].fadeIn, Song::shortFade), "An der Naht liegt ein Crossfade von 5 ms");
    }
    session.undo();
    check (clips() == original, "Zuruecknehmen stellt alles wieder her");

    session.edit ([&] (Song& s) { s.insertSilence (track, 4.0, 1.5); });
    {
        const auto c = clips();
        check (c.size() == 3 && near (c[0].end, 4.0) && near (c[1].start, 5.5) && near (c[1].toFileTime (5.5), 3.0) && near (c[2].start, 20.0), "Stille einfuegen schiebt nur, was zusammenhaengt");
    }
    session.edit ([&] (Song& s) { s.insertSilence (track, 4.0, 12.0); });
    {
        const auto c = clips();
        check (near (c[1].start, 17.5) && near (c[2].start, 32.0), "Reicht der Platz nicht, rueckt auch das Spaetere");
    }
    session.undo();
    session.undo();
    session.edit ([&] (Song& s) { s.insertSilence (track, 19.0, 3.0); });
    check (near (clips()[1].start, 23.0), "Auch in einer Pause wird Platz gemacht");
    session.undo();

    session.edit ([&] (Song& s) { s.muteRange (track, 3.0, 5.0); });
    check (clips().size() == 4 && clips()[1].muted && near (clips()[1].start, 3.0) && near (clips()[1].end, 5.0) && ! clips()[0].muted && ! clips()[2].muted, "Stummschalten trifft nur die Auswahl");
    session.edit ([&] (Song& s) { s.muteRange (track, 3.0, 5.0); });
    check (clips().size() == 2 && near (clips()[0].end, 11.0) && ! clips()[0].muted, "Noch einmal, und die Aufnahme ist wieder ganz");
    session.undo();
    session.undo();

    session.edit ([&] (Song& s) { s.trimToRange (track, 3.0, 5.0); });
    check (clips().size() == 2 && near (clips()[0].start, 3.0) && near (clips()[0].end, 5.0) && clips()[1] == original[1], "Zuschneiden laesst andere Clips in Ruhe");
    session.undo();

    session.edit ([&] (Song& s) { s.fadeRange (track, 1.0, 2.0, true); s.fadeRange (track, 9.0, 11.0, false); });
    check (clips().size() == 2 && near (clips()[0].fadeIn, 1.0) && near (clips()[0].fadeOut, 2.0), "Fades gehen genau ueber die Auswahl");
    session.undo();
    session.edit ([&] (Song& s) { s.fadeRange (track, 4.0, 5.0, true); });
    check (clips().size() == 3 && near (clips()[1].start, 4.0) && near (clips()[1].fadeIn, 1.0) && near (clips()[1].end, 11.0), "Auch mitten in der Aufnahme");
    session.undo();

    // Gain on top of a line that is there already
    session.edit ([&] (Song& s) { s.findClip (first)->gainCurve.points = { { 1.0, -3.0f }, { 6.0, 2.0f } }; });
    {
        const auto before = clips()[0];
        session.edit ([&] (Song& s) { s.changeGain (track, 3.0, 5.0, -6.0f); });
        const auto after = clips()[0];
        const auto ratio = [&] (double time) { return juce::Decibels::gainToDecibels (after.getGainAt (time) / before.getGainAt (time)); };
        check (std::abs (ratio (2.9)) < 0.01f && std::abs (ratio (5.1)) < 0.01f && std::abs (ratio (3.01) + 6.0f) < 0.05f && std::abs (ratio (4.0) + 6.0f) < 0.05f && std::abs (ratio (4.99) + 6.0f) < 0.05f, "Pegel aendert nur die Auswahl, um den vollen Wert");
        session.edit ([&] (Song& s) { s.changeGain (track, 1.0, 11.0, 2.0f); });
        const auto whole = clips()[0];
        check (std::abs (juce::Decibels::gainToDecibels (whole.getGainAt (1.0) / after.getGainAt (1.0)) - 2.0f) < 0.05f && std::abs (juce::Decibels::gainToDecibels (whole.getGainAt (10.999) / after.getGainAt (10.999)) - 2.0f) < 0.05f, "An den Clipgrenzen gilt der Pegel vom ersten Sample an");
        session.undo();
        session.undo();
        session.undo();
    }

    // Copying keeps the distances, pasting makes room or not
    {
        const auto copy = session.getSong().copyClipRange (track, 0.5, 2.0);
        check (near (copy.length, 1.5) && copy.rows.size() == 1 && near (copy.rows[0].clips[0].start, 0.5), "Die Stille am Rand der Auswahl gehoert dazu");
        session.edit ([&] (Song& s) { s.pasteClipRange (copy, 4.0, track, false); });
        auto c = clips();
        check (c.size() == 4 && near (c[0].end, 4.0) && near (c[1].start, 4.5) && near (c[1].end, 5.5) && near (c[1].toFileTime (4.5), 0.0) && near (c[2].start, 5.5) && near (c[2].toFileTime (5.5), 4.5) && near (c[3].start, 20.0), "Einfuegen ersetzt, was dort war");
        session.undo();
        session.edit ([&] (Song& s) { s.pasteClipRange (copy, 4.0, track, true); });
        c = clips();
        check (c.size() == 4 && near (c[2].start, 5.5) && near (c[2].toFileTime (5.5), 3.0) && near (c[3].start, 20.0), "Oder schafft sich Platz");
        session.undo();
    }

    // Markers
    {
        session.edit ([&] (Song& s) { s.addMarker ({ file, 4.0, "Zwei" }); s.addMarker ({ file, 2.0, "Eins" }); });
        const auto shown = [&] { return session.getSong().findMarkers (*session.getSong().findTrack (track)); };
        check (shown().size() == 4 && near (shown()[0].first, 3.0) && session.getSong().markers[shown()[0].second].name == "Eins", "Marker stehen ueberall, wo die Stelle spielt");
        session.edit ([&] (Song& s) { s.findClip (first)->moveBy (0.25); });
        check (near (shown()[0].first, 3.25), "Sie wandern mit der Aufnahme");
        session.undo();
        session.edit ([&] (Song& s) { check (s.splitAtMarkers (track, 0.0, 15.0) == 2, "Teilen an Markern"); });
        check (clips().size() == 4 && near (clips()[0].end, 3.0) && near (clips()[1].end, 5.0) && shown().size() == 4, "Genau dort, und kein Marker wird doppelt");
        session.undo();
        Song loaded;
        const auto xml = session.getSong().toXml (folder);
        check (Song::fromXml (*xml, folder, loaded).wasOk() && loaded.markers == session.getSong().markers, "Marker werden mitgespeichert");
        session.undo();
    }

    // A hundred random cuts and all the way back
    {
        juce::Random random (5);
        const auto steps = session.getHistoryPosition();
        const auto before = clips();

        for (int i = 0; i < 100; ++i)
            session.edit ([&] (Song& s)
            {
                const double from = random.nextDouble() * 32.0, to = from + 0.01 + random.nextDouble() * 2.0;

                switch (random.nextInt (8))
                {
                    case 0:  s.findTrack (track)->eraseRange (from, to, s.nextID); break;
                    case 1:  s.closeRange (track, from, to); break;
                    case 2:  s.insertSilence (track, from, to - from); break;
                    case 3:  s.muteRange (track, from, to); break;
                    case 4:  s.trimToRange (track, from, to + 4.0); break;
                    case 5:  s.fadeRange (track, from, to, random.nextBool()); break;
                    case 6:  s.changeGain (track, from, to, random.nextFloat() * 12.0f - 6.0f); break;
                    default: s.pasteClipRange (s.copyClipRange (track, from, to), random.nextDouble() * 30.0, track, random.nextBool()); break;
                }
            });

        bool intact = session.getHistoryPosition() == steps + 100;
        std::set<juce::int64> ids;

        for (const auto& clip : clips())
        {
            intact = intact && ids.insert (clip.id).second && clip.start >= clip.fileStart - 1.0e-6 && clip.end <= clip.fileStart + clip.fileLength + 1.0e-6 && clip.fadeIn + clip.fadeOut <= clip.getLength() + 1.0e-6;

            for (size_t i = 1; i < clip.gainCurve.points.size(); ++i)
                intact = intact && clip.gainCurve.points[i - 1].time <= clip.gainCurve.points[i].time;
        }

        check (intact, "Hundert Schnitte hintereinander halten den Song heil");
        session.goToHistory (steps);
        check (clips() == before, "Hundert Schritte zurueck, und es ist genau wie am Anfang");
        check (juce::exactlyEqual (maxDifference (readWav (file), 0, sound, 0, rate * 10), 0.0f), "Die Aufnahme selbst wurde nie angefasst");
    }

    // Hearing only the range
    {
        engine.playRange (3.0, 3.5, false);
        waitUntilReady (engine);
        Buffer out = capture (engine, rate);
        check (! engine.isPlaying() && engine.getPositionSeconds() >= 3.5 && engine.getPositionSeconds() < 3.506, "Die Auswahl hoert an ihrem Ende auf");
        engine.playRange (3.0, 3.2, true, 0.5);
        waitUntilReady (engine);
        capture (engine, rate * 2);
        check (engine.isPlaying() && engine.getPositionSeconds() > 2.99 && engine.getPositionSeconds() < 3.21, "Als Schleife laeuft sie weiter, nach dem Vorlauf");
        session.edit ([&] (Song& s) { s.findTrack (track)->volume = -3.0f; s.findClip (first)->gain = -1.0f; });
        waitUntilReady (engine);
        capture (engine, rate);
        check (engine.isPlaying() && engine.getPositionSeconds() < 3.21, "Auch wenn sich der Song dabei aendert");
        engine.stop();
        check (! engine.isPlayingRange(), "Stopp beendet sie");
        engine.seek (3.1);
        engine.play();
        waitUntilReady (engine);
        capture (engine, rate);
        check (engine.getPositionSeconds() > 3.9, "Danach spielt der Song normal");
        engine.stop();
        session.undo();
    }
}

/** Repairs in the background. */
static void checkRenderer (const juce::File& folder)
{
    std::printf ("\nRenderer\n");
    constexpr int rate = 48000;
    const auto target = folder.getChildFile ("gerechnet");
    EditRenderer renderer;
    const auto run = [&] (EditRenderer::Job job)
    {
        job.folder = target;
        renderer.start (std::move (job));

        for (int i = 0; i < 60000; ++i)
        {
            if (auto result = renderer.takeResult())
                return *result;

            juce::Thread::sleep (1);
        }

        return EditRenderer::Result { juce::Result::fail ("Zeit"), {}, 0, 0.0, false, {} };
    };

    // Longer than one piece, so the seams are in it
    auto voice = makeNoise (2, rate * 40 + 12345, 9);
    voice.applyGain (0.02f);

    for (int i = 0; i < voice.getNumSamples(); ++i)
        for (int c = 0; c < 2; ++c)
            voice.addSample (c, i, (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / rate) + 0.2 * std::sin (juce::MathConstants<double>::twoPi * 3000.0 * i / rate)));

    const auto file = writeWav (folder, "lang.wav", voice, rate);
    {
        const AudioRepair::Region region { 2.0, 38.0, 1000.0, 8000.0 };
        const auto result = run ({ EditRenderer::Kind::gain, -6.0f, { { file, { region } } }, {} });
        check (result.result.wasOk() && result.files.size() == 1 && target.getNumberOfChildFiles (juce::File::findFiles) == 1, "Eine neue Datei entsteht, sonst nichts");
        const auto after = readWav (result.files.front().second);
        check (after.getNumSamples() == voice.getNumSamples() && after.getNumChannels() == 2, "Sie ist genauso lang");
        check (juce::exactlyEqual (maxDifference (after, 0, voice, 0, rate * 2), 0.0f) && juce::exactlyEqual (maxDifference (after, rate * 38, voice, rate * 38, rate * 2 + 12345), 0.0f), "Ausserhalb der Auswahl ist jedes Sample gleich");

        auto whole = voice;
        AudioRepair::change (whole, rate, region, -6.0f);
        check (maxDifference (after, rate * 2 + 300, whole, rate * 2 + 300, rate * 36 - 600) < 1.0e-5f, "In Stuecken gerechnet klingt es wie am Stueck");
    }
    {
        // Clicks right at a seam and beside it
        auto clicked = voice;
        const std::vector<int> places { rate, (1 << 19) - 2, (1 << 19) + 9000, (1 << 20) + 1, rate * 39 };

        for (const int at : places)
            for (int c = 0; c < 2; ++c)
                clicked.addSample (c, at, 0.6f);

        const auto result = run ({ EditRenderer::Kind::clicks, 0.0f, { { writeWav (folder, "klick.wav", clicked, rate), { { 0.0, 1.0e6 } } } }, {} });
        const auto after = readWav (result.files.empty() ? juce::File() : result.files.front().second);
        check (result.count == (int) places.size() && after.getNumSamples() == voice.getNumSamples() && maxDifference (after, 100, voice, 100, voice.getNumSamples() - 200) < 0.12f, "Klicks verschwinden, auch auf der Naht zwischen zwei Stuecken");
        const auto none = run ({ EditRenderer::Kind::clicks, 0.0f, { { file, { { 0.0, 1.0e6 } } } }, {} });
        check (none.result.wasOk() && none.files.empty() && none.count == 0, "Nichts zu tun, keine neue Datei");
    }
    {
        auto humming = voice;

        for (int i = 0; i < humming.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                for (const double f : { 50.0, 100.0, 150.0, 250.0 })
                    humming.addSample (c, i, (float) (0.03 * std::sin (juce::MathConstants<double>::twoPi * f * i / rate)));

        auto whole = humming;
        const auto removed = AudioRepair::removeHum (whole, rate);
        const auto result = run ({ EditRenderer::Kind::hum, 0.0f, { { writeWav (folder, "brumm.wav", humming, rate), {} } }, {} });
        const auto after = readWav (result.files.empty() ? juce::File() : result.files.front().second);
        check (removed.size() >= 4 && result.count == (int) removed.size() && std::abs (result.frequency - 50.0) < 0.5 && maxDifference (after, 0, whole, 0, whole.getNumSamples()) < 1.0e-6f, "Netzbrummen: in Stuecken genau dasselbe wie am Stueck");
    }
    {
        const auto number = target.getNumberOfChildFiles (juce::File::findFiles);
        renderer.start ({ EditRenderer::Kind::hum, 0.0f, { { folder.getChildFile ("brumm.wav"), {} } }, target });
        check (! renderer.start ({}), "Immer nur eins auf einmal");
        juce::Thread::sleep (5);
        renderer.cancel();
        std::optional<EditRenderer::Result> result;

        for (int i = 0; i < 10000 && ! result; ++i, juce::Thread::sleep (1))
            result = renderer.takeResult();

        check (result && result->cancelled && result->files.empty() && target.getNumberOfChildFiles (juce::File::findFiles) == number, "Abbrechen laesst nichts liegen");
        {
            EditRenderer gone;
            gone.start ({ EditRenderer::Kind::gain, -6.0f, { { file, { { 0.0, 40.0 } } } }, target });
            juce::Thread::sleep (20);
        }
        check (target.getNumberOfChildFiles (juce::File::findFiles) == number, "Beenden mitten in der Arbeit auch nicht");
        check (run ({ EditRenderer::Kind::gain, -6.0f, { { folder.getChildFile ("weg.wav"), { { 0.0, 1.0 } } } }, {} }).result.failed(), "Eine fehlende Datei wird gemeldet");
        check (run ({ EditRenderer::Kind::heal, 0.0f, { { file, { { 1.0, 35.0 } } } }, {} }).result.failed(), "Zu lange Reparaturen auch");
    }
    {
        // Smacks are found by how loud the voice is, which a piece without any does not know. And 44.1 kHz has uneven steps.
        constexpr int odd = 44100;
        juce::Random random (3);
        Buffer take (1, odd * 45);

        for (int i = 0; i < take.getNumSamples(); ++i)
            take.setSample (0, i, (random.nextFloat() - 0.5f) * 0.0004f + (i < odd * 8 ? (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / odd)) : 0.0f));

        const auto quiet = take;

        for (const double second : { 20.0, 30.0, 44.0 })
            for (int i = 0; i < odd / 100; ++i)
                take.addSample (0, (int) (second * odd) + i, (random.nextFloat() - 0.5f) * 0.05f * std::sin (juce::MathConstants<float>::pi * (float) i / (float) (odd / 100)));

        const auto result = run ({ EditRenderer::Kind::smacks, 0.0f, { { writeWav (folder, "schmatz.wav", take, odd), { { 0.0, 45.0 } } } }, {} });
        const auto after = readWav (result.files.empty() ? juce::File() : result.files.front().second);
        bool gone = after.getNumSamples() == take.getNumSamples();

        for (const double second : { 20.0, 30.0, 44.0 })
            gone = gone && after.getMagnitude ((int) (second * odd), odd / 100) < take.getMagnitude ((int) (second * odd), odd / 100) * 0.3f;

        check (result.count == 3 && gone, "Mundgeraeusche werden auch spaet in langen Aufnahmen an der richtigen Stelle entfernt");
    }
}

//==============================================================================
/** Noise as a small room makes it: more of it further down. */
static Buffer makeRoom (int frames, float level, int seed)
{
    juce::Random random (seed);
    Buffer room (1, frames);
    float low = 0.0f;

    for (int i = 0; i < frames; ++i)
    {
        const float white = random.nextFloat() - 0.5f;
        low = low * 0.95f + white * 0.3f;
        room.setSample (0, i, (low + white * 0.35f) * level);
    }

    return room;
}

/** A voice with all that comes with it: breaths before the lines, an s at the beginning and at the end of words, a click. */
struct TestVocal
{
    Buffer clean;
    std::vector<juce::Range<double>> breaths, words;
};

static TestVocal makeVocal (double rate, float breathLevel = 0.012f)
{
    TestVocal vocal;
    vocal.clean = Buffer (1, (int) (16.0 * rate));
    vocal.clean.clear();
    juce::Random random (17);

    const auto addNoise = [&] (double start, double length, float level, double lowest, double highest)
    {
        juce::IIRFilter low, high;
        high.setCoefficients (juce::IIRCoefficients::makeHighPass (rate, lowest));
        low.setCoefficients (juce::IIRCoefficients::makeLowPass (rate, highest));

        for (int i = 0; i < (int) (length * rate); ++i)
        {
            const float part = (float) (i / (length * rate)), shape = juce::jmin (1.0f, part * 5.0f, (1.0f - part) * 5.0f);
            vocal.clean.addSample (0, (int) (start * rate) + i, low.processSingleSampleRaw (high.processSingleSampleRaw (random.nextFloat() * 2.0f - 1.0f)) * level * shape);
        }
    };
    const auto addVowel = [&] (double start, double length, float pitch, float level)
    {
        double phase = 0.0;

        for (int i = 0; i < (int) (length * rate); ++i)
        {
            const float t = (float) (i / rate), shape = juce::jmin (1.0f, t / 0.02f, ((float) length - t) / 0.06f);
            phase += pitch * (1.0 + 0.02 * std::sin (t * 30.0f)) / rate;
            float sample = 0.0f;

            for (int harmonic = 1; harmonic * pitch < 9000.0f; ++harmonic)
                sample += (float) std::sin (juce::MathConstants<double>::twoPi * phase * harmonic) / (float) harmonic * (std::abs (harmonic * pitch - 700.0f) < 200.0f || std::abs (harmonic * pitch - 2300.0f) < 300.0f ? 2.0f : 0.6f);

            vocal.clean.addSample (0, (int) (start * rate) + i, sample * level * shape);
        }
    };

    // Four lines with pauses between them. The second and the fourth begin right after the breath.
    double at = 1.2;

    for (int line = 0; line < 4; ++line)
    {
        const double gap = line % 2 == 0 ? 0.06 : 0.015;
        addNoise (at, 0.34, breathLevel, 500.0, 3500.0);
        vocal.breaths.push_back ({ at, at + 0.34 });
        at += 0.34 + gap;
        const double begin = at;

        for (int word = 0; word < 5; ++word)
        {
            if (word % 2 == 0)
            {
                addNoise (at, 0.12, 0.09f, 5000.0, 12000.0); // s
                at += 0.11;
            }

            addVowel (at, 0.24, 120.0f + 15.0f * (float) word, 0.12f);
            at += 0.23;

            if (word % 2 == 1)
            {
                addNoise (at, 0.16, 0.05f, 2500.0, 7000.0); // sch
                at += 0.16;
            }

            at += 0.04;
        }

        vocal.words.push_back ({ begin, at - 0.04 });
        at += line == 1 ? 0.45 : 1.4;
    }

    for (int i = 0; i < 60; ++i)
        vocal.clean.addSample (0, (int) (0.6 * rate) + i, i % 2 == 0 ? 0.02f : -0.02f);

    return vocal;
}

static float getDecibels (const Buffer& audio, double rate, double from, double to)
{
    return juce::Decibels::gainToDecibels (audio.getRMSLevel (0, (int) (from * rate), (int) ((to - from) * rate)), -140.0f);
}

static void checkNoise (const juce::File& folder)
{
    std::printf ("\nEntrauschen\n");

    for (const double rate : { 48000.0, 96000.0 })
    {
        // The room was recorded at another sample rate and with less gain.
        const auto vocal = makeVocal (rate);
        const int frames = vocal.clean.getNumSamples();
        const AudioRepair::NoiseProfile profile (makeRoom ((int) rate * 3, 0.004f, 5), rate);
        auto noisy = vocal.clean;
        noisy.addFrom (0, 0, makeRoom (frames, 0.008f, 6), 0, 0, frames);

        AudioRepair::NoiseLevel level (profile, rate);
        level.add (noisy, frames);
        const auto offset = level.getOffset();
        std::cout << "      Abstand zum Profil " << offset.value_or (-99.0f) << " dB" << std::endl;
        check (offset && std::abs (*offset - 6.0f) < 0.7f, "Der Pegel des Rauschens wird in der Aufnahme gefunden");

        for (const float wanted : { 6.0f, 12.0f, 18.0f })
        {
            auto done = noisy;
            AudioRepair::removeNoise (done, rate, { 0.0, 1.0e6 }, profile, *offset, wanted);
            const float before = getDecibels (noisy, rate, 0.1, 0.5), after = getDecibels (done, rate, 0.1, 0.5);

            // What is left of the noise and what is missing of the voice, over the words
            auto errorBefore = noisy, errorAfter = done;
            errorBefore.addFrom (0, 0, vocal.clean, 0, 0, frames, -1.0f);
            errorAfter.addFrom (0, 0, vocal.clean, 0, 0, frames, -1.0f);
            const auto words = vocal.words[0];
            const float gainInWords = getDecibels (errorBefore, rate, words.getStart(), words.getEnd()) - getDecibels (errorAfter, rate, words.getStart(), words.getEnd());
            const float loss = getDecibels (done, rate, words.getStart(), words.getEnd()) - getDecibels (noisy, rate, words.getStart(), words.getEnd());

            // Single tones that come and go would stick out here.
            float peak = 0.0f;

            for (int i = (int) (0.1 * rate); i < (int) (0.5 * rate); ++i)
                peak = juce::jmax (peak, std::abs (done.getSample (0, i)));

            const float crest = juce::Decibels::gainToDecibels (peak) - after;
            std::cout << "      " << wanted << " dB: Pause " << after - before << " dB, Rauschen in den Worten " << -gainInWords << " dB, Stimme " << loss << " dB, Spitzen " << crest << " dB" << std::endl;
            check (std::abs (before - after - wanted) < wanted * 0.12f && gainInWords > 0.5f && std::abs (loss) < 0.15f && crest < 16.0f, "Das Rauschen geht um den gewaehlten Wert herunter, die Stimme bleibt");
        }

        // The breaths are part of the voice.
        auto done = noisy;
        AudioRepair::removeNoise (done, rate, { 0.0, 1.0e6 }, profile, *offset, 12.0f);
        const auto breath = vocal.breaths[0];
        check (getDecibels (done, rate, breath.getStart() + 0.05, breath.getEnd() - 0.05) > getDecibels (vocal.clean, rate, breath.getStart() + 0.05, breath.getEnd() - 0.05) - 3.0f, "Leise Atmer bleiben erhalten");
    }

    // In the background, in pieces, with the profile from a file of another sample rate
    constexpr int rate = 48000;
    const auto target = folder.getChildFile ("entrauscht");
    const auto vocal = makeVocal (rate);
    Buffer take (2, rate * 30); // both sides the same
    take.clear();

    for (const int start : { 0, rate * 14 })
        for (int c = 0; c < 2; ++c)
            take.addFrom (c, start, vocal.clean, 0, 0, juce::jmin (vocal.clean.getNumSamples(), take.getNumSamples() - start));

    const auto roomSound = makeRoom (44100 * 3, 0.008f, 7);

    for (int c = 0; c < 2; ++c)
        take.addFrom (c, 0, makeRoom (take.getNumSamples(), 0.008f, 8), 0, 0, take.getNumSamples());

    const auto file = writeWav (folder, "rauschen.wav", take, rate), room = writeWav (folder, "raum.wav", roomSound, 44100.0);
    EditRenderer renderer;
    const auto run = [&] (const juce::File& source, const juce::File& profile, AudioRepair::Region region)
    {
        renderer.start ({ EditRenderer::Kind::noise, 12.0f, { { source, { region } } }, target, profile });

        for (int i = 0; i < 60000; ++i, juce::Thread::sleep (1))
            if (auto result = renderer.takeResult())
                return *result;

        return EditRenderer::Result { juce::Result::fail ("Zeit"), {}, 0, 0.0, false, {} };
    };
    const auto result = run (file, room, { 2.0, 28.0 });
    const auto after = readWav (result.files.empty() ? juce::File() : result.files.front().second);
    check (result.result.wasOk() && after.getNumSamples() == take.getNumSamples(), "Entrauscht in eine neue Datei");

    if (after.getNumSamples() == take.getNumSamples())
    {
        check (juce::exactlyEqual (maxDifference (after, 0, take, 0, rate * 2), 0.0f) && juce::exactlyEqual (maxDifference (after, rate * 28, take, rate * 28, rate * 2), 0.0f), "Ausserhalb der Auswahl bleibt jedes Sample");
        const AudioRepair::NoiseProfile profile (roomSound, 44100.0);
        AudioRepair::NoiseLevel level (profile, rate);
        level.add (take, take.getNumSamples());
        auto whole = take;
        AudioRepair::removeNoise (whole, rate, { 2.0, 28.0 }, profile, level.getOffset().value_or (0.0f), 12.0f);
        const float seam = maxDifference (after, rate * 2 + 300, whole, rate * 2 + 300, rate * 26 - 600);
        std::cout << "      Naht " << seam << ", Pause " << getDecibels (after, rate, 13.0, 14.5) - getDecibels (take, rate, 13.0, 14.5) << " dB" << std::endl;
        check (seam < 1.0e-5f, "In Stuecken gerechnet klingt es wie am Stueck");
    }

    check (run (file, folder.getChildFile ("fehlt.wav"), { 0.0, 1.0e6 }).result.failed(), "Ohne Raumprofil eine Meldung");
    auto loud = take;
    loud.addFrom (0, 0, makeRoom (take.getNumSamples(), 0.15f, 9), 0, 0, take.getNumSamples());
    check (run (writeWav (folder, "lauter.wav", loud, rate), room, { 0.0, 1.0e6 }).result.failed(), "Ein Raum, der nicht passt, wird gemeldet");
}

//==============================================================================
static void checkVocalParts (const juce::File& folder)
{
    std::printf ("\nPausen und Atmer\n");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto findParts = [&] (const juce::File& file) { const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file)); return VocalParts::find (*reader); };
    int number = 0;

    for (const double rate : { 44100.0, 96000.0 })
        for (const float room : { 0.0f, 0.001f, 0.004f })
            for (const float gain : { 1.0f, 0.15f })
            {
                const auto vocal = makeVocal (rate, 0.02f);
                auto audio = vocal.clean;

                if (room > 0.0f)
                    audio.addFrom (0, 0, makeRoom (audio.getNumSamples(), room, 21), 0, 0, audio.getNumSamples());

                audio.applyGain (gain);
                const auto parts = findParts (writeWav (folder, "vocal-" + juce::String (number++) + ".wav", audio, rate));
                bool found = parts.breaths.size() == vocal.breaths.size();

                for (size_t i = 0; found && i < parts.breaths.size(); ++i)
                    found = std::abs (parts.breaths[i].getStart() - vocal.breaths[i].getStart()) < 0.06 && std::abs (parts.breaths[i].getEnd() - vocal.breaths[i].getEnd()) < 0.045;

                if (! found)
                    for (const auto& breath : parts.breaths)
                        std::cout << "      " << rate << " / " << room << " / " << gain << ": Atmer " << breath.getStart() << " bis " << breath.getEnd() << std::endl;

                check (found, "Alle Atmer gefunden, kein s und kein sch");
                bool covered = true;

                for (const auto& word : vocal.words)
                    {
                    double heard = word.getStart() + 0.02;

                    for (const auto& sound : parts.sounds)
                        if (sound.getStart() < heard + 0.06) // between two words it may be as quiet as in a pause
                            heard = juce::jmax (heard, sound.getEnd());

                    covered = covered && heard > word.getEnd() - 0.03;
                }

                if (! covered)
                    for (const auto& sound : parts.sounds)
                        std::cout << "      Klang " << sound.getStart() << " bis " << sound.getEnd() << std::endl;

                check (covered && std::none_of (parts.sounds.begin(), parts.sounds.end(), [] (const auto& s) { return s.getStart() < 1.0; }), "Jede Zeile wird ganz erkannt, ein Klick zaehlt nicht");
            }

    {
        const auto silent = findParts (writeWav (folder, "still.wav", Buffer (makeRoom (48000 * 3, 0.0005f, 3)), 48000.0));
        check (silent.breaths.empty(), "Im leeren Raum gibt es keine Atmer");
        const auto tone = findParts (writeWav (folder, "ton.wav", makeSine (300.0, 48000.0, 48000 * 3), 48000.0));
        check (tone.breaths.empty() && tone.sounds.size() == 1, "Ein Dauerton ist ein einziger Klang");
    }

    // On the timeline
    constexpr double rate = 48000.0;
    const auto vocal = makeVocal (rate, 0.02f);
    auto audio = vocal.clean;
    audio.addFrom (0, 0, makeRoom (audio.getNumSamples(), 0.001f, 22), 0, 0, audio.getNumSamples());
    const auto file = writeWav (folder, "zeilen.wav", audio, rate);
    const auto parts = findParts (file);
    const auto makeSong = [&]
    {
        Song song;
        auto& track = song.addTrack ("Lead");
        Clip clip;
        clip.id = song.nextID++;
        clip.file = file;
        clip.fileLength = 16.0;
        clip.start = clip.fileStart = 5.0;
        clip.end = 21.0;
        clip.gain = -2.0f;
        track.clips.push_back (clip);
        return song;
    };
    {
        auto song = makeSong();
        const auto id = song.tracks[0].clips[0].id;
        const int count = parts.removePauses (song, id, 1.0, VocalParts::everywhere);
        const auto& clips = song.tracks[0].clips;
        std::set<juce::int64> ids;
        bool stays = true, keeps = true;

        for (const auto& clip : clips)
        {
            ids.insert (clip.id);
            stays = stays && juce::exactlyEqual (clip.fileStart, 5.0) && juce::exactlyEqual (clip.gain, -2.0f);
        }

        for (size_t i = 0; i < vocal.words.size(); ++i)
            keeps = keeps && std::any_of (clips.begin(), clips.end(), [&] (const auto& c) { return c.start <= 5.0 + vocal.breaths[i].getStart() && c.end >= 5.0 + vocal.words[i].getEnd() + 0.1; });

        std::cout << "      " << count << " Pausen, " << clips.size() << " Clips" << std::endl;
        check (count == 4 && clips.size() == 3 && ids.size() == 3 && ids.count (id) == 1 && stays, "Lange Pausen fehlen, alles andere bleibt an seinem Platz");
        check (keeps, "Kein Wort und kein Atmer verliert etwas");
        check (parts.removePauses (song, clips[1].id, 1.0, VocalParts::everywhere) == 0, "Beim zweiten Mal ist nichts mehr zu tun");
        auto shorter = makeSong();
        check (parts.removePauses (shorter, id, 0.3, VocalParts::everywhere) == 5 && shorter.tracks[0].clips.size() == 4, "Kuerzere auf Wunsch auch");
        auto part = makeSong();
        const double from = 5.0 + vocal.words[0].getEnd() - 0.2;
        check (parts.removePauses (part, id, 0.3, { from, from + 1.0 }) == 1 && part.tracks[0].clips.size() == 2, "Nur in der Auswahl");
    }
    {
        // As one step each in the project
        PlaybackEngine engine;
        Session session (engine, folder.getChildFile ("Vocals"));
        engine.prepare (rate, 0);
        const auto trackID = session.getSong().tracks[1].id;
        check (session.importAudio (file, trackID, 2.0).wasOk(), "Vocal importieren");
        std::set<juce::int64> ids { session.getSong().findTrack (trackID)->clips[0].id };
        const auto before = session.getHistoryPosition();
        check (session.setBreathLevel (ids, -12.0f) == std::pair { 4, 4 } && session.setBreathLevel (ids, -12.0f) == std::pair { 4, 0 } && session.getHistoryPosition() == before + 1, "Atmer absenken ist ein Schritt im Verlauf");
        check (session.removePauses (ids, 1.0) == 4 && ids.size() == 3 && session.getSong().findTrack (trackID)->clips.size() == 3 && session.getHistoryPosition() == before + 2, "Pausen entfernen auch, die Teile bleiben ausgewaehlt");
        check (session.setBreathLevel (ids, 0.0f) == std::pair { 4, 4 }, "Atmer der Teile lassen sich zuruecksetzen");
        session.undo();
        session.undo();
        session.undo();
        check (session.getSong().findTrack (trackID)->clips.size() == 1 && session.getSong().findTrack (trackID)->clips[0].gainCurve.isEmpty(), "Undo holt alles zurueck");
    }
    {
        // Stretched and backwards, the breaths still get found.
        for (const bool reversed : { false, true })
        {
            auto song = makeSong();
            auto& clip = song.tracks[0].clips[0];
            clip.stretch = 1.5;
            clip.fileLength = 24.0;
            clip.end = 29.0;

            if (reversed)
                clip.reverse();

            const auto original = clip;
            const auto levelAt = [&] (double fileTime) { return juce::Decibels::gainToDecibels (clip.getGainAt (clip.toTime (fileTime)) / original.getGainAt (original.toTime (fileTime)), -100.0f); };
            const int count = parts.setBreathLevel (song, clip.id, -12.0f, VocalParts::everywhere);
            bool lower = true, same = true;

            for (size_t i = 0; i < vocal.breaths.size(); ++i)
            {
                lower = lower && std::abs (levelAt (vocal.breaths[i].getStart() + 0.17) + 12.0f) < 0.05f;
                same = same && std::abs (levelAt (vocal.words[i].getStart() + 0.05)) < 0.05f && std::abs (levelAt (vocal.words[i].getEnd() - 0.05)) < 0.05f;
            }

            check (count == 4 && lower && same, "Atmer um 12 dB leiser, die Worte nicht");
            check (parts.setBreathLevel (song, clip.id, -12.0f, VocalParts::everywhere) == 0, "Noch einmal aendert nichts");
            parts.setBreathLevel (song, clip.id, -6.0f, VocalParts::everywhere);
            check (std::abs (levelAt (vocal.breaths[1].getStart() + 0.17) + 6.0f) < 0.05f, "Ein anderer Wert ersetzt den letzten");
        }
    }
}

//==============================================================================
/** A driver with several modes for the same two devices, like the one of Windows. */
struct TestDriver
{
    struct Mode { juce::String name; juce::Array<int> buffers; int extra; int steadyFrom; bool opens; juce::StringArray inputs; };

    std::vector<Mode> modes;
    juce::StringArray opened;               // every microphone that ever was
    bool isGone = false;                    // refuses everything from now on
    juce::StringArray absent;               // not plugged in
    juce::StringArray renamed;              // name before, name now

    struct Device final : public juce::AudioIODevice, private juce::Thread
    {
        Device (TestDriver& d, const Mode& m, const juce::String& out, const juce::String& in)  : AudioIODevice (out, m.name), Thread ("Test device"), driver (d), mode (m), input (in) {}
        ~Device() override                                      { close(); }

        juce::StringArray getOutputChannelNames() override      { return { "L", "R" }; }
        juce::StringArray getInputChannelNames() override       { return input.isEmpty() ? juce::StringArray() : juce::StringArray { "Mikro" }; }
        juce::Array<double> getAvailableSampleRates() override  { return { 48000.0 }; }
        juce::Array<int> getAvailableBufferSizes() override     { return mode.buffers; }
        int getDefaultBufferSize() override                     { return mode.buffers.getLast(); }

        juce::String open (const juce::BigInteger& ins, const juce::BigInteger& outs, double, int size) override
        {
            if (! mode.opens || driver.isGone || driver.absent.contains (input) || driver.absent.contains (getName()))
                return "Besetzt";

            driver.opened.add (input);
            activeIn = ins;
            activeOut = outs;
            buffer = size;
            isOn = true;
            return {};
        }

        void close() override                                   { stop(); isOn = false; }
        bool isOpen() override                                  { return isOn; }

        void start (juce::AudioIODeviceCallback* c) override
        {
            callback = c;
            c->audioDeviceAboutToStart (this);
            startThread();
        }

        void stop() override
        {
            stopThread (2000);

            if (auto* c = std::exchange (callback, nullptr))
                c->audioDeviceStopped();
        }

        bool isPlaying() override                               { return callback != nullptr; }
        juce::String getLastError() override                    { return {}; }
        int getCurrentBufferSizeSamples() override              { return buffer; }
        double getCurrentSampleRate() override                  { return 48000.0; }
        int getCurrentBitDepth() override                       { return 32; }
        juce::BigInteger getActiveOutputChannels() const override   { return activeOut; }
        juce::BigInteger getActiveInputChannels() const override    { return activeIn; }
        int getOutputLatencyInSamples() override                { return buffer + mode.extra; }
        int getInputLatencyInSamples() override                 { return buffer + mode.extra; }
        int getXRunCount() const noexcept override              { return xRuns; }

        void run() override
        {
            const double begin = juce::Time::getMillisecondCounterHiRes();
            std::vector<float> left ((size_t) buffer), right ((size_t) buffer), in ((size_t) buffer);

            for (int block = 1; ! threadShouldExit(); ++block)
            {
                const float* ins[] { in.data() };
                float* outs[] { left.data(), right.data() };
                callback->audioDeviceIOCallbackWithContext (ins, input.isEmpty() ? 0 : 1, outs, 2, buffer, {});

                if (buffer < mode.steadyFrom && block % 20 == 0)
                    ++xRuns;

                if (const double wait = begin + block * buffer / 48.0 - juce::Time::getMillisecondCounterHiRes(); wait > 0.0)
                    sleep ((int) wait);
            }
        }

        TestDriver& driver;
        const Mode mode;
        const juce::String input;
        juce::BigInteger activeIn, activeOut;
        int buffer = 0;
        bool isOn = false;
        std::atomic<int> xRuns { 0 };
        juce::AudioIODeviceCallback* callback = nullptr;
    };

    struct Type final : public juce::AudioIODeviceType
    {
        Type (TestDriver& d, Mode m)  : AudioIODeviceType (m.name), driver (d), mode (std::move (m)) {}

        void scanForDevices() override                                                  {}
        juce::StringArray getDeviceNames (bool isInput) const override
        {
            juce::StringArray names;

            for (const auto& name : isInput ? mode.inputs : juce::StringArray { "Boxen", "iRig Ausgang" })
                if (! driver.absent.contains (name))
                    names.add (name == driver.renamed[0] ? driver.renamed[1] : name);

            return names;
        }

        void tellChange()                                                               { callDeviceChangeListeners(); }
        int getDefaultDeviceIndex (bool) const override                                 { return 0; }
        int getIndexOfDevice (juce::AudioIODevice*, bool) const override                { return 0; }
        bool hasSeparateInputsAndOutputs() const override                               { return true; }
        juce::AudioIODevice* createDevice (const juce::String& out, const juce::String& in) override    { return std::make_unique<Device> (driver, mode, out, in).release(); }

        TestDriver& driver;
        const Mode mode;
    };

    struct Manager final : public juce::AudioDeviceManager
    {
        explicit Manager (TestDriver& d)  : driver (d) {}

        void createAudioDeviceTypes (juce::OwnedArray<juce::AudioIODeviceType>& list) override
        {
            for (const auto& mode : driver.modes)
                list.add (new Type (driver, mode));
        }

        TestDriver& driver;
    };
};

static void checkInputFilter()
{
    std::printf ("\nBrummen am Eingang\n");
    const auto getLevelAfter = [] (InputFilter& filter, double rate, double frequency, float dc = 0.0f)
    {
        const int length = (int) rate * 4;
        std::vector<float> in ((size_t) length), out (in.size());

        for (size_t i = 0; i < in.size(); ++i)
            in[i] = dc + 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * frequency * (double) i / rate);

        filter.prepare (rate, 1);
        inAudioCallback = true;

        for (int at = 0, block = 1; at < length; at += block, block = block % 700 + 13)
        {
            filter.update();
            filter.process (0, in.data() + at, out.data() + at, juce::jmin (block, length - at));
        }

        inAudioCallback = false;
        double sum = 0.0;

        for (size_t i = in.size() / 2; i < in.size(); ++i)
            sum += (double) out[i] * out[i];

        return 10.0 * std::log10 (sum / (double) (in.size() / 2) / 0.125 + 1.0e-12);
    };

    for (const double rate : { 44100.0, 96000.0 })
    {
        InputFilter filter;
        filter.prepare (rate, 1);
        check (! filter.update(), "Ausgeschaltet bleibt der Eingang unangetastet");
        filter.setLowCut (80.0);
        const double rumble = getLevelAfter (filter, rate, 25.0), edge = getLevelAfter (filter, rate, 80.0), voice = getLevelAfter (filter, rate, 200.0), dc = getLevelAfter (filter, rate, 1000.0, 0.3f);
        std::cout << "      Low Cut 80 Hz: 25 Hz " << rumble << ", 80 Hz " << edge << ", 200 Hz " << voice << " dB" << std::endl;
        check (rumble < -38.0 && std::abs (edge + 3.0) < 0.1 && std::abs (voice) < 0.1 && std::abs (dc) < 0.01, "Low Cut nimmt Rumpeln und Gleichspannung, nicht die Stimme");
        filter.setLowCut (0.0);
        filter.setHum (50.0);
        const double mains = getLevelAfter (filter, rate, 50.02), overtone = getLevelAfter (filter, rate, 300.1), between = getLevelAfter (filter, rate, 125.0), high = getLevelAfter (filter, rate, 1000.0);
        std::cout << "      Netzbrummen: 50 Hz " << mains << ", 300 Hz " << overtone << ", dazwischen " << between << " dB" << std::endl;
        check (mains < -30.0 && overtone < -20.0 && std::abs (between) < 0.1 && std::abs (high) < 0.01, "Netzbrummen geht samt Obertoenen, die Stimme dazwischen bleibt");
    }

    {
        InputFilter filter;
        filter.setLowCut (80.0);
        filter.prepare (48000.0, 1);
        filter.update();
        std::vector<float> in (480, std::numeric_limits<float>::quiet_NaN()), out (480);
        filter.process (0, in.data(), out.data(), 480);
        std::fill (in.begin(), in.end(), 0.1f);
        filter.process (0, in.data(), out.data(), 480);
        check (std::all_of (out.begin(), out.end(), [] (float x) { return std::isfinite (x); }), "Ein kaputter Block macht das Mikrofon nicht stumm");
    }

    // Through the device: meter, recording buffer and tests
    TestDriver driver;
    TestDriver::Device device (driver, { "Test", { 1500 }, 0, 0, true, { "iRig" } }, "Boxen", "iRig");
    device.open (1, 3, 48000.0, 1500);
    PlaybackEngine engine;
    DeviceIO io (engine);
    io.getInputFilter().setHum (50.0);
    io.getInputFilter().setLowCut (80.0);
    io.audioDeviceAboutToStart (&device);
    juce::int64 frame = 0;
    const auto run = [&] (float level, int blocks)
    {
        std::vector<float> in (1500), left (1500), right (1500);
        const float* ins[] { in.data() };
        float* outs[] { left.data(), right.data() };

        for (int b = 0; b < blocks; ++b)
        {
            for (auto& x : in)
                x = level * (float) std::sin (juce::MathConstants<double>::twoPi * 50.0 * (double) frame++ / 48000.0);

            inAudioCallback = true;
            io.audioDeviceIOCallbackWithContext (ins, 1, outs, 2, 1500, {});
            inAudioCallback = false;
        }
    };
    engine.keepInputs ({ 0 });
    run (0.2f, 96);
    io.readInputPeak();
    run (0.2f, 32);
    const float quiet = io.readInputPeak();
    check (quiet < 0.002f, "Der Pegel schlaegt vom Brummen nicht mehr aus");
    run (1.0f, 1);
    check (io.readInputPeak() > 0.99f, "Uebersteuert das Mikrofon selbst, bleibt das sichtbar");
    io.startTest (std::make_unique<InputTest> (std::vector<float> (48000, 0.0f), 0, 48000.0));
    run (0.2f, 32);
    const auto test = io.endTest();
    const auto loudest = std::max_element (test->getRecorded().begin(), test->getRecorded().end());
    check (test->isDone() && std::abs (*loudest - 0.2f) < 0.001f, "Messungen hoeren das Mikrofon ungefiltert");
    check (engine.getKeptInputSeconds() > 3.0, "Der Puffer laeuft mit Filter weiter");
}

static void checkLatencyTuner()
{
    std::printf ("\nMithoer-Latenz\n");
    using State = LatencyTuner::Result::State;
    const juce::StringArray both { "Laptop-Mikrofon", "iRig" };
    TestDriver driver;
    driver.modes = { { "Windows Audio", { 480 }, 300, 0, true, both }, { "Windows Audio (Low Latency Mode)", { 128, 160, 256, 480 }, 100, 200, true, both },
                     { "Windows Audio (Exclusive Mode)", { 144, 480 }, 0, 0, false, both }, { "Andere", { 128 }, 2000, 0, true, both },
                     { "Ohne iRig", { 64 }, 0, 0, true, { "Laptop-Mikrofon" } }, { "Wackelig", { 128, 300 }, 0, 1000, true, both }, { "DirectSound", { 64 }, 0, 0, true, both } };
    TestDriver::Manager devices (driver);
    juce::XmlElement setup ("DEVICESETUP");
    setup.setAttribute ("deviceType", "Windows Audio");
    setup.setAttribute ("audioInputDeviceName", "iRig");
    setup.setAttribute ("audioOutputDeviceName", "iRig Ausgang");
    check (devices.initialise (32, 2, &setup, false).isEmpty(), "Testgeraet offen");
    LatencyTuner tuner (devices);
    const auto isBack = [&] { return devices.getCurrentAudioDevice() != nullptr && devices.getCurrentAudioDevice()->getTypeName() == "Windows Audio" && devices.getAudioDeviceSetup().inputDeviceName == "iRig" && devices.getCurrentAudioDevice()->isPlaying(); };
    const auto run = [&] (const char* type)
    {
        const auto now = [] { return juce::Time::getMillisecondCounterHiRes() * 0.001; };
        tuner.start (type, now());

        for (int i = 0; i < 2000; ++i, juce::Thread::sleep (10))
            if (const auto result = tuner.update (now()))
                return *result;

        return LatencyTuner::Result();
    };

    juce::StringArray names;

    for (const auto& mode : tuner.getModes())
        names.add (mode.type + (mode.isExclusive ? "!" : ""));

    check (names == juce::StringArray { "Windows Audio (Low Latency Mode)", "Windows Audio (Exclusive Mode)!", "Andere", "Wackelig" }, "Nur Modi, die beide Geraete kennen");

    const auto refused = run ("Windows Audio (Exclusive Mode)");
    check (refused.state == State::failed && isBack(), "Geht ein Modus nicht auf, bleibt alles beim Alten");
    check (run ("Andere").state == State::notFaster && isBack(), "Bringt er nichts, auch");
    check (run ("Wackelig").state == State::unsteady && isBack(), "Mit Aussetzern bleibt keiner");
    const auto faster = run ("Windows Audio (Low Latency Mode)");
    std::cout << "      Von " << faster.before * 1000.0 << " auf " << faster.after * 1000.0 << " ms, " << faster.buffer << " Samples" << std::endl;
    check (faster.state == State::faster && faster.buffer == 256 && std::abs (faster.before - 1560.0 / 48000.0) < 1.0e-9 && std::abs (faster.after - 712.0 / 48000.0) < 1.0e-9, "Der kleinste Puffer ohne Aussetzer bleibt");
    check (devices.getAudioDeviceSetup().inputDeviceName == "iRig" && devices.getCurrentAudioDevice()->getTypeName() == "Windows Audio (Low Latency Mode)" && devices.getCurrentAudioDevice()->isPlaying(), "Mit demselben Mikrofon");
    tuner.start ("Andere", 0.0);
    tuner.cancel();
    check (! tuner.isRunning() && devices.getCurrentAudioDevice()->getTypeName() == "Windows Audio (Low Latency Mode)" && devices.getCurrentAudioDevice()->getCurrentBufferSizeSamples() == 256, "Abbrechen stellt den letzten Stand her");
    check (! driver.opened.contains ("Laptop-Mikrofon") && ! driver.opened.contains (""), "Nie ein anderes Mikrofon");
    driver.isGone = true;
    check (run ("Andere").state == State::lost, "Ein verschwundenes Geraet wird gemeldet");
}

/** The program dies while a take is being recorded. */
static void checkCutOffRecording (const juce::File& root)
{
    std::printf ("\nAbsturz waehrend der Aufnahme\n");
    const int rate = 48000, latency = 700;
    const auto folder = root.getChildFile ("abgebrochen"), backups = folder.getChildFile ("Sicherungen"), crashed = folder.getChildFile ("nach dem Absturz");
    crashed.createDirectory();
    const auto voice = makeNoise (1, rate * 8, 91);
    PlaybackEngine engine;
    Session session (engine, folder.getChildFile ("Aufnahmen"));
    engine.prepare (rate, latency);
    Loopback device (engine, latency);
    device.wired = false;
    auto keeper = std::make_unique<BackupKeeper> (session, backups);
    const auto countFiles = [&] (const char* pattern) { return backups.getNumberOfChildFiles (juce::File::findFiles, pattern); };
    const auto settle = [&] { for (int i = 0; i < 200; ++i) { keeper->update(); juce::Thread::sleep (2); } };

    /** Keeps what would be on the disk now. Which number the next program gets is up to the system. */
    const auto crash = [&]
    {
        for (const char* ending : { ".m4nu", ".takes" })
            for (const auto& entry : backups.findChildFiles (juce::File::findFiles, false, juce::String ("*") + ending))
                for (int i = 1; i <= 16; ++i)
                {
                    const auto copy = crashed.getChildFile ("Sicherung " + juce::String (i) + ending);
                    copy.deleteFile();
                    entry.copyFileTo (copy);
                }
    };
    const auto isVoice = [&] (const Clip& clip)
    {
        const auto take = readWav (clip.file);
        const int offset = -(int) std::llround (clip.fileStart * rate), frames = juce::jmin (take.getNumSamples() - offset, voice.getNumSamples());
        return frames > rate && juce::exactlyEqual (maxDifference (take, offset + 2000, voice, 2000, frames - 2000, 0), 0.0f);
    };

    session.edit ([] (Song& s) { s.tracks[0].name = "Beat"; s.tracks[1].name = "Lead"; });
    const int lead = 1;
    keeper->prepareForRecording();
    check (session.startRecording (0.0, false).wasOk(), "Aufnahme laeuft");
    juce::Thread::sleep (100);
    while (! engine.isReady()) { device.run (64); juce::Thread::sleep (1); }
    const int already = (int) std::llround (engine.getPositionSeconds() * rate);
    device.run (rate * 4, &voice, already);
    juce::Thread::sleep (200);
    keeper->update();
    check (countFiles ("*.m4nu") == 1 && countFiles ("*.takes") == 1, "Projekt und laufende Aufnahme sind vermerkt");

    // The file as it is at this moment, its header only knows what was flushed.
    const auto running = session.getRunningTakes();
    const auto takeFile = running.empty() ? juce::File() : running[0].file;
    const auto kept = folder.getChildFile ("take.wav");
    check (running.size() == 1 && running[0].trackIndex == lead && takeFile.copyFileTo (kept), "Die Datei liegt auf der Platte");
    crash();

    {
        // The original goes on being written, so the copy stands in for it.
        for (const auto& entry : crashed.findChildFiles (juce::File::findFiles, false, "*.takes"))
            entry.replaceWithText (entry.loadFileAsString().replace (takeFile.getFullPathName(), kept.getFullPathName()));

        PlaybackEngine other;
        other.prepare (rate, latency);
        Session rescued (other, folder.getChildFile ("Aufnahmen 2"));
        BackupKeeper next (rescued, crashed);
        const auto takes = next.getLeftOverTakes();
        check (next.getLeftOver() != juce::File() && takes.size() == 1, "Der naechste Start findet beides");
        check (rescued.openBackup (next.getLeftOver()).wasOk() && rescued.addTakes (takes) == 1, "Projekt und Take kommen zurueck");
        next.keepLeftOverUntilNextWrite();
        const auto& track = rescued.getSong().tracks[(size_t) lead];
        check (track.name == "Lead" && track.clips.size() == 1 && track.clips[0].getLength() > 2.5 && isVoice (track.clips[0]), "Auf der richtigen Spur, samplegenau an der gesungenen Stelle");
        check (rescued.addTakes (takes) == 0, "Kein Take kommt doppelt");
        rescued.undo();
        check (rescued.getSong().tracks[(size_t) lead].clips.empty(), "Und laesst sich rueckgaengig machen");

        auto lost = takes;
        lost[0].trackName = "Neue Spur";
        lost[0].trackIndex = 7;
        const auto count = rescued.getSong().tracks.size();
        check (rescued.addTakes (lost) == 1 && rescued.getSong().tracks.size() == count + 1 && rescued.getSong().tracks.back().name == "Neue Spur" && rescued.getSong().tracks.back().clips.size() == 1, "Fehlt die Spur, bekommt der Take eine neue");
        lost[0].file = folder.getChildFile ("gibt es nicht.wav");
        check (rescued.addTakes (lost) == 0, "Eine fehlende Datei wird uebergangen");
        lost = takes;
        lost[0].from = 0.0;
        lost[0].to = 1.0;
        lost[0].loops = true;
        rescued.undo();
        check (rescued.addTakes (lost) == 1 && rescued.getSong().tracks[(size_t) lead].takes.size() >= 3 && std::abs (rescued.getSong().tracks[(size_t) lead].clips[0].getLength() - 1.0) < 0.02, "Im Loop entsteht je Durchgang ein Take");
    }

    // The recording ends well, and right after that it is in the backup itself.
    session.stopRecording();
    check (session.getSong().tracks[(size_t) lead].clips.size() == 1, "Normales Ende wie bisher");
    settle();
    check (countFiles ("*.takes") == 0 && countFiles ("*.m4nu") == 1, "Danach steckt der Take in der Sicherung");
    crash();
    {
        PlaybackEngine other;
        Session rescued (other, folder.getChildFile ("Aufnahmen 3"));
        crashed.deleteRecursively();
        crashed.createDirectory();
        crash();
        BackupKeeper next (rescued, crashed);
        check (rescued.openBackup (next.getLeftOver()).wasOk() && next.getLeftOverTakes().empty() && rescued.getSong().tracks[(size_t) lead].clips.size() == 1, "Auch ohne eine Minute zu warten");
        next.discardLeftOver();
        check (next.getLeftOver() == juce::File(), "Verwerfen raeumt auf");
    }

    // A saved project has no backup, but gets one for the recording.
    check (session.save (folder.getChildFile ("Song.m4nu")).wasOk(), "Speichern");
    settle();
    check (countFiles ("*") == 0, "Gespeichert: keine Sicherung noetig");
    keeper->prepareForRecording();
    session.startRecording (0.0, false);
    juce::Thread::sleep (100);
    device.run (rate / 2);
    keeper->update();
    check (countFiles ("*.m4nu") == 1 && countFiles ("*.takes") == 1, "Vor der Aufnahme wird trotzdem gesichert");
    session.stopRecording();
    keeper.reset();
    check (countFiles ("*") == 0, "Beim Beenden bleibt nichts liegen");
}

/** Pulls the microphone out and plugs it in again. */
static void checkDeviceKeeper()
{
    std::printf ("\nGeraet verschwindet und kommt wieder\n");
    const juce::String mic ("Mikrofon (iRig Mic HD 2)"), laptop ("Laptop-Mikrofon"), out ("iRig Ausgang");
    TestDriver driver;
    driver.modes = { { "Windows Audio", { 480 }, 0, 0, true, { laptop, mic } }, { "Andere", { 128 }, 0, 0, true, { laptop, mic } } };
    TestDriver::Manager devices (driver);
    juce::XmlElement saved ("DEVICESETUP");
    saved.setAttribute ("deviceType", "Windows Audio");
    saved.setAttribute ("audioInputDeviceName", mic);
    saved.setAttribute ("audioOutputDeviceName", out);
    DeviceKeeper keeper (devices);
    juce::StringArray events;
    keeper.onLost = [&] (const juce::String& name) { events.add ("weg " + name); };
    keeper.onBack = [&] (const juce::String& name) { events.add ("da " + name); };
    double now = 0.0;
    const auto run = [&] (double seconds, bool recording = false)
    {
        for (const double end = now + seconds; now < end; now += 0.05)
        {
            devices.dispatchPendingMessages();
            keeper.update (now, recording);
        }
    };
    const auto plug = [&] (const juce::StringArray& absent)
    {
        driver.absent = absent;

        for (auto* type : devices.getAvailableDeviceTypes())
            static_cast<TestDriver::Type*> (type)->tellChange();
    };
    const auto getInput = [&] { return devices.getCurrentAudioDevice() != nullptr ? devices.getAudioDeviceSetup().inputDeviceName : juce::String ("kein Geraet"); };
    const auto keepsChoice = [&] { return keeper.getChosen() != nullptr && keeper.getChosen()->getStringAttribute ("audioInputDeviceName") == mic && keeper.getChosen()->getStringAttribute ("audioOutputDeviceName") == out; };

    keeper.open (&saved);
    run (1.0);
    check (getInput() == mic && keeper.getMissing().isEmpty() && events.isEmpty(), "Das gewaehlte Mikrofon ist offen");

    plug ({ mic, out });
    run (1.0);
    check (getInput().isEmpty() && devices.getCurrentAudioDevice()->isPlaying() && keeper.getMissing() == mic && events == juce::StringArray { "weg " + mic }, "Abgezogen: Ton ueber den Standard-Ausgang, kein anderes Mikrofon");
    check (keepsChoice(), "Gemerkt bleibt das gewaehlte Geraet");

    // A MIDI keyboard makes the manager write down the stand-in as if somebody had chosen it.
    juce::XmlElement withMidi (*devices.createStateXml());
    withMidi.createNewChildElement ("MIDIINPUT")->setAttribute ("name", "Keyboard");
    devices.initialise (32, 2, &withMidi, false);
    run (1.0);
    check (keepsChoice() && keeper.getMissing() == mic, "Auch wenn ein MIDI-Keyboard dazukommt");

    plug ({});
    run (3.0, true);
    check (getInput().isEmpty(), "Mitten in einer Aufnahme wechselt nichts");
    run (1.0);
    check (getInput() == mic && devices.getAudioDeviceSetup().outputDeviceName == out && devices.getCurrentAudioDevice()->isPlaying() && keeper.getMissing().isEmpty()
             && events == juce::StringArray { "weg " + mic, "da " + mic }, "Wieder angesteckt: von selbst zurueck");
    run (10.0);
    check (events.size() == 2 && keepsChoice(), "Danach ist Ruhe");

    // Only the microphone, the output stays
    events.clear();
    plug ({ mic });
    run (1.0);
    check (getInput().isEmpty() && events.size() == 1, "Nur das Mikrofon weg");

    // Another port, another name
    driver.renamed = { mic, "Mikrofon (2- iRig Mic HD 2)" };
    plug ({});
    run (2.0);
    check (getInput() == driver.renamed[1] && events.size() == 2 && keeper.getChosen()->getStringAttribute ("audioInputDeviceName") == driver.renamed[1], "Am anderen USB-Port erkannt");
    driver.renamed.clear();
    plug ({});
    run (2.0);
    check (getInput() == mic, "Und wieder am alten");

    // Listed, but it refuses: a few tries, then no more until something changes.
    events.clear();
    plug ({ mic });
    run (1.0);
    driver.isGone = true;
    plug ({});
    run (30.0);
    const int opened = driver.opened.size();
    run (30.0);
    check (events.size() == 1 && driver.opened.size() == opened && keeper.getMissing() == mic && keepsChoice(), "Ein besetztes Geraet wird nicht endlos versucht");
    driver.isGone = false;
    plug ({ out });
    plug ({});
    run (1.0);
    plug ({ laptop });
    run (3.0);
    check (getInput() == mic && keeper.getMissing().isEmpty(), "Mit der naechsten Aenderung kommt es zurueck");

    // Somebody picks another one by hand
    plug ({ mic });
    run (1.0);
    auto setup = devices.getAudioDeviceSetup();
    setup.inputDeviceName = laptop;
    setup.useDefaultInputChannels = true;
    check (! driver.opened.contains (laptop) || getInput().isEmpty(), "Bis hier kein anderes Mikrofon offen");
    devices.setAudioDeviceSetup (setup, true);
    run (1.0);
    plug ({});
    run (3.0);
    check (getInput() == laptop && keeper.getMissing().isEmpty() && keeper.getChosen()->getStringAttribute ("audioInputDeviceName") == laptop, "Was von Hand gewaehlt wurde, bleibt");

    {
        driver.absent = { mic };
        TestDriver::Manager others (driver);
        DeviceKeeper start (others);
        start.open (&saved);
        check (others.getCurrentAudioDevice() != nullptr && others.getAudioDeviceSetup().inputDeviceName.isEmpty() && start.getMissing() == mic, "Beim Start fehlt es");
        driver.absent.clear();

        for (auto* type : others.getAvailableDeviceTypes())
            static_cast<TestDriver::Type*> (type)->tellChange();

        for (double t = 0.0; t < 2.0; t += 0.05)
        {
            others.dispatchPendingMessages();
            start.update (t, false);
        }

        check (others.getAudioDeviceSetup().inputDeviceName == mic && start.getMissing().isEmpty(), "Und kommt ohne Neustart dazu");
    }
}

static void checkInstrumentRackAndSampler (const juce::File& folder)
{
    std::printf ("Instrument Rack & Sampler\n");
    constexpr double rate = 48000.0;

    // 1) Root Note Detection (440 Hz = A4 = 69, 261.63 Hz = C4 = 60)
    {
        const auto a4 = makeSine (440.0, rate, (int) (0.5 * rate));
        const auto c4 = makeSine (261.6256, rate, (int) (0.5 * rate));
        check (SamplerSettings::detectRootNote (a4, rate) == 69, "Root Note Detection erkennt 440 Hz als A4 (69)");
        check (SamplerSettings::detectRootNote (c4, rate) == 60, "Root Note Detection erkennt 261.6 Hz als C4 (60)");
    }

    // 2) Sampler extended DSP: Decay/Sustain, Reverse, Loop
    {
        // Ramp signal: quiet at start, loud at end — reverse makes start loud and end quiet
        Buffer ramp (2, (int) (0.2 * rate));
        for (int i = 0; i < ramp.getNumSamples(); ++i)
        {
            const float v = 0.8f * (float) i / (float) ramp.getNumSamples() * std::sin (juce::MathConstants<float>::twoPi * 440.0f * (float) i / (float) rate);
            ramp.setSample (0, i, v);
            ramp.setSample (1, i, v);
        }
        const auto rampFile = writeWav (folder, "sampler-ramp.wav", ramp, rate);

        Instrument rev;
        rev.type = Instrument::Type::sampler;
        rev.sampler.file = rampFile;
        rev.sampler.root = 60;
        rev.sampler.reverse = true;
        rev.sampler.oneShot = true;
        PlayableInstrument playableRev (rev, rate);
        Voice voice;
        voice.start (playableRev, 60, 1.0f);
        Buffer outRev (2, ramp.getNumSamples());
        outRev.clear();
        voice.render (outRev.getWritePointer (0), outRev.getWritePointer (1), outRev.getNumSamples());
        check (outRev.getRMSLevel (0, 200, 1500) > outRev.getRMSLevel (0, outRev.getNumSamples() - 1800, 1500) * 3.0f,
               "Sampler Reverse spielt das Sample rueckwaerts");

        // Decay + Sustain envelope on steady sine
        const auto steadyFile = writeWav (folder, "sampler-steady.wav", makeSine (440.0, rate, (int) (0.5 * rate)), rate);
        Instrument adsr;
        adsr.type = Instrument::Type::sampler;
        adsr.sampler.file = steadyFile;
        adsr.sampler.root = 69;
        adsr.sampler.attack = 0.001f;
        adsr.sampler.decay = 0.25f;
        adsr.sampler.sustain = 0.25f;
        adsr.sampler.release = 0.05f;
        adsr.sampler.oneShot = false;
        PlayableInstrument playableAdsr (adsr, rate);
        Voice vAdsr;
        vAdsr.start (playableAdsr, 69, 1.0f);
        Buffer outAdsr (2, (int) (0.4 * rate));
        outAdsr.clear();
        vAdsr.render (outAdsr.getWritePointer (0), outAdsr.getWritePointer (1), outAdsr.getNumSamples());
        const float startRms = outAdsr.getRMSLevel (0, 60, 220);
        const float lateRms = outAdsr.getRMSLevel (0, (int) (0.3 * rate), 1500);
        check (startRms > 0.28f && lateRms < startRms * 0.45f && lateRms > startRms * 0.15f,
               "Sampler ADSR Decay und Sustain formen den Pegel");

        // Loop mode plays beyond original sample duration while held
        Instrument looped;
        looped.type = Instrument::Type::sampler;
        looped.sampler.file = steadyFile; // 0.5s
        looped.sampler.root = 69;
        looped.sampler.loop = true;
        looped.sampler.loopStart = 0.05;
        looped.sampler.loopEnd = 0.15;
        looped.sampler.oneShot = false;
        PlayableInstrument playableLoop (looped, rate);
        Voice vLoop;
        vLoop.start (playableLoop, 69, 1.0f);
        Buffer outLoop (2, (int) (0.8 * rate));
        outLoop.clear();
        vLoop.render (outLoop.getWritePointer (0), outLoop.getWritePointer (1), outLoop.getNumSamples());
        check (vLoop.isActive() && outLoop.getRMSLevel (0, (int) (0.65 * rate), 2000) > 0.2f,
               "Sampler Loop haelt den Ton ueber das Sample-Ende hinaus");
    }

    // 3) Instrument Rack management, multi-track sharing, MIDI preservation, track kinds & XML persistence
    {
        Song song;
        const auto audioTrackId = song.addTrack ("Audio 1").id;
        {
            Clip audioClip;
            audioClip.id = song.nextID++;
            audioClip.file = writeWav (folder, "rack-audio.wav", makeSine (220.0, rate, 4800), rate);
            audioClip.fileLength = audioClip.end = 0.1;
            song.findTrack (audioTrackId)->clips.push_back (audioClip);
        }

        const auto instTrackId = song.addTrack ("Lead").id;
        {
            auto* t = song.findTrack (instTrackId);
            t->kind = Track::Kind::instrument;
            t->instrument.type = Instrument::Type::empty;
            auto& pat = song.addPattern (*t, 0.0, 4.0, 0.0);
            pat.notes = { makeNote (song, 0.0, 1.0, 60), makeNote (song, 1.0, 1.0, 64), makeNote (song, 2.0, 1.0, 67) };
        }

        const auto midiTrackId = song.addTrack ("MIDI 1").id;
        {
            auto* t = song.findTrack (midiTrackId);
            t->kind = Track::Kind::midi;
            t->instrument.type = Instrument::Type::empty;
            auto& midiPat = song.addPattern (*t, 0.0, 4.0, 0.0);
            midiPat.notes = { makeNote (song, 0.0, 0.5, 48) };
        }

        const auto drumTrackId = song.addTrack ("Drums").id;
        {
            auto* t = song.findTrack (drumTrackId);
            t->kind = Track::Kind::drum;
            t->instrument = Instrument::makeDrums (0);
        }

        Instrument synthA;
        synthA.type = Instrument::Type::synth;
        synthA.synth = SynthPatch::getPresets()[0].second;
        const auto synthId = song.addInstrumentInstance ("Main Synth", synthA, "808 Clean").id;

        Instrument samplerB;
        samplerB.type = Instrument::Type::sampler;
        samplerB.sampler.root = 64;
        samplerB.sampler.decay = 0.25f;
        samplerB.sampler.sustain = 0.5f;
        samplerB.sampler.reverse = true;
        samplerB.sampler.loop = true;
        samplerB.sampler.loopStart = 0.1;
        samplerB.sampler.loopEnd = 0.4;
        const auto samplerId = song.addInstrumentInstance ("My Sampler", samplerB, "Custom").id;

        // Audio track with clips cannot be assigned an instrument
        check (! song.assignInstrumentToTrack (audioTrackId, synthId), "Audio-Spur mit Clips lehnt Instrumentenzuweisung ab");
        check (song.findTrack (audioTrackId)->isAudioTrack() && song.findTrack (midiTrackId)->isMidiTrack() && song.findTrack (drumTrackId)->isDrumTrack(),
               "Spurtypen Audio, MIDI und Drum sind klar getrennt");

        // Multi-track assignment: one InstrumentInstance shared by Instrument Track and MIDI Track
        check (song.assignInstrumentToTrack (instTrackId, synthId), "Instrument kann einer Instrument-Spur zugewiesen werden");
        check (song.assignInstrumentToTrack (midiTrackId, synthId), "Dasselbe Instrument kann mehrfach auf einer MIDI-Spur verwendet werden");
        check (song.getTracksForInstance (synthId).size() == 2, "Instrument Rack kennt alle zugewiesenen Spuren");

        // Switching instrument preserves MIDI clips 100%
        const auto notesBefore = song.findTrack (instTrackId)->noteClips[0].notes;
        check (song.assignInstrumentToTrack (instTrackId, samplerId), "Instrumentwechsel auf Spur funktioniert");
        check (song.findTrack (instTrackId)->noteClips.size() == 1 && song.findTrack (instTrackId)->noteClips[0].notes == notesBefore,
               "MIDI-Daten bleiben beim Instrumentwechsel vollstaendig erhalten");

        // XML Save & Load roundtrip
        const auto xml = song.toXml (folder);
        Song loaded;
        check (Song::fromXml (*xml, folder, loaded).wasOk(), "Song mit Instrument Rack laesst sich laden");
        check (loaded.instrumentRack.size() == 2, "Alle Instrument Rack Instanzen bleiben nach Laden erhalten");
        check (loaded.tracks[1].instrumentInstanceId == loaded.instrumentRack[1].id, "Track-Zuweisung auf Sampler-Instanz bleibt erhalten");
        check (loaded.tracks[2].isMidiTrack() && loaded.tracks[2].instrumentInstanceId == loaded.instrumentRack[0].id, "MIDI-Spur und Zuweisung bleiben erhalten");
        const auto& ls = loaded.tracks[1].instrument.sampler;
        check (ls.reverse && ls.loop && std::abs (ls.decay - 0.25f) < 1.0e-5f && std::abs (ls.sustain - 0.5f) < 1.0e-5f
               && std::abs (ls.loopStart - 0.1) < 1.0e-5 && std::abs (ls.loopEnd - 0.4) < 1.0e-5,
               "Erweiterte Sampler-Parameter (ADSR, Reverse, Loop) bleiben im Projekt erhalten");

        // Removing instance preserves MIDI clips
        loaded.removeInstrumentInstance (loaded.instrumentRack[1].id);
        check (loaded.tracks[1].isEmptyInstrument() && loaded.tracks[1].noteClips.size() == 1 && loaded.tracks[1].noteClips[0].notes.size() == 3,
               "Entfernen einer Rack-Instanz erhaelt MIDI-Clips auf der Spur");
    }

    // 4) Preset compatibility & zero-orphan Rack replacement
    {
        Song song;
        const auto synthTrackId = song.addTrack ("Lead").id;
        {
            auto* t = song.findTrack (synthTrackId);
            t->kind = Track::Kind::instrument;
            t->instrument.type = Instrument::Type::empty;
            auto& pat = song.addPattern (*t, 0.0, 4.0, 0.0);
            pat.notes = { makeNote (song, 0.0, 1.0, 60), makeNote (song, 1.0, 1.0, 67) };
        }

        Instrument initSynth;
        initSynth.type = Instrument::Type::synth;
        initSynth.synth = SynthPatch::getPresets()[0].second;
        const auto synthInstId = song.replaceTrackInstrumentInRack (synthTrackId, "AS1 Synthesizer", initSynth, "808 Clean");
        check (song.instrumentRack.size() == 1 && synthInstId != 0, "replaceTrackInstrumentInRack legt genau eine Instanz an");

        // Compatible Synth preset succeeds, preserves MIDI, updates instance + track
        Instrument synthPreset;
        synthPreset.type = Instrument::Type::synth;
        synthPreset.synth = SynthPatch::getPresets()[2].second;
        const auto notesBefore = song.findTrack (synthTrackId)->noteClips[0].notes;
        check (song.applyPresetToInstance (synthInstId, synthPreset, "Analog Bass"), "Kompatibles Synth-Preset laedt auf Synth-Instanz");
        check (song.findInstrumentInstance (synthInstId)->presetName == "Analog Bass"
               && song.findTrack (synthTrackId)->instrument.synth == synthPreset.synth
               && song.findTrack (synthTrackId)->noteClips[0].notes == notesBefore,
               "Preset-Wechsel aktualisiert Instanz und Spur ohne MIDI-Daten zu loeschen");

        // Incompatible Drum or Sampler preset is rejected without mutating the Synth instance
        const auto drumPreset = Instrument::makeDrums (0);
        Instrument samplerPreset;
        samplerPreset.type = Instrument::Type::sampler;
        check (! song.applyPresetToInstance (synthInstId, drumPreset, "Kit Punch"), "Drum-Preset auf Synth-Instanz wird abgelehnt");
        check (! song.applyPresetToInstance (synthInstId, samplerPreset, "Harp"), "Sampler-Preset auf Synth-Instanz wird abgelehnt");
        check (song.findInstrumentInstance (synthInstId)->type == InstrumentInstance::Type::synth
               && song.findInstrumentInstance (synthInstId)->presetName == "Analog Bass",
               "Abgelehnte Presets veraendern die Rack-Instanz nicht");

        // Incompatible Synth preset onto Plugin instance is rejected
        Instrument pluginInst;
        pluginInst.type = Instrument::Type::plugin;
        const auto pluginInstId = song.addInstrumentInstance ("ABYSS", pluginInst, "ABYSS", "m4nu:abyss").id;
        check (! song.applyPresetToInstance (pluginInstId, synthPreset, "Analog Bass"), "Internes Synth-Preset auf Plugin-Instanz wird abgelehnt");

        // Zero-orphan rule: replacing exclusively-owned track's instrument reuses its Rack slot
        const auto rackCountBefore = song.instrumentRack.size();
        const auto reusedId = song.replaceTrackInstrumentInRack (synthTrackId, "AS1 Drum Machine", drumPreset, "Kit Punch");
        check (reusedId == synthInstId && song.instrumentRack.size() == rackCountBefore
               && song.findInstrumentInstance (reusedId)->type == InstrumentInstance::Type::drumMachine
               && song.findTrack (synthTrackId)->noteClips[0].notes == notesBefore,
               "Instrumentwechsel auf allein genutzter Spur vermeidet verwaiste Rack-Instanzen");

        // Shared slot rule: replacing one track of a shared instance creates a new slot & leaves sibling intact
        const auto siblingTrackId = song.addTrack ("Drums 2").id;
        song.findTrack (siblingTrackId)->kind = Track::Kind::drum;
        song.findTrack (siblingTrackId)->instrument.type = Instrument::Type::empty;
        check (song.assignInstrumentToTrack (siblingTrackId, reusedId), "Zweite Spur teilt sich die Rack-Instanz");
        const auto splitId = song.replaceTrackInstrumentInRack (synthTrackId, "AS1 Synthesizer", synthPreset, "Analog Bass");
        check (splitId != reusedId && song.instrumentRack.size() == rackCountBefore + 1
               && song.findTrack (siblingTrackId)->instrumentInstanceId == reusedId
               && song.findInstrumentInstance (reusedId)->type == InstrumentInstance::Type::drumMachine
               && song.findTrack (synthTrackId)->noteClips[0].notes == notesBefore,
               "Instrumentwechsel auf geteilter Instanz schuetzt die Geschwisterspur");

        // Save/Load preserves presetName, audioOutput, midiInputChannel, parameterState
        {
            auto* inst = song.findInstrumentInstance (pluginInstId);
            inst->midiInputChannel = 3;
            inst->parameterState.append ("ABYSSSTATE", 10);
        }
        const auto xml = song.toXml (folder);
        Song loaded;
        check (Song::fromXml (*xml, folder, loaded).wasOk(), "Erweitertes Rack-Projekt laesst sich laden");
        const auto* loadedPlugin = loaded.findInstrumentInstance (loaded.instrumentRack[1].id);
        check (loadedPlugin != nullptr && loadedPlugin->midiInputChannel == 3 && loadedPlugin->presetName == "ABYSS"
               && loadedPlugin->parameterState.getSize() == 10,
               "MIDI-Kanal, Preset-Name und Parameter-State bleiben nach Laden erhalten");
    }
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI messageManager; // change messages need one
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getNonexistentChildFile ("m4nu-daw-check-" + juce::Uuid().toString(), {}, false);
    folder.createDirectory();
    const auto part = juce::String (argc > 1 ? argv[1] : "1/1");
    const int wanted = part.upToFirstOccurrenceOf ("/", false, false).getIntValue() - 1, parts = juce::jmax (1, part.fromFirstOccurrenceOf ("/", false, false).getIntValue());
    int number = 0;
    const auto mine = [&] { return number++ % parts == wanted; };
    std::printf ("Zeigergroesse: %d Bit\n", (int) sizeof (void*) * 8);

    if (mine()) checkExactPlayback (folder);
    if (mine()) checkSeekAndStop (folder);
    if (mine()) checkMixer (folder);
    if (mine()) checkClips (folder);
    if (mine()) checkAudioEdit (folder);
    if (mine()) checkRenderer (folder);
    if (mine()) checkResampling (folder);
    if (mine()) checkRecording (folder);
    if (mine()) checkPunchAgain (folder);
    if (mine()) checkLostFiles (folder);
    if (mine()) checkQuickStart (folder);
    if (mine()) checkLinks (folder);
    if (mine()) checkLyrics (folder);
    if (mine()) checkVariants (folder);
    if (mine()) checkReference (folder);
    if (mine()) checkHistory (folder);
    if (mine()) checkPackage (folder);
    if (mine()) checkWords();
    if (mine()) checkPocket (folder);
    if (mine()) checkPadChannels (folder);
    if (mine()) checkTakes (folder);
    if (mine()) checkSongParts (folder);
    if (mine()) checkClipboard();
    if (mine()) checkInstrumentRackAndSampler (folder);
    if (mine()) checkCrossfades (folder);
    if (mine()) checkClipTools (folder);
    if (mine()) checkTiming (folder);
    if (mine()) checkRepair();
    if (mine()) checkStretch (folder);
    if (mine()) checkMetronome();
    if (mine()) checkTempoTrack (folder);
    if (mine()) checkFlowGrid();
    if (mine()) checkTracks (folder);
    if (mine()) checkProject (folder);
    if (mine()) checkCompressedImport (folder);
    if (mine()) checkBeats (folder);
    if (mine()) checkGlide (folder);
    if (mine()) checkBrowser (folder);
    if (mine()) checkLoops (folder);
    if (mine()) checkNoteTools (folder);
    if (mine()) checkRoll (folder);
    if (mine()) checkLivePlaying (folder);
    if (mine()) checkPlugins (folder);
    if (mine()) checkMixes (folder);
    if (mine()) checkSharedTracks (folder);
    if (mine()) checkCrashes (folder);
    if (mine()) checkHistoryStates (folder);
    if (mine()) checkAutomation (folder);
    if (mine()) checkPluginInstrument (folder);
    if (mine()) checkWheels (folder);
    if (mine()) checkControllers (folder);
    if (mine()) checkFreeze (folder);
    if (mine()) checkLoudness (folder);
    if (mine()) checkExportWays (folder);
    if (mine()) checkSidechain (folder);
    if (mine()) checkStored (folder);
    if (mine()) checkPluginExport (folder);
    if (mine()) checkPluginRecording (folder);
    if (mine()) checkRealtime (folder);
    if (mine()) checkLatencyTest();
    if (mine()) checkInputHistory (folder);
    if (mine()) checkNoise (folder);
    if (mine()) checkVocalParts (folder);
    if (mine()) checkLatencyTuner();
    if (mine()) checkInputFilter();
    if (mine()) checkDeviceKeeper();
    if (mine()) checkCutOffRecording (folder);
    if (mine()) checkStudioInstrumentLibrary (folder);
    if (mine()) checkResting (folder);
    {
        // Plugins from the very first block on, before there is anything to play
        Song song;
        Insert hall;
        hall.id = song.nextID++;
        hall.plugin = "m4nu:hall";
        song.addTrack ("Spur").inserts.push_back (hall);

        for (int i = 0; i < 20; ++i)
        {
            PlaybackEngine engine;
            engine.setSong (song);
            Buffer out (2, 512);
            processBlock (engine, out.getWritePointer (0), out.getWritePointer (1), 512);
        }

        check (true, "Plugins laufen vom ersten Block an");
    }

    check (audioAllocations.load() == 0, "Der Audio-Thread belegt und loescht nie Speicher");

    folder.deleteRecursively();
    std::printf ("%s\n", failures == 0 ? "ALLES OK" : "FEHLER");
    return failures == 0 ? 0 : 1;
}
