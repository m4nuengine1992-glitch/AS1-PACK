#include "HistoryPanel.h"

HistoryPanel::HistoryPanel (Session& s) : session (s), list ({}, this)
{
    hint.setText (utf8 ("Ein Klick stellt den Stand nach diesem Schritt her. Spätere Schritte bleiben erhalten, bis eine neue Änderung folgt."), juce::dontSendNotification);
    hint.setColour (juce::Label::textColourId, Colours::dim);
    hint.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (hint);
    list.setRowHeight (24);
    list.setWantsKeyboardFocus (false);
    addAndMakeVisible (list);
    setWantsKeyboardFocus (true);
    session.addChangeListener (this);
    setSize (400, 440);
    update();
}

HistoryPanel::~HistoryPanel()   { session.removeChangeListener (this); }

void HistoryPanel::update()
{
    if (getParentComponent() != nullptr && ! isShowing())
        return; // there may be hundreds of steps

    steps = session.getHistory();
    list.setEnabled (! session.isRecording());
    list.updateContent();
    list.repaint();
    list.scrollToEnsureRowIsOnscreen ((int) session.getHistoryPosition());
}

void HistoryPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool)
{
    const int current = (int) session.getHistoryPosition();
    auto area = juce::Rectangle<int> (width, height).reduced (10, 0);

    if (row == current)
        g.fillAll (Colours::accent);

    g.setColour (row == current ? Colours::onAccent : row < current ? Colours::text : Colours::dim.withMultipliedAlpha (0.7f));
    g.setFont (juce::FontOptions (13.5f, row == current ? juce::Font::bold : juce::Font::plain));

    if (row > 0 && row <= (int) steps.size())
        g.drawText (steps[(size_t) row - 1].time.toString (false, true, true, true), area.removeFromRight (64), juce::Justification::centredRight);

    g.drawText (row > 0 && row <= (int) steps.size() ? steps[(size_t) row - 1].text : juce::String ("Ausgangszustand"), area, juce::Justification::centredLeft);
}

void HistoryPanel::listBoxItemClicked (int row, const juce::MouseEvent&)
{
    if (row >= 0)
        session.goToHistory ((size_t) row);
}

void HistoryPanel::resized()
{
    auto area = getLocalBounds().reduced (14);
    hint.setBounds (area.removeFromTop (42));
    list.setBounds (area);
}

void HistoryPanel::paint (juce::Graphics& g)                { g.fillAll (Colours::background); }
bool HistoryPanel::keyPressed (const juce::KeyPress& key)   { return onKey != nullptr && onKey (key); }
