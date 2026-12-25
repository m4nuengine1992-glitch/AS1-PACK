#pragma once

#include "MixerView.h"
#include "ReferencePanel.h"
#include "SongOverview.h"

/** A bar with the four mixes, the switches for piano roll and pads, and the reference track. */
class MixStage final : public juce::Component,
                       private juce::ChangeListener
{
public:
    MixStage (Session&, PlaybackEngine&);
    ~MixStage() override;

    void update()                                           { reference.update(); }
    int getIdealHeight() const;
    std::function<void()> onHeight;                         // needs another height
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
    int lastHeight = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixStage)
};
