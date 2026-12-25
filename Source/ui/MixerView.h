#pragma once

#include "PluginRack.h"

/** The menus of a plugin on a track and of the button for a new one, wherever they are shown. */
void showInsertMenu (juce::Component& parent, Session&, PlaybackEngine&, PluginRack&, juce::int64 trackID, juce::int64 insertID);
void showPluginMenu (juce::Component& button, PluginRack&, juce::int64 trackID);

/** Bypass on or off. */
void switchInsert (Session&, PluginRack&, juce::int64 trackID, juce::int64 insertID);

/** All channels next to each other: plugins, sends, output, pan and fader.
    On a desk the channels are narrow and stand on the left, the plugins and sends of the selected one are on the right,
    and what is between them is free for something else. */
class MixerView final : public juce::Component,
                        private juce::ChangeListener
{
public:
    MixerView (Session&, PlaybackEngine&, PluginRack&);
    ~MixerView() override;

    std::function<void (juce::int64 trackID)> onSelect;
    std::function<void (juce::int64 trackID, juce::Component& button)> onAutomation;

    void setSelectedTrack (juce::int64);

    /** A desk with a free field in the middle, or all channels in full. */
    void setDesk (bool isDesk, bool keepsMiddleFree);

    /** The free field of a desk. */
    juce::Rectangle<int> getMiddle() const      { return middle; }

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
    std::unique_ptr<Channel> slots;                     // of the selected channel, on a desk
    juce::int64 selected = 0;
    bool desk = false, freeMiddle = false, masterSelected = false;
    juce::Rectangle<int> middle;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerView)
};
