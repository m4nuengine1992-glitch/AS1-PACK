#include "Controllers.h"

#include <algorithm>

namespace
{
const char* const typeNames[] { "none", "cc", "nrpn", "bend", "note", "program" };
}

juce::String ControlSource::describe() const
{
    const auto on = ", Kanal " + juce::String (channel);

    switch (type)
    {
        case Type::controller:  return "CC " + juce::String (number) + on;
        case Type::nrpn:        return "NRPN " + juce::String (number) + on;
        case Type::bend:        return "Pitchbend" + on;
        case Type::note:        return "Note " + juce::MidiMessage::getMidiNoteName (number, true, true, 3) + on;
        case Type::program:     return "Programm " + juce::String (number + 1) + on;
        case Type::none:
        default:                return {};
    }
}

juce::String ControlSource::toString() const
{
    return juce::String (typeNames[(int) type]) + " " + juce::String (channel) + " " + juce::String (number);
}

ControlSource ControlSource::fromString (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text, " ", "");

    for (int i = 1; i < (int) std::size (typeNames) && parts.size() == 3; ++i)
        if (parts[0] == typeNames[i])
            return { (Type) i, juce::jlimit (1, 16, parts[1].getIntValue()), juce::jlimit (0, 16383, parts[2].getIntValue()) };

    return {};
}

ControlMode toControlMode (int value) noexcept      { return (ControlMode) juce::jlimit (0, 2, value); }

int getControlSteps (ControlMode mode, int value) noexcept
{
    if (mode == ControlMode::centred)
        return value - 64;

    // Two ways to count down are in use. They do not get into each other's way, because nobody turns that fast.
    return value < 64 ? value : value < 96 ? 64 - value : value - 128;
}

std::unique_ptr<juce::XmlElement> writeControls (const std::vector<ControlLink>& links)
{
    auto xml = std::make_unique<juce::XmlElement> ("CONTROLS");

    for (const auto& link : links)
    {
        auto* c = xml->createNewChildElement ("CONTROL");
        c->setAttribute ("source", link.source.toString());
        c->setAttribute ("mode", (int) link.mode);
        c->setAttribute ("target", link.target);
    }

    return xml;
}

std::vector<ControlLink> readControls (const juce::XmlElement* xml)
{
    std::vector<ControlLink> links;

    if (xml != nullptr)
        for (const auto* c : xml->getChildWithTagNameIterator ("CONTROL"))
            if (ControlLink link { ControlSource::fromString (c->getStringAttribute ("source")), toControlMode (c->getIntAttribute ("mode")), c->getStringAttribute ("target") };
                link.source.isValid() && link.target.isNotEmpty())
                links.push_back (std::move (link));

    return links;
}

std::vector<ControlLink> makeMackieLinks()
{
    using Type = ControlSource::Type;
    std::vector<ControlLink> links;
    const auto button = [&] (int note, const juce::String& target) { links.push_back ({ { Type::note, 1, note }, ControlMode::absolute, target }); };

    for (int i = 0; i < 8; ++i)
    {
        const auto channel = "channel/" + juce::String (i + 1) + "/";
        links.push_back ({ { Type::bend, i + 1, 0 }, ControlMode::absolute, channel + "volume" });
        links.push_back ({ { Type::controller, 1, 16 + i }, ControlMode::relative, channel + "pan" });
        button (i, channel + "arm");
        button (8 + i, channel + "solo");
        button (16 + i, channel + "mute");
        button (24 + i, channel + "select");
    }

    links.push_back ({ { Type::bend, 9, 0 }, ControlMode::absolute, "master/volume" });
    button (46, "bank/previous");
    button (47, "bank/next");
    button (86, "action/loop");
    button (89, "action/metronome");
    button (91, "action/toStart");
    button (93, "transport/stop");
    button (94, "transport/play");
    button (95, "action/record");
    return links;
}

//==============================================================================
void ControlInput::setLinkedSources (std::vector<ControlSource> sources)
{
    const std::lock_guard guard (lock);
    linked = std::move (sources);
}

void ControlInput::setWatching (bool shouldWatch)
{
    const std::lock_guard guard (lock);
    watching = shouldWatch;
}

void ControlInput::setLearning (bool shouldLearn)
{
    const std::lock_guard guard (lock);
    learning = shouldLearn;
}

std::vector<ControlMove> ControlInput::read()
{
    const std::lock_guard guard (lock);
    return std::exchange (moves, {});
}

bool ControlInput::take (const juce::MidiMessage& message, bool& hasNews)
{
    const std::lock_guard guard (lock);
    hasNews = false;

    const auto post = [&] (const ControlMove& move)
    {
        // Nobody reads while a window is being dragged on some systems.
        if (moves.size() < 4096)
            moves.push_back (move);

        hasNews = true;
    };
    const auto wants = [&] (ControlTransport transport) { post ({ {}, 0, transport }); return true; };

    if (message.isMidiMachineControlMessage())
    {
        using Command = juce::MidiMessage::MidiMachineControlCommand;

        switch (message.getMidiMachineControlCommand())
        {
            case Command::mmc_play:
            case Command::mmc_deferredplay: return wants (ControlTransport::play);
            case Command::mmc_stop:
            case Command::mmc_pause:        return wants (ControlTransport::stop);
            case Command::mmc_recordStart:  return wants (ControlTransport::record);
            case Command::mmc_recordStop:   return wants (ControlTransport::stop);
            case Command::mmc_rewind:       return wants (ControlTransport::toStart);
            case Command::mmc_fastforward:
            default:                        return true;
        }
    }

    if (message.isMidiStart() || message.isMidiContinue())  return wants (ControlTransport::play);
    if (message.isMidiStop())                               return wants (ControlTransport::stop);
    if (message.isMidiClock() || message.isActiveSense() || message.isSysEx()) return true;

    ControlMove move;
    move.source.channel = message.getChannel();
    using Type = ControlSource::Type;

    if (move.source.channel < 1)
        return true;

    if (message.isController())
    {
        const int number = message.getControllerNumber(), value = message.getControllerValue();
        auto& own = selected[(size_t) move.source.channel - 1];
        move.source.type = Type::controller;
        move.source.number = number;
        move.value = value;

        if (number >= 98 && number <= 101)
        {
            own.isNrpn = number < 100;
            (number % 2 == 0 ? own.low : own.high) = value;

            if (own.high == 127 && own.low == 127)
                own.isNrpn = false; // that means: none any more

            return learning;
        }

        if (own.isNrpn && (number == 6 || number == 38))
        {
            move.source.type = Type::nrpn;
            move.source.number = own.high * 128 + own.low;

            if (number == 38) // only makes the value finer
                return learning || std::find (linked.begin(), linked.end(), move.source) != linked.end();
        }
    }
    else if (message.isPitchWheel())
    {
        move.source.type = Type::bend;
        move.value = message.getPitchWheelValue();
    }
    else if (message.isNoteOnOrOff())
    {
        move.source.type = Type::note;
        move.source.number = message.getNoteNumber();
        move.value = message.isNoteOn() ? message.getVelocity() : 0;
    }
    else if (message.isProgramChange())
    {
        move.source.type = Type::program;
        move.source.number = message.getProgramChangeNumber();
        move.value = 127;
    }
    else
    {
        return learning;
    }

    const bool isLinked = std::find (linked.begin(), linked.end(), move.source) != linked.end();

    if (isLinked || watching || learning)
        post (move);

    return isLinked || learning;
}

//==============================================================================
void ControlLearner::start (bool forButton)
{
    wantsButton = forButton;
    heard.clear();
}

void ControlLearner::add (const ControlMove& move, double now)
{
    using Type = ControlSource::Type;
    const auto type = move.source.type;

    // Faders that can be felt send a note when they are touched. A key is no knob either.
    if (type == Type::none || (! wantsButton && (type == Type::note || type == Type::program)) || (wantsButton && type == Type::bend))
        return;

    auto it = std::find_if (heard.begin(), heard.end(), [&] (const auto& h) { return h.source == move.source; });

    if (it == heard.end())
        it = heard.insert (heard.end(), { move.source, {}, 0.0 });

    it->values.push_back (move.value);
    it->last = now;
}

std::optional<ControlLink> ControlLearner::find (double now) const
{
    if (wantsButton)
    {
        for (const auto& h : heard)
            if (std::any_of (h.values.begin(), h.values.end(), [&] (int v) { return v >= 64 || (h.source.type == ControlSource::Type::note && v > 0); }))
                return ControlLink { h.source, ControlMode::absolute, {} };

        return {};
    }

    const auto most = std::max_element (heard.begin(), heard.end(), [] (const auto& a, const auto& b) { return a.values.size() < b.values.size(); });

    // It may still be on its way, and one value alone says little.
    if (most == heard.end() || (most->values.size() < 6 && now - most->last < 0.35))
        return {};

    const auto& values = most->values;
    const auto allIn = [&] (auto&& isInside) { return std::all_of (values.begin(), values.end(), isInside); };
    ControlMode mode = ControlMode::absolute;

    // A knob that tells where it stands never says the same twice in a row. One that counts steps does.
    if (most->source.type == ControlSource::Type::controller && std::adjacent_find (values.begin(), values.end()) != values.end())
    {
        if (allIn ([] (int v) { return v >= 48 && v <= 80; }))
            mode = ControlMode::centred;
        else if (allIn ([] (int v) { return (v >= 1 && v <= 16) || v >= 112 || (v >= 65 && v <= 80); }))
            mode = ControlMode::relative;
    }

    return ControlLink { most->source, mode, {} };
}
