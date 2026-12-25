#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <mutex>
#include <optional>
#include <vector>

/** One knob, fader or button of a MIDI controller, no matter which device it is on. */
struct ControlSource
{
    enum class Type { none, controller, nrpn, bend, note, program };

    Type type = Type::none;
    int channel = 1;            // 1 to 16
    int number = 0;             // 0 for bend

    bool isValid() const noexcept       { return type != Type::none; }

    /** The highest value it can send. */
    int getRange() const noexcept       { return type == Type::bend ? 16383 : 127; }

    /** The way it is called in the manual of a controller. */
    juce::String describe() const;

    juce::String toString() const;
    static ControlSource fromString (const juce::String&);

    bool operator== (const ControlSource&) const = default;
};

/** How the values of a knob are meant. */
enum class ControlMode
{
    absolute,       // where it stands
    relative,       // steps: 1, 2... to the right, 127, 126... or 65, 66... to the left
    centred         // steps from 64 on: 65 to the right, 63 to the left
};

ControlMode toControlMode (int) noexcept;

/** How many steps a value of an endless knob stands for. */
int getControlSteps (ControlMode, int value) noexcept;

/** A knob and what it turns. */
struct ControlLink
{
    ControlSource source;
    ControlMode mode = ControlMode::absolute;
    juce::String target;        // see ControlSurface

    bool operator== (const ControlLink&) const = default;
};

/** The links as they are kept in the settings. */
std::unique_ptr<juce::XmlElement> writeControls (const std::vector<ControlLink>&);
std::vector<ControlLink> readControls (const juce::XmlElement*);

/** For controllers in a DAW mode that speaks Mackie Control: eight channels, their faders and knobs, and the transport. */
std::vector<ControlLink> makeMackieLinks();

/** What a transport button of a controller wants, without any link. */
enum class ControlTransport { none, play, stop, record, toStart };

/** One thing that came from a controller. */
struct ControlMove
{
    ControlSource source;       // none for a transport button
    int value = 0;
    ControlTransport transport = ControlTransport::none;
};

/** Sorts out what goes to the notes and what turns something. take() may be called on any thread, the rest is for the message thread. */
class ControlInput
{
public:
    /** What is linked does not reach the instruments any more. */
    void setLinkedSources (std::vector<ControlSource>);

    /** Everything is reported, linked or not. */
    void setWatching (bool);

    /** Nothing reaches the instruments, because somebody is about to link something. */
    void setLearning (bool);

    /** Returns true if the message is not for the instruments. hasNews: there is something to read. */
    bool take (const juce::MidiMessage&, bool& hasNews);

    std::vector<ControlMove> read();

private:
    /** Some knobs send four messages: which one it is, and then its value. */
    struct Selected
    {
        int high = 127, low = 127;
        bool isNrpn = false;
    };

    std::mutex lock;
    std::vector<ControlSource> linked;
    std::vector<ControlMove> moves;
    std::array<Selected, 16> selected;
    bool watching = false, learning = false;
};

/** Finds out which knob is being turned, and how it counts. */
class ControlLearner
{
public:
    /** Buttons can be keys and pads too, knobs cannot. */
    void start (bool forButton);

    /** Time in seconds. */
    void add (const ControlMove&, double now);

    /** The knob, once it is certain. */
    std::optional<ControlLink> find (double now) const;

private:
    struct Heard
    {
        ControlSource source;
        std::vector<int> values;
        double last = 0.0;
    };

    bool wantsButton = false;
    std::vector<Heard> heard;
};
