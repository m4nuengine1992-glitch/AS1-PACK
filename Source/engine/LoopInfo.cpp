#include "LoopInfo.h"

#include <array>
#include <vector>

namespace
{
using Category = LoopInfo::Category;

struct Token
{
    juce::String text, lower;
    double bpm = 0.0;           // it says so
    double number = 0.0;        // could be a tempo
    int root = -1;
    bool minor = false;
    bool isPlainLetter = false, isLowerCase = false; // may well be a word
};

bool isMinorWord (const juce::String& lower)    { return lower == "m" || lower == "min" || lower == "minor" || lower == "moll"; }
bool isMajorWord (const juce::String& lower)    { return lower == "maj" || lower == "major" || lower == "dur"; }

void readKey (Token& token)
{
    const auto& text = token.text;
    const auto letter = text[0];
    static constexpr int roots[] { 9, 11, 0, 2, 4, 5, 7, 11 }; // A to H
    const bool upper = letter >= 'A' && letter <= 'H';

    if (! upper && ! (letter >= 'a' && letter <= 'h'))
        return;

    int root = roots[letter - (upper ? 'A' : 'a')], at = 1;
    const bool accidental = text[1] == '#' || (text[1] == 'b' && letter != 'H' && letter != 'h');

    if (accidental)
        root += text[at++] == '#' ? 1 : 11;

    auto rest = text.substring (at);
    const bool chord = rest.containsAnyOf ("0123456789");
    rest = rest.trimCharactersAtEnd ("0123456789"); // Dm7

    if (rest.isEmpty() && (chord || ! upper || letter == 'H'))
        return; // a pad number, or a plain word

    // A capital M is no minor
    const bool isMinor = rest == "m" || (rest.length() > 1 && isMinorWord (rest.toLowerCase()));

    if (rest.isNotEmpty() && ! isMinor && ! isMajorWord (rest.toLowerCase()))
        return;

    token.root = root % 12;
    token.minor = isMinor;
    token.isPlainLetter = rest.isEmpty() && ! accidental;
    token.isLowerCase = ! upper && rest.length() < 3;
}

std::vector<Token> split (const juce::String& name)
{
    std::vector<Token> tokens;
    juce::String word;
    const auto finish = [&]
    {
        if (word.isEmpty())
            return;

        Token token { word, word.toLowerCase() };
        const bool hasDigits = word.containsAnyOf ("0123456789");

        if (const auto rest = token.lower.replace ("bpm", ""); hasDigits && rest.containsOnly ("0123456789") && rest.length() <= 3)
        {
            const double value = rest.getDoubleValue();

            if (rest.length() < token.lower.length())
                token.bpm = value >= 40.0 && value <= 300.0 ? value : 0.0;
            else if (value >= 60.0 && value <= 200.0)
                token.number = value;
        }
        else
        {
            readKey (token);
        }

        tokens.push_back (std::move (token));
        word.clear();
    };

    for (auto p = name.getCharPointer(); ! p.isEmpty();)
    {
        const auto c = p.getAndAdvance();

        if (juce::CharacterFunctions::isLetterOrDigit (c) || c == '#')
            word << juce::String::charToString (c);
        else
            finish();
    }

    finish();

    // "174 BPM", "BPM 174", "A Minor"
    for (size_t i = 0; i < tokens.size(); ++i)
    {
        const auto number = [&] (size_t at) { return at < tokens.size() && tokens[at].lower.containsOnly ("0123456789") ? tokens[at].lower.getDoubleValue() : 0.0; };

        if (tokens[i].lower == "bpm")
            for (const auto value : { i > 0 ? number (i - 1) : 0.0, number (i + 1) })
                if (value >= 40.0 && value <= 300.0 && tokens[i].bpm <= 0.0)
                    tokens[i].bpm = value;

        if (i > 0 && tokens[i - 1].root >= 0 && ! tokens[i - 1].minor && ! tokens[i - 1].isLowerCase && (isMinorWord (tokens[i].lower) || isMajorWord (tokens[i].lower)))
        {
            tokens[i - 1].minor = isMinorWord (tokens[i].lower);
            tokens[i - 1].isPlainLetter = false;
        }
    }

    return tokens;
}

void readTempoAndKey (const std::vector<Token>& tokens, LoopInfo& info)
{
    double bpm = 0.0;

    for (const auto& token : tokens)
        if (bpm <= 0.0)
            bpm = token.bpm;

    // A name alone could be a word, next to a tempo it is a key.
    const Token* key = nullptr;
    int best = 0;

    for (size_t i = 0; i < tokens.size(); ++i)
    {
        const auto& token = tokens[i];

        if (token.root < 0)
            continue;

        const auto isTempo = [&] (size_t at) { return at < tokens.size() && (tokens[at].bpm > 0.0 || tokens[at].number > 0.0); };
        const bool besideTempo = isTempo (i + 1) || (i > 0 && isTempo (i - 1));
        const int score = (token.isPlainLetter || token.isLowerCase ? 0 : 2) + (besideTempo ? 2 : 0)
                        + (token.isPlainLetter && i + 1 == tokens.size() && bpm > 0.0 ? 1 : 0);

        if (score > best)
        {
            best = score;
            key = &token;

            // "155 Dm", or "Dm 155" without the word BPM
            if (bpm <= 0.0 && besideTempo)
                bpm = i > 0 && tokens[i - 1].number > 0.0 ? tokens[i - 1].number : i + 1 < tokens.size() ? tokens[i + 1].number : 0.0;
        }
    }

    if (info.bpm <= 0.0)
        info.bpm = bpm;

    if (info.root < 0 && key != nullptr)
    {
        info.root = key->root;
        info.minor = key->minor;
    }
}

struct Word
{
    const char* text;
    Category category;
    int pad = -1;
};

/** The first one in the list counts, so "808 Kick" is a kick and "Bass Guitar" a bass. */
constexpr Word words[] {
    { "komplett", Category::sets }, { "komplette", Category::sets }, { "fullmix", Category::sets },
    { "vocal", Category::vocals }, { "vocals", Category::vocals }, { "vox", Category::vocals }, { "acapella", Category::vocals }, { "adlib", Category::vocals }, { "adlibs", Category::vocals },
    { "fx", Category::effects }, { "sfx", Category::effects }, { "riser", Category::effects }, { "sweep", Category::effects }, { "downlifter", Category::effects }, { "transition", Category::effects }, { "laser", Category::effects },
    { "kick", Category::drums, 0 }, { "kicks", Category::drums, 0 }, { "bassdrum", Category::drums, 0 },
    { "rim", Category::drums, 1 }, { "rims", Category::drums, 1 }, { "rimshot", Category::drums, 1 },
    { "snare", Category::drums, 2 }, { "snares", Category::drums, 2 }, { "clap", Category::drums, 3 }, { "claps", Category::drums, 3 }, { "snap", Category::drums, 3 },
    { "openhat", Category::drums, 10 }, { "openhats", Category::drums, 10 },
    { "hihat", Category::drums, 6 }, { "hihats", Category::drums, 6 }, { "hat", Category::drums, 6 }, { "hats", Category::drums, 6 }, { "hh", Category::drums, 6 },
    { "tom", Category::drums, 7 }, { "toms", Category::drums, 7 }, { "crash", Category::drums, 13 }, { "ride", Category::drums, 13 }, { "cymbal", Category::drums, 13 },
    { "perc", Category::drums, 1 }, { "percs", Category::drums, 1 }, { "percussion", Category::drums, 1 }, { "clave", Category::drums, 1 }, { "shaker", Category::drums, 8 }, { "cowbell", Category::drums, 11 },
    { "drum", Category::drums }, { "drums", Category::drums }, { "drumloop", Category::drums }, { "break", Category::drums }, { "breaks", Category::drums }, { "breakbeat", Category::drums },
    { "808", Category::bass808 }, { "808s", Category::bass808 },
    { "bass", Category::bass }, { "bassline", Category::bass }, { "reese", Category::bass }, { "sub", Category::bass },
    { "guitar", Category::guitar }, { "guitars", Category::guitar }, { "gitarre", Category::guitar }, { "gtr", Category::guitar },
    { "piano", Category::keys }, { "keys", Category::keys }, { "epiano", Category::keys }, { "rhodes", Category::keys }, { "organ", Category::keys }, { "orgel", Category::keys },
    { "omnichord", Category::keys }, { "wurli", Category::keys }, { "wurlitzer", Category::keys }, { "clavinet", Category::keys }, { "harpsichord", Category::keys }, { "celesta", Category::keys }, { "klavier", Category::keys },
    { "synth", Category::synth }, { "pad", Category::synth }, { "pads", Category::synth }, { "lead", Category::synth }, { "pluck", Category::synth }, { "arp", Category::synth },
    { "strings", Category::synth }, { "streicher", Category::synth }, { "brass", Category::synth }, { "choir", Category::synth }, { "chor", Category::synth },
    { "melody", Category::melody }, { "melodies", Category::melody }, { "melodie", Category::melody }, { "songstarter", Category::melody }, { "flute", Category::melody }, { "bell", Category::melody }, { "bells", Category::melody }, { "glocke", Category::melody },
    { "chord", Category::chords }, { "chords", Category::chords }, { "akkord", Category::chords }, { "akkorde", Category::chords }, { "progression", Category::chords }, { "progressions", Category::chords }, { "triads", Category::chords },
};

void readCategory (const std::vector<Token>& tokens, LoopInfo& info)
{
    // "HiHats" and "GuitarBass" are two words, and "Open Hat" is one thing.
    juce::StringArray parts;

    for (const auto& token : tokens)
    {
        parts.add (token.lower);

        if (const auto plain = token.lower.trimCharactersAtEnd ("0123456789"); plain.isNotEmpty()) // Guitar2
            parts.add (plain);

        int start = 0;

        for (int i = 1; i <= token.text.length(); ++i)
            if (i == token.text.length() || (juce::CharacterFunctions::isUpperCase (token.text[i]) && juce::CharacterFunctions::isLowerCase (token.text[i - 1])))
            {
                if (start > 0 || i < token.text.length())
                    parts.add (token.lower.substring (start, i));

                start = i;
            }
    }

    const auto* hit = [&]() -> const Word*
    {
        for (const auto& word : words)
            for (const auto& part : parts)
                if (part == word.text)
                    return &word;

        return nullptr;
    }();

    if (hit == nullptr)
        return;

    info.category = hit->category;
    info.pad = hit->pad == 6 && (parts.contains ("open") || parts.contains ("offen")) ? 10 : hit->pad;
}
}

LoopInfo LoopInfo::fromPath (const juce::String& path)
{
    auto levels = juce::StringArray::fromTokens (path, "/\\", "");
    levels.removeEmptyStrings();
    LoopInfo info;

    if (levels.isEmpty())
        return info;

    if (auto& name = levels.getReference (levels.size() - 1); name.lastIndexOfChar ('.') > 0)
        name = name.upToLastOccurrenceOf (".", false, false);

    for (int i = levels.size(); --i >= juce::jmax (0, levels.size() - 3);)
    {
        const auto tokens = split (levels[i]);
        readTempoAndKey (tokens, info);

        if (info.category == Category::unknown)
            readCategory (tokens, info);
    }

    return info;
}

const char* LoopInfo::getCategoryName (Category category)
{
    static constexpr std::array<const char*, numCategories> names { "", "Komplett", "Drums", "808", "Bass", "Keys", "Gitarre", "Synth", "Melodie", "Akkorde", "Vocals", "FX" };
    return names[(size_t) category];
}

const char* LoopInfo::getNoteName (int pitchClass)
{
    static constexpr std::array<const char*, 12> names { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "H" };
    return names[(size_t) (((pitchClass % 12) + 12) % 12)];
}

juce::String LoopInfo::getKeyName() const
{
    return root < 0 ? juce::String() : juce::String (getNoteName (root)) + (minor ? "m" : "");
}

juce::String LoopInfo::getText() const
{
    auto text = getKeyName();

    if (bpm > 0.0)
        text << (text.isEmpty() ? "" : "  ") << juce::roundToInt (bpm);

    return text;
}

bool LoopFilter::matches (const LoopInfo& info) const noexcept
{
    if (category.has_value() && info.category != *category)
        return false;

    const bool isDrum = info.category == LoopInfo::Category::drums;

    if (root >= 0 && ! (relatives && isDrum))
    {
        if (info.root < 0)
            return false;

        if (relatives ? LoopInfo::getFamily (info.root, info.minor) != LoopInfo::getFamily (root, minor)
                      : info.root != root || info.minor != minor)
            return false;
    }

    if (highestBpm <= 0.0)
        return true;

    const auto fits = [this] (double bpm) { return bpm > 0.0 && bpm >= lowestBpm && bpm < highestBpm; };
    return fits (info.bpm) || (halfAndDouble && (fits (info.bpm * 2.0) || fits (info.bpm * 0.5)));
}
