#include "OneShots.h"
#include "OneShotData.h"

const std::vector<OneShot>& OneShot::getAll()
{
    static const std::vector<OneShot> all
    {
        { "Kick 01 Punch",       "Kicks",    60, false }, { "Kick 02 Heavy",       "Kicks",    60, false }, { "Kick 03 Tight",       "Kicks",    60, false },
        { "Kick 04 Deep",        "Kicks",    60, false }, { "Kick 05 Crunch",      "Kicks",    60, false },
        { "Snare 01 Crack",      "Snares",   60, false }, { "Snare 02 Fat",        "Snares",   60, false }, { "Snare 03 Rim",        "Snares",   60, false },
        { "Snare 04 Crunch",     "Snares",   60, false }, { "Clap 01 Tight",       "Claps",    60, false }, { "Clap 02 Long",        "Claps",    60, false },
        { "Closed Hat 01 Sharp", "Hi-Hats",  60, false }, { "Closed Hat 02 Tick",  "Hi-Hats",  60, false }, { "Closed Hat 03 Metal", "Hi-Hats",  60, false },
        { "Closed Hat 04 Crisp", "Hi-Hats",  60, false }, { "Closed Hat 05 Crunch", "Hi-Hats", 60, false }, { "Open Hat 01 Sharp",   "Hi-Hats",  60, false },
        { "Open Hat 02 Metal",   "Hi-Hats",  60, false },
        { "808 01 Punch C",      "808",      24, true },  { "808 02 Distorted C",  "808",      24, true },  { "808 03 Short C",      "808",      24, true },
        { "808 04 Crunch C",     "808",      24, true },
        { "Dusty Stab Cm",       "Synths",   48, true },  { "Dusty Stab Dim C",    "Synths",   48, true },  { "Dusty Keys C",        "Synths",   48, true },
        { "Dusty Lead C",        "Synths",   48, true },  { "Dusty Reese C",       "Synths",   36, true },  { "Dusty Pad Cm",        "Synths",   48, true },
        { "Dusty Brass C",       "Synths",   36, true },  { "Dusty Pluck C",       "Synths",   48, true }
    };
    jassert ((int) all.size() == Instrument::numOneShots);
    return all;
}

const OneShot* OneShot::find (int builtIn)
{
    const int index = builtIn - Instrument::firstOneShot;
    return index >= 0 && index < (int) getAll().size() ? &getAll()[(size_t) index] : nullptr;
}

Pad OneShot::makePad (int index)
{
    const auto& sound = getAll()[(size_t) index];
    Pad pad;
    pad.name = sound.name;
    pad.builtIn = Instrument::firstOneShot + index;
    const juce::String group (sound.group);
    pad.chokeGroup = group == "Hi-Hats" ? 1 : group == "808" ? 2 : 0;    // as in the kits
    return pad;
}

std::unique_ptr<juce::InputStream> OneShot::open (int index)
{
    const auto file = juce::String (getAll()[(size_t) index].name) + ".wav";

    for (int i = 0; i < OneShotData::namedResourceListSize; ++i)
        if (file == OneShotData::originalFilenames[i])
        {
            int size = 0;

            if (const auto* data = OneShotData::getNamedResource (OneShotData::namedResourceList[i], size))
                return std::make_unique<juce::MemoryInputStream> (data, (size_t) size, false);
        }

    return nullptr;
}
