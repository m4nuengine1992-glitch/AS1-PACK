// Checks the playback core without a window or an audio device.

#include "engine/PlaybackEngine.h"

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
    engine.process (left, right, frames);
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

//==============================================================================
static void checkExactPlayback (const juce::File& folder)
{
    const int frames = 44100 * 6;
    const auto stereo = makeNoise (2, frames, 7);
    PlaybackEngine engine;
    engine.prepare (44100.0);

    check (engine.load (writeWav (folder, "stereo.wav", stereo, 44100.0)).wasOk(), "Stereo-WAV laden");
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

    const auto mono = makeNoise (1, 44100, 9);
    engine.load (writeWav (folder, "mono.wav", mono, 44100.0));
    waitUntilReady (engine);
    engine.play();
    check (juce::exactlyEqual (maxDifference (capture (engine, 44100), 0, mono, 0, 44100, 0), 0.0f), "Mono liegt auf beiden Kanaelen");
}

static void checkSeekAndStop (const juce::File& folder)
{
    const int fade = 256;
    const auto audio = makeNoise (2, 44100 * 10, 11);
    PlaybackEngine engine;
    engine.prepare (44100.0);
    engine.load (writeWav (folder, "seek.wav", audio, 44100.0));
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

    // Many jumps while playing: the last one wins and the core survives.
    juce::Random random (3);
    Buffer scratch (2, 128);

    for (int i = 0; i < 3000; ++i)
    {
        if (random.nextInt (3) == 0)    engine.seek (random.nextDouble() * 9.0);
        if (random.nextInt (40) == 0)   engine.stop(); else engine.play();

        processBlock (engine, scratch.getWritePointer (0), scratch.getWritePointer (1), 128);

        if (random.nextInt (4) == 0)
            juce::Thread::sleep (1);
    }

    engine.stop();
    engine.seek (2.0);
    waitUntilReady (engine);
    engine.play();
    out = capture (engine, 10000);
    check (juce::exactlyEqual (maxDifference (out, fade, audio, 2 * 44100 + fade, 10000 - fade), 0.0f), "Nach rund 1000 Spruengen immer noch samplegenau");
}

static void checkResampling (const juce::File& folder)
{
    const auto error = [&] (double fileRate, double deviceRate, double frequency)
    {
        PlaybackEngine engine;
        engine.prepare (deviceRate);
        engine.load (writeWav (folder, "sine.wav", makeSine (frequency, fileRate, (int) fileRate * 2), fileRate));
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
    engine.load (writeWav (folder, "ultra.wav", makeSine (30000.0, 96000.0, 96000), 96000.0));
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

static void checkBadFiles (const juce::File& folder)
{
    PlaybackEngine engine;
    const auto text = folder.getChildFile ("kaputt.wav");
    text.replaceWithText ("das ist kein audio");

    check (engine.load (text).failed(), "Kaputte Datei wird abgelehnt");
    check (engine.load (folder.getChildFile ("gibtsnicht.wav")).failed(), "Fehlende Datei wird abgelehnt");
    engine.play();
    check (! engine.isPlaying(), "Ohne Datei startet nichts");
}

/** 64-frame blocks at the pace of a real device. */
static void checkRealtime (const juce::File& folder)
{
    const double rate = 48000.0;
    const int block = 64, blocks = (int) (rate * 5.0 / block);
    PlaybackEngine engine;
    engine.prepare (rate);
    engine.load (writeWav (folder, "echtzeit.wav", makeNoise (2, 44100 * 8, 21), 44100.0));
    waitUntilReady (engine);
    engine.play();

    Buffer out (2, block);
    const auto start = juce::Time::getMillisecondCounterHiRes();
    double busy = 0.0;

    for (int i = 0; i < blocks; ++i)
    {
        while (juce::Time::getMillisecondCounterHiRes() < start + i * 1000.0 * block / rate)
            juce::Thread::sleep (1);

        const auto before = juce::Time::getMillisecondCounterHiRes();
        processBlock (engine, out.getWritePointer (0), out.getWritePointer (1), block);
        busy += juce::Time::getMillisecondCounterHiRes() - before;
    }

    std::printf ("      Audio-Thread-Last %.3f %%\n", 100.0 * busy / 5000.0);
    check (engine.getUnderrunCount() == 0 && engine.isPlaying(), "5 s in Echtzeit mit 64 Samples ohne Aussetzer");
}

int main()
{
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getNonexistentChildFile ("m4nu-daw-check", {}, false);
    folder.createDirectory();
    std::printf ("Zeigergroesse: %d Bit\n", (int) sizeof (void*) * 8);

    checkExactPlayback (folder);
    checkSeekAndStop (folder);
    checkResampling (folder);
    checkBadFiles (folder);
    checkRealtime (folder);
    check (audioAllocations.load() == 0, "Der Audio-Thread belegt und loescht nie Speicher");

    folder.deleteRecursively();
    std::printf ("%s\n", failures == 0 ? "ALLES OK" : "FEHLER");
    return failures == 0 ? 0 : 1;
}
