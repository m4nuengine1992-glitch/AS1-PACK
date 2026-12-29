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

// OBSIDIAN STUDIO: dark chrome, teal for the primary actions, violet as the second colour.
// Track colours stay on the tracks, their clips and the notes. Record red is for recording and clipping.
namespace Colours
{
const juce::Colour background { 0xff101217 }, panel { 0xff1B1F27 }, raised { 0xff252B35 },
                   lane { 0xff141820 }, laneSelected { 0xff1C2430 },
                   line { 0xff2C3340 }, text { 0xffF2F4F8 }, dim { 0xff929BAA }, key { 0xff252B35 }, outline { 0xff3A4352 },
                   clip { 0xff24343A }, clipSelected { 0xff2A4A48 }, wave { 0xff00D4C7 },
                   wine { 0xffb03a58 }, berry { 0xff9d3f7c }, violet { 0xff8a50aa }, plum { 0xff6a589c }, smoke { 0xff4a78a8 }, slate { 0xff3f8097 },
                   accent { 0xff00D4C7 }, onAccent { 0xff06221F }, red { 0xffFF5263 },
                   warning { 0xffFFB454 }, secondary { 0xff7C6CFF };

// To choose from. Track::colour counts from 1, without one a track has the colour of its kind, see Stage::getTint().
const std::array<std::pair<const char*, juce::Colour>, 8> tracks { { { "Weinrot", wine }, { "Beere", berry }, { "Violett", violet }, { "Pflaume", plum },
    { "Dunkles Weinrot", juce::Colour (0xff7d2f42) }, { "Altrosa", juce::Colour (0xffa8788a) }, { "Rauchblau", juce::Colour (0xff566a86) }, { "Stahl", juce::Colour (0xff7f8a90) } } };

inline juce::Colour forTrack (int colour)       { return colour > 0 ? tracks[(size_t) juce::jlimit (1, 8, colour) - 1].second : juce::Colours::transparentBlack; }

/** A surface that belongs to something with a colour. */
inline juce::Colour tinted (juce::Colour surface, juce::Colour tint, float amount)     { return surface.interpolatedWith (tint, amount); }

/** The body of a clip, dark enough for what is drawn on it. */
inline juce::Colour clipBody (juce::Colour tint, bool isSelected)       { return isSelected ? tint.interpolatedWith (juce::Colours::white, 0.12f) : tint.interpolatedWith (lane, 0.42f); }

/** Waves and notes on it. */
inline juce::Colour clipContent (juce::Colour tint)                     { return tint.interpolatedWith (juce::Colours::white, 0.74f); }
}

/** Empty workspace and unused arrangement lanes: same stripe rhythm and grid as the tracks. */
inline void paintTrackSurface (juce::Graphics& g, juce::Rectangle<int> area, int originY = 0, int originX = 0, bool withGrid = true)
{
    constexpr int laneH = 78;
    constexpr int grid = 80;

    if (area.isEmpty())
        return;

    g.setColour (Colours::lane);
    g.fillRect (area);

    const int y0 = area.getY(), y1 = area.getBottom();

    for (int y = originY + ((y0 - originY) >= 0 ? ((y0 - originY) / laneH) * laneH : -laneH); y < y1; y += laneH)
    {
        const int row = (y - originY) / laneH;
        const int top = juce::jmax (y, y0);
        const int bottom = juce::jmin (y + laneH, y1);

        if (bottom <= top)
            continue;

        g.setColour (((row % 2) + 2) % 2 == 1 ? Colours::laneSelected : Colours::lane);
        const int stripeBottom = juce::jmin (bottom, y + laneH - 1);
        if (stripeBottom > top)
            g.fillRect (area.getX(), top, area.getWidth(), stripeBottom - top);

        if (y + laneH - 1 >= y0 && y + laneH - 1 < y1)
        {
            g.setColour (Colours::line);
            g.fillRect (area.getX(), y + laneH - 1, area.getWidth(), 1);
        }
    }

    if (! withGrid)
        return;

    g.setColour (Colours::line.withAlpha (0.35f));
    const int x0 = area.getX(), x1 = area.getRight();

    for (int x = originX + ((x0 - originX) >= 0 ? ((x0 - originX) / grid) * grid : -grid); x < x1; x += grid)
        if (x >= x0)
            g.fillRect (x, area.getY(), 1, area.getHeight());
}

/** A level bar. Falls back slowly so short peaks stay visible. */
struct LevelMeter
{
    std::array<float, 2> levels {};

    void update (float left, float right) noexcept;
    void paint (juce::Graphics&, juce::Rectangle<int>, juce::Colour = Colours::wave) const;
};

/** What a kind of instrument is called on its track and its window. */
juce::String getKindName (Instrument::Type);

/** Ways to give the pads of a drum track channels of their own in the mixer. */
juce::PopupMenu getPadChannelMenu (Session&, juce::int64 drumID);

/** Name, mixer and input of one track. Below that, a row for each take if they are shown. */
class TrackHeader final : public juce::Component, public juce::TooltipClient
{
public:
    static constexpr int usualHeight = 78, audioHeight = 140, smallest = 44, highest = 600, takeHeight = 30;

    /** Without the takes. Every track uses the same height. */
    static int getMainHeight (const Track&);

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

    juce::int64 getTrackID() const noexcept     { return trackID; }
    void refresh (bool isSelected);

    /** Only what a mixer channel does not have: name, takes and input. */
    void setPlain (bool);
    void setAutomationShown (bool shown)        { automation.setToggleState (shown, juce::dontSendNotification); }
    void setInstrumentShown (bool shown)        { input.setToggleState (shown, juce::dontSendNotification); }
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
    int getMainHeight() const;
    void editTrack (const std::function<void (Track&)>&, const juce::String& mergeKey);
    void showInputMenu();
    void showTrackMenu();
    void editTakes (const std::function<void (Track&, Song&)>&);
    juce::Rectangle<int> getTakeArea (int index) const  { return { 0, getMainHeight() + index * takeHeight, getWidth(), takeHeight }; }

    Session& session;
    PlaybackEngine& engine;
    const juce::int64 trackID;
    static constexpr int grip = 13;                 // to drag it by, in front of the name
    static constexpr int indent = 14;               // of tracks in a group
    int colour = 0;
    juce::Colour tint { Colours::outline };         // that colour, or the one for its kind
    bool isGroup = false, folded = false, dragging = false, gripLit = false;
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
    int renamedTake = -1;
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Slider pan { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    LevelMeter meter;
    juce::Rectangle<int> meterArea, gripArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TrackHeader)
};
