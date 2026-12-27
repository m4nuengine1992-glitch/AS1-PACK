#pragma once

#include "TrackHeader.h"
#include "engine/NoteTools.h"

/** What several parts of the window have in common. */
namespace Stage
{
/** The colour of what is on a track: the one it was given, or one for its kind. */
juce::Colour getTint (const Track&);

/** Parts with the same name have the same colour. */
juce::Colour getTint (const Song&, const Section&);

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
