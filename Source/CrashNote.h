#pragma once

#include <juce_core/juce_core.h>

/** If the program goes down because of a plugin, this writes down which one, for the next start. */
namespace CrashNote
{
    /** From now on. The folder has to exist. */
    void watch (const juce::File& folder);

    /** The file of the plugin the last crash happened in, only once. Empty if there was none or it is not known. */
    juce::String take();
}
