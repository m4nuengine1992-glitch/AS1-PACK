#pragma once

#include "PluginRack.h"

/** All channels next to each other: plugins, sends, output, pan and fader. */
class MixerView final : public juce::Component,
                        private juce::ChangeListener
{
public:
    MixerView (Session&, PlaybackEngine&, PluginRack&);
    ~MixerView() override;

    std::function<void (juce::int64 trackID)> onSelect;
    std::function<void (juce::int64 trackID, juce::Component& button)> onAutomation;

    void setSelectedTrack (juce::int64);

    /** Call regularly. */
    void update();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Channel;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refresh();

    Session& session;
    PlaybackEngine& engine;
    PluginRack& rack;
    juce::Component strip;
    juce::Viewport viewport;
    std::vector<std::unique_ptr<Channel>> channels;     // like the tracks
    std::unique_ptr<Channel> master;                    // always in sight on the right
    juce::int64 selected = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerView)
};
