#pragma once

#include <juce_core/juce_core.h>
#include <optional>

/** What a sample or a MIDI file holds, as far as its name tells. */
struct LoopInfo
{
    enum class Category { unknown, sets, drums, bass808, bass, keys, guitar, synth, melody, chords, vocals, effects };
    static constexpr int numCategories = 12;

    Category category = Category::unknown;
    int pad = -1;               // the pad of a kit if it is a single drum
    int root = -1;              // 0: C. -1: no key given
    bool minor = false;
    double bpm = 0.0;           // 0: not given

    bool operator== (const LoopInfo&) const = default;

    /** Reads names such as "PJB_174BPM_Kick_Dm.mid". What the name does not say may come from the two folders around it.
        Give the path below the folder of the user, so the folders above it do not count. */
    static LoopInfo fromPath (const juce::String& path);

    /** For menus, in UTF-8. */
    static const char* getCategoryName (Category);
    static const char* getNoteName (int pitchClass);

    juce::String getKeyName() const;        // "Dm", empty without a key
    juce::String getText() const;           // "Dm  174"

    /** Tonic of the major key with the same notes. Keys with the same number go together. */
    static int getFamily (int root, bool minor) noexcept   { return (root + (minor ? 3 : 0)) % 12; }
};

/** What to look for. Something without a key or tempo does not match once one is asked for. */
struct LoopFilter
{
    std::optional<LoopInfo::Category> category;
    int root = -1;
    bool minor = false;
    bool relatives = false;             // D minor finds F major as well. Drums go with every key
    double lowestBpm = 0.0, highestBpm = 0.0; // highest 0: any tempo. The highest one itself does not count
    bool halfAndDouble = false;

    bool isActive() const noexcept      { return category.has_value() || root >= 0 || highestBpm > 0.0; }
    bool matches (const LoopInfo&) const noexcept;
};
