#include "PocketPanel.h"

namespace
{
constexpr int rowHeight = 30;
const char* const groupNames[] { "Kick, 808", "Snare, Clap", "Hi-Hat", "Toms, Rest" };
}

PocketPanel::Row::Row (PocketPanel& panel, juce::int64 track, int group, const juce::String& name) : trackID (track), drumGroup (group)
{
    label.setText (name, juce::dontSendNotification);
    label.setColour (juce::Label::textColourId, group < 0 ? Colours::text : Colours::dim);
    label.setFont (juce::FontOptions (14.0f, group < 0 ? juce::Font::bold : juce::Font::plain));
    addAndMakeVisible (label);

    slider.setRange (-Track::maxPocket, Track::maxPocket, 1.0);
    slider.setDoubleClickReturnValue (true, 0.0);
    slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 96, 22);
    slider.textFromValueFunction = [] (double v)
    {
        const int ms = juce::roundToInt (v);
        return ms == 0 ? juce::String ("genau") : juce::String (std::abs (ms)) + (ms < 0 ? utf8 (" ms früher") : utf8 (" ms später"));
    };
    slider.valueFromTextFunction = [] (const juce::String& t) { return std::abs (t.getDoubleValue()) * (t.containsIgnoreCase ("fr") || t.startsWithChar ('-') ? -1.0 : 1.0); };
    slider.setScrollWheelEnabled (false); // the wheel scrolls the list
    slider.setWantsKeyboardFocus (false);
    slider.updateText();
    auto& session = panel.session;
    slider.onDragStart = slider.onDragEnd = [&session] { session.finishGesture(); };
    slider.onValueChange = [this, &session]
    {
        session.edit ([this] (Song& s)
        {
            if (auto* t = s.findTrack (trackID))
                getValue (*t, drumGroup) = (float) slider.getValue();
        }, "pocket" + juce::String (trackID) + "/" + juce::String (drumGroup));
    };
    addAndMakeVisible (slider);
}

void PocketPanel::Row::resized()
{
    auto area = getLocalBounds().reduced (0, 3);
    label.setBounds (area.removeFromLeft (150).withTrimmedLeft (drumGroup < 0 ? 0 : 14));
    slider.setBounds (area);
}

PocketPanel::PocketPanel (Session& s) : session (s)
{
    hint.setText (utf8 ("Links zieht nach vorn, rechts lehnt sich zurück. Die Noten und Clips bleiben, wo sie sind. Doppelklick: genau auf den Takt."), juce::dontSendNotification);
    hint.setColour (juce::Label::textColourId, Colours::dim);
    hint.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (hint);
    viewport.setViewedComponent (&list, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    straight.setButtonText (utf8 ("Alles gerade"));
    straight.setWantsKeyboardFocus (false);
    straight.onClick = [this]
    {
        session.edit ([] (Song& song)
        {
            for (auto& t : song.tracks)
            {
                t.pocket = 0.0f;
                t.drumPocket.fill (0.0f);
            }
        });
    };
    addAndMakeVisible (straight);
    setWantsKeyboardFocus (true);
    session.addChangeListener (this);
    setSize (520, 420);
    update();
}

PocketPanel::~PocketPanel()     { session.removeChangeListener (this); }

float& PocketPanel::getValue (Track& track, int drumGroup)
{
    return drumGroup < 0 ? track.pocket : track.drumPocket[(size_t) drumGroup];
}

void PocketPanel::update()
{
    struct Wanted { juce::int64 trackID; int group; juce::String name; };
    std::vector<Wanted> wanted;

    for (const auto& track : session.getSong().tracks)
        if (track.role == Track::Role::track)
        {
            wanted.push_back ({ track.id, -1, track.name });

            if (track.instrument.type == Instrument::Type::drums && ! track.instrument.isChopped())
                for (int group = 0; group < (int) track.drumPocket.size(); ++group)
                    wanted.push_back ({ track.id, group, utf8 (groupNames[group]) });
        }

    // Not while a slider is held, unless the tracks are others now
    if (! std::equal (rows.begin(), rows.end(), wanted.begin(), wanted.end(), [] (const auto& row, const auto& w) { return row->trackID == w.trackID && row->drumGroup == w.group; }))
    {
        rows.clear();

        for (const auto& w : wanted)
            list.addAndMakeVisible (*rows.emplace_back (std::make_unique<Row> (*this, w.trackID, w.group, w.name)));

        resized();
    }

    auto song = session.getSong();
    const bool idle = ! session.isRecording();
    straight.setEnabled (idle);

    for (size_t i = 0; i < rows.size(); ++i)
    {
        rows[i]->label.setText (wanted[i].name, juce::dontSendNotification);
        rows[i]->slider.setValue (getValue (*song.findTrack (wanted[i].trackID), wanted[i].group), juce::dontSendNotification);
        rows[i]->slider.setEnabled (idle);
    }
}

void PocketPanel::resized()
{
    auto area = getLocalBounds().reduced (14);
    hint.setBounds (area.removeFromTop (42));
    straight.setBounds (area.removeFromBottom (28).removeFromRight (120));
    area.removeFromBottom (8);
    viewport.setBounds (area);
    list.setSize (area.getWidth() - viewport.getScrollBarThickness() - 4, (int) rows.size() * rowHeight);

    for (size_t i = 0; i < rows.size(); ++i)
        rows[i]->setBounds (0, (int) i * rowHeight, list.getWidth(), rowHeight);
}

void PocketPanel::paint (juce::Graphics& g)     { g.fillAll (Colours::background); }

bool PocketPanel::keyPressed (const juce::KeyPress& key)   { return onKey != nullptr && onKey (key); }
