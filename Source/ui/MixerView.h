#pragma once

#include "PluginRack.h"

/** The menus of a plugin on a track and of the button for a new one, wherever they are shown. */
void showInsertMenu (juce::Component& parent, Session&, PlaybackEngine&, PluginRack&, juce::int64 trackID, juce::int64 insertID);
void showPluginMenu (juce::Component& button, PluginRack&, juce::int64 trackID);

/** Bypass on or off. */
void switchInsert (Session&, PluginRack&, juce::int64 trackID, juce::int64 insertID);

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
    class DeskStrip;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refresh();
    void select (juce::int64 trackID);

    Session& session;
    PlaybackEngine& engine;
    PluginRack& rack;
    std::unique_ptr<DeskStrip> strip;
    MouseViewport viewport;
    std::vector<std::unique_ptr<Channel>> channels;     // like the tracks
    std::unique_ptr<Channel> master;                    // always in sight on the right
    juce::int64 selected = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerView)
};
