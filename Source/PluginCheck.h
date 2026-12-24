#pragma once

#include "engine/PluginHost.h"

#include <juce_audio_processors/juce_audio_processors.h>

/** Loads the plugins of one VST3 file the way the DAW does, plays them, opens their windows and writes down what happens.
    For "M4NU DAW.exe" --check-plugin <file.vst3> <report.txt> [picture.png]. Every step is written before it starts,
    so the report also tells where a plugin crashed or hung. */
class PluginCheck final  : private juce::Timer
{
public:
    /** Null if the command line is not about that. */
    static std::unique_ptr<PluginCheck> make (const juce::StringArray& arguments, std::function<void()> done);
    ~PluginCheck() override;

private:
    PluginCheck (juce::File plugin, juce::File report, juce::File picture, std::function<void()> done);

    void timerCallback() override;
    void start (const juce::PluginDescription&);
    void play (bool withNote);
    void finish();
    void write (const juce::String&);

    const juce::File report, picture;
    const std::function<void()> done;
    juce::AudioPluginFormatManager formats;
    juce::OwnedArray<juce::PluginDescription> found;
    PluginHost host;
    std::unique_ptr<juce::DocumentWindow> window;
    juce::int64 lastWrite = juce::Time::getMillisecondCounter();
    int next = 0, ticks = 0;
};
