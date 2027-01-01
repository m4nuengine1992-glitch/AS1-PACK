#include "StudioLibrary.h"
#include "RecordedInstruments.h"

#include <algorithm>
#include <cmath>

namespace
{
Instrument makeSamplerPreset (int recordedIndex, float attack, float decay, float sustain, float release,
                              float tune = 0.0f, float volume = 0.0f, int polyphony = 16,
                              bool mono = false, float glide = 0.0f, bool oneShot = false)
{
    Instrument inst = RecordedInstrument::make (recordedIndex);
    inst.sampler.attack = attack;
    inst.sampler.decay = decay;
    inst.sampler.sustain = sustain;
    inst.sampler.release = release;
    inst.sampler.tune = tune;
    inst.sampler.volume = volume;
    inst.sampler.polyphony = polyphony;
    inst.sampler.mono = mono;
    inst.sampler.glide = glide;
    inst.sampler.oneShot = oneShot;
    return inst;
}

Instrument makeSynthInst (const SynthPatch& patch)
{
    Instrument inst;
    inst.type = Instrument::Type::synth;
    inst.synth = patch;
    return inst;
}

SynthPatch makePatch (std::function<void (SynthPatch&)> fn)
{
    SynthPatch p;
    fn (p);
    return p;
}

StudioLibrary::Preset recPreset (const juce::String& name, int idx,
                                 float att, float dec, float sus, float rel,
                                 float tune = 0.0f, float vol = 0.0f, int poly = 16,
                                 bool mono = false, float glide = 0.0f, bool oneShot = false)
{
    return { name, makeSamplerPreset (idx, att, dec, sus, rel, tune, vol, poly, mono, glide, oneShot) };
}

StudioLibrary::Preset synPreset (const juce::String& name, const SynthPatch& p)
{
    return { name, makeSynthInst (p) };
}

bool folderHasSamples (const juce::File& dir)
{
    if (! dir.isDirectory())
        return false;

    for (const auto& f : dir.findChildFiles (juce::File::findFiles, false))
    {
        const auto ext = f.getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".flac" || ext == ".aif" || ext == ".aiff")
            return true;
    }
    return false;
}
} // namespace

//==============================================================================
bool StudioLibrary::Entry::isInstalled (const StudioLibrary& lib) const
{
    switch (backing)
    {
        case Backing::recordedSample:
            return RecordedInstrument::find (Instrument::firstRecorded + recordedIndex) != nullptr
                && ! RecordedInstrument::getKeys (recordedIndex).empty();

        case Backing::synthPatch:
        case Backing::drumKit:
        case Backing::plugin:
            return true;

        case Backing::diskSamplePack:
            return lib.findDiskFolder (*this).isDirectory();
    }
    return false;
}

Instrument StudioLibrary::Entry::makeDefaultInstrument() const
{
    if (! presets.empty() && backing != Backing::plugin && backing != Backing::diskSamplePack)
        return presets.front().instrument;

    Instrument inst;
    switch (backing)
    {
        case Backing::recordedSample:
            return RecordedInstrument::make (recordedIndex);

        case Backing::synthPatch:
            inst.type = Instrument::Type::synth;
            return inst;

        case Backing::drumKit:
            return Instrument::makeDrums (drumKitIndex >= 0 ? drumKitIndex : 0);

        case Backing::plugin:
            inst.type = Instrument::Type::plugin;
            return inst;

        case Backing::diskSamplePack:
            inst.type = Instrument::Type::sampler;
            inst.sampler.studioInstrument = id;
            inst.sampler.root = defaultRoot;
            inst.sampler.release = defaultRelease;
            inst.sampler.polyphony = 16;
            return inst;
    }
    return inst;
}

//==============================================================================
StudioLibrary& StudioLibrary::get()
{
    static StudioLibrary lib;
    return lib;
}

const std::vector<juce::String>& StudioLibrary::getCategories()
{
    static const std::vector<juce::String> cats
    {
        "Keyboards",
        "Synthesizers",
        "Bass",
        "Guitars",
        "Strings",
        "Brass",
        "Woodwinds",
        "Mallets",
        "Orchestral",
        "World",
        "Vocal",
        "Sampler",
        "Drum Instruments"
    };
    return cats;
}

StudioLibrary::StudioLibrary()
{
    rescanDisk();
    buildCatalog();
}

std::vector<juce::File> StudioLibrary::getSearchPaths() const
{
    return diskRoots;
}

void StudioLibrary::rescanDisk()
{
    diskRoots.clear();
    const auto exeDir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    const auto musicDir = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    const auto appData = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);

    diskRoots.push_back (exeDir.getChildFile ("Instrument Library"));
    diskRoots.push_back (musicDir.getChildFile ("M4NU DAW").getChildFile ("Instrument Library"));
    diskRoots.push_back (appData.getChildFile ("M4NU").getChildFile ("Instrument Library"));
}

juce::File StudioLibrary::findDiskFolder (const Entry& entry) const
{
    if (entry.diskFolder.isEmpty())
        return {};

    for (const auto& root : diskRoots)
    {
        if (! root.isDirectory())
            continue;

        const auto byCat = root.getChildFile (entry.category).getChildFile (entry.diskFolder);
        if (folderHasSamples (byCat))
            return byCat;

        const auto direct = root.getChildFile (entry.diskFolder);
        if (folderHasSamples (direct))
            return direct;
    }
    return {};
}

juce::File StudioLibrary::findDiskFolderById (const juce::String& id) const
{
    if (const auto* e = find (id))
        return findDiskFolder (*e);
    return {};
}

juce::String StudioLibrary::getInstallHint() const
{
    const auto music = juce::File::getSpecialLocation (juce::File::userMusicDirectory)
                           .getChildFile ("M4NU DAW")
                           .getChildFile ("Instrument Library");
    return juce::String::fromUTF8 ("Offline-Sample-Pack nicht installiert.\nLege WAV/FLAC-Samples in:\n")
         + music.getFullPathName() + "\\<Kategorie>\\<Instrument>";
}

const std::vector<StudioLibrary::Entry>& StudioLibrary::getAll() const { return entries; }

const StudioLibrary::Entry* StudioLibrary::find (const juce::String& id) const
{
    const auto it = std::find_if (entries.begin(), entries.end(), [&id] (const Entry& e) { return e.id == id; });
    return it != entries.end() ? &*it : nullptr;
}

const StudioLibrary::Entry* StudioLibrary::findByName (const juce::String& name) const
{
    const auto it = std::find_if (entries.begin(), entries.end(), [&name] (const Entry& e) { return e.name.equalsIgnoreCase (name); });
    return it != entries.end() ? &*it : nullptr;
}

const StudioLibrary::Entry* StudioLibrary::findByRecordedIndex (int index) const
{
    const auto it = std::find_if (entries.begin(), entries.end(), [index] (const Entry& e)
    {
        return e.backing == Backing::recordedSample && e.recordedIndex == index;
    });
    return it != entries.end() ? &*it : nullptr;
}

const StudioLibrary::Entry* StudioLibrary::findByPluginKey (const juce::String& pluginKey) const
{
    const auto it = std::find_if (entries.begin(), entries.end(), [&pluginKey] (const Entry& e)
    {
        return e.backing == Backing::plugin && e.pluginKey == pluginKey;
    });
    return it != entries.end() ? &*it : nullptr;
}

int StudioLibrary::parseMidiKeyFromFilename (const juce::String& filename)
{
    static constexpr std::pair<const char*, int> pitchMap[]
    {
        { "C#", 1 }, { "Db", 1 }, { "D#", 3 }, { "Eb", 3 },
        { "F#", 6 }, { "Gb", 6 }, { "G#", 8 }, { "Ab", 8 },
        { "A#", 10 }, { "Bb", 10 },
        { "C", 0 }, { "D", 2 }, { "E", 4 }, { "F", 5 },
        { "G", 7 }, { "A", 9 }, { "B", 11 }
    };

    const auto stem = juce::File::createFileWithoutCheckingPath (filename).getFileNameWithoutExtension();
    const auto tokens = juce::StringArray::fromTokens (stem, " _-.", "");

    // First look for explicit note tokens like C4, F#3, Bb2
    for (int t = tokens.size() - 1; t >= 0; --t)
    {
        const auto tok = tokens[t];
        for (const auto& [note, semi] : pitchMap)
        {
            const juce::String n (note);
            if (tok.startsWithIgnoreCase (n))
            {
                const auto rest = tok.substring (n.length());
                if (rest.isNotEmpty() && rest.containsOnly ("-0123456789"))
                {
                    const int oct = rest.getIntValue();
                    if (oct >= -1 && oct <= 8)
                        return juce::jlimit (12, 108, semi + 12 * (oct + 1));
                }
            }
        }
    }

    // Fallback: trailing integer MIDI key (e.g. "Piano 60.flac")
    if (! tokens.isEmpty())
    {
        const auto last = tokens[tokens.size() - 1];
        if (last.isNotEmpty() && last.containsOnly ("0123456789"))
        {
            const int key = last.getIntValue();
            if (key >= 21 && key <= 108)
                return key;
        }
    }

    return -1;
}

std::vector<PlayableInstrument::Zone> StudioLibrary::loadDiskZonesFromDirectory (const juce::File& dir,
                                                                                 const SamplerSettings& s,
                                                                                 double sampleRate)
{
    std::vector<PlayableInstrument::Zone> result;
    if (! dir.isDirectory() || sampleRate <= 0.0)
        return result;

    auto files = dir.findChildFiles (juce::File::findFiles, false);
    files.sort();

    for (const auto& f : files)
    {
        const auto ext = f.getFileExtension().toLowerCase();
        if (ext != ".wav" && ext != ".flac" && ext != ".aif" && ext != ".aiff")
            continue;

        auto sample = SampleStore::get().load (f, sampleRate);
        if (sample == nullptr || sample->getNumSamples() <= 0)
            continue;

        int key = parseMidiKeyFromFilename (f.getFileName());
        if (key < 0)
            key = SamplerSettings::detectRootNote (*sample, sampleRate);

        PlayableInstrument::Zone z;
        z.sample = std::move (sample);
        const int length = z.sample->getNumSamples();
        z.start = juce::jlimit (0, length, juce::roundToInt (s.start * sampleRate));
        z.end = s.end > 0.0 ? juce::jlimit (z.start, length, juce::roundToInt (s.end * sampleRate)) : length;
        z.root = key + s.root - 60;
        z.left = z.right = juce::Decibels::decibelsToGain (s.volume, -60.0f);
        z.tune = s.tune;
        z.attack = s.attack;
        z.decay = s.decay;
        z.sustain = s.sustain;
        z.release = s.release;
        z.oneShot = s.oneShot;
        z.reverse = s.reverse;
        z.group = s.mono || s.glide >= 0.001f ? 1 : 0;

        if (s.loop && ! z.oneShot && z.end > z.start)
        {
            const int lStart = s.loopStart > 0.0 ? juce::jlimit (z.start, z.end, juce::roundToInt (s.loopStart * sampleRate)) : z.start;
            const int lEnd = s.loopEnd > 0.0 ? juce::jlimit (lStart, z.end, juce::roundToInt (s.loopEnd * sampleRate)) : z.end;
            if (lEnd - lStart >= 32)
            {
                z.loop = lStart;
                z.loopEnd = lEnd;
            }
        }

        result.push_back (std::move (z));
    }

    std::sort (result.begin(), result.end(),
               [] (const PlayableInstrument::Zone& a, const PlayableInstrument::Zone& b) { return a.root < b.root; });
    return result;
}

std::vector<PlayableInstrument::Zone> StudioLibrary::loadDiskZones (const juce::String& idOrName,
                                                                    const SamplerSettings& settings,
                                                                    double sampleRate) const
{
    const auto* entry = find (idOrName);
    if (entry == nullptr)
        entry = findByName (idOrName);
    if (entry == nullptr)
        return {};

    return loadDiskZonesFromDirectory (findDiskFolder (*entry), settings, sampleRate);
}

//==============================================================================
void StudioLibrary::buildCatalog()
{
    entries.clear();

    const auto addRec = [this] (const char* id, const char* name, const char* cat, const char* tags,
                                int recIdx, bool looped, float rel, std::vector<Preset> presets)
    {
        Entry e;
        e.id = id;
        e.name = name;
        e.category = cat;
        e.tags = tags;
        e.license = "CC0 1.0 Universal (VSCO-2-CE / VCSL)";
        e.backing = Backing::recordedSample;
        e.recordedIndex = recIdx;
        e.defaultLooped = looped;
        e.defaultRelease = rel;
        e.presets = std::move (presets);
        entries.push_back (std::move (e));
    };

    const auto addSynth = [this] (const char* id, const char* name, const char* cat, const char* tags,
                                  std::vector<Preset> presets)
    {
        Entry e;
        e.id = id;
        e.name = name;
        e.category = cat;
        e.tags = tags;
        e.license = "AS1 PAC Built-in Synth Engine";
        e.backing = Backing::synthPatch;
        e.presets = std::move (presets);
        entries.push_back (std::move (e));
    };

    const auto addPlug = [this] (const char* id, const char* name, const char* cat, const char* tags,
                                 const char* pluginKey, const char* license)
    {
        Entry e;
        e.id = id;
        e.name = name;
        e.category = cat;
        e.tags = tags;
        e.license = license;
        e.backing = Backing::plugin;
        e.pluginKey = pluginKey;
        entries.push_back (std::move (e));
    };

    const auto addKit = [this] (const char* id, const char* name, int kitIdx, const char* tags)
    {
        Entry e;
        e.id = id;
        e.name = name;
        e.category = "Drum Instruments";
        e.tags = tags;
        e.license = "AS1 PAC Built-in";
        e.backing = Backing::drumKit;
        e.drumKitIndex = kitIdx;
        e.presets = { { name, Instrument::makeDrums (kitIdx) } };
        entries.push_back (std::move (e));
    };

    const auto addDisk = [this] (const char* id, const char* name, const char* cat, const char* tags,
                                 const char* folder, int root = 60, float rel = 0.3f)
    {
        Entry e;
        e.id = id;
        e.name = name;
        e.category = cat;
        e.tags = tags;
        e.license = "Offline Sample Pack erforderlich";
        e.backing = Backing::diskSamplePack;
        e.diskFolder = folder;
        e.defaultRoot = root;
        e.defaultRelease = rel;
        entries.push_back (std::move (e));
    };

    // ==================== 1. KEYBOARDS ====================
    addRec ("studio:grand-piano", "Grand Piano", "Keyboards", "piano grand steinway acoustic keys", 10, false, 0.35f, {
        recPreset ("Concert Grand", 10, 0.001f, 1.2f, 1.0f, 0.35f, 0.0f, 0.0f, 24),
        recPreset ("Warm Ballad",   10, 0.004f, 1.8f, 0.85f, 0.75f, 0.0f, -1.0f, 24),
        recPreset ("Tight Pop",     10, 0.001f, 0.9f, 0.75f, 0.16f, 0.0f, 0.5f, 20),
        recPreset ("Dream Hall",    10, 0.025f, 2.5f, 0.95f, 1.60f, 0.0f, -1.5f, 24),
    });
    addRec ("studio:upright-piano", "Upright Piano", "Keyboards", "piano upright knight acoustic keys", 0, false, 0.25f, {
        recPreset ("Studio Upright", 0, 0.001f, 1.0f, 1.0f, 0.25f, 0.0f, 0.0f, 24),
        recPreset ("Soft Intimate",  0, 0.008f, 1.4f, 0.85f, 0.50f, 0.0f, -1.5f, 20),
        recPreset ("Detuned Vintage",0, 0.002f, 1.1f, 0.90f, 0.30f, -0.15f, 0.0f, 16),
    });
    addDisk ("studio:felt-piano", "Felt Piano", "Keyboards", "piano felt soft indie cinematic", "Felt Piano", 60, 0.45f);
    addPlug ("studio:rhodes", "Rhodes", "Keyboards", "electric piano epiano rhodes tine keys", "m4nu:mda-EPiano", "MIT (mda EPiano)");
    addDisk ("studio:wurlitzer", "Wurlitzer", "Keyboards", "electric piano wurli reed vintage", "Wurlitzer", 60, 0.25f);
    addDisk ("studio:clavinet", "Clavinet", "Keyboards", "clavinet funk keyboard percussive", "Clavinet", 60, 0.15f);
    addDisk ("studio:hammond-organ", "Hammond Organ", "Keyboards", "organ hammond b3 drawbar rotary", "Hammond Organ", 60, 0.20f);
    addRec ("studio:church-organ", "Church Organ", "Keyboards", "organ church pipe cathedral sacred", 9, true, 0.25f, {
        recPreset ("Cathedral Full", 9, 0.03f, 0.5f, 1.0f, 0.45f, 0.0f, -1.0f, 24),
        recPreset ("Soft Choir",     9, 0.12f, 0.8f, 0.9f, 0.85f, 0.0f, -2.0f, 20),
        recPreset ("Short Manual",   9, 0.01f, 0.4f, 1.0f, 0.12f, 0.0f, 0.0f, 16),
    });
    addRec ("studio:harpsichord", "Harpsichord", "Keyboards", "harpsichord baroque plucked keys", 2, false, 0.12f, {
        recPreset ("English Normal", 2, 0.001f, 0.8f, 1.0f, 0.12f, 0.0f, 0.0f, 16),
        recPreset ("Crisp Staccato", 2, 0.001f, 0.35f, 0.6f, 0.06f, 0.0f, 0.5f, 16),
        recPreset ("Dark Octave",    2, 0.002f, 1.1f, 0.9f, 0.28f, -12.0f, -1.0f, 16),
    });
    addPlug ("studio:mda-piano", "Klavier (mda)", "Keyboards", "piano klavier mda", "m4nu:mda-Piano", "MIT (mda Piano)");

    // ==================== 2. SYNTHESIZERS ====================
    addSynth ("studio:analog-synth", "Analog Synth", "Synthesizers", "synth analog saw warm vintage", {
        synPreset ("Warm Analog",   makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 3; p.mix = 0.35f; p.spread = 10; p.cutoff = 1800; p.resonance = 0.25f; p.filterEnv = 2.0f; p.filterDecay = 0.45f; p.attack = 0.008f; p.release = 0.28f; p.volume = -8; p.polyphony = 12; })),
        synPreset ("Classic Brass", makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 2; p.mix = 0.5f; p.spread = 14; p.cutoff = 1100; p.resonance = 0.22f; p.filterEnv = 2.8f; p.filterDecay = 0.55f; p.attack = 0.03f; p.release = 0.35f; p.volume = -9; p.polyphony = 12; })),
        synPreset ("Hollow Square", makePatch ([] (SynthPatch& p) { p.wave1 = 3; p.wave2 = 1; p.mix = 0.3f; p.tune2 = 12; p.cutoff = 2400; p.resonance = 0.3f; p.attack = 0.005f; p.release = 0.22f; p.volume = -9; p.polyphony = 12; })),
        synPreset ("Tape Poly",     makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 1; p.mix = 0.4f; p.unison = 3; p.detune = 18; p.cutoff = 1350; p.lfoRate = 0.6f; p.lfoPitch = 0.18f; p.release = 0.45f; p.volume = -10; p.polyphony = 10; })),
    });
    addSynth ("studio:fm-synth", "FM Synth", "Synthesizers", "synth fm dx bell metallic digital", {
        synPreset ("FM Glass Bell", makePatch ([] (SynthPatch& p) { p.wave1 = 0; p.wave2 = 0; p.mix = 0.12f; p.tune2 = 19; p.fm = 2.4f; p.cutoff = 6500; p.decay = 2.2f; p.sustain = 0.0f; p.release = 1.4f; p.volume = -8; p.polyphony = 12; })),
        synPreset ("FM E-Tine",     makePatch ([] (SynthPatch& p) { p.wave1 = 0; p.wave2 = 0; p.mix = 0.2f; p.tune2 = 12; p.fm = 1.2f; p.cutoff = 4200; p.decay = 1.8f; p.sustain = 0.15f; p.release = 0.5f; p.volume = -8; p.polyphony = 16; })),
        synPreset ("FM Metallic",   makePatch ([] (SynthPatch& p) { p.wave1 = 0; p.wave2 = 1; p.mix = 0.25f; p.tune2 = 7; p.fm = 4.2f; p.cutoff = 5200; p.decay = 1.1f; p.sustain = 0.4f; p.release = 0.35f; p.volume = -10; p.polyphony = 8; })),
    });
    addPlug ("studio:wavetable-synth", "Wavetable Synth", "Synthesizers", "synth wavetable abyss flagship finsta", "m4nu:abyss", "FINSTA AUDIOWORKS");
    addSynth ("studio:poly-synth", "Poly Synth", "Synthesizers", "synth poly chords keys wide", {
        synPreset ("Wide Poly",     makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 2; p.unison = 3; p.detune = 16; p.spread = 16; p.cutoff = 2900; p.filterEnv = 1.8f; p.attack = 0.015f; p.sustain = 0.75f; p.release = 0.45f; p.volume = -10; p.polyphony = 16; })),
        synPreset ("Warm Fifths",   makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 1; p.mix = 0.45f; p.tune2 = 7; p.cutoff = 2100; p.attack = 0.02f; p.release = 0.55f; p.volume = -9; p.polyphony = 12; })),
        synPreset ("Lo-Fi Chords",  makePatch ([] (SynthPatch& p) { p.wave1 = 1; p.wave2 = 3; p.mix = 0.3f; p.noise = 0.03f; p.cutoff = 1100; p.lfoRate = 0.8f; p.lfoPitch = 0.22f; p.release = 0.4f; p.volume = -9; p.polyphony = 12; })),
    });
    addSynth ("studio:lead-synth", "Lead Synth", "Synthesizers", "synth lead solo mono siren", {
        synPreset ("Siren Lead",    makePatch ([] (SynthPatch& p) { p.wave1 = 3; p.wave2 = 2; p.mix = 0.4f; p.cutoff = 2200; p.resonance = 0.25f; p.filterEnv = 1.5f; p.mono = 1; p.glide = 0.06f; p.volume = -9; p.polyphony = 1; })),
        synPreset ("Bright Solo",   makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 2; p.unison = 5; p.detune = 22; p.cutoff = 4200; p.mono = 1; p.glide = 0.04f; p.volume = -11; p.polyphony = 1; })),
        synPreset ("Soft Flute Lead",makePatch ([] (SynthPatch& p) { p.wave1 = 1; p.wave2 = 0; p.mix = 0.35f; p.noise = 0.025f; p.cutoff = 2000; p.lfoRate = 5.2f; p.lfoPitch = 0.25f; p.attack = 0.06f; p.mono = 1; p.glide = 0.08f; p.volume = -8; p.polyphony = 1; })),
    });
    addSynth ("studio:pluck-synth", "Pluck Synth", "Synthesizers", "synth pluck short arp melody", {
        synPreset ("Clean Pluck",   makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 1; p.mix = 0.3f; p.cutoff = 550; p.filterEnv = 3.8f; p.filterDecay = 0.22f; p.attack = 0.001f; p.decay = 0.38f; p.sustain = 0.0f; p.release = 0.22f; p.volume = -7; p.polyphony = 16; })),
        synPreset ("Glassy Pluck",  makePatch ([] (SynthPatch& p) { p.wave1 = 0; p.wave2 = 2; p.tune2 = 12; p.fm = 1.6f; p.cutoff = 4200; p.decay = 0.32f; p.sustain = 0.0f; p.release = 0.35f; p.volume = -8; p.polyphony = 16; })),
        synPreset ("Dark Trap Pluck",makePatch ([] (SynthPatch& p) { p.wave1 = 3; p.wave2 = 2; p.mix = 0.45f; p.cutoff = 420; p.filterEnv = 3.2f; p.filterDecay = 0.16f; p.drive = 0.35f; p.decay = 0.28f; p.sustain = 0.0f; p.release = 0.18f; p.volume = -8; p.polyphony = 16; })),
    });
    addSynth ("studio:pad-synth", "Pad Synth", "Synthesizers", "synth pad ambient lush atmosphere", {
        synPreset ("Cold Atmosphere",makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 1; p.mix = 0.5f; p.tune2 = -12; p.unison = 3; p.detune = 24; p.cutoff = 720; p.filterEnv = 1.2f; p.filterDecay = 3.2f; p.attack = 0.85f; p.sustain = 0.88f; p.release = 2.0f; p.volume = -11; p.polyphony = 12; })),
        synPreset ("Warm Velvet",   makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 2; p.mix = 0.5f; p.spread = 22; p.cutoff = 980; p.attack = 0.6f; p.sustain = 0.9f; p.release = 1.6f; p.volume = -10; p.polyphony = 12; })),
        synPreset ("Shimmer Pad",   makePatch ([] (SynthPatch& p) { p.wave1 = 1; p.wave2 = 2; p.tune2 = 12; p.unison = 5; p.detune = 26; p.cutoff = 2400; p.attack = 0.9f; p.sustain = 0.85f; p.release = 2.4f; p.volume = -12; p.polyphony = 10; })),
    });
    addSynth ("studio:arpeggiator", "Arpeggiator", "Synthesizers", "synth arp arpeggiator rhythmic sequence", {
        synPreset ("Sync Pulse 1/8", makePatch ([] (SynthPatch& p) { p.wave1 = 3; p.wave2 = 2; p.mix = 0.35f; p.cutoff = 900; p.filterEnv = 3.0f; p.filterDecay = 0.18f; p.lfoSync = 4; p.lfoFilter = 1.8f; p.lfoVolume = 0.8f; p.release = 0.18f; p.volume = -9; p.polyphony = 12; })),
        synPreset ("Sync Pluck 1/16",makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 1; p.mix = 0.4f; p.cutoff = 1100; p.filterEnv = 2.5f; p.lfoSync = 6; p.lfoFilter = 2.2f; p.lfoVolume = 0.9f; p.release = 0.15f; p.volume = -9; p.polyphony = 12; })),
        synPreset ("Trance Gate",    makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 2; p.unison = 5; p.detune = 28; p.cutoff = 2800; p.lfoSync = 6; p.lfoVolume = 0.95f; p.release = 0.25f; p.volume = -12; p.polyphony = 10; })),
    });
    addSynth ("studio:sub-synth", "Sub Synth", "Synthesizers", "synth sub low sine deep", {
        synPreset ("Pure Sine Sub", makePatch ([] (SynthPatch& p) { p.wave1 = 0; p.wave2 = 0; p.mix = 0.0f; p.cutoff = 420; p.attack = 0.004f; p.sustain = 1.0f; p.release = 0.14f; p.mono = 1; p.volume = -4; p.polyphony = 1; })),
        synPreset ("Warm Sub",      makePatch ([] (SynthPatch& p) { p.wave1 = 0; p.wave2 = 1; p.mix = 0.2f; p.cutoff = 340; p.drive = 0.22f; p.mono = 1; p.glide = 0.05f; p.volume = -5; p.polyphony = 1; })),
        synPreset ("808 Sub Glide", makePatch ([] (SynthPatch& p) { p.wave1 = 0; p.wave2 = 0; p.mix = 0.0f; p.cutoff = 1600; p.pitchEnv = 14; p.pitchDecay = 0.045f; p.decay = 4.2f; p.sustain = 0.0f; p.release = 0.15f; p.mono = 1; p.glide = 0.09f; p.volume = -5; p.polyphony = 1; })),
    });
    addSynth ("studio:supersaw", "Supersaw", "Synthesizers", "synth supersaw unison edm trance wide", {
        synPreset ("Huge Supersaw", makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 2; p.mix = 0.4f; p.tune2 = 12; p.unison = 7; p.detune = 32; p.spread = 18; p.cutoff = 4200; p.filterEnv = 1.0f; p.sustain = 0.88f; p.release = 0.45f; p.volume = -13; p.polyphony = 12; })),
        synPreset ("Rave Stack",    makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 2; p.mix = 0.5f; p.unison = 7; p.detune = 45; p.cutoff = 5200; p.drive = 0.25f; p.release = 0.35f; p.volume = -13; p.polyphony = 10; })),
        synPreset ("Dark Saw Wall", makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 2; p.mix = 0.5f; p.tune2 = -12; p.unison = 5; p.detune = 26; p.cutoff = 1600; p.filterEnv = 2.0f; p.release = 0.55f; p.volume = -12; p.polyphony = 12; })),
    });
    addSynth ("studio:as1-synth", "AS1 Synthesizer", "Synthesizers", "synth as1 internal default", {
        synPreset ("Init", SynthPatch {}),
        synPreset ("Analog Bass", SynthPatch::getPresets()[2].second),
        synPreset ("Cold Pad", SynthPatch::getPresets()[7].second),
    });
    addPlug ("studio:mda-jx10", "JX10", "Synthesizers", "synth analog jx10 mda", "m4nu:mda-JX10", "MIT (mda JX10)");
    addPlug ("studio:mda-dx10", "DX10", "Synthesizers", "synth fm dx10 mda", "m4nu:mda-DX10", "MIT (mda DX10)");

    // ==================== 3. BASS ====================
    addDisk ("studio:electric-bass", "Electric Bass", "Bass", "bass electric e-bass", "Electric Bass", 40, 0.20f);
    addDisk ("studio:finger-bass", "Finger Bass", "Bass", "bass finger electric warm", "Finger Bass", 40, 0.20f);
    addDisk ("studio:pick-bass", "Pick Bass", "Bass", "bass pick rock punk", "Pick Bass", 40, 0.18f);
    addDisk ("studio:slap-bass", "Slap Bass", "Bass", "bass slap funk pop", "Slap Bass", 40, 0.15f);
    addDisk ("studio:fretless-bass", "Fretless Bass", "Bass", "bass fretless smooth jazz", "Fretless Bass", 40, 0.25f);
    addRec ("studio:upright-bass", "Upright Bass", "Bass", "bass upright double bass pizzicato acoustic jazz", 8, false, 0.20f, {
        recPreset ("Natural Pizz",  8, 0.001f, 0.8f, 1.0f, 0.20f, 0.0f, 0.0f, 12),
        recPreset ("Tight Walking", 8, 0.001f, 0.5f, 0.85f, 0.12f, 0.0f, 0.5f, 8),
        recPreset ("Deep Sust.",    8, 0.002f, 1.2f, 1.0f, 0.38f, 0.0f, -0.5f, 10),
    });
    addDisk ("studio:acoustic-bass", "Acoustic Bass", "Bass", "bass acoustic guitar unplugged", "Acoustic Bass", 40, 0.22f);
    addSynth ("studio:synth-bass", "Synth Bass", "Bass", "bass synth analog moog fat", {
        synPreset ("Analog Bass",   makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 3; p.mix = 0.35f; p.tune2 = -12; p.cutoff = 280; p.resonance = 0.32f; p.filterEnv = 2.5f; p.filterDecay = 0.32f; p.sub = 0.7f; p.mono = 1; p.volume = -6; p.polyphony = 1; })),
        synPreset ("Punchy Saw",    makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 2; p.mix = 0.4f; p.cutoff = 380; p.resonance = 0.28f; p.filterEnv = 3.0f; p.filterDecay = 0.22f; p.drive = 0.35f; p.mono = 1; p.volume = -7; p.polyphony = 1; })),
        synPreset ("Wobble Bass",   makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 3; p.mix = 0.35f; p.tune2 = -12; p.cutoff = 300; p.resonance = 0.52f; p.lfoSync = 4; p.lfoFilter = 2.4f; p.sub = 0.7f; p.mono = 1; p.volume = -8; p.polyphony = 1; })),
    });
    addSynth ("studio:sub-bass", "Sub Bass", "Bass", "bass sub 808 deep low", {
        synPreset ("Deep Sine Sub", makePatch ([] (SynthPatch& p) { p.wave1 = 0; p.wave2 = 0; p.mix = 0.0f; p.cutoff = 500; p.mono = 1; p.glide = 0.05f; p.release = 0.14f; p.volume = -4; p.polyphony = 1; })),
        synPreset ("808 Clean",     SynthPatch::getPresets()[0].second),
        synPreset ("808 Distorted", SynthPatch::getPresets()[1].second),
        synPreset ("Drill Glide 808", SynthPatch::getPresets()[17].second),
    });
    addSynth ("studio:reese-bass", "Reese Bass", "Bass", "bass reese dnb dark detuned", {
        synPreset ("Dark Reese",    makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 2; p.mix = 0.5f; p.tune2 = -12; p.unison = 5; p.detune = 36; p.cutoff = 480; p.resonance = 0.35f; p.filterEnv = 2.2f; p.drive = 0.65f; p.sub = 0.8f; p.mono = 1; p.glide = 0.07f; p.volume = -9; p.polyphony = 1; })),
        synPreset ("Evil Reese",    SynthPatch::getPresets()[15].second),
        synPreset ("Wide Neuro",    makePatch ([] (SynthPatch& p) { p.wave1 = 2; p.wave2 = 3; p.mix = 0.5f; p.unison = 7; p.detune = 42; p.cutoff = 620; p.resonance = 0.45f; p.lfoRate = 0.5f; p.lfoFilter = 1.4f; p.drive = 0.8f; p.mono = 1; p.volume = -10; p.polyphony = 1; })),
    });

    // ==================== 4. GUITARS ====================
    addDisk ("studio:acoustic-guitar", "Acoustic Guitar", "Guitars", "guitar acoustic steel chord", "Acoustic Guitar", 52, 0.30f);
    addDisk ("studio:nylon-guitar", "Nylon Guitar", "Guitars", "guitar nylon classical spanish", "Nylon Guitar", 52, 0.30f);
    addDisk ("studio:steel-guitar", "Steel Guitar", "Guitars", "guitar steel western folk", "Steel Guitar", 52, 0.28f);
    addDisk ("studio:electric-clean", "Electric Clean", "Guitars", "guitar electric clean strat tele", "Electric Clean", 52, 0.25f);
    addDisk ("studio:electric-crunch", "Electric Crunch", "Guitars", "guitar electric crunch overdrive", "Electric Crunch", 52, 0.25f);
    addDisk ("studio:electric-distortion", "Electric Distortion", "Guitars", "guitar electric distortion metal rock", "Electric Distortion", 52, 0.25f);
    addDisk ("studio:muted-guitar", "Muted Guitar", "Guitars", "guitar muted palm funk", "Muted Guitar", 52, 0.12f);
    addDisk ("studio:guitar-harmonics", "Guitar Harmonics", "Guitars", "guitar harmonics chime flageolet", "Guitar Harmonics", 64, 0.60f);

    // ==================== 5. STRINGS ====================
    addRec ("studio:violin", "Violin", "Strings", "strings violin solo arco vibrato", 11, true, 0.30f, {
        recPreset ("Solo Arco Vib",  11, 0.04f, 0.5f, 1.0f, 0.30f, 0.0f, 0.0f, 12),
        recPreset ("Expressive Swell",11, 0.25f, 0.6f, 0.95f, 0.65f, 0.0f, -1.0f, 12),
        recPreset ("Crisp Attack",   11, 0.005f, 0.4f, 0.9f, 0.18f, 0.0f, 0.5f, 12),
    });
    addRec ("studio:viola", "Viola", "Strings", "strings viola section orchestral", 6, true, 0.35f, {
        recPreset ("Viola Section",  6, 0.05f, 0.5f, 1.0f, 0.35f, 0.0f, 0.0f, 16),
        recPreset ("Slow Pad Bow",   6, 0.35f, 0.8f, 0.95f, 0.85f, 0.0f, -1.0f, 16),
        recPreset ("Direct Lead",    6, 0.01f, 0.4f, 0.95f, 0.20f, 0.0f, 0.5f, 12),
    });
    addRec ("studio:cello", "Cello", "Strings", "strings cello section warm", 4, true, 0.35f, {
        recPreset ("Cello Section",  4, 0.04f, 0.5f, 1.0f, 0.35f, 0.0f, 0.0f, 16),
        recPreset ("Dramatic Swell", 4, 0.30f, 0.8f, 0.95f, 0.90f, 0.0f, -1.0f, 16),
        recPreset ("Tight Sustain",  4, 0.01f, 0.4f, 0.92f, 0.18f, 0.0f, 0.5f, 12),
    });
    addRec ("studio:double-bass", "Double Bass", "Strings", "strings double bass contrabass arco", 12, true, 0.30f, {
        recPreset ("Arco SusVib",    12, 0.04f, 0.5f, 1.0f, 0.30f, 0.0f, 0.0f, 10),
        recPreset ("Deep Foundation",12, 0.12f, 0.7f, 1.0f, 0.55f, 0.0f, -0.5f, 10),
        recPreset ("Direct Bass",    12, 0.01f, 0.4f, 0.92f, 0.18f, 0.0f, 0.5f, 8),
    });
    addRec ("studio:string-ensemble", "String Ensemble", "Strings", "strings ensemble section orchestra violin", 13, true, 0.45f, {
        recPreset ("Lush Ensemble",  13, 0.08f, 0.6f, 1.0f, 0.45f, 0.0f, 0.0f, 20),
        recPreset ("Cinema Swell",   13, 0.45f, 0.9f, 0.95f, 1.20f, 0.0f, -1.0f, 20),
        recPreset ("Fast Chamber",   13, 0.015f, 0.4f, 0.95f, 0.22f, 0.0f, 0.5f, 16),
    });
    addDisk ("studio:pizzicato", "Pizzicato", "Strings", "strings pizzicato pluck short", "Strings Pizzicato", 60, 0.25f);
    addRec ("studio:staccato", "Staccato", "Strings", "strings staccato spiccato short cello", 5, false, 0.30f, {
        recPreset ("Cello Spiccato", 5, 0.001f, 0.6f, 1.0f, 0.30f, 0.0f, 0.0f, 16),
        recPreset ("Trailer Tight",  5, 0.001f, 0.3f, 0.8f, 0.12f, 0.0f, 0.8f, 16),
        recPreset ("Room Release",   5, 0.002f, 0.9f, 1.0f, 0.55f, 0.0f, -0.5f, 16),
    });
    addRec ("studio:legato", "Legato", "Strings", "strings legato smooth non-vibrato", 14, true, 0.50f, {
        recPreset ("Smooth Legato",  14, 0.08f, 0.5f, 1.0f, 0.50f, 0.0f, 0.0f, 12, false, 0.0f),
        recPreset ("Mono Glide",     14, 0.05f, 0.5f, 1.0f, 0.35f, 0.0f, 0.0f, 1, true, 0.08f),
        recPreset ("Slow Swell",     14, 0.35f, 0.7f, 0.95f, 0.90f, 0.0f, -1.0f, 12),
    });
    addRec ("studio:harp", "Harp", "Strings", "strings harp orchestral pluck", 1, false, 1.5f, {
        recPreset ("Concert Harp",   1, 0.001f, 1.8f, 1.0f, 1.50f, 0.0f, 0.0f, 24),
        recPreset ("Muted Harp",     1, 0.001f, 0.7f, 0.6f, 0.35f, 0.0f, 0.5f, 16),
        recPreset ("Celestial Ring", 1, 0.01f, 2.5f, 1.0f, 2.40f, 0.0f, -1.0f, 24),
    });
    addRec ("studio:violin-tremolo", "Violin Tremolo", "Strings", "strings violin tremolo suspense", 7, true, 0.35f, {
        recPreset ("Tension Trem",   7, 0.05f, 0.5f, 1.0f, 0.35f, 0.0f, 0.0f, 16),
        recPreset ("Horror Swell",   7, 0.45f, 0.9f, 0.95f, 1.10f, 0.0f, -1.0f, 16),
        recPreset ("Sharp Accent",   7, 0.01f, 0.4f, 0.92f, 0.18f, 0.0f, 0.5f, 16),
    });

    // ==================== 6. BRASS ====================
    addRec ("studio:trumpet", "Trumpet", "Brass", "brass trumpet solo orchestral", 15, true, 0.25f, {
        recPreset ("Solo Trumpet",   15, 0.015f, 0.4f, 1.0f, 0.25f, 0.0f, 0.0f, 12),
        recPreset ("Fanfare Punch",  15, 0.004f, 0.35f, 0.95f, 0.18f, 0.0f, 0.8f, 12),
        recPreset ("Soft Ballad",    15, 0.08f, 0.6f, 0.9f, 0.50f, 0.0f, -1.0f, 10),
    });
    addRec ("studio:trombone", "Trombone", "Brass", "brass trombone tenor orchestral", 16, true, 0.30f, {
        recPreset ("Tenor Trombone", 16, 0.02f, 0.5f, 1.0f, 0.30f, 0.0f, 0.0f, 12),
        recPreset ("Epic Brass Hit", 16, 0.006f, 0.4f, 0.9f, 0.45f, 0.0f, 0.8f, 12),
        recPreset ("Warm Swell",     16, 0.18f, 0.8f, 0.95f, 0.70f, 0.0f, -1.0f, 12),
    });
    addRec ("studio:french-horn", "French Horn", "Brass", "brass french horn cinema orchestral", 17, true, 0.40f, {
        recPreset ("Concert Horn",   17, 0.04f, 0.6f, 1.0f, 0.40f, 0.0f, 0.0f, 12),
        recPreset ("Heroic Swell",   17, 0.22f, 0.8f, 0.95f, 0.95f, 0.0f, -0.5f, 12),
        recPreset ("Tight Stabs",    17, 0.01f, 0.35f, 0.85f, 0.18f, 0.0f, 0.6f, 12),
    });
    addRec ("studio:tuba", "Tuba", "Brass", "brass tuba low bass orchestral", 18, false, 0.35f, {
        recPreset ("Orchestral Tuba",18, 0.025f, 0.5f, 1.0f, 0.35f, 0.0f, 0.0f, 8),
        recPreset ("Deep Pedal",     18, 0.06f, 0.7f, 1.0f, 0.60f, 0.0f, -0.5f, 6),
        recPreset ("Short March",    18, 0.008f, 0.35f, 0.8f, 0.15f, 0.0f, 0.5f, 8),
    });
    addDisk ("studio:brass-ensemble", "Brass Ensemble", "Brass", "brass ensemble section horn cinema", "Brass Ensemble", 60, 0.45f);

    // ==================== 7. WOODWINDS ====================
    addRec ("studio:flute", "Flute", "Woodwinds", "woodwinds flute solo breathy", 19, true, 0.25f, {
        recPreset ("Concert Flute",  19, 0.02f, 0.5f, 1.0f, 0.25f, 0.0f, 0.0f, 12),
        recPreset ("Airy Ballad",    19, 0.10f, 0.6f, 0.92f, 0.55f, 0.0f, -1.0f, 12),
        recPreset ("Quick Run",      19, 0.006f, 0.3f, 0.95f, 0.14f, 0.0f, 0.5f, 12),
    });
    addRec ("studio:clarinet", "Clarinet", "Woodwinds", "woodwinds clarinet solo classical", 20, true, 0.25f, {
        recPreset ("Solo Clarinet",  20, 0.015f, 0.5f, 1.0f, 0.25f, 0.0f, 0.0f, 12),
        recPreset ("Warm Legato",    20, 0.05f, 0.6f, 0.95f, 0.40f, 0.0f, -0.5f, 1, true, 0.05f),
        recPreset ("Crisp Artic.",   20, 0.005f, 0.35f, 0.9f, 0.12f, 0.0f, 0.4f, 12),
    });
    addRec ("studio:oboe", "Oboe", "Woodwinds", "woodwinds oboe reed solo", 21, true, 0.22f, {
        recPreset ("Orchestral Oboe",21, 0.015f, 0.5f, 1.0f, 0.22f, 0.0f, 0.0f, 10),
        recPreset ("Soft Cantabile", 21, 0.07f, 0.6f, 0.92f, 0.45f, 0.0f, -1.0f, 10),
        recPreset ("Agile Reed",     21, 0.005f, 0.3f, 0.9f, 0.12f, 0.0f, 0.3f, 10),
    });
    addRec ("studio:bassoon", "Bassoon", "Woodwinds", "woodwinds bassoon low reed", 22, true, 0.25f, {
        recPreset ("Concert Bassoon",22, 0.02f, 0.5f, 1.0f, 0.25f, 0.0f, 0.0f, 10),
        recPreset ("Dark Wood",      22, 0.08f, 0.6f, 0.95f, 0.50f, 0.0f, -0.5f, 10),
        recPreset ("Staccato Reed",  22, 0.005f, 0.3f, 0.78f, 0.12f, 0.0f, 0.5f, 10),
    });
    addRec ("studio:saxophone", "Saxophone", "Woodwinds", "woodwinds saxophone tenor jazz", 23, true, 0.25f, {
        recPreset ("Tenor Sax",      23, 0.018f, 0.5f, 1.0f, 0.25f, 0.0f, 0.0f, 10),
        recPreset ("Smooth Jazz",    23, 0.06f, 0.6f, 0.92f, 0.55f, 0.0f, -0.8f, 1, true, 0.06f),
        recPreset ("Punchy Horn",    23, 0.004f, 0.35f, 0.9f, 0.14f, 0.0f, 0.6f, 10),
    });
    addDisk ("studio:pan-flute", "Pan Flute", "Woodwinds", "woodwinds pan flute world airy", "Pan Flute", 67, 0.35f);

    // ==================== 8. MALLETS ====================
    addRec ("studio:marimba", "Marimba", "Mallets", "mallets marimba wood percussion", 24, false, 0.60f, {
        recPreset ("Concert Marimba",24, 0.001f, 0.9f, 1.0f, 0.60f, 0.0f, 0.0f, 16),
        recPreset ("Short Dry",      24, 0.001f, 0.35f, 0.7f, 0.18f, 0.0f, 0.5f, 16),
        recPreset ("Warm Ring",      24, 0.004f, 1.4f, 1.0f, 1.10f, 0.0f, -0.5f, 16),
    });
    addRec ("studio:vibraphone", "Vibraphone", "Mallets", "mallets vibraphone jazz metal", 25, false, 1.40f, {
        recPreset ("Hard Mallets",   25, 0.001f, 1.6f, 1.0f, 1.40f, 0.0f, 0.0f, 16),
        recPreset ("Jazz Comp",      25, 0.002f, 0.8f, 0.75f, 0.45f, 0.0f, 0.0f, 16),
        recPreset ("Long Shimmer",   25, 0.006f, 2.8f, 1.0f, 2.40f, 0.0f, -1.0f, 20),
    });
    addRec ("studio:xylophone", "Xylophone", "Mallets", "mallets xylophone bright wood", 26, false, 0.40f, {
        recPreset ("Concert Xylo",   26, 0.001f, 0.6f, 1.0f, 0.40f, 0.0f, 0.0f, 16),
        recPreset ("Tight Cut",      26, 0.001f, 0.25f, 0.7f, 0.15f, 0.0f, 0.5f, 16),
        recPreset ("Soft Toy",       26, 0.003f, 0.8f, 0.9f, 0.60f, 0.0f, -1.0f, 16),
    });
    addRec ("studio:glockenspiel", "Glockenspiel", "Mallets", "mallets glockenspiel bells bright", 27, false, 1.60f, {
        recPreset ("Orchestral Glock",27, 0.001f, 1.8f, 1.0f, 1.60f, 0.0f, 0.0f, 16),
        recPreset ("Music Box Ring", 27, 0.002f, 0.9f, 0.8f, 0.85f, 0.0f, -0.5f, 16),
        recPreset ("Sparkle Tail",   27, 0.004f, 2.5f, 1.0f, 2.60f, 0.0f, -1.5f, 20),
    });
    addDisk ("studio:celesta", "Celesta", "Mallets", "mallets celesta bell keyboard", "Celesta", 67, 1.20f);
    addRec ("studio:tubular-bells", "Tubular Bells", "Mallets", "mallets bells tubular chimes orchestral", 3, false, 2.50f, {
        recPreset ("Cathedral Chimes",3, 0.001f, 3.0f, 1.0f, 2.50f, 0.0f, 0.0f, 16),
        recPreset ("Short Toll",      3, 0.001f, 1.2f, 0.8f, 0.80f, 0.0f, 0.0f, 16),
        recPreset ("Dark Omen",       3, 0.005f, 3.5f, 1.0f, 3.20f, -12.0f, -1.0f, 12),
    });

    // ==================== 9. ORCHESTRAL ====================
    addRec ("studio:timpani", "Timpani", "Orchestral", "orchestral timpani kettle drum", 28, false, 1.20f, {
        recPreset ("Concert Timpani",28, 0.001f, 1.8f, 1.0f, 1.20f, 0.0f, 0.0f, 12),
        recPreset ("Tight Hit",      28, 0.001f, 0.6f, 0.8f, 0.35f, 0.0f, 0.5f, 12),
        recPreset ("Thunder Low",    28, 0.002f, 2.6f, 1.0f, 2.00f, -5.0f, 0.0f, 8),
    });
    addRec ("studio:orch-perc", "Orchestral Percussion", "Orchestral", "orchestral percussion bass drum snare gong crash", 29, false, 1.00f, {
        recPreset ("Orchestra Kit",  29, 0.001f, 2.0f, 1.0f, 1.00f, 0.0f, 0.0f, 16, false, 0.0f, true),
        recPreset ("Tight Trailer",  29, 0.001f, 0.8f, 0.7f, 0.35f, 0.0f, 0.8f, 16, false, 0.0f, false),
        recPreset ("Epic Long",      29, 0.001f, 3.0f, 1.0f, 2.20f, 0.0f, -0.5f, 16, false, 0.0f, true),
    });
    addDisk ("studio:cinematic-hits", "Cinematic Hits", "Orchestral", "orchestral cinematic hit trailer impact", "Cinematic Hits", 48, 2.00f);
    addDisk ("studio:choir", "Choir", "Orchestral", "orchestral choir voices ensemble", "Choir", 60, 0.80f);
    addDisk ("studio:male-choir", "Male Choir", "Orchestral", "orchestral choir male bass tenor", "Male Choir", 48, 0.80f);
    addDisk ("studio:female-choir", "Female Choir", "Orchestral", "orchestral choir female soprano alto", "Female Choir", 64, 0.80f);

    // ==================== 10. WORLD ====================
    addDisk ("studio:sitar", "Sitar", "World", "world sitar india plucked", "Sitar", 60, 0.70f);
    addDisk ("studio:koto", "Koto", "World", "world koto japan plucked", "Koto", 60, 0.60f);
    addDisk ("studio:oud", "Oud", "World", "world oud middle east plucked", "Oud", 55, 0.50f);
    addDisk ("studio:banjo", "Banjo", "World", "world banjo country folk plucked", "Banjo", 60, 0.35f);
    addDisk ("studio:mandolin", "Mandolin", "World", "world mandolin folk plucked", "Mandolin", 67, 0.35f);
    addRec ("studio:kalimba", "Kalimba", "World", "world kalimba mbira africa thumb piano", 30, false, 0.90f, {
        recPreset ("Kenya Kalimba",  30, 0.001f, 1.2f, 1.0f, 0.90f, 0.0f, 0.0f, 16),
        recPreset ("Dry Pluck",      30, 0.001f, 0.5f, 0.75f, 0.25f, 0.0f, 0.4f, 16),
        recPreset ("Ambient Mbira",  30, 0.008f, 2.0f, 1.0f, 1.65f, 0.0f, -0.8f, 16),
    });
    addDisk ("studio:steel-drum", "Steel Drum", "World", "world steel drum caribbean pan", "Steel Drum", 60, 0.75f);
    addDisk ("studio:duduk", "Duduk", "World", "world duduk armenia woodwind", "Duduk", 55, 0.45f);

    // ==================== 11. VOCAL ====================
    addDisk ("studio:vocal-chops", "Vocal Chops", "Vocal", "vocal chops slice pop trap", "Vocal Chops", 60, 0.25f);
    addDisk ("studio:vocal-ahh", "Vocal Ahh", "Vocal", "vocal ahh choir sustain", "Vocal Ahh", 60, 0.55f);
    addDisk ("studio:vocal-ooh", "Vocal Ooh", "Vocal", "vocal ooh choir sustain", "Vocal Ooh", 60, 0.55f);
    addDisk ("studio:vocal-pad", "Vocal Pad", "Vocal", "vocal pad ambient lush", "Vocal Pad", 60, 1.10f);
    addDisk ("studio:gregorian-choir", "Gregorian Choir", "Vocal", "vocal gregorian choir chant dark", "Gregorian Choir", 50, 1.20f);

    // ==================== 12. SAMPLER ====================
    {
        Entry e;
        e.id = "studio:as1-sampler";
        e.name = "AS1 Sampler";
        e.category = "Sampler";
        e.tags = "sampler audio slice chromatic";
        e.license = "AS1 PAC Built-in";
        e.backing = Backing::drumKit;
        e.drumKitIndex = -1;
        Instrument s;
        s.type = Instrument::Type::sampler;
        e.presets = { { "Init", s } };
        entries.push_back (std::move (e));
    }

    // ==================== 13. DRUM INSTRUMENTS ====================
    addKit ("studio:kit-punch", "Kit Punch", 0, "drums kit punch hiphop trap");
    addKit ("studio:kit-lofi",  "Kit Lo-Fi", 1, "drums kit lofi vintage boom bap");
    addKit ("studio:kit-808",   "Kit 808",   2, "drums kit 808 trap electronic");
    addKit ("studio:kit-asis",  "Kit ASIS",  3, "drums kit asis clean dry");
    addPlug ("studio:drumpad", "DRUMPAD", "Drum Instruments", "drums pad sequencer finsta", "m4nu:drumpad", "FINSTA AUDIOWORKS");
}
