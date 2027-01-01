#include "RecordedInstruments.h"
#include "InstrumentData.h"

#include <algorithm>

const std::vector<RecordedInstrument>& RecordedInstrument::getAll()
{
    static const std::vector<RecordedInstrument> all
    {
        { "Upright Piano",    "Keys",    0.25f, false, 60 },
        { "Harp",             "Strings", 1.5f,  false, 60 },
        { "Harpsichord",      "Keys",    0.12f, false, 60 },
        { "Tubular Bells",    "Bells",   2.5f,  false, 65 },
        { "Cello Section",    "Strings", 0.35f, true,  48 },
        { "Cello Short",      "Strings", 0.3f,  false, 48 },
        { "Viola Section",    "Strings", 0.35f, true,  60 },
        { "Violin Tremolo",   "Strings", 0.35f, true,  67 },
        { "Double Bass Pizz",     "Bass",       0.20f, false, 36 },
        { "Pipe Organ",           "Keys",       0.25f, true,  60 },
        // Studio Instrument Library expansion (indices 10..30, CC0 1.0 from VSCO-2-CE / VCSL)
        { "Grand Piano",          "Keyboards",  0.35f, false, 60 },
        { "Violin Solo",          "Strings",    0.30f, true,  69 },
        { "Double Bass",          "Bass",       0.30f, true,  40 },
        { "String Ensemble",      "Strings",    0.45f, true,  67 },
        { "Strings Legato",       "Strings",    0.50f, true,  45 },
        { "Trumpet",              "Brass",      0.25f, true,  69 },
        { "Trombone",             "Brass",      0.30f, true,  48 },
        { "French Horn",          "Brass",      0.40f, true,  50 },
        { "Tuba",                 "Brass",      0.35f, false, 41 },
        { "Flute",                "Woodwinds",  0.25f, true,  72 },
        { "Clarinet",             "Woodwinds",  0.25f, true,  65 },
        { "Oboe",                 "Woodwinds",  0.22f, true,  69 },
        { "Bassoon",              "Woodwinds",  0.25f, true,  48 },
        { "Saxophone",            "Woodwinds",  0.25f, true,  60 },
        { "Marimba",              "Mallets",    0.60f, false, 60 },
        { "Vibraphone",           "Mallets",    1.40f, false, 65 },
        { "Xylophone",            "Mallets",    0.40f, false, 72 },
        { "Glockenspiel",         "Mallets",    1.60f, false, 84 },
        { "Timpani",              "Orchestral", 1.20f, false, 45 },
        { "Orchestral Percussion","Orchestral", 1.00f, false, 45 },
        { "Kalimba",              "World",      0.90f, false, 64 }
    };
    return all;
}

const RecordedInstrument* RecordedInstrument::find (int builtIn)
{
    const int index = builtIn - Instrument::firstRecorded;
    return index >= 0 && index < (int) getAll().size() ? &getAll()[(size_t) index] : nullptr;
}

Instrument RecordedInstrument::make (int index)
{
    Instrument result;
    result.type = Instrument::Type::sampler;
    result.sampler.builtIn = Instrument::firstRecorded + index;
    result.sampler.release = getAll()[(size_t) index].release;
    return result;
}

const std::vector<int>& RecordedInstrument::getKeys (int index)
{
    static const auto keys = []
    {
        std::vector<std::vector<int>> found (getAll().size());

        for (int i = 0; i < InstrumentData::namedResourceListSize; ++i)
        {
            const auto file = juce::String (InstrumentData::originalFilenames[i]).upToLastOccurrenceOf (".", false, false);

            for (size_t instrument = 0; instrument < found.size(); ++instrument)
                if (file.upToLastOccurrenceOf (" ", false, false) == getAll()[instrument].name)
                    found[instrument].push_back (file.fromLastOccurrenceOf (" ", false, false).getIntValue());
        }

        for (auto& list : found)
            std::sort (list.begin(), list.end());

        return found;
    }();
    return keys[(size_t) index];
}

std::unique_ptr<juce::InputStream> RecordedInstrument::open (int index, int key)
{
    const auto file = juce::String (getAll()[(size_t) index].name) + " " + juce::String (key) + ".flac";

    for (int i = 0; i < InstrumentData::namedResourceListSize; ++i)
        if (file == InstrumentData::originalFilenames[i])
        {
            int size = 0;

            if (const auto* data = InstrumentData::getNamedResource (InstrumentData::namedResourceList[i], size))
                return std::make_unique<juce::MemoryInputStream> (data, (size_t) size, false);
        }

    return nullptr;
}
