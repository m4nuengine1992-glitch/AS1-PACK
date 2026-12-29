#include "FactoryMidi.h"

namespace
{
constexpr int padKick      = Instrument::firstPadNote + 0;
constexpr int padRim       = Instrument::firstPadNote + 1;
constexpr int padSnare     = Instrument::firstPadNote + 2;
constexpr int padClap      = Instrument::firstPadNote + 3;
constexpr int padSnare2    = Instrument::firstPadNote + 4;
constexpr int padClosedHat = Instrument::firstPadNote + 6;
constexpr int padTightHat  = Instrument::firstPadNote + 8;
constexpr int padOpenHat   = Instrument::firstPadNote + 10;
constexpr int padBell      = Instrument::firstPadNote + 11;
constexpr int pad808       = Instrument::firstPadNote + 12;
constexpr int padImpact    = Instrument::firstPadNote + 14;

Note hit (int pitch, double startBeat, double lengthBeats, float velocity, int rolls = 1, float chance = 1.0f)
{
    Note n;
    n.pitch = pitch;
    n.start = startBeat;
    n.length = lengthBeats;
    n.velocity = velocity;
    n.rolls = rolls;
    n.chance = chance;
    return n;
}

FactoryMidi makeDrumPattern (const char* name, double bpm, std::vector<Note> notes, double lengthBeats = 8.0)
{
    FactoryMidi entry;
    entry.name = name;
    entry.info.category = LoopInfo::Category::drums;
    entry.info.bpm = bpm;
    entry.content.bpm = bpm;
    entry.content.beatsPerBar = 4;

    MidiFiles::Part part;
    part.name = name;
    part.drums = true;
    part.notes = std::move (notes);
    part.length = lengthBeats;
    entry.content.parts.push_back (std::move (part));
    return entry;
}

std::vector<Note> trapRollingHats()
{
    std::vector<Note> n;
    // Two-bar Trap groove (140 BPM, half-time snare on beat 3 & 7)
    for (const double t : { 0.0, 1.5, 2.75, 4.0, 5.25, 6.75 })
        n.push_back (hit (padKick, t, 0.25, t == 0.0 || t == 4.0 ? 0.96f : 0.86f));
    for (const double t : { 0.0, 1.5, 3.0, 4.0, 5.25, 7.0 })
        n.push_back (hit (pad808, t, 0.75, 0.90f));
    for (const double t : { 2.0, 6.0 })
    {
        n.push_back (hit (padSnare, t, 0.25, 0.94f));
        n.push_back (hit (padClap, t, 0.25, 0.88f));
    }
    n.push_back (hit (padOpenHat, 3.5, 0.5, 0.65f));
    n.push_back (hit (padOpenHat, 7.5, 0.5, 0.70f));

    for (int step = 0; step < 16; ++step)
    {
        const double t = step * 0.5;
        int rolls = 1;
        float vel = (step % 2 == 0) ? 0.78f : 0.56f;
        if (step == 3 || step == 11) { rolls = 3; vel = 0.72f; }
        else if (step == 7)          { rolls = 4; vel = 0.76f; }
        else if (step == 15)         { rolls = 6; vel = 0.80f; }
        n.push_back (hit (padClosedHat, t, 0.5, vel, rolls));
    }
    return n;
}

std::vector<Note> trapHardBounce()
{
    std::vector<Note> n;
    for (const double t : { 0.0, 0.75, 2.5, 4.0, 5.5, 6.5 })
        n.push_back (hit (padKick, t, 0.25, 0.95f));
    for (const double t : { 0.0, 2.5, 4.0, 5.5 })
        n.push_back (hit (pad808, t, 0.75, 0.92f));
    for (const double t : { 2.0, 6.0 })
        n.push_back (hit (padClap, t, 0.25, 0.96f));
    n.push_back (hit (padSnare2, 3.75, 0.25, 0.45f, 1, 0.75f));
    n.push_back (hit (padSnare2, 7.5, 0.25, 0.55f));
    n.push_back (hit (padOpenHat, 1.5, 0.5, 0.62f));
    n.push_back (hit (padOpenHat, 5.5, 0.5, 0.68f));

    for (int step = 0; step < 32; ++step)
    {
        const double t = step * 0.25;
        if (step == 6 || step == 14 || step == 22 || step == 30)
            continue; // breathing gaps
        int rolls = (step == 13 || step == 29) ? 3 : 1;
        float vel = (step % 4 == 0) ? 0.82f : (step % 2 == 0) ? 0.64f : 0.44f;
        n.push_back (hit (padTightHat, t, 0.25, vel, rolls));
    }
    return n;
}

std::vector<Note> drillUkBounce()
{
    std::vector<Note> n;
    // Two-bar UK/NY Drill bounce (144 BPM): snares on 2 & 5.5 / 7
    for (const double t : { 0.0, 1.5, 4.0, 5.25, 6.5 })
        n.push_back (hit (padKick, t, 0.25, 0.95f));
    for (const double t : { 0.0, 3.0, 4.0, 6.5, 7.5 })
        n.push_back (hit (pad808, t, 0.5, 0.92f));
    for (const double t : { 2.0, 5.5, 7.0 })
    {
        n.push_back (hit (padSnare, t, 0.25, 0.94f));
        n.push_back (hit (padRim, t, 0.25, 0.72f));
    }
    n.push_back (hit (padOpenHat, 3.5, 0.5, 0.65f));
    // Signature Drill 3-3-2 hat skip
    const double hatPattern[] { 0.0, 0.75, 1.5, 2.0, 2.75, 3.5, 4.0, 4.75, 5.5, 6.0, 6.75, 7.5 };
    for (double t : hatPattern)
        n.push_back (hit (padClosedHat, t, 0.25, 0.76f));
    n.push_back (hit (padClosedHat, 3.25, 0.25, 0.62f, 2));
    n.push_back (hit (padClosedHat, 7.25, 0.25, 0.68f, 3));
    return n;
}

std::vector<Note> drillDarkCounter()
{
    std::vector<Note> n;
    for (const double t : { 0.0, 2.75, 4.0, 5.75, 7.25 })
        n.push_back (hit (padKick, t, 0.25, 0.94f));
    for (const double t : { 2.0, 6.0 })
        n.push_back (hit (padSnare, t, 0.25, 0.92f));
    n.push_back (hit (padSnare2, 3.5, 0.25, 0.80f));
    n.push_back (hit (padSnare2, 7.5, 0.25, 0.84f));
    n.push_back (hit (padRim, 1.25, 0.25, 0.52f, 1, 0.75f));
    n.push_back (hit (padRim, 5.25, 0.25, 0.55f, 1, 0.75f));
    n.push_back (hit (padBell, 0.0, 0.5, 0.48f, 1, 0.5f));

    for (const double t : { 0.0, 0.75, 1.5, 2.5, 3.0, 3.75, 4.0, 4.75, 5.5, 6.5, 7.0, 7.75 })
        n.push_back (hit (padTightHat, t, 0.25, (std::fmod (t, 1.0) == 0.0) ? 0.80f : 0.60f));
    n.push_back (hit (padClosedHat, 3.25, 0.5, 0.70f, 3));
    n.push_back (hit (padClosedHat, 7.25, 0.5, 0.74f, 4));
    return n;
}

std::vector<Note> boomBapClassic90s()
{
    std::vector<Note> n;
    // Two-bar dusty Boom Bap (90 BPM): kick on 1, 2.75, 4.5, 5.75; snare on 2 & 4
    for (const double t : { 0.0, 1.75, 2.5, 4.0, 4.75, 6.5 })
        n.push_back (hit (padKick, t, 0.25, t == 0.0 || t == 4.0 ? 0.96f : 0.82f));
    for (const double t : { 1.0, 3.0, 5.0, 7.0 })
        n.push_back (hit (padSnare, t, 0.25, 0.94f));
    // Ghost snares for classic head-nod pocket
    n.push_back (hit (padSnare2, 2.25, 0.25, 0.34f, 1, 0.75f));
    n.push_back (hit (padSnare2, 3.75, 0.25, 0.38f, 1, 0.75f));
    n.push_back (hit (padSnare2, 6.25, 0.25, 0.32f, 1, 0.75f));
    n.push_back (hit (padOpenHat, 3.5, 0.5, 0.58f));
    n.push_back (hit (padOpenHat, 7.5, 0.5, 0.60f));

    for (int step = 0; step < 16; ++step)
    {
        const double t = step * 0.5;
        if (step == 7 || step == 15) continue;
        n.push_back (hit (padClosedHat, t, 0.25, (step % 2 == 0) ? 0.78f : 0.52f));
    }
    return n;
}

std::vector<Note> boomBapDustyPocket()
{
    std::vector<Note> n;
    for (const double t : { 0.0, 1.5, 2.75, 4.0, 5.5, 6.75 })
        n.push_back (hit (padKick, t, 0.25, 0.92f));
    for (const double t : { 1.0, 3.0, 5.0, 7.0 })
    {
        n.push_back (hit (padSnare, t, 0.25, 0.90f));
        n.push_back (hit (padRim, t, 0.25, 0.50f));
    }
    n.push_back (hit (padRim, 0.75, 0.25, 0.40f));
    n.push_back (hit (padRim, 4.75, 0.25, 0.42f));
    n.push_back (hit (padOpenHat, 2.5, 0.5, 0.54f));
    n.push_back (hit (padOpenHat, 6.5, 0.5, 0.56f));
    for (int step = 0; step < 16; ++step)
    {
        const double t = step * 0.5;
        n.push_back (hit (padTightHat, t, 0.25, (step % 2 == 0) ? 0.72f : 0.48f, 1, step % 2 == 0 ? 1.0f : 0.85f));
    }
    return n;
}

std::vector<Note> horrorcoreCreepyCrawl()
{
    std::vector<Note> n;
    // Ominous sparse Horrorcore (130 BPM)
    n.push_back (hit (padImpact, 0.0, 1.0, 0.75f));
    for (const double t : { 0.0, 2.5, 4.0, 6.5, 7.75 })
        n.push_back (hit (padKick, t, 0.25, 0.98f));
    for (const double t : { 0.0, 4.0, 6.5 })
        n.push_back (hit (pad808, t, 1.0, 0.90f));
    for (const double t : { 2.0, 6.0 })
        n.push_back (hit (padSnare, t, 0.25, 0.95f));
    n.push_back (hit (padSnare2, 3.75, 0.25, 0.65f, 2));
    n.push_back (hit (padBell, 1.5, 0.5, 0.55f));
    n.push_back (hit (padBell, 5.5, 0.5, 0.58f));
    n.push_back (hit (padClosedHat, 3.0, 0.5, 0.68f, 4));
    n.push_back (hit (padClosedHat, 7.0, 0.5, 0.72f, 6));
    for (int step = 0; step < 8; ++step)
        n.push_back (hit (padClosedHat, step * 1.0, 0.5, 0.60f));
    return n;
}

std::vector<Note> horrorcoreHeavyStomp()
{
    std::vector<Note> n;
    for (const double t : { 0.0, 1.0, 3.25, 4.0, 5.0, 7.25 })
        n.push_back (hit (padKick, t, 0.25, 0.98f));
    for (const double t : { 2.0, 6.0 })
    {
        n.push_back (hit (padSnare, t, 0.25, 0.96f));
        n.push_back (hit (padClap, t, 0.25, 0.90f));
    }
    n.push_back (hit (padImpact, 4.0, 0.75, 0.60f));
    n.push_back (hit (padOpenHat, 1.5, 0.5, 0.70f));
    n.push_back (hit (padOpenHat, 5.5, 0.5, 0.72f));
    for (int step = 0; step < 16; ++step)
    {
        const double t = step * 0.5;
        n.push_back (hit (padTightHat, t, 0.25, (step % 4 == 0) ? 0.80f : 0.52f, (step == 14) ? 4 : 1));
    }
    return n;
}

std::vector<Note> undergroundGrittyLoop()
{
    std::vector<Note> n;
    // Gritty Underground Rap (115 BPM)
    for (const double t : { 0.0, 1.25, 2.5, 4.0, 5.75, 6.5 })
        n.push_back (hit (padKick, t, 0.25, 0.94f));
    for (const double t : { 1.0, 3.0, 5.0, 7.0 })
        n.push_back (hit (padSnare, t, 0.25, 0.92f));
    n.push_back (hit (padRim, 2.25, 0.25, 0.60f));
    n.push_back (hit (padRim, 6.25, 0.25, 0.64f));
    n.push_back (hit (padOpenHat, 3.5, 0.5, 0.62f));
    for (int step = 0; step < 16; ++step)
    {
        const double t = step * 0.5;
        n.push_back (hit (padClosedHat, t, 0.25, (step % 2 == 0) ? 0.76f : 0.56f, step == 13 ? 3 : 1));
    }
    return n;
}

std::vector<Note> undergroundRawKnock()
{
    std::vector<Note> n;
    for (const double t : { 0.0, 1.75, 3.5, 4.0, 5.5, 6.75 })
        n.push_back (hit (padKick, t, 0.25, 0.95f));
    for (const double t : { 0.0, 4.0, 6.75 })
        n.push_back (hit (pad808, t, 0.75, 0.88f));
    for (const double t : { 1.0, 3.0, 5.0, 7.0 })
    {
        n.push_back (hit (padSnare, t, 0.25, 0.92f));
        n.push_back (hit (padClap, t, 0.25, 0.65f));
    }
    n.push_back (hit (padSnare2, 2.75, 0.25, 0.48f, 1, 0.8f));
    n.push_back (hit (padOpenHat, 7.5, 0.5, 0.66f));
    for (int step = 0; step < 16; ++step)
        n.push_back (hit (padTightHat, step * 0.5, 0.25, (step % 2 == 0) ? 0.74f : 0.50f));
    return n;
}
FactoryMidi makeMelodyPattern (const char* name, LoopInfo::Category category, int root, bool minor, double bpm, std::vector<Note> notes, double lengthBeats = 16.0)
{
    FactoryMidi entry;
    entry.name = name;
    entry.info.category = category;
    entry.info.root = root;
    entry.info.minor = minor;
    entry.info.bpm = bpm;
    entry.content.bpm = bpm;
    entry.content.beatsPerBar = 4;

    MidiFiles::Part part;
    part.name = name;
    part.drums = false;
    part.notes = std::move (notes);
    part.length = lengthBeats;
    entry.content.parts.push_back (std::move (part));
    return entry;
}

std::vector<Note> trapDarkMinorChords()
{
    // A minor -> F major -> G major -> E minor (4 bars, dark atmospheric Trap pad/keys)
    std::vector<Note> n;
    auto chord = [&] (double start, double len, std::initializer_list<int> pitches, float vel)
    {
        for (int p : pitches) n.push_back (hit (p, start, len, vel));
    };
    chord (0.0,  4.0, { 57, 60, 64, 69 }, 0.72f); // Am
    chord (4.0,  4.0, { 53, 57, 60, 64 }, 0.68f); // Fmaj7
    chord (8.0,  4.0, { 55, 59, 62, 67 }, 0.70f); // G
    chord (12.0, 4.0, { 52, 55, 59, 64 }, 0.66f); // Em
    return n;
}

std::vector<Note> trapEerieBellLoop()
{
    // C minor bell motif (4 bars, 140 BPM)
    const int pitches[] { 72, 75, 79, 78, 72, 75, 74, 71 };
    std::vector<Note> n;
    for (int bar = 0; bar < 4; ++bar)
    {
        const double b = bar * 4.0;
        const int base = (bar % 2 == 0) ? 0 : 4;
        n.push_back (hit (pitches[base + 0], b + 0.0,  0.75, 0.78f));
        n.push_back (hit (pitches[base + 1], b + 1.0,  0.75, 0.68f));
        n.push_back (hit (pitches[base + 2], b + 2.0,  0.75, 0.74f));
        n.push_back (hit (pitches[base + 3], b + 3.0,  0.75, 0.62f));
        n.push_back (hit (pitches[base + 0] - 12, b + 0.0, 3.5, 0.45f));
    }
    return n;
}

std::vector<Note> drillColdStrings()
{
    // F minor tense half-step Drill strings (4 bars, 144 BPM)
    std::vector<Note> n;
    const double starts[] { 0.0, 4.0, 8.0, 12.0 };
    const std::initializer_list<int> chords[] {
        { 53, 56, 60 },
        { 53, 56, 61 }, // Db/F tension
        { 52, 56, 60 }, // Phrygian drop
        { 51, 55, 58 }
    };
    for (int i = 0; i < 4; ++i)
        for (int p : chords[i])
            n.push_back (hit (p, starts[i], 3.75, 0.70f));
    return n;
}

std::vector<Note> boomBapJazzyKeys()
{
    // D minor9 -> G13 -> Cmaj9 -> A7alt feel (4 bars, 90 BPM)
    std::vector<Note> n;
    auto chord = [&] (double start, double len, std::initializer_list<int> pitches, float vel)
    {
        for (int p : pitches) n.push_back (hit (p, start, len, vel));
    };
    chord (0.0,  3.5, { 50, 57, 60, 64, 65 }, 0.70f); // Dm9
    chord (4.0,  3.5, { 55, 59, 62, 65, 69 }, 0.68f); // G9
    chord (8.0,  3.5, { 48, 55, 59, 62, 64 }, 0.72f); // Cmaj9
    chord (12.0, 3.5, { 45, 52, 55, 58, 61 }, 0.66f); // A7b9
    return n;
}

std::vector<Note> horrorcoreDreadPiano()
{
    // E minor tritone/minor-2nd dread piano (4 bars, 130 BPM)
    std::vector<Note> n;
    for (int bar = 0; bar < 4; ++bar)
    {
        const double b = bar * 4.0;
        const int low = (bar == 2) ? 46 : 40; // Bb or E
        n.push_back (hit (low, b + 0.0, 3.5, 0.80f));
        n.push_back (hit (low + 12, b + 0.0, 1.5, 0.65f));
        n.push_back (hit (76, b + 1.5, 0.5, 0.58f));
        n.push_back (hit (77, b + 2.0, 0.5, 0.62f)); // tense minor 2nd
        n.push_back (hit (75, b + 3.0, 0.75, 0.54f));
    }
    return n;
}

std::vector<Note> undergroundMoodyChords()
{
    // G minor -> Eb major -> C minor -> D7 (4 bars, 115 BPM)
    std::vector<Note> n;
    auto chord = [&] (double start, double len, std::initializer_list<int> pitches, float vel)
    {
        for (int p : pitches) n.push_back (hit (p, start, len, vel));
    };
    chord (0.0,  3.75, { 55, 58, 62, 65 }, 0.72f); // Gm7
    chord (4.0,  3.75, { 51, 55, 58, 62 }, 0.68f); // Ebmaj7
    chord (8.0,  3.75, { 48, 51, 55, 58 }, 0.70f); // Cm7
    chord (12.0, 3.75, { 50, 54, 57, 60 }, 0.66f); // D7
    return n;
}
}

const std::vector<FactoryMidi>& FactoryMidi::getAll()
{
    static const std::vector<FactoryMidi> all {
        makeDrumPattern ("Trap - Rolling Hats", 140.0, trapRollingHats()),
        makeDrumPattern ("Trap - Hard Bounce", 140.0, trapHardBounce()),
        makeDrumPattern ("Drill - UK Bounce", 144.0, drillUkBounce()),
        makeDrumPattern ("Drill - Dark Counter", 144.0, drillDarkCounter()),
        makeDrumPattern ("Boom Bap - Classic 90s", 90.0, boomBapClassic90s()),
        makeDrumPattern ("Boom Bap - Dusty Pocket", 92.0, boomBapDustyPocket()),
        makeDrumPattern ("Horrorcore - Creepy Crawl", 130.0, horrorcoreCreepyCrawl()),
        makeDrumPattern ("Horrorcore - Heavy Stomp", 128.0, horrorcoreHeavyStomp()),
        makeDrumPattern ("Underground - Gritty Loop", 115.0, undergroundGrittyLoop()),
        makeDrumPattern ("Underground - Raw Knock", 112.0, undergroundRawKnock()),
        makeMelodyPattern ("Trap - Dark Minor Chords", LoopInfo::Category::chords, 9,  true, 140.0, trapDarkMinorChords()),
        makeMelodyPattern ("Trap - Eerie Bell Loop",   LoopInfo::Category::melody, 0,  true, 140.0, trapEerieBellLoop()),
        makeMelodyPattern ("Drill - Cold Strings",     LoopInfo::Category::chords, 5,  true, 144.0, drillColdStrings()),
        makeMelodyPattern ("Boom Bap - Jazzy Keys",    LoopInfo::Category::keys,   2,  true, 90.0,  boomBapJazzyKeys()),
        makeMelodyPattern ("Horrorcore - Dread Piano", LoopInfo::Category::melody, 4,  true, 130.0, horrorcoreDreadPiano()),
        makeMelodyPattern ("Underground - Moody Chords", LoopInfo::Category::chords, 7, true, 115.0, undergroundMoodyChords())
    };
    return all;
}
