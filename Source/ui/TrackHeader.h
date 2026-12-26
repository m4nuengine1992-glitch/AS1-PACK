#pragma once

#include "Session.h"

#include <juce_audio_utils/juce_audio_utils.h>

/** Scrolls with the mouse only. The arrows and Home are shortcuts. */
struct MouseViewport final : public juce::Viewport
{
    bool keyPressed (const juce::KeyPress&) override    { return false; }
};

/** Says what a component on screen stands for, so that a MIDI controller can be linked to it. See ControlSurface for the names.
    Channels count from the first track here, without the bank. */
void setControlTarget (juce::Component&, const juce::String& target);

inline juce::String utf8 (const char* text)     { return juce::String::fromUTF8 (text); }

// Gunmetal like the V0K4LZ faceplate. Controls are steel, without any colour. Only notes have one, between
// wine red and plum and half transparent. Bright red is for recording and clipping only.
namespace Colours
{
const juce::Colour background { 0xff2b3237 }, panel { 0xff384046 }, lane { 0xff20262a }, laneSelected { 0xff2b3237 },
                   line { 0xff454e54 }, text { 0xffe2e6e8 }, dim { 0xffa6aeb3 }, key { 0xff49535a }, outline { 0xff717c83 },
                   clip { 0xff566168 }, clipSelected { 0xff778590 }, wave { 0xffc3ced3 },
                   wine { 0xffb03a58 }, berry { 0xff9d3f7c }, violet { 0xff8a50aa }, plum { 0xff6a589c },
                   accent { 0xffb0babf }, onAccent { 0xff14181a }, red { 0xffd92f35 };

// For narrow stripes only. Track::colour counts from 1.
const std::array<std::pair<const char*, juce::Colour>, 8> tracks { { { "Weinrot", wine }, { "Beere", berry }, { "Violett", violet }, { "Pflaume", plum },
    { "Dunkles Weinrot", juce::Colour (0xff7d2f42) }, { "Altrosa", juce::Colour (0xffa8788a) }, { "Rauchblau", juce::Colour (0xff566a86) }, { "Stahl", juce::Colour (0xff7f8a90) } } };

inline juce::Colour forTrack (int colour)       { return colour > 0 ? tracks[(size_t) juce::jlimit (1, 8, colour) - 1].second : juce::Colours::transparentBlack; }
}

/** A level bar. Falls back slowly so short peaks stay visible. */
struct LevelMeter
{
    std::array<float, 2> levels {};

    void update (float left, float right) noexcept;
    void paint (juce::Graphics&, juce::Rectangle<int>) const;

    /** Two rows of lamps behind glass. */
    void paintLamps (juce::Graphics&, juce::Rectangle<int>) const;
};

/** A metal cap in a slot, lying or upright. Without `metal` it is a slider like all others. */
struct MetalFader final : public juce::Slider
{
    MetalFader() : Slider (LinearHorizontal, NoTextBox) {}
    void paint (juce::Graphics&) override;
    bool metal = false;
};

/** Switches of a channel: raised, and pressed in with a light while they are on. */
struct SwitchLook final : public juce::LookAndFeel_V4
{
    SwitchLook();
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool isOver, bool isDown) override;
    int getSliderThumbRadius (juce::Slider&) override;
};

/** What a kind of instrument is called on its track and its window. */
juce::String getKindName (Instrument::Type);

/** Ways to give the pads of a drum track channels of their own in the mixer. */
juce::PopupMenu getPadChannelMenu (Session&, juce::int64 drumID);

/** The plugins of one channel, for its header. */
class InsertStrip : public juce::Component
{
public:
    virtual void refresh() = 0;
};

/** Name, mixer and input of one track. Below that, a row for each take if they are shown. */
class TrackHeader final : public juce::Component, public juce::TooltipClient
{
public:
    static constexpr int usualHeight = 78, audioHeight = 140, channelHeight = 100, smallest = 44, highest = 600, takeHeight = 30;

    /** Without the takes. Audio gets more room than patterns, unless the user has chosen something else. With a channel in the
        header it gets as much as that needs. */
    static int getMainHeight (const Track&, bool withChannel = false);

    /** This track, or all of its kind. 0: back to the usual height. */
    void setTrackHeight (int height, bool all);

    TrackHeader (Session&, PlaybackEngine&, juce::int64 trackID);

    std::function<void()> onSelect;
    std::function<void (juce::Component& button)> onAutomation;
    std::function<void()> onTakes;
    std::function<void()> onDelete;                     // the button for it
    std::function<void()> onInstrument;                 // to be shown
    std::function<void (juce::PopupMenu&)> addInstrumentsTo;    // for a track that can take one

    /** While the header is dragged up or down, and when it is let go. */
    std::function<void (const juce::MouseEvent&)> onDrag;
    std::function<void()> onDrop;
    std::function<void (juce::int64)> onMade;       // a copy
    std::function<void (const std::set<juce::int64>&)> onFreeze;
    std::function<void (juce::PopupMenu&)> addPresetsTo;
    std::function<juce::StringArray()> getInputNames;

    /** The plugins of the track, shown while the header is wide. */
    void setStrip (std::unique_ptr<InsertStrip>);

    static constexpr int wideWidth = 540;

    juce::int64 getTrackID() const noexcept     { return trackID; }
    void refresh (bool isSelected);

    /** Only what a mixer channel does not have: name, takes and input. */
    void setPlain (bool);
    void setAutomationShown (bool shown)        { automation.setToggleState (shown, juce::dontSendNotification); }
    void setTakesShown (bool shown)             { takes.setToggleState (shown, juce::dontSendNotification); }
    void updateMeters();

    /** Lets a take play, all of it or only in a time range. */
    void useTake (int index, double from = 0.0, double to = 1.0e9);
    void showTakeMenu (int index, juce::int64 pieceID = 0);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    juce::String getTooltip() override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    bool isWide() const         { return strip != nullptr && ! plain && getWidth() >= wideWidth; }
    void placeWide();
    int getMainHeight() const;
    bool isOnEdge (const juce::MouseEvent&) const;
    void editTrack (const std::function<void (Track&)>&, const juce::String& mergeKey);
    void showInputMenu();
    void showTrackMenu();
    void editTakes (const std::function<void (Track&, Song&)>&);
    juce::Rectangle<int> getTakeArea (int index) const  { return { 0, getMainHeight() + index * takeHeight, getWidth(), takeHeight }; }

    juce::SharedResourcePointer<SwitchLook> look;   // outlives the buttons
    Session& session;
    PlaybackEngine& engine;
    const juce::int64 trackID;
    static constexpr int grip = 13;                 // to drag it by, in front of the name
    static constexpr int indent = 14;               // of tracks in a group
    int colour = 0;
    bool isGroup = false, folded = false, dragging = false, gripLit = false, resizing = false;
    int heightBefore = 0;
    int level = 0;      // how deep it lies in groups and drum tracks
    bool plain = false, selected = false, automatedVolume = false, automatedPan = false;

    /** The little triangle of a group. */
    struct FoldButton final : public juce::Button
    {
        FoldButton() : Button ({}) {}
        void paintButton (juce::Graphics&, bool isOver, bool isDown) override;
    };

    FoldButton fold;
    juce::Label name;
    juce::TextButton mute { "M" }, solo { "S" }, arm { "R" }, automation { "A" }, takes, input, remove;
    juce::Label takeName;   // only there while it is being edited
    std::unique_ptr<InsertStrip> strip;
    juce::Label decibels;
    int renamedTake = -1;
    MetalFader volume, pan;
    LevelMeter meter;
    juce::Rectangle<int> meterArea, gripArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TrackHeader)
};
