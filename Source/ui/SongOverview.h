#pragma once

#include "TrackHeader.h"
#include "engine/NoteTools.h"

/** What the strip and the stages for beat, vocals and mix have in common. */
namespace Stage
{
/** The colour of what is on a track: the one it was given, or one for its kind. */
juce::Colour getTint (const Track&);

/** Parts with the same name have the same colour. */
juce::Colour getTint (const Song&, const Section&);

/** The sound of a clip as upright bars, the way it is heard. toX is for seconds on the timeline. */
void paintWave (juce::Graphics&, juce::AudioThumbnail&, const Clip&, juce::Rectangle<int> area, double pixelsPerSecond, double startSeconds);

/** The pattern a stage works on: the chosen one if it lies on this track, otherwise the one at this beat. 0: none. */
juce::int64 findPattern (const Track&, juce::int64 chosenClip, double beat);

/** An empty pattern around a beat. It is a bar long and repeats until the end of the part of the song. */
juce::int64 addPattern (Session&, juce::int64 trackID, double beat);

/** One with a menu on a right click. */
struct MenuButton final : juce::TextButton
{
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu())
            TextButton::mouseDown (e);
        else if (onMenu)
            onMenu();
    }

    std::function<void()> onMenu;
};

/** Opens a menu. */
struct ArrowButton final : juce::TextButton
{
    void paintButton (juce::Graphics&, bool isOver, bool isDown) override;
};

void setUp (juce::Button&, const juce::String& text, const juce::String& tooltip, std::function<void()> action);
}

/** The whole song on a narrow strip below the stages, with its parts on top. A click jumps there and opens what was hit. */
class SongOverview final : public juce::Component,
                           public juce::SettableTooltipClient,
                           private juce::ChangeListener
{
public:
    SongOverview (Session&, PlaybackEngine&);
    ~SongOverview() override;

    std::function<juce::AudioThumbnail& (const juce::File&)> getThumbnail;
    std::function<void (juce::int64 trackID, juce::int64 clipID, double seconds)> onOpen;
    std::function<void (double seconds)> onSeek;

    void setSelectedTrack (juce::int64);

    /** Call regularly: moves the playhead. */
    void update();

    /** A waveform has come in. */
    void refresh()                              { picture.repaint(); }
    int getIdealHeight() const;

    void resized() override;
    void paintOverChildren (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    static constexpr int nameWidth = 104, headHeight = 26, wantedRow = 24, gap = 3;

    /** Drawn once and kept, the playhead goes over it. */
    struct Picture final : public juce::Component
    {
        explicit Picture (SongOverview& o) : owner (o)
        {
            setBufferedToImage (true);
            setInterceptsMouseClicks (false, false);
        }

        void paint (juce::Graphics& g) override     { owner.paintSong (g); }

        SongOverview& owner;
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void paintSong (juce::Graphics&);
    std::vector<const Track*> getRows() const;
    double getSongLength() const;               // seconds
    double findSongLength() const;
    mutable double knownLength = 0.0;
    mutable juce::uint32 knownCount = 0;
    int toX (double seconds) const;
    double toTime (int x) const;
    juce::Rectangle<int> getRow (int index, int count) const;

    Session& session;
    PlaybackEngine& engine;
    Picture picture { *this };
    juce::int64 selected = 0;
    int playhead = -1, hoveredRow = -1, litSection = -1;     // litSection: the one the playhead stands in

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SongOverview)
};
