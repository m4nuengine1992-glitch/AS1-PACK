#include "SongChanges.h"

#include <algorithm>

namespace
{
juce::String utf8 (const char* text)                { return juce::String::fromUTF8 (text); }
juce::String onOff (const char* text, bool on)      { return utf8 (text) + (on ? " ein" : " aus"); }
juce::String decibels (float value)                 { return value <= Song::silentDb ? utf8 ("-\xe2\x88\x9e dB") : juce::String (value, 1).replaceCharacter ('.', ',') + " dB"; }
bool differ (double a, double b)                    { return std::abs (a - b) > 1.0e-9; }

/** What happened to a list of things with ids. */
template <typename Item>
struct Difference
{
    Difference (const std::vector<Item>& before, const std::vector<Item>& after)
    {
        for (const auto& item : after)
        {
            const auto old = std::find_if (before.begin(), before.end(), [&] (const Item& i) { return i.id == item.id; });

            if (old == before.end())
                added.push_back (&item);
            else if (! (*old == item))
                changed.push_back ({ &*old, &item });
        }

        for (const auto& item : before)
            if (std::none_of (after.begin(), after.end(), [&] (const Item& i) { return i.id == item.id; }))
                removed.push_back (&item);
    }

    /** One piece became two at the same place. */
    bool isSplit() const
    {
        return removed.empty() && added.size() == changed.size() && ! added.empty()
            && std::all_of (added.begin(), added.end(), [this] (const Item* right)
               {
                   return std::any_of (changed.begin(), changed.end(), [right] (const auto& c) { return ! differ (c.second->end, right->start) && ! differ (c.first->end, right->end); });
               });
    }

    std::vector<const Item*> added, removed;
    std::vector<std::pair<const Item*, const Item*>> changed;
};

juce::String count (size_t number, const char* one, const char* many)
{
    return number == 1 ? utf8 (one) : juce::String ((int) number) + " " + utf8 (many);
}

juce::String describe (const Clip& a, const Clip& b)
{
    if (a.reversed != b.reversed)                                           return "Clip umgekehrt";
    if (a.file != b.file)                                                   return "Audio bearbeitet";
    if (differ (a.stretch, b.stretch))                                      return "Clip gedehnt";
    if (a.warp != b.warp)                                                   return "Timing";
    if (differ (a.pitch, b.pitch))                                          return utf8 ("Clip-Tonhöhe");
    if (a.inverted != b.inverted)                                           return utf8 ("Polarität");
    if (a.followsTempo != b.followsTempo)                                   return onOff ("Clip folgt dem Tempo", b.followsTempo);
    if (a.muted != b.muted)                                                 return onOff ("Clip stumm", b.muted);
    if (differ (a.gain, b.gain))                                            return "Clip-Gain " + decibels (b.gain);
    if (a.gainCurve != b.gainCurve)                                         return "Clip-Gain-Linie";
    if (differ (a.start, b.start) && differ (a.end, b.end) && ! differ (a.getLength(), b.getLength())) return "Clip verschoben";
    if (differ (a.start, b.start) || differ (a.end, b.end))                 return utf8 ("Clip-Länge");
    if (differ (a.fadeIn, b.fadeIn) || differ (a.fadeOut, b.fadeOut)
         || differ (a.fadeInCurve, b.fadeInCurve) || differ (a.fadeOutCurve, b.fadeOutCurve)) return "Fade";

    return "Clip bearbeitet";
}

juce::String describe (const std::vector<Note>& a, const std::vector<Note>& b)
{
    const Difference<Note> notes (a, b);

    if (notes.removed.empty() && notes.changed.empty() && ! notes.added.empty())    return count (notes.added.size(), "Note gesetzt", "Noten gesetzt");
    if (notes.added.empty() && notes.changed.empty() && ! notes.removed.empty())    return count (notes.removed.size(), "Note gelöscht", "Noten gelöscht");

    const auto all = [&] (auto same) { return ! notes.changed.empty() && notes.added.empty() && notes.removed.empty()
                                                && std::all_of (notes.changed.begin(), notes.changed.end(), [&] (const auto& c) { auto x = *c.first; same (x, *c.second); return x == *c.second; }); };

    if (all ([] (Note& x, const Note& y) { x.velocity = y.velocity; }))                         return "Velocity";
    if (all ([] (Note& x, const Note& y) { x.rolls = y.rolls; }))                               return "Roll";
    if (all ([] (Note& x, const Note& y) { x.chance = y.chance; }))                             return "Wahrscheinlichkeit";
    if (all ([] (Note& x, const Note& y) { x.start = y.start; x.pitch = y.pitch; }))            return "Noten verschoben";
    if (all ([] (Note& x, const Note& y) { x.start = y.start; x.length = y.length; }))          return utf8 ("Notenlänge");

    return "Noten bearbeitet";
}

juce::String describe (const NoteClip& a, const NoteClip& b)
{
    if (a.variant != b.variant)                             return b.variant > 0 ? "Variante " + juce::String::charToString ((juce::juce_wchar) ('A' + b.variant - 1)) : juce::String (utf8 ("Variante gelöst"));
    if (a.notes != b.notes)                                 return describe (a.notes, b.notes);
    if (differ (a.swing, b.swing))                          return "Swing";
    if (a.muted != b.muted)                                 return onOff ("Pattern stumm", b.muted);
    if (differ (a.patternLength, b.patternLength))          return utf8 ("Pattern-Länge");
    if (differ (a.start, b.start) && ! differ (a.getLength(), b.getLength())) return "Pattern verschoben";

    return utf8 ("Clip-Länge");
}

/** Clips of either kind. */
template <typename Item>
juce::String describe (const std::vector<Item>& a, const std::vector<Item>& b, const juce::String& kind)
{
    const Difference<Item> clips (a, b);

    if (clips.isSplit())                                                        return kind + " geteilt";
    if (clips.added.size() == 1 && clips.removed.size() > 1)                    return kind + "s konsolidiert";
    if (! clips.added.empty() && clips.removed.empty())                         return kind + utf8 (" eingefügt");
    if (clips.added.empty() && ! clips.removed.empty())                         return kind + utf8 (" gelöscht");
    if (clips.added.empty() && ! clips.changed.empty())                         return describe (*clips.changed.front().first, *clips.changed.front().second);

    return kind + "s bearbeitet";
}

juce::String describe (const Instrument& a, const Instrument& b)
{
    if (a.type != b.type)
        return "Instrument";

    if (a.pads != b.pads)
    {
        std::vector<size_t> changed;

        for (size_t i = 0; i < juce::jmin (a.pads.size(), b.pads.size()); ++i)
            if (a.pads[i] != b.pads[i])
                changed.push_back (i);

        if (changed.size() != 1 || a.pads.size() != b.pads.size())
            return "Drum-Kit";

        const auto &x = a.pads[changed.front()], &y = b.pads[changed.front()];
        const auto name = y.name + " ";

        if (x.builtIn != y.builtIn || x.file != y.file)     return name + "Sound";
        if (x.mute != y.mute)                               return name + onOff ("stumm", y.mute);
        if (x.solo != y.solo)                               return name + onOff ("solo", y.solo);
        if (differ (x.volume, y.volume))                    return name + decibels (y.volume);
        if (differ (x.tune, y.tune))                        return name + utf8 ("Tonhöhe");
        if (differ (x.pan, y.pan))                          return name + "Pan";

        return name + "bearbeitet";
    }

    if (a.synth != b.synth)
    {
        const SynthPatch::Parameter* only = nullptr;
        int changed = 0;

        for (const auto& p : SynthPatch::getParameters())
            if (differ (a.synth.*p.value, b.synth.*p.value))
            {
                only = &p;
                ++changed;
            }

        return changed == 1 ? "Synth " + utf8 (only->label) : juce::String ("Synth-Sound");
    }

    return "Sampler";
}

juce::String describe (const Track& a, const Track& b)
{
    if (a.name != b.name && a.instrument == b.instrument)   return "umbenannt, vorher " + a.name;
    if (a.takes.size() < b.takes.size())                    return "Aufnahme";
    if (a.clips != b.clips)                                 return describe (a.clips, b.clips, "Clip");
    if (a.takes != b.takes)                                 return "Takes";
    if (a.instrument != b.instrument)                       return describe (a.instrument, b.instrument);
    if (a.noteClips != b.noteClips)                         return describe (a.noteClips, b.noteClips, "Pattern");
    if (a.variants != b.variants)                           return "Pattern-Varianten";

    if (a.inserts != b.inserts)
    {
        const Difference<Insert> plugins (a.inserts, b.inserts);

        if (! plugins.added.empty())                        return plugins.added.front()->name + utf8 (" hinzugefügt");
        if (! plugins.removed.empty())                      return plugins.removed.front()->name + " entfernt";
        if (plugins.changed.empty())                        return "Plugin-Reihenfolge";

        const auto &x = *plugins.changed.front().first, &y = *plugins.changed.front().second;

        if (x.bypass != y.bypass)                           return y.name + onOff (" Bypass", y.bypass);
        if (x.sidechain != y.sidechain)                     return y.name + " Sidechain";
        if (x.automation != y.automation)                   return "Automation " + y.name;
        if (x.controls != y.controls)                       return "MIDI-Zuweisung " + y.name;

        return y.name;
    }

    if (differ (a.volume, b.volume) && differ (a.pan, b.pan)) return "Pegel und Pan";
    if (differ (a.volume, b.volume))                        return "Pegel " + decibels (b.volume);
    if (differ (a.pan, b.pan))                              return "Pan";
    if (a.mute != b.mute)                                   return onOff ("Stumm", b.mute);
    if (a.solo != b.solo)                                   return onOff ("Solo", b.solo);

    if (a.sends != b.sends)
    {
        const bool sameLevels = std::equal (a.sends.begin(), a.sends.end(), b.sends.begin(), b.sends.end(), [] (const Send& x, const Send& y) { return x.target == y.target && ! differ (x.level, y.level); });
        const bool sameKinds = std::equal (a.sends.begin(), a.sends.end(), b.sends.begin(), b.sends.end(), [] (const Send& x, const Send& y) { return x.target == y.target && x.preFader == y.preFader; });
        return ! sameKinds && sameLevels ? "Send Pre/Post-Fader" : sameLevels ? "Automation Send" : "Send";
    }

    if (a.volumeCurve != b.volumeCurve)                     return "Automation Pegel";
    if (a.panCurve != b.panCurve)                           return "Automation Pan";
    if (a.wheels != b.wheels)                               return a.wheels[bendWheel] != b.wheels[bendWheel] ? "Pitchbend" : a.wheels[modulationWheel] != b.wheels[modulationWheel] ? "Modulation" : "Aftertouch";
    if (differ (a.pocket, b.pocket) || a.drumPocket != b.drumPocket) return "Groove";
    if (a.output != b.output)                               return "Ausgang";
    if (a.pads != b.pads)                                   return "Pads zugeordnet";
    if (a.inputLeft != b.inputLeft || a.inputRight != b.inputRight) return "Eingang";
    if (a.armed != b.armed)                                 return onOff ("Aufnahmebereit", b.armed);
    if (a.colour != b.colour)                               return "Farbe";
    if (a.height != b.height)                               return utf8 ("Spurhöhe");
    if (a.folded != b.folded)                               return b.folded ? "eingeklappt" : "ausgeklappt";
    if (a.frozen != b.frozen)                               return b.isFrozen() ? "eingefroren" : "aufgetaut";

    return {};
}

juce::String describeSections (const Song& before, const Song& after)
{
    const Difference<Section> parts (before.sections, after.sections);

    if (! parts.added.empty() && parts.removed.empty())     return utf8 ("Songteil hinzugefügt: ") + parts.added.front()->name;
    if (parts.added.empty() && ! parts.removed.empty())     return "Songteil entfernt: " + parts.removed.front()->name;

    // Parts that stand alone from now on are what comes of another change.
    const auto change = std::find_if (parts.changed.begin(), parts.changed.end(), [] (const auto& c) { auto x = *c.first; x.link = c.second->link; return ! (x == *c.second); });

    if (change == parts.changed.end())
        return {};

    return change->first->name != change->second->name ? "Songteil umbenannt: " + change->second->name : juce::String ("Songteile verschoben");
}
}

juce::String describeChange (const Song& before, const Song& after)
{
    // What reaches far comes first, because it takes clips on many tracks along.
    if (const auto text = describeSections (before, after); text.isNotEmpty())
        return text;

    if (static_cast<const BeatMap&> (before) != after)
    {
        if (before.beatsPerBar != after.beatsPerBar || before.metres != after.metres)
            return "Taktart";

        return after.tempos.empty() ? "Tempo " + juce::String (after.bpm, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".").replaceCharacter ('.', ',') + " BPM" : juce::String ("Tempoverlauf");
    }

    const auto getMixName = [] (size_t index) { return "Mix " + juce::String::charToString ((juce::juce_wchar) ('A' + (int) index)); };

    if (before.mix != after.mix)
        return getMixName ((size_t) after.mix);

    for (size_t i = 0; i < after.mixes.size(); ++i)
        if (before.mixes[i].id != after.mixes[i].id || before.mixes[i].used != after.mixes[i].used)
            if ((int) i != after.mix)
                return getMixName (i) + (after.mixes[i].used ? utf8 (" überschrieben") : utf8 (" gelöscht"));

    std::vector<const Track*> added, removed;

    for (const auto& track : after.tracks)
        if (before.findTrack (track.id) == nullptr)
            added.push_back (&track);

    for (const auto& track : before.tracks)
        if (after.findTrack (track.id) == nullptr)
            removed.push_back (&track);

    if (! added.empty())
        return (added.size() == 1 ? utf8 ("Spur hinzugefügt: ") : juce::String ((int) added.size()) + utf8 (" Spuren hinzugefügt: ")) + added.front()->name;

    if (! removed.empty())
        return (removed.size() == 1 ? juce::String ("Spur entfernt: ") : juce::String ((int) removed.size()) + " Spuren entfernt: ") + removed.front()->name;

    juce::StringArray names, texts;

    after.forEachChannel ([&] (const Track& track)
    {
        const auto* old = track.id == Song::masterID ? &before.master : before.findTrack (track.id);

        if (const auto text = old != nullptr ? describe (*old, track) : juce::String(); text.isNotEmpty())
        {
            names.add (track.name);
            texts.add (text);
        }
    });

    if (names.size() == 1)
        return names[0] + ": " + texts[0];

    if (names.size() > 1)
    {
        const auto number = juce::String (names.size()) + " Spuren";
        texts.removeDuplicates (false);
        return texts.size() == 1 ? number + ": " + texts[0] : number + " bearbeitet";
    }

    if (! std::equal (before.tracks.begin(), before.tracks.end(), after.tracks.begin(), after.tracks.end(), [] (const Track& a, const Track& b) { return a.id == b.id; }))
        return "Spuren sortiert";

    if (before.markers.size() != after.markers.size())                              return after.markers.size() > before.markers.size() ? "Marker gesetzt" : "Marker entfernt";
    if (before.markers != after.markers)                                            return utf8 ("Marker geändert");
    if (before.lyrics != after.lyrics)                                              return "Lyrics";
    if (before.scaleRoot != after.scaleRoot || before.scale != after.scale)         return "Tonart";
    if (before.loop != after.loop)                                                  return onOff ("Loop", after.loop);
    if (before.punch != after.punch)                                                return onOff ("Punch", after.punch);
    if (differ (before.punchIn, after.punchIn) || differ (before.punchOut, after.punchOut)) return "Bereich markiert";
    if (before.autoCrossfade != after.autoCrossfade)                                return onOff ("Automatische Crossfades", after.autoCrossfade);
    if (before.reference != after.reference || differ (before.referenceStart, after.referenceStart)
         || before.referenceMatched != after.referenceMatched)                      return "Referenztrack";
    if (before.sections != after.sections)                                          return utf8 ("Songteile verknüpft");

    return utf8 ("Änderung");
}
