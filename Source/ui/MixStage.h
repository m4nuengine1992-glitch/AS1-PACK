#pragma once

#include "MixerView.h"
#include "ReferencePanel.h"
#include "SongOverview.h"

/** Mixing: the four mixes and what to show between the channels above, the reference track below. In between is the room for the mixer. */
class MixStage final : public juce::Component,
                       private juce::ChangeListener
{
public:
    MixStage (Session&, PlaybackEngine&);
    ~MixStage() override;

    void update()                                           { reference.update(); }
    juce::Rectangle<int> getMiddle() const                  { return middle; }
    std::function<void()> onMiddle;                         // the room has changed
    juce::TextButton rollButton { "Piano Roll" }, padsButton { "Drumpad" };

    void resized() override;
    void visibilityChanged() override                       { if (! isVisible()) reference.stopListening(); }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override     { refresh(); }
    void refresh();
    void showMixMenu (int index);

    Session& session;
    std::array<Stage::MenuButton, Song::numMixes> mixes;    // A to D
    ReferencePanel reference;
    juce::Label mixLabel;
    juce::Rectangle<int> middle;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixStage)
};
