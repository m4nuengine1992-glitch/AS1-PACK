#pragma once

#include "Session.h"

#include <map>

/** Lets the knobs and buttons of MIDI controllers work the song. Message thread, except for take().

    What a knob turns has a name:
      channel/3/volume, pan, send/1, mute, solo, arm, select     the third track from the top, together with the bank
      master/volume, pan, mute
      instrument/cutoff ...                                      the instrument that is shown
      plugin/12/key                                              a parameter of an insert, kept in the project
      transport/play, transport/stop, bank/next, bank/previous
      action/...                                                 anything that can have a key on the computer keyboard
    All but the plugins count for every project.
*/
class ControlSurface final : private juce::AsyncUpdater
{
public:
    ControlSurface (Session&, PlaybackEngine&);
    ~ControlSurface() override;

    std::function<void (const juce::String& action)> onAction;
    std::function<void (ControlTransport)> onTransport;
    std::function<void (juce::int64 trackID)> onSelect;
    std::function<juce::int64()> getInstrumentTrack;
    std::function<void (const juce::String&)> onMessage;    // something the user should know
    std::function<void()> onLinksChanged;                   // to save them
    std::function<void (const ControlMove&)> onHeard;       // while watching

    /** Any thread. True if the message is not for the instruments. */
    bool take (const juce::MidiMessage&);

    /** Call regularly. */
    void update();

    /** Works off what has arrived by now. */
    void handleMoves();

    //==============================================================================
    /** Those for every project. */
    void setLinks (std::vector<ControlLink>);

    const std::vector<ControlLink>& getOwnLinks() const noexcept    { return links; }

    /** These and the ones to the plugins of the project. */
    std::vector<ControlLink> getLinks() const;

    /** The knob lets go of what it turned before. */
    void link (const ControlLink&);
    void unlink (const juce::String& target);
    void unlinkAll();
    void setMode (const juce::String& target, ControlMode);

    /** The knob has to come past the current value before it takes over. */
    void setPickup (bool shouldWait) noexcept       { pickup = shouldWait; }

    //==============================================================================
    void setWatching (bool);

    /** While learning, nothing sounds and nothing turns. */
    void setLearning (bool);
    bool isLearning() const noexcept                { return learning; }

    /** The next knob or button that moves is linked to this. Empty: to nothing. */
    void waitFor (const juce::String& target);
    const juce::String& getWaiting() const noexcept { return waiting; }

    //==============================================================================
    static bool isButton (const juce::String& target);
    static juce::String makePluginTarget (juce::int64 insertID, const juce::String& key);

    /** What it is called on screen. Actions are up to the caller, they come back empty. */
    juce::String describe (const juce::String& target) const;

    /** From 0 to 1, nothing if it cannot be turned at the moment. */
    std::optional<float> getValue (const juce::String& target) const;
    int getBank() const noexcept                    { return bank; }

private:
    void handleAsyncUpdate() override               { handleMoves(); }
    void refreshSources();
    void turn (const ControlLink&, int value);
    void press (const juce::String& target);
    void setValue (const juce::String& target, float);
    const Track* findChannel (const juce::String& target) const;    // the track it is about, or null
    static std::pair<juce::int64, juce::String> splitPluginTarget (const juce::String&);

    Session& session;
    PlaybackEngine& engine;
    ControlInput input;
    ControlLearner learner;
    std::vector<ControlLink> links;
    std::map<juce::String, int> lastValues;     // by source
    juce::String waiting;
    bool learning = false, pickup = false, turning = false;
    int bank = 0;
    juce::uint32 lastTurn = 0, seenChange = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ControlSurface)
};
