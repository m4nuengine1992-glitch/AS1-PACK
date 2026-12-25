#pragma once

#include <juce_core/juce_core.h>

/** Manual and licences, built into the program and shown in the browser of the computer. Both work without a network. */
namespace Manual
{
    /** The page made from the README, only the part about using AS1 PACK. */
    juce::String makePage (const juce::String& readme);

    /** The licences as a page. */
    juce::String makeLicencePage (const juce::String& licences);

    /** Writes the page into the folder and opens it. */
    juce::Result open (const juce::File& folder);
    juce::Result openLicences (const juce::File& folder);
}
