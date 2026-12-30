#pragma once

#include "PluginRack.h"

/** The menus of a plugin on a track and of the button for a new one, wherever they are shown. */
void showInsertMenu (juce::Component& parent, Session&, PlaybackEngine&, PluginRack&, juce::int64 trackID, juce::int64 insertID);
void showPluginMenu (juce::Component& button, PluginRack&, juce::int64 trackID);

/** Bypass on or off. */
void switchInsert (Session&, PluginRack&, juce::int64 trackID, juce::int64 insertID);

#include <set>

/** All channels next to each other: plugins, sends, output, pan and fader. */
class MixerView final : public juce::Component,
                        private juce::ChangeListener,
                        private juce::Timer
{
public:
    MixerView (Session&, PlaybackEngine&, PluginRack&);
    ~MixerView() override;

    std::function<void (juce::int64 trackID)> onSelect;
    std::function<void (juce::int64 trackID, juce::Component& button)> onAutomation;

    void setSelectedTrack (juce::int64);
    void setChannelCollapsed (juce::int64 trackID, bool collapsed);
    void showChannelsMenu (juce::Component& target);
    juce::String cycleWidth();
    juce::String currentWidthLabel() const;
    juce::String saveLayout() const;
    void loadLayout (const juce::String& xml);
    std::function<void()> onLayoutChanged;

    /** Call regularly. */
    void update();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    class Channel;
    class DeskStrip;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void refresh();
    void select (juce::int64 trackID);
    int getChannelWidth() const noexcept;

    Session& session;
    PlaybackEngine& engine;
    PluginRack& rack;
    std::unique_ptr<DeskStrip> strip;
    MouseViewport viewport;
    std::vector<std::unique_ptr<Channel>> channels;     // like the tracks
    struct ChannelLayout
    {
        int x = 0, y = 0, width = 104, height = 0;
        bool custom = false;
    };

    std::unique_ptr<Channel> master;                    // always in sight on the right
    std::set<juce::int64> collapsedIds;
    std::map<juce::int64, ChannelLayout> customLayouts;
    int widthMode = 1; // 0=Schmal(116), 1=Normal(152), 2=Breit(188)
    juce::int64 selected = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerView)
};
