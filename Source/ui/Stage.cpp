#include "Stage.h"

#include <algorithm>
#include <cmath>

juce::Colour Stage::getTint (const Track& track)
{
    if (track.colour > 0)
        return Colours::forTrack (track.colour);

    if (track.role != Track::Role::track)
        return track.role == Track::Role::group ? Colours::plum : track.role == Track::Role::effect ? Colours::slate : track.role == Track::Role::pads ? Colours::wine : Colours::outline;

    if (track.instrument.type == Instrument::Type::drums)
        return Colours::wine;

    if (! track.isInstrument())
        return Colours::smoke;

    const auto name = track.name.toLowerCase();
    return name.contains ("808") || name.contains ("bass") ? Colours::berry : Colours::violet;
}

void Stage::ArrowButton::paintButton (juce::Graphics& g, bool isOver, bool isDown)
{
    TextButton::paintButton (g, isOver, isDown);
    const auto area = getLocalBounds().toFloat().withSizeKeepingCentre (9.0f, 5.0f);
    juce::Path triangle;
    triangle.addTriangle (area.getTopLeft(), area.getTopRight(), { area.getCentreX(), area.getBottom() });
    g.setColour (findColour (getToggleState() ? textColourOnId : textColourOffId));
    g.fillPath (triangle);
}

juce::Colour Stage::getTint (const Song& song, const Section& section)
{
    static const std::array<juce::Colour, 6> tints { Colours::plum, Colours::wine, Colours::smoke, Colours::berry, Colours::slate, Colours::violet };
    juce::StringArray names;

    for (const auto& other : song.sections)
        names.addIfNotAlreadyThere (other.name.trim(), true);

    names.addIfNotAlreadyThere (section.name.trim(), true);
    return tints[(size_t) names.indexOf (section.name.trim(), true) % tints.size()];
}

void Stage::setUp (juce::Button& button, const juce::String& text, const juce::String& tooltip, std::function<void()> action)
{
    button.setButtonText (text);
    button.setTooltip (tooltip);
    button.onClick = std::move (action);
    button.setWantsKeyboardFocus (false);
}
