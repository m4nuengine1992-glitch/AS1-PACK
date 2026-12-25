#pragma once

#include "TrackHeader.h"

/** How a curve looks on screen: where a value sits between bottom (0) and top (1), and what it is called. */
struct CurveDisplay
{
    CurveDisplay (const Song&, PlaybackEngine&, juce::int64 trackID, const CurveID&);

    float toHeight (float value) const;
    float fromHeight (float height) const;
    juce::String toText (float value) const;

    CurveID id;
    juce::String name;
    float fallback = 0.0f;      // the value without any points

private:
    bool isBend() const noexcept    { return id.kind == CurveID::Kind::wheel && id.target == bendWheel; }

    std::shared_ptr<PluginHost::Slot> slot;
    juce::AudioProcessorParameter* parameter = nullptr;
};

/** Everything on a track that can be automated. chosen gets Kind::none to hide the line. */
void showAutomationMenu (Session&, PlaybackEngine&, juce::int64 trackID, const CurveID& shown, juce::Component& target,
                         std::function<void (const CurveID&)> chosen);
