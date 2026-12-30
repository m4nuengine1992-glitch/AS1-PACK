#include "MixerView.h"
#include "Stage.h"

namespace
{
constexpr int channelWidth = DesignTokens::mixerChannelWidth,
              masterWidth  = DesignTokens::mixerMasterWidth,
              rowHeight    = DesignTokens::rowHeight;

juce::String toDecibels (double v)
{
    return v <= Song::silentDb ? juce::String ("aus") : juce::String (v, 1).replaceCharacter ('.', ',') + " dB";
}

/** Hardware-inspired vertical channel fader with recessed slot, dB scale ticks and brushed-metal cap. */
struct Fader final : public juce::Slider
{
    Fader()  : Slider (LinearVertical, NoTextBox) {}

    void paint (juce::Graphics& g) override
    {
        StudioControls::drawVerticalFader (g, *this, getLocalBounds());
    }
};

/** A plugin insert slot: restrained LED bypass indicator on the left, plugin name on the right. */
struct InsertRow final : public juce::Component,
                         public juce::SettableTooltipClient
{
    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().reduced (0, 1);
        g.setColour (isMouseOver() ? DesignTokens::controlHover : DesignTokens::control);
        g.fillRoundedRectangle (area.toFloat(), DesignTokens::capRadius);
        g.setColour (DesignTokens::border);
        g.drawRoundedRectangle (area.toFloat(), DesignTokens::capRadius, 0.75f);

        const bool on = ! bypass && ! failed;
        const auto light = juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ 9.0f, (float) area.getCentreY() });
        g.setColour (failed ? DesignTokens::signalRed : on ? DesignTokens::signalGreen : DesignTokens::borderStrong);

        if (on || failed)
            g.fillEllipse (light);
        else
            g.drawEllipse (light, 1.0f);

        g.setColour (failed ? DesignTokens::signalRed : on ? DesignTokens::textPrimary : DesignTokens::textMuted);
        g.setFont (juce::FontOptions (DesignTokens::fontValue));
        g.drawText (failed ? "fehlt: " + name : name, area.withTrimmedLeft (17).withTrimmedRight (3), juce::Justification::centredLeft);
    }

    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! getLocalBounds().contains (e.getPosition()))
            return;

        if (e.mods.isPopupMenu())
            onMenu();
        else if (e.x < 20)
            onSwitch();
        else
            onOpen();
    }

    juce::int64 id = 0;
    juce::String name;
    bool bypass = false, failed = false;
    std::function<void()> onOpen, onSwitch, onMenu;
};

struct SendRow final : public juce::Slider
{
    SendRow()  : Slider (LinearBar, NoTextBox)
    {
        setRange (-60.0, 6.0, 0.1);
        setSkewFactorFromMidPoint (-12.0);
        setDoubleClickReturnValue (true, -12.0);
        setScrollWheelEnabled (false);
        setWantsKeyboardFocus (false);
        setTextBoxStyle (TextBoxLeft, false, 0, 0);
        setTextBoxIsEditable (false);
        textFromValueFunction = [this] (double v) { return name + "  " + toDecibels (v); };
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            onMenu();
        else
            Slider::mouseDown (e);
    }

    juce::int64 target = 0;
    juce::String name;
    std::function<void()> onMenu;
};
}

//==============================================================================
void showPluginMenu (juce::Component& button, PluginRack& rack, juce::int64 trackID)
{
    juce::PopupMenu menu;

    if (rack.addPresetsTo)
    {
        rack.addPresetsTo (menu, trackID);
        menu.addSeparator();
    }

    rack.addToMenu (menu, false, [&rack, trackID] (const auto& entry) { rack.add (trackID, entry); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button).withDeletionCheck (button));
}

void switchInsert (Session& session, PluginRack& rack, juce::int64 trackID, juce::int64 insertID)
{
    // The plugins of a frozen track are not there. Opening one says so.
    if (const auto* track = session.getSong().findTrack (trackID); track != nullptr && track->isFrozen())
        rack.open (insertID);
    else
        session.edit ([=] (Song& song)
        {
            if (auto* own = song.findTrack (trackID))
                if (auto* insert = own->findInsert (insertID))
                    insert->bypass = ! insert->bypass;
        });
}

void showInsertMenu (juce::Component& parent, Session& session, PlaybackEngine& engine, PluginRack& rack, juce::int64 trackID, juce::int64 insertID)
{
    const auto* track = session.getSong().findTrack (trackID);

    if (track == nullptr)
        return;

    const auto it = std::find_if (track->inserts.begin(), track->inserts.end(), [&] (const auto& i) { return i.id == insertID; });

    if (it == track->inserts.end())
        return;

    const auto edit = [&session, trackID] (const std::function<void (Track&)>& change)
    {
        session.edit ([&] (Song& song) { if (auto* own = song.findTrack (trackID)) change (*own); });
    };
    const int index = (int) (it - track->inserts.begin()), first = track->playsPlugin() ? 1 : 0; // the instrument stays where it is
    const bool idle = ! session.isRecording();
    const auto moveTo = [edit, insertID] (int place) { edit ([=] (Track& t) { t.moveInsert (insertID, place); }); };
    juce::PopupMenu menu;
    menu.addItem (utf8 ("Fenster öffnen"), [&rack, insertID] { rack.open (insertID); });
    menu.addItem (it->bypass || track->isFrozen() ? "Aktivieren" : "Bypass", idle, false, [&session, &rack, trackID, insertID] { switchInsert (session, rack, trackID, insertID); });

    if (const auto slot = engine.getPlugins().find (insertID); it->sidechain != 0 || (slot != nullptr && slot->acceptsSidechain()))
    {
        const auto listenTo = [edit, &rack, insertID] (juce::int64 source) { edit ([=] (Track& t) { if (auto* insert = t.findInsert (insertID)) insert->sidechain = source; }); rack.open (insertID); }; // its window was closed on the way
        const auto& song = session.getSong();
        juce::PopupMenu sources;
        sources.addItem ("Keiner", idle, it->sidechain == 0, [=] { listenTo (0); });

        for (const auto& other : song.tracks)
            if (other.id != trackID && (other.id == it->sidechain || song.canListen (trackID, other.id)))
                sources.addItem (other.name, idle, other.id == it->sidechain, [=, id = other.id] { listenTo (id); });

        menu.addSubMenu (utf8 ("Sidechain-Quelle"), sources);
    }

    menu.addSeparator();
    menu.addItem ("Nach vorn", idle && index > first, false, [=] { moveTo (index - 1); });
    menu.addItem ("Nach hinten", idle && index >= first && index + 1 < (int) track->inserts.size(), false, [=] { moveTo (index + 1); });
    menu.addItem ("Entfernen", idle && index >= first, false, [edit, insertID] { edit ([insertID] (Track& t) { std::erase_if (t.inserts, [insertID] (const auto& i) { return i.id == insertID; }); }); });
    menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (parent));
}

//==============================================================================
class MixerView::Channel final : public juce::Component
{
public:
    Channel (MixerView& v, juce::int64 id)  : view (v), session (v.session), trackID (id)
    {
        name.setColour (juce::Label::textColourId, DesignTokens::textPrimary);
        name.setInterceptsMouseClicks (false, false);
        name.setFont (juce::FontOptions (DesignTokens::fontLabel, juce::Font::bold));
        name.setJustificationType (juce::Justification::centredLeft);

        indexLabel.setColour (juce::Label::textColourId, DesignTokens::textSecondary);
        indexLabel.setInterceptsMouseClicks (false, false);
        indexLabel.setFont (juce::FontOptions (DesignTokens::fontMicro, juce::Font::bold));
        indexLabel.setJustificationType (juce::Justification::centredLeft);

        inputBadge.setColour (juce::Label::textColourId, DesignTokens::textSecondary);
        inputBadge.setColour (juce::Label::backgroundColourId, DesignTokens::background);
        inputBadge.setColour (juce::Label::outlineColourId, DesignTokens::border);
        inputBadge.setInterceptsMouseClicks (false, false);
        inputBadge.setFont (juce::FontOptions (DesignTokens::fontMicro));
        inputBadge.setJustificationType (juce::Justification::centred);

        volume.setRange (-60.0, 6.0, 0.1);
        volume.setSkewFactorFromMidPoint (-12.0);
        volume.setDoubleClickReturnValue (true, 0.0);
        volume.textFromValueFunction = toDecibels;
        volume.onValueChange = [this] { edit ([this] (Track& t) { t.volume = (float) volume.getValue(); }, "volume"); };

        pan.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        pan.setRange (-1.0, 1.0, 0.01);
        pan.setDoubleClickReturnValue (true, 0.0);
        pan.textFromValueFunction = [] (double value)
        {
            const int percent = juce::roundToInt (std::abs (value) * 100.0);
            return percent == 0 ? juce::String ("C") : (value < 0.0 ? "L" : "R") + juce::String (percent);
        };
        pan.onValueChange = [this] { edit ([this] (Track& t) { t.pan = (float) pan.getValue(); }, "pan"); };

        for (auto* slider : std::initializer_list<juce::Slider*> { &volume, &pan })
        {
            slider->onDragStart = slider->onDragEnd = [this] { session.finishGesture(); };
            slider->setScrollWheelEnabled (false);
            slider->setPopupDisplayEnabled (true, true, nullptr);
        }

        level.setFont (juce::FontOptions (DesignTokens::fontValue, juce::Font::bold));
        level.setColour (juce::Label::textColourId, DesignTokens::textPrimary);
        level.setColour (juce::Label::backgroundColourId, DesignTokens::background);
        level.setColour (juce::Label::outlineColourId, DesignTokens::border);
        level.setJustificationType (juce::Justification::centred);
        level.setBorderSize ({});

        mute.setTooltip ("Stumm");
        mute.setColour (juce::TextButton::buttonOnColourId, DesignTokens::amber);
        mute.setColour (juce::TextButton::textColourOnId, DesignTokens::onAmber);
        solo.setTooltip ("Solo");
        solo.setColour (juce::TextButton::buttonOnColourId, DesignTokens::textPrimary);
        solo.setColour (juce::TextButton::textColourOnId, DesignTokens::onAmber);
        mute.onClick = [this] { edit ([] (Track& t) { t.mute = ! t.mute; }, "mute"); session.finishGesture(); };
        solo.onClick = [this] { edit ([] (Track& t) { t.solo = ! t.solo; }, "solo"); session.finishGesture(); };
        arm.setTooltip (utf8 ("Aufnahmebereit (Strg: mehrere Spuren)"));
        arm.setColour (juce::TextButton::buttonOnColourId, DesignTokens::signalRed);
        arm.setColour (juce::TextButton::textColourOnId, DesignTokens::textPrimary);
        arm.onClick = [this]
        {
            const auto id = trackID;
            const bool several = juce::ModifierKeys::currentModifiers.isCtrlDown();
            session.edit ([=] (Song& s) { s.toggleArmed (id, several); });
            view.select (id);
        };
        automation.setTooltip ("Automation anzeigen und bearbeiten");
        automation.onClick = [this] { if (view.onAutomation) view.onAutomation (trackID, automation); };
        output.setTooltip ("Ausgang des Kanals");
        output.onClick = [this] { showOutputMenu(); };
        addPlugin.onClick = [this] { showPluginMenu(); };
        addSend.onClick = [this] { showSendMenu(); };
        addSend.setTooltip (utf8 ("Signalanteil an eine Effektspur senden"));

        list.setInterceptsMouseClicks (false, true);
        scroller.setViewedComponent (&list, false);
        scroller.setScrollBarsShown (true, false);
        scroller.setScrollBarThickness (6);

        for (auto* component : std::initializer_list<juce::Component*> { &indexLabel, &name, &inputBadge, &scroller, &volume, &pan, &level, &mute, &solo, &arm, &automation, &output })
            addAndMakeVisible (component);

        list.addAndMakeVisible (addSend);
        list.addAndMakeVisible (addPlugin);

        for (auto* component : std::initializer_list<juce::Component*> { &volume, &pan, &mute, &solo, &arm, &automation, &output, &addPlugin, &addSend, &scroller })
            component->setWantsKeyboardFocus (false);
    }

    juce::int64 getTrackID() const noexcept     { return trackID; }

    void refresh (bool isSelected)
    {
        const auto& song = session.getSong();
        const auto* track = song.findTrack (trackID);

        if (track == nullptr)
            return;

        selected = isSelected;
        role = track->role;
        const auto at = std::find_if (song.tracks.begin(), song.tracks.end(), [this] (const auto& t) { return t.id == trackID; });
        const int chNum = at != song.tracks.end() ? (int) (at - song.tracks.begin()) + 1 : 0;
        const auto channel = at != song.tracks.end() ? "channel/" + juce::String (chNum) + "/" : juce::String ("master/");
        indexLabel.setText (role == Track::Role::master ? juce::String ("M") : juce::String (chNum).paddedLeft ('0', 2), juce::dontSendNotification);

        const juce::String inText = role == Track::Role::master ? juce::String ("SUM")
                                  : role == Track::Role::group  ? juce::String ("BUS")
                                  : role == Track::Role::effect ? juce::String ("FX")
                                  : role == Track::Role::pads   ? juce::String ("PADS")
                                  : track->isInstrument()       ? juce::String ("MIDI")
                                  : track->inputLeft < 0        ? juce::String ("NO IN")
                                  : track->inputRight >= 0      ? ("IN " + juce::String (track->inputLeft + 1) + "/" + juce::String (track->inputRight + 1))
                                                                : ("IN " + juce::String (track->inputLeft + 1));
        inputBadge.setText (inText, juce::dontSendNotification);
        setControlTarget (volume, channel + "volume");
        setControlTarget (pan, channel + "pan");
        setControlTarget (mute, channel + "mute");
        setControlTarget (solo, channel + "solo");
        setControlTarget (arm, track->isBus() ? juce::String() : channel + "arm");
        tint = Stage::getTint (*track);
        automatedVolume = ! track->volumeCurve.isEmpty();
        automatedPan = ! track->panCurve.isEmpty();
        name.setText (track->name, juce::dontSendNotification);
        volume.setEnabled (! automatedVolume);
        pan.setEnabled (! automatedPan);

        if (! automatedVolume)
            volume.setValue (track->volume, juce::dontSendNotification);

        if (! automatedPan)
            pan.setValue (track->pan, juce::dontSendNotification);

        level.setText (automatedVolume ? juce::String ("Auto") : toDecibels (track->volume), juce::dontSendNotification);
        mute.setToggleState (track->mute, juce::dontSendNotification);
        solo.setToggleState (track->solo, juce::dontSendNotification);
        solo.setVisible (role != Track::Role::master);
        arm.setVisible (! track->isBus());
        arm.setToggleState (track->armed, juce::dontSendNotification);
        arm.setEnabled (! session.isRecording());
        showsInput = track->armed && ! track->isInstrument();
        output.setVisible (role == Track::Role::track || role == Track::Role::pads);
        name.setTooltip (track->name);
        const auto* group = song.findTrack (track->output);
        output.setButtonText (utf8 ("→ ") + (track->output != 0 && group != nullptr ? group->name : juce::String ("Master")));
        addSend.setVisible (role == Track::Role::track || role == Track::Role::group || role == Track::Role::pads);
        const bool idle = ! session.isRecording();
        addPlugin.setEnabled (idle);
        addSend.setEnabled (idle);
        output.setEnabled (idle);

        // Rows are only made anew when their number changes, so none disappears under the mouse.
        while (inserts.size() > track->inserts.size())
            inserts.pop_back();

        while (inserts.size() < track->inserts.size())
        {
            auto& row = *inserts.emplace_back (std::make_unique<InsertRow>());
            row.onOpen = [this, &row] { view.rack.open (row.id); };
            row.onSwitch = [this, &row] { switchInsert (session, view.rack, trackID, row.id); };
            row.onMenu = [this, &row] { showInsertMenu (*this, session, view.engine, view.rack, trackID, row.id); };
            list.addAndMakeVisible (row);
        }

        for (size_t i = 0; i < inserts.size(); ++i)
        {
            const auto& insert = track->inserts[i];
            const auto slot = view.engine.getPlugins().find (insert.id);
            inserts[i]->id = insert.id;
            const auto* source = insert.sidechain != 0 ? song.findTrack (insert.sidechain) : nullptr;
            inserts[i]->name = (source != nullptr ? source->name + utf8 (" → ") : juce::String()) + insert.name;
            inserts[i]->bypass = insert.bypass || track->isFrozen(); // unloaded
            inserts[i]->failed = slot != nullptr && slot->getProcessor() == nullptr;
            inserts[i]->setTooltip (insert.name + utf8 (". Punkt: Bypass, Name: Plugin-Fenster, Rechtsklick: Menü"));
            inserts[i]->repaint();
        }

        while (sends.size() > track->sends.size())
            sends.pop_back();

        while (sends.size() < track->sends.size())
        {
            auto& row = *sends.emplace_back (std::make_unique<SendRow>());
            row.setColour (juce::Slider::trackColourId, Colours::clipSelected);
            row.onDragStart = row.onDragEnd = [this] { session.finishGesture(); };
            row.onValueChange = [this, &row]
            {
                edit ([&row] (Track& t) { if (auto* send = t.findSend (row.target)) send->level = (float) row.getValue(); }, "send" + juce::String (row.target) + "/");
            };
            row.onMenu = [this, &row]
            {
                juce::PopupMenu menu;
                const auto* owner = session.getSong().findTrack (trackID);
                const bool isBefore = owner != nullptr && std::any_of (owner->sends.begin(), owner->sends.end(), [&row] (const auto& s) { return s.target == row.target && s.preFader; });
                menu.addItem (utf8 ("Pre-Fader (unabhängig von Pegel und Pan)"), true, isBefore, [this, isBefore, target = row.target]
                {
                    session.finishGesture();
                    edit ([=] (Track& t) { if (auto* send = t.findSend (target)) send->preFader = ! isBefore; }, "preFader");
                    session.finishGesture();
                });
                menu.addItem ("Send entfernen", ! session.isRecording(), false, [this, target = row.target]
                {
                    edit ([target] (Track& t) { std::erase_if (t.sends, [target] (const auto& s) { return s.target == target; }); }, {});
                });
                menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
            };
            list.addAndMakeVisible (row);
        }

        for (size_t i = 0; i < sends.size(); ++i)
        {
            const auto& send = track->sends[i];
            const auto* target = song.findTrack (send.target);
            sends[i]->target = send.target;
            setControlTarget (*sends[i], channel + "send/" + juce::String ((int) i + 1));
            sends[i]->name = (send.preFader ? "Pre: " : "") + (target != nullptr ? target->name : juce::String());
            sends[i]->setEnabled (send.automation.isEmpty());
            sends[i]->setValue (send.level, juce::dontSendNotification);
            sends[i]->updateText();
            sends[i]->setTooltip (send.automation.isEmpty() ? utf8 ("Ziehen: Send-Pegel, Rechtsklick: Pre-Fader, entfernen") : juce::String ("Automatisiert"));
        }

        resized();
        repaint();
    }

    void update()
    {
        const float prevL = meter.levels[0], prevR = meter.levels[1];

        // An armed track shows what comes in, so the level can be set before recording.
        const float in = view.engine.readInputPeak (trackID);
        meter.update (showsInput ? in : view.engine.getTrackPeak (trackID, 0), showsInput ? in : view.engine.getTrackPeak (trackID, 1));

        if (prevL > 1.0e-3f || prevR > 1.0e-3f || meter.levels[0] > 1.0e-3f || meter.levels[1] > 1.0e-3f)
            repaint (meterArea);

        if (automatedVolume || automatedPan)
        {
            const auto [shownVolume, shownPan] = view.engine.getShownLevels (trackID);

            if (automatedVolume)
                volume.setValue (shownVolume, juce::dontSendNotification);

            if (automatedPan)
                pan.setValue (shownPan, juce::dontSendNotification);
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds();
        StudioControls::drawChannelFrame (g, area, selected, tint);
        StudioControls::drawStereoMeter (g, meterArea, meter.levels[0], meter.levels[1], true);

        // Subtle dB labels beside fader when there is vertical headroom
        if (volume.getHeight() >= 100)
        {
            g.setColour (DesignTokens::textMuted);
            g.setFont (juce::FontOptions (DesignTokens::fontMicro));

            for (const int dB : { 6, 0, -6, -12, -24, -60 })
            {
                const int y = volume.getY() + (int) volume.getPositionOfValue (dB) - 5;
                g.drawText (dB == -60 ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")) : juce::String (std::abs (dB)),
                            6, y, 16, 10, juce::Justification::centredRight, false);
            }
        }
    }

    void placeRows (juce::Rectangle<int> area)
    {
        scroller.setBounds (area);

        int y = 0;
        const int rows = (int) inserts.size() + 1 + (int) sends.size() + (addSend.isVisible() ? 1 : 0);
        const int width = juce::jmax (1, area.getWidth() - (rows * rowHeight + 4 > area.getHeight() ? 7 : 0));
        const auto place = [&] (juce::Component& component) { component.setBounds (0, y, width, rowHeight - 1); y += rowHeight; };

        for (auto& row : inserts)
            place (*row);

        place (addPlugin);
        y += 4;

        for (auto& row : sends)
            place (*row);

        if (addSend.isVisible())
            place (addSend);

        list.setSize (width, y);
    }

    /** Uniform professional console strip layout:
        1. Channel number & name
        2. Input / routing selector
        3. Inserts & sends
        4. Rotary pan knob
        5. Stereo LED meter + vertical fader
        6. Numeric gain display
        7. M / S / R / A switches
        8. Output routing */
    void resized() override
    {
        auto area = getLocalBounds().reduced (5, 5);

        // 1. Channel number & name
        auto header = area.removeFromTop (18);
        indexLabel.setBounds (header.removeFromLeft (20));
        name.setBounds (header);
        area.removeFromTop (3);

        // 2. Input / routing badge
        inputBadge.setBounds (area.removeFromTop (16));
        area.removeFromTop (4);

        // 8. Output routing (fixed at bottom)
        if (role != Track::Role::master)
            output.setBounds (area.removeFromBottom (18));
        else
            area.removeFromBottom (18);
        area.removeFromBottom (3);

        // 7. Uniform M / S / R / A switches
        auto buttons = area.removeFromBottom (20);
        const int bw = (buttons.getWidth() - 9) / 4;
        mute.setBounds (buttons.removeFromLeft (bw));
        buttons.removeFromLeft (3);
        if (solo.isVisible())
            solo.setBounds (buttons.removeFromLeft (bw));
        else
            buttons.removeFromLeft (bw);
        buttons.removeFromLeft (3);
        if (arm.isVisible())
            arm.setBounds (buttons.removeFromLeft (bw));
        else
            buttons.removeFromLeft (bw);
        buttons.removeFromLeft (3);
        automation.setBounds (buttons);
        area.removeFromBottom (4);

        // 6. Numeric gain display
        level.setBounds (area.removeFromBottom (17));
        area.removeFromBottom (4);

        // 3. Inserts & sends (fixed proportion so every channel matches)
        const int insertsH = juce::jlimit (42, 120, area.getHeight() * 34 / 100);
        placeRows (area.removeFromTop (insertsH));
        area.removeFromTop (4);

        // 4. Rotary pan knob
        pan.setBounds (area.removeFromTop (28).withSizeKeepingCentre (28, 28));
        area.removeFromTop (2);

        // 5. Stereo LED meter + precision fader
        meterArea = area.removeFromRight (14).reduced (0, 6);
        area.removeFromRight (4);
        area.removeFromLeft (16); // room for dB labels
        volume.setBounds (area);
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        view.select (trackID);
    }

private:
    void edit (const std::function<void (Track&)>& change, const juce::String& mergeKey)
    {
        session.edit ([&] (Song& song)
                      {
                          if (auto* track = song.findTrack (trackID))
                              change (*track);
                      },
                      mergeKey.isEmpty() ? juce::String() : mergeKey + juce::String (trackID));
    }

    void showPluginMenu()       { ::showPluginMenu (addPlugin, view.rack, trackID); }

    void addSendTo (juce::int64 target)
    {
        edit ([target] (Track& t) { if (t.findSend (target) == nullptr) t.sends.push_back ({ target, -12.0f, {} }); }, {});
    }

    void showSendMenu()
    {
        juce::PopupMenu menu;

        for (const auto& track : session.getSong().tracks)
            if (track.role == Track::Role::effect)
                menu.addItem (track.name, [this, id = track.id] { addSendTo (id); });

        menu.addSeparator();
        menu.addItem (utf8 ("Neue Effektspur mit Hall"), [this] { addSendTo (view.rack.addEffectTrack ("m4nu:hall", "Hall")); });
        menu.addItem (utf8 ("Neue Effektspur mit Delay"), [this] { addSendTo (view.rack.addEffectTrack ("m4nu:delay", "Delay")); });
        menu.addItem (utf8 ("Neue leere Effektspur"), [this] { addSendTo (view.rack.addEffectTrack ({}, "Effekt")); });
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addSend).withDeletionCheck (*this));
    }

    void showOutputMenu()
    {
        if (role == Track::Role::pads)
        {
            juce::PopupMenu menu;
            menu.addItem (utf8 ("Kanal auflösen (Pads bleiben erhalten)"), [this] { session.edit ([id = trackID] (Song& s) { s.removeTrack (id); }); });
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (output).withDeletionCheck (*this));
            return;
        }

        const auto current = session.getSong().findTrack (trackID)->output;
        const auto route = [this] (juce::int64 target) 
        {
            session.edit ([target, id = trackID] (Song& s)
            {
                if (auto* t = s.findTrack (id))
                    t->output = target;

                s.gatherGroups();
            });
        };
        juce::PopupMenu menu;
        menu.addItem ("Master", true, current == 0, [route] { route (0); });

        for (const auto& track : session.getSong().tracks)
            if (track.role == Track::Role::group)
                menu.addItem (track.name, true, current == track.id, [route, id = track.id] { route (id); });

        menu.addSeparator();
        menu.addItem ("Neue Gruppe", [this]
        {
            session.edit ([this] (Song& s)
            {
                const auto group = s.addTrack ("Gruppe", Track::Role::group).id;

                if (auto* track = s.findTrack (trackID))
                    track->output = group;

                s.gatherGroups();
            });
        });

        if (session.getSong().findTrack (trackID)->instrument.type == Instrument::Type::drums)
        {
            menu.addSeparator();
            menu.addSubMenu (utf8 ("Einzelausgänge für Pads"), getPadChannelMenu (session, trackID));
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (output).withDeletionCheck (*this));
    }

    MixerView& view;
    Session& session;
    juce::int64 trackID;
    Track::Role role = Track::Role::track;
    juce::Colour tint { Colours::outline };
    bool selected = false, automatedVolume = false, automatedPan = false, showsInput = false;

    juce::Label indexLabel, name, inputBadge, level;
    Fader volume;
    juce::Slider pan;
    juce::TextButton mute { "M" }, solo { "S" }, arm { "R" }, automation { "A" }, output, addPlugin { "+ Plugin" }, addSend { "+ Send" };
    juce::Component list;
    MouseViewport scroller;
    std::vector<std::unique_ptr<InsertRow>> inserts;
    std::vector<std::unique_ptr<SendRow>> sends;
    LevelMeter meter;
    juce::Rectangle<int> meterArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Channel)
};

//==============================================================================
MixerView::MixerView (Session& s, PlaybackEngine& e, PluginRack& r)  : session (s), engine (e), rack (r)
{
    setWantsKeyboardFocus (true);
    viewport.setViewedComponent (&strip, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollBarThickness (10);
    addAndMakeVisible (viewport);
    master = std::make_unique<Channel> (*this, Song::masterID);
    addAndMakeVisible (*master);
    session.addChangeListener (this);
    refresh();
}

MixerView::~MixerView()
{
    session.removeChangeListener (this);
}

void MixerView::changeListenerCallback (juce::ChangeBroadcaster*)      { refresh(); }

void MixerView::setSelectedTrack (juce::int64 trackID)
{
    if (std::exchange (selected, trackID) == trackID)
        return;

    for (auto& channel : channels)
        channel->refresh (channel->getTrackID() == selected);

}

void MixerView::select (juce::int64 trackID)
{
    if (trackID != Song::masterID && onSelect)
        onSelect (trackID);
}

void MixerView::refresh()
{
    const auto& tracks = session.getSong().tracks;

    if (! std::equal (tracks.begin(), tracks.end(), channels.begin(), channels.end(), [] (const auto& t, const auto& c) { return t.id == c->getTrackID(); }))
    {
        channels.clear();

        for (const auto& track : tracks)
            strip.addAndMakeVisible (*channels.emplace_back (std::make_unique<Channel> (*this, track.id)));

        resized();
    }

    bool changed = false;

    for (size_t i = 0; i < channels.size(); ++i)
    {
        channels[i]->refresh (channels[i]->getTrackID() == selected);

        // Pad channels are there for the mixer, so only a group hides them.
        const auto* drums = tracks[i].role == Track::Role::pads ? session.getSong().findTrack (tracks[i].output) : nullptr;

        if (const bool shows = ! session.getSong().isFolded (drums != nullptr ? *drums : tracks[i]); shows != channels[i]->isVisible())
        {
            channels[i]->setVisible (shows);
            changed = true;
        }
    }

    master->refresh (false);

    if (changed)
        resized();
}

void MixerView::update()
{
    for (auto& channel : channels)
        channel->update();

    master->update();
}

void MixerView::paint (juce::Graphics& g)       { g.fillAll (DesignTokens::background); }

void MixerView::resized()
{
    auto area = getLocalBounds();
    int width = 0;

    for (const auto& channel : channels)
        width += channel->isVisible() ? channelWidth : 0;

    master->setBounds (area.removeFromRight (masterWidth));
    area.removeFromRight (4);
    viewport.setBounds (area);
    strip.setSize (width, area.getHeight() - (width > area.getWidth() ? 10 : 0));

    int x = 0;

    for (auto& channel : channels)
        if (channel->isVisible())
        {
            channel->setBounds (std::exchange (x, x + channelWidth), 0, channelWidth, strip.getHeight());
        }
}
