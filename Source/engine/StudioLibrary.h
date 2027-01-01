#pragma once

#include "Notes.h"
#include "Sounds.h"

#include <juce_core/juce_core.h>
#include <vector>

/** Central catalog of AS1 PAC's Studio Instrument Library.
    Preserves existing RecordedInstruments, SynthPatch presets, Drum Kits, and built-in/VST3 plugins.
    Never creates fake placeholders: sample-based packs without installed samples report isInstalled() == false. */
class StudioLibrary
{
public:
    enum class Backing
    {
        recordedSample, // Embedded CC0 1.0 multi-sample instrument (RecordedInstrument index)
        synthPatch,     // Internal dual-oscillator / FM / Unison AS1 Synthesizer
        drumKit,        // Factory Drum Machine kit (0..3)
        plugin,         // Built-in plugin (e.g. m4nu:mda-EPiano, m4nu:abyss, m4nu:drumpad)
        diskSamplePack  // Offline disk multi-sample pack; marked "Nicht installiert" if absent
    };

    struct Preset
    {
        juce::String name;
        Instrument instrument;
    };

    struct Entry
    {
        juce::String id;            // Stable unique ID, e.g. "studio:grand-piano"
        juce::String name;          // Display name in Browser & menus
        juce::String category;      // One of getCategories()
        juce::String tags;          // Search tags
        juce::String license;       // Exact verified license string
        Backing backing = Backing::diskSamplePack;
        int recordedIndex = -1;     // When backing == recordedSample
        int drumKitIndex = -1;      // When backing == drumKit
        juce::String pluginKey;     // When backing == plugin (e.g. "m4nu:abyss")
        juce::String diskFolder;    // Relative folder name under Instrument Library/
        int defaultRoot = 60;
        bool defaultLooped = false;
        float defaultRelease = 0.25f;
        std::vector<Preset> presets;

        bool isInstalled (const StudioLibrary& lib) const;
        Instrument makeDefaultInstrument() const;
    };

    static StudioLibrary& get();

    /** Ordered list of all 13 Studio Instrument Library categories. */
    static const std::vector<juce::String>& getCategories();

    /** All catalog entries in canonical category order. */
    const std::vector<Entry>& getAll() const;

    const Entry* find (const juce::String& id) const;
    const Entry* findByName (const juce::String& name) const;
    const Entry* findByRecordedIndex (int index) const;
    const Entry* findByPluginKey (const juce::String& pluginKey) const;

    /** Offline directories scanned for user-installed multi-sample packs. */
    std::vector<juce::File> getSearchPaths() const;

    /** Resolves an installed disk sample folder for an entry, or invalid File() if missing. */
    juce::File findDiskFolder (const Entry& entry) const;
    juce::File findDiskFolderById (const juce::String& id) const;

    /** Rescans offline sample library folders. */
    void rescanDisk();

    /** Loads multi-sample WAV/FLAC/AIFF zones from a directory (sorted low-to-high by root note). */
    static std::vector<PlayableInstrument::Zone> loadDiskZonesFromDirectory (const juce::File& dir,
                                                                            const SamplerSettings& settings,
                                                                            double sampleRate);

    /** Loads zones for a named StudioLibrary entry (diskSamplePack). */
    std::vector<PlayableInstrument::Zone> loadDiskZones (const juce::String& idOrName,
                                                         const SamplerSettings& settings,
                                                         double sampleRate) const;

    /** Parses MIDI key from filename (e.g. "Piano_C4.wav", "Cello 48.flac", "G#3.wav"), or -1 if absent. */
    static int parseMidiKeyFromFilename (const juce::String& filename);

    /** Human-readable hint showing where to place offline sample packs. */
    juce::String getInstallHint() const;

private:
    StudioLibrary();
    void buildCatalog();

    std::vector<Entry> entries;
    std::vector<juce::File> diskRoots;
};

