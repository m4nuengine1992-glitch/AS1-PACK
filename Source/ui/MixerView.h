#pragma once

#include "PluginRack.h"

/** The menus of a plugin on a track and of the button for a new one, wherever they are shown. */
void showInsertMenu (juce::Component& parent, Session&, PlaybackEngine&, PluginRack&, juce::int64 trackID, juce::int64 insertID);
void showPluginMenu (juce::Component& button, PluginRack&, juce::int64 trackID);

/** Bypass on or off. */
void switchInsert (Session&, PluginRack&, juce::int64 trackID, juce::int64 insertID);

/** A button with the plugins of a channel in its menu. */
std::unique_ptr<InsertStrip> makeInsertStrip (Session&, PlaybackEngine&, PluginRack&, juce::int64 trackID);

/** All channels next to each other: plugins, sends, output, pan and fader.
    The sends of the selected channel are a component of their own. */
class MixerView final : public juce::Component,
                        private juce::ChangeListener
{
public:
    MixerView (Session&, PlaybackEngine&, PluginRack&);
    ~MixerView() override;

    std::function<void (juce::int64 trackID)> onSelect;
    std::function<void (juce::int64 trackID, juce::Component& button)> onAutomation;

    void setSelectedTrack (juce::int64);

    /** Sends and output of the selected channel, to be placed by the owner of this. */
    juce::Component& getSlots();

    /** With its plugins as well, for when the channels are not in sight. */
    void setSlotsShowPlugins (bool);

    /** Call regularly. */
    void update();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Channel;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refresh();
    void select (juce::int64 trackID);
    void refreshSlots();

    Session& session;
    PlaybackEngine& engine;
    PluginRack& rack;
    juce::Component strip;
    MouseViewport viewport;
    std::vector<std::unique_ptr<Channel>> channels;     // like the tracks
    std::unique_ptr<Channel> master;                    // always in sight on the right
    std::unique_ptr<Channel> slots;                     // of the selected channel
    juce::int64 selected = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerView)
};
