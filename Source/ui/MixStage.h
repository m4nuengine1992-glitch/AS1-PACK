#pragma once

#include "MixerView.h"
#include "ReferencePanel.h"
#include "SongOverview.h"

/** The mix as a place: left and right is the pan, near (below) is loud, the ring around a track is its share of the reverb. */
class MixField final : public juce::Component,
                       public juce::SettableTooltipClient
{
public:
    MixField (Session&, PlaybackEngine&);

    std::function<void (juce::int64 trackID)> onSelect;
    std::function<void (juce::int64 trackID, float percent)> onRoom;
    std::function<float (const Track&)> getRoom;            // percent

    void setSelected (juce::int64 trackID)                  { selected = trackID; repaint(); }
    void update();

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    bool isShown (const Track&) const;
    juce::Rectangle<float> getArea() const                  { return getLocalBounds().toFloat().reduced (52.0f, 44.0f); }
    std::pair<float, float> getLevels (const Track&) const; // volume and pan as they are now
    juce::Point<float> getPoint (const Track&) const;       // for its levels
    juce::Point<float> getPlace (const Track&) const;       // where it is drawn
    const Track* findTrackAt (juce::Point<float>) const;
    static constexpr float radius = 32.0f;

    Session& session;
    PlaybackEngine& engine;
    juce::int64 selected = 0, hovered = 0, dragged = 0;
    juce::Point<float> grabbed;
    std::map<juce::int64, float> levels;                    // falls back slowly

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixField)
};

/** Mixing: the field, and everything about the chosen channel next to it. */
class MixStage final : public juce::Component,
                       private juce::ChangeListener
{
public:
    MixStage (Session&, PlaybackEngine&, PluginRack&);
    ~MixStage() override;

    std::function<void (juce::int64 trackID)> onSelect;
    std::function<void (juce::int64 trackID, juce::Component& button)> onAutomation;

    void setSelected (juce::int64 trackID);
    void update();

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override                       { if (! isVisible()) reference.stopListening(); }

private:
    struct PluginRow;

    void changeListenerCallback (juce::ChangeBroadcaster*) override     { refresh(); }
    void refresh();
    void editTrack (const std::function<void (Track&)>&, const juce::String& mergeKey = {});
    float getRoom (const Track&) const;
    void setRoom (juce::int64 trackID, float percent);
    void showMixMenu (int index);
    juce::int64 findReverb() const;                         // the effect track with the reverb, 0: none

    Session& session;
    PlaybackEngine& engine;
    PluginRack& rack;
    juce::int64 trackID = 0;                                // or Song::masterID
    MixField field;
    std::array<Stage::MenuButton, Song::numMixes> mixes;    // A to D
    ReferencePanel reference { session, engine };
    juce::Label mixLabel, name, volumeLabel, panLabel, roomLabel, pluginLabel;
    juce::TextButton mute, solo, automation, master, addPlugin;
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight }, pan { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight },
                 room { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    MouseViewport viewport;
    juce::Component list;
    std::vector<std::unique_ptr<PluginRow>> plugins;
    LevelMeter meter;
    juce::Rectangle<int> meterArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixStage)
};
