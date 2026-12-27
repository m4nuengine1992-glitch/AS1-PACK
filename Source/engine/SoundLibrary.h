#pragma once

#include "LoopInfo.h"
#include "NoteTools.h"
#include "Song.h"
#include "Sounds.h"

/** A kit or a synth sound with its name: from the factory or saved by the user. */
struct NamedSound
{
    juce::String name;
    Instrument instrument;
    juce::File file;                // only sounds of the user have one

    /** Stays the same between runs. */
    juce::String getKey() const;
    const char* getKind() const;

    /** Where it stands in the browser and in the menus: "Kicks", "Hi-Hats/Closed Hats". Sounds of a group stand together,
        no matter where they come from. */
    juce::String getFolder() const;
};

/** Everything there is to choose from. The folder holds the sounds of the user, one file each. Without a folder: only the built-in ones. */
class SoundLibrary
{
public:
    static constexpr const char* extension = ".m4nusound";

    explicit SoundLibrary (juce::File soundFolder) : folder (std::move (soundFolder))   {}

    /** Folder by folder, in each of them by name. */
    std::vector<NamedSound> getSounds() const;

    /** The folder of a MIDI file. Single drums have the same ones as the sounds. */
    static juce::String getMidiFolder (const LoopInfo&);

    /** The user's own first, unsorted last, everything else by name. Below 0: a comes first. */
    static int compareFolders (const juce::String& a, const juce::String& b);

    /** A built-in single sound for a pad of a kit. */
    static Pad makePad (int builtIn);

    /** Never overwrites another sound: a name that is taken gets a number. */
    juce::Result save (const juce::String& name, const Instrument&, NamedSound& saved) const;
    static juce::Result load (const juce::File&, NamedSound&);

    /** A short demo: a beat for a kit, a few notes for everything else. Takes a moment, so not on the message thread. */
    static Sample makePreview (const Instrument&, double rate);

    /** Plays MIDI at its own tempo, half a minute at most. Without a tempo it takes the given one. */
    static Sample makePreview (const MidiFiles::Content&, double rate, double usualBpm, double longest = 30.0);

private:
    const juce::File folder;
};

/** Finds samples in all folders of the user. The names are collected in the background. */
class SampleIndex final : private juce::Thread
{
public:
    static constexpr int maxFiles = 300000;

    SampleIndex() : Thread ("M4NU sample index")    {}
    ~SampleIndex() override                         { stopThread (10000); }

    /** Starts over with these folders. */
    void scan (const std::vector<juce::File>& folders);
    bool isScanning() const                         { return isThreadRunning(); }
    int size() const;

    /** Files whose path below the folder contains every word, best matches first. */
    std::vector<juce::File> find (const juce::String& words, int limit) const;

    struct Match
    {
        juce::File file;
        LoopInfo info;
    };

    /** Only samples or only MIDI files. Without words everything that passes the filter, by name. */
    std::vector<Match> search (const juce::String& words, const LoopFilter&, bool midi, int limit) const;

    static bool isSample (const juce::File&);
    static bool isMidi (const juce::File&);

private:
    void run() override;

    struct Entry
    {
        juce::String path;
        int nameStart = 0, rootEnd = 0;
        LoopInfo info;
        bool midi = false;
    };

    std::vector<Match> collect (const juce::String& words, const std::function<bool (const Entry&)>& wanted, bool needsWords, int limit) const;

    mutable std::mutex lock;
    std::vector<Entry> entries;
    std::vector<juce::File> roots;
};
