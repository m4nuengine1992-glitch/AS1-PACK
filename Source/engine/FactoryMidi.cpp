#include "FactoryMidi.h"

const std::vector<FactoryMidi>& FactoryMidi::getAll()
{
    // The patterns of 0.57.0 were taken out again. New ones go here.
    static const std::vector<FactoryMidi> all;
    return all;
}
