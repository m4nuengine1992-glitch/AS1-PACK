#include "MixStage.h"

MixStage::MixStage (Session& s, PlaybackEngine& e)  : session (s), reference (s, e)
{
    mixLabel.setText ("Mix", juce::dontSendNotification);
    mixLabel.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    addAndMakeVisible (mixLabel);
    addAndMakeVisible (reference);

    for (int i = 0; i < Song::numMixes; ++i)
    {
        auto& button = mixes[(size_t) i];
        Stage::setUp (button, juce::String::charToString ((juce::juce_wchar) ('A' + i)), {}, [this, i] { session.useMix (i); });
        button.onMenu = [this, i] { showMixMenu (i); };
        button.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
        button.setColour (juce::TextButton::textColourOnId, Colours::onAccent);
        addAndMakeVisible (button);
    }

    for (auto* button : { &rollButton, &padsButton })
    {
        button->setClickingTogglesState (true);
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (button);
    }

    session.addChangeListener (this);
    refresh();
}

MixStage::~MixStage()       { session.removeChangeListener (this); }

void MixStage::showMixMenu (int index)
{
    const auto& song = session.getSong();
    const auto getName = [] (int i) { return "Mix " + juce::String::charToString ((juce::juce_wchar) ('A' + i)); };
    const bool isOther = index != song.mix && ! session.isRecording(), used = song.mixes[(size_t) index].used;
    juce::PopupMenu menu;
    menu.addSectionHeader (getName (index));
    menu.addItem (getName (song.mix) + " hierher kopieren", isOther, false, [this, index] { session.copyMixTo (index); });
    menu.addItem (utf8 ("Löschen"), isOther && used, false, [this, index] { session.edit ([index] (Song& s) { s.clearMix (index); }); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (mixes[(size_t) index]).withDeletionCheck (*this));
}

void MixStage::refresh()
{
    const auto& song = session.getSong();

    for (int i = 0; i < Song::numMixes; ++i)
    {
        auto& button = mixes[(size_t) i];
        const bool used = song.mixes[(size_t) i].used || i == song.mix;
        button.setToggleState (i == song.mix, juce::dontSendNotification);
        button.setEnabled (! session.isRecording());
        button.setColour (juce::TextButton::textColourOffId, used ? Colours::text : Colours::dim);
        button.setTooltip (used ? utf8 ("Pegel, Pan, Stumm, Sends und Plugin-Einstellungen dieses Mix. Rechtsklick: kopieren, löschen")
                                : utf8 ("Unbenutzt. Beginnt als Kopie des aktuellen Mix"));
    }

    // The reference track takes more room once there is one.
    if (std::exchange (lastHeight, getIdealHeight()) != getIdealHeight() && onHeight)
        onHeight();

    resized();
}

int MixStage::getIdealHeight() const
{
    return session.getSong().reference == juce::File() ? 28 : 28 + 8 + reference.getIdealHeight();
}

void MixStage::resized()
{
    auto area = getLocalBounds();
    auto row = area.removeFromTop (28);
    mixLabel.setBounds (row.removeFromLeft (44));

    for (auto& button : mixes)
        button.setBounds (row.removeFromLeft (36).withTrimmedRight (4));

    row.removeFromLeft (12);
    rollButton.setBounds (row.removeFromLeft (84).withTrimmedRight (4));
    padsButton.setBounds (row.removeFromLeft (80).withTrimmedRight (4));

    // A loaded one gets a line of its own, the button to load one fits next to the mixes.
    if (session.getSong().reference == juce::File())
    {
        row.removeFromLeft (12);
        reference.setBounds (row.withHeight (reference.getIdealHeight()));
    }
    else
    {
        reference.setBounds (area.removeFromBottom (reference.getIdealHeight()));
    }
}
