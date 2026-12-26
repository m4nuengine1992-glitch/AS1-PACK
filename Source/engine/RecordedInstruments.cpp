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
        { "Double Bass Pizz", "Bass",    0.2f,  false, 36 },
        { "Pipe Organ",       "Keys",    0.25f, true,  60 }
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
