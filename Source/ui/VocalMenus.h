#pragma once

#include "TrackHeader.h"

/** The menus for pauses and breaths, the same above the tracks and in the audio editor. */
inline juce::PopupMenu makePauseMenu (std::function<void (double shortest)> chosen)
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Pausen entfernen, Timing bleibt erhalten");

    for (const double seconds : { 0.3, 0.5, 1.0, 2.0 })
        menu.addItem ("Ab " + juce::String (seconds, 1).replaceCharacter ('.', ',') + " s", [chosen, seconds] { chosen (seconds); });

    return menu;
}

inline juce::PopupMenu makeBreathMenu (std::function<void (float decibels)> chosen)
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Atmer absenken");

    for (const int decibels : { 6, 12, 18 })
        menu.addItem ("Um " + juce::String (decibels) + " dB", [chosen, decibels] { chosen ((float) -decibels); });

    menu.addItem ("Stummschalten", [chosen] { chosen (Clip::lowestLineGain); });
    menu.addSeparator();
    menu.addItem (utf8 ("Zurücksetzen"), [chosen] { chosen (0.0f); });
    return menu;
}

inline juce::String describePauses (int count)
{
    return count == 0 ? utf8 ("Keine Pause dieser Länge gefunden.") : count == 1 ? juce::String ("1 Pause entfernt.") : juce::String (count) + " Pausen entfernt.";
}

inline juce::String describeBreaths (int count, float decibels)
{
    if (count == 0)
        return "Keine Atmer gefunden.";

    const auto number = juce::String (count) + " Atmer";
    return decibels > -0.5f ? number + utf8 (" zurückgesetzt.") : decibels <= Clip::lowestLineGain ? number + " stummgeschaltet." : number + " um " + juce::String (juce::roundToInt (-decibels)) + " dB abgesenkt.";
}
