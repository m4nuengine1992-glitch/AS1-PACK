#include "MixerView.h"

namespace
{
constexpr int wideChannel = 172, tallChannel = 124, tallFrom = 350, rowHeight = 21, narrowChannel = 58, tileWidth = 26, addWidth = 20;

juce::String toDecibels (double v)
{
    return v <= Song::silentDb ? juce::String ("aus") : juce::String (v, 1).replaceCharacter ('.', ',') + " dB";
}

/** With a cap to take hold of and a line at each step of the scale. */
struct Fader final : public juce::Slider
{
    Fader()  : Slider (LinearVertical, NoTextBox) {}

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds();
        const int middle = area.getCentreX();
        g.setColour (Colours::lane);
        g.fillRoundedRectangle (juce::Rectangle<int> (middle - 2, 6, 4, juce::jmax (0, area.getHeight() - 12)).toFloat(), 2.0f);

        if (area.getWidth() >= 40)
            for (const int dB : { 6, 3, 0, -3, -6, -12, -18, -24, -36, -60 })
            {
                g.setColour (dB == 0 ? Colours::text : Colours::outline);
                const auto y = (int) getPositionOfValue (dB);
                g.fillRect (middle - 13, y, 8, 1);
                g.fillRect (middle + 5, y, 8, 1);
            }

        const auto cap = juce::Rectangle<int> (juce::jmin (30, area.getWidth() - 4), area.getWidth() >= 40 ? 30 : 20).withCentre ({ middle, (int) getPositionOfValue (getValue()) }).toFloat();
        const auto colour = isEnabled() ? Colours::accent : Colours::outline;
        g.setGradientFill (juce::ColourGradient::vertical (colour.brighter (isMouseOverOrDragging() ? 0.35f : 0.15f), cap.getY(), colour.darker (0.45f), cap.getBottom()));
        g.fillRoundedRectangle (cap, 3.0f);
        g.setColour (Colours::lane);
        g.drawRoundedRectangle (cap, 3.0f, 1.0f);
        g.fillRect (cap.withSizeKeepingCentre (cap.getWidth() - 4.0f, 2.0f));
    }
};

/** A plugin in its place: switch on the left, name on the right. Upright, the switch is at the bottom and the name runs
    up from there, and it can be dragged to another place. */
struct InsertRow final : public juce::Component,
                         public juce::SettableTooltipClient
{
    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().reduced (0, 1);
        g.setColour (isMouseOver() ? Colours::key.brighter (0.1f) : Colours::key);
        g.fillRoundedRectangle (area.toFloat(), 3.0f);

        if (movable) // the selected channel is as light as they are
        {
            g.setColour (Colours::outline.withAlpha (0.6f));
            g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 3.0f, 1.0f);
        }

        const bool on = ! bypass && ! failed;
        const auto light = juce::Rectangle<float> (8.0f, 8.0f).withCentre (upright ? juce::Point<float> ((float) getWidth() * 0.5f, (float) getHeight() - 11.0f)
                                                                                    : juce::Point<float> (10.0f, (float) area.getCentreY()));
        g.setColour (on ? Colours::wave : Colours::outline);

        if (on)
            g.fillEllipse (light);
        else
            g.drawEllipse (light, 1.2f);

        g.setColour (on ? Colours::text : Colours::dim);
        g.setFont (juce::FontOptions (upright ? 14.0f : 12.5f));
        const auto text = failed ? "fehlt: " + name : name;

        if (upright)
        {
            const juce::Graphics::ScopedSaveState state (g);
            g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi).translated (0.0f, (float) getHeight()));
            g.drawText (text, juce::Rectangle<int> (getHeight(), getWidth()).withTrimmedLeft (switchSize).withTrimmedRight (5), juce::Justification::centredLeft);
            return;
        }

        g.drawText (text, area.withTrimmedLeft (20).withTrimmedRight (4), juce::Justification::centredLeft);
    }

    static constexpr int switchSize = 22;

    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }

    void mouseDown (const juce::MouseEvent&) override   { dragged = false; }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! movable || ! onDrag || e.mods.isPopupMenu() || ! (dragged || e.getDistanceFromDragStart() > 5))
            return;

        dragged = true;
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        onDrag (e);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (std::exchange (dragged, false))
        {
            setMouseCursor (juce::MouseCursor::NormalCursor);
            onDrop();
            return;
        }

        if (! getLocalBounds().contains (e.getPosition()))
            return;

        if (e.mods.isPopupMenu())
            onMenu();
        else if (upright ? e.y >= getHeight() - switchSize : e.x < 20)
            onSwitch();
        else
            onOpen();
    }

    juce::int64 id = 0;
    juce::String name;
    bool bypass = false, failed = false, upright = false, movable = false, dragged = false;
    std::function<void()> onOpen, onSwitch, onMenu, onDrop;
    std::function<void (const juce::MouseEvent&)> onDrag;
};

/** A new plugin: an empty place at the end of the chain, or a line of text in a list. */
struct AddButton final : public juce::TextButton
{
    AddButton()  : TextButton ("+ Plugin") {}

    void paintButton (juce::Graphics& g, bool isOver, bool isDown) override
    {
        if (! upright)
        {
            TextButton::paintButton (g, isOver, isDown);
            return;
        }

        const auto area = getLocalBounds().reduced (0, 1).toFloat().reduced (0.5f);
        g.setColour (isOver || isDown ? Colours::key.brighter (0.1f) : Colours::lane);
        g.fillRoundedRectangle (area, 3.0f);
        g.setColour (Colours::outline.withAlpha (0.6f));
        g.drawRoundedRectangle (area, 3.0f, 1.0f);
        g.setColour (isEnabled() ? Colours::text : Colours::outline);
        g.fillRect (area.withSizeKeepingCentre (9.0f, 1.5f));
        g.fillRect (area.withSizeKeepingCentre (1.5f, 9.0f));
    }

    bool upright = false;
};

/** Shows where in the chain a dragged plugin will go. */
struct DropLine final : public juce::Component
{
    DropLine()                                  { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override     { g.fillAll (Colours::text); }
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
namespace
{
void showSendMenuFor (juce::Component& button, Session& session, PluginRack& rack, juce::int64 trackID)
{
    const auto add = [&session, trackID] (juce::int64 target)
    {
        session.edit ([=] (Song& s) { if (auto* t = s.findTrack (trackID); t != nullptr && t->findSend (target) == nullptr) t->sends.push_back ({ target, -12.0f, {} }); });
    };
    juce::PopupMenu menu;

    for (const auto& track : session.getSong().tracks)
        if (track.role == Track::Role::effect)
            menu.addItem (track.name, [add, id = track.id] { add (id); });

    menu.addSeparator();
    menu.addItem (utf8 ("Neue Effektspur mit Hall"), [add, &rack] { add (rack.addEffectTrack ("m4nu:hall", "Hall")); });
    menu.addItem (utf8 ("Neue Effektspur mit Delay"), [add, &rack] { add (rack.addEffectTrack ("m4nu:delay", "Delay")); });
    menu.addItem (utf8 ("Neue leere Effektspur"), [add, &rack] { add (rack.addEffectTrack ({}, "Effekt")); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button).withDeletionCheck (button));
}

void showSendRowMenu (juce::Component& row, Session& session, juce::int64 trackID, juce::int64 target)
{
    const auto edit = [&session, trackID] (std::function<void (Track&)> change)
    {
        session.finishGesture();
        session.edit ([&] (Song& s) { if (auto* t = s.findTrack (trackID)) change (*t); });
    };
    const auto* owner = session.getSong().findTrack (trackID);
    const bool isBefore = owner != nullptr && std::any_of (owner->sends.begin(), owner->sends.end(), [=] (const auto& s) { return s.target == target && s.preFader; });
    juce::PopupMenu menu;
    menu.addItem (utf8 ("Pre-Fader (unabhängig von Pegel und Pan)"), true, isBefore, [=] { edit ([=] (Track& t) { if (auto* send = t.findSend (target)) send->preFader = ! isBefore; }); });
    menu.addItem ("Send entfernen", ! session.isRecording(), false, [=] { edit ([=] (Track& t) { std::erase_if (t.sends, [=] (const auto& s) { return s.target == target; }); }); });
    menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (row));
}

class TrackStrip final : public InsertStrip
{
public:
    TrackStrip (Session& s, PlaybackEngine& e, PluginRack& r, juce::int64 id)  : session (s), engine (e), rack (r), trackID (id)
    {
        addPlugin.upright = true; // only a plus
        addPlugin.setTooltip (utf8 ("Plugin hinzufügen"));
        addPlugin.onClick = [this] { ::showPluginMenu (addPlugin, rack, trackID); };
        addSend.setTooltip (utf8 ("Signalanteil an eine Effektspur senden"));
        addSend.onClick = [this] { showSendMenuFor (addSend, session, rack, trackID); };
        addPlugin.setWantsKeyboardFocus (false);
        addSend.setWantsKeyboardFocus (false);
        addAndMakeVisible (addPlugin);
        addChildComponent (addSend);
        addChildComponent (dropLine);
        setInterceptsMouseClicks (false, true); // what is free belongs to the header
    }

    void refresh() override
    {
        const auto& song = session.getSong();
        const auto* track = song.findTrack (trackID);

        if (track == nullptr)
            return;

        const bool idle = ! session.isRecording();
        hasSends = track->role == Track::Role::track || track->role == Track::Role::group || track->role == Track::Role::pads;
        addPlugin.setEnabled (idle);
        addSend.setEnabled (idle);

        // Rows are only made anew when their number changes, so none disappears under the mouse.
        while (inserts.size() > track->inserts.size())
            inserts.pop_back();

        while (inserts.size() < track->inserts.size())
        {
            auto& row = *inserts.emplace_back (std::make_unique<InsertRow>());
            row.movable = true;
            row.onOpen = [this, &row] { rack.open (row.id); };
            row.onSwitch = [this, &row] { switchInsert (session, rack, trackID, row.id); };
            row.onMenu = [this, &row] { showInsertMenu (*this, session, engine, rack, trackID, row.id); };
            row.onDrag = [this, &row] (const juce::MouseEvent& e) { dragInsert (row, e.getEventRelativeTo (this).getPosition()); };
            row.onDrop = [this, &row] { dropInsert (row.id); };
            addAndMakeVisible (row);
        }

        for (size_t i = 0; i < inserts.size(); ++i)
        {
            const auto& insert = track->inserts[i];
            const auto slot = engine.getPlugins().find (insert.id);
            const auto* source = insert.sidechain != 0 ? song.findTrack (insert.sidechain) : nullptr;
            auto& row = *inserts[i];
            row.id = insert.id;
            row.name = (source != nullptr ? source->name + utf8 (" → ") : juce::String()) + insert.name;
            row.bypass = insert.bypass || track->isFrozen();
            row.failed = slot != nullptr && slot->getProcessor() == nullptr;
            row.setTooltip (insert.name + utf8 (". Punkt: Bypass, Name: Plugin-Fenster, Rechtsklick: Menü") + (i > 0 || ! track->playsPlugin() ? utf8 (", Ziehen: Reihenfolge") : juce::String()));
            row.repaint();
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
                session.edit ([&] (Song& s) { if (auto* t = s.findTrack (trackID)) if (auto* send = t->findSend (row.target)) send->level = (float) row.getValue(); },
                              "send" + juce::String (row.target) + "/" + juce::String (trackID));
            };
            row.onMenu = [this, &row] { showSendRowMenu (row, session, trackID, row.target); };
            addAndMakeVisible (row);
        }

        for (size_t i = 0; i < sends.size(); ++i)
        {
            const auto& send = track->sends[i];
            const auto* target = song.findTrack (send.target);
            sends[i]->target = send.target;
            sends[i]->name = (send.preFader ? "Pre: " : "") + (target != nullptr ? target->name : juce::String());
            sends[i]->setEnabled (send.automation.isEmpty());
            sends[i]->setValue (send.level, juce::dontSendNotification);
            sends[i]->updateText();
            sends[i]->setTooltip (send.automation.isEmpty() ? utf8 ("Ziehen: Send-Pegel, Rechtsklick: Pre-Fader, entfernen") : juce::String ("Automatisiert"));
        }

        resized();
    }

    void resized() override
    {
        const int lines = juce::jmax (1, getHeight() / lineHeight), plusWidth = 22;
        const bool showsSends = hasSends && lines > 1;
        const int pluginLines = showsSends ? lines - 1 : lines;
        const juce::Font font (juce::FontOptions (12.5f));
        std::vector<int> widths;

        for (const auto& row : inserts)
            widths.push_back (juce::jmin (getWidth(), 30 + juce::GlyphArrangement::getStringWidthInt (font, row->name)));

        // As wide as their names, or all the same if that does not fit
        const auto place = [&]
        {
            int x = 0, line = 0;
            const auto put = [&] (juce::Component& c, int w)
            {
                if (x > 0 && x + w > getWidth())
                {
                    x = 0;
                    ++line;
                }

                c.setBounds (x, line * lineHeight, w, lineHeight - 1);
                x += w + gap;
            };

            for (size_t i = 0; i < inserts.size(); ++i)
                put (*inserts[i], widths[i]);

            put (addPlugin, plusWidth);
            return line < pluginLines;
        };

        if (! place())
        {
            const int perLine = ((int) inserts.size() + pluginLines) / pluginLines;
            std::fill (widths.begin(), widths.end(), juce::jmax (16, (getWidth() - (pluginLines == 1 ? plusWidth + gap : 0)) / juce::jmax (1, pluginLines == 1 ? (int) inserts.size() : perLine) - gap));
            place();
        }

        // Right below the plugins
        const int sendLine = addPlugin.getBottom() + 1;
        addSend.setVisible (showsSends);
        const int sendWidth = juce::jmin (112, sends.empty() ? 0 : (getWidth() - 56) / (int) sends.size() - gap);
        int x = 0;

        for (auto& row : sends)
        {
            row->setVisible (showsSends);
            row->setBounds (std::exchange (x, x + sendWidth + gap), sendLine, sendWidth, lineHeight - 2);
        }

        addSend.setBounds (x, sendLine, 56, lineHeight - 2);
    }

private:
    void dragInsert (const InsertRow& row, juce::Point<int> at)
    {
        const auto* track = session.getSong().findTrack (trackID);
        dropPlace = -1;

        if (track != nullptr && ! session.isRecording() && ! (track->playsPlugin() && &row == inserts.front().get()))
        {
            const int line = juce::jlimit (0, juce::jmax (0, inserts.back()->getY() / lineHeight), at.y / lineHeight);
            size_t place = track->playsPlugin() ? 1 : 0;

            while (place < inserts.size() && (inserts[place]->getY() / lineHeight < line || (inserts[place]->getY() / lineHeight == line && at.x > inserts[place]->getBounds().getCentreX())))
                ++place;

            const auto own = (size_t) (std::find_if (inserts.begin(), inserts.end(), [&] (const auto& i) { return i.get() == &row; }) - inserts.begin());
            dropPlace = (int) (place > own ? place - 1 : place);

            if (dropPlace == (int) own)
                dropPlace = -1;

            // At the end of the line that the mouse is on, not at the start of the next one
            const bool before = place < inserts.size() && inserts[place]->getY() / lineHeight == line;
            const auto edge = before ? inserts[place]->getBounds().getTopLeft().translated (-2, 0) : inserts[place - 1]->getBounds().getTopRight().translated (1, 0);
            dropLine.setBounds (juce::jmax (0, edge.x), edge.y, 2, lineHeight - 1);
        }

        dropLine.setVisible (dropPlace >= 0);
        dropLine.toFront (false);
    }

    void dropInsert (juce::int64 insertID)
    {
        dropLine.setVisible (false);

        if (const int place = std::exchange (dropPlace, -1); place >= 0 && ! session.isRecording())
            session.edit ([=, id = trackID] (Song& s) { if (auto* t = s.findTrack (id)) t->moveInsert (insertID, place); });
    }

    static constexpr int lineHeight = 22, gap = 3;
    Session& session;
    PlaybackEngine& engine;
    PluginRack& rack;
    const juce::int64 trackID;
    bool hasSends = false;
    int dropPlace = -1;
    std::vector<std::unique_ptr<InsertRow>> inserts;
    std::vector<std::unique_ptr<SendRow>> sends;
    AddButton addPlugin;
    juce::TextButton addSend { "+ Send" };
    DropLine dropLine;
};
}

std::unique_ptr<InsertStrip> makeInsertStrip (Session& session, PlaybackEngine& engine, PluginRack& rack, juce::int64 trackID)
{
    return std::make_unique<TrackStrip> (session, engine, rack, trackID);
}

//==============================================================================
class MixerView::Channel final : public juce::Component
{
public:
    /** Everything, only the plugins and the fader with pan and switches, or only sends and output. */
    enum class Look { full, narrow, slots };

    Channel (MixerView& v, juce::int64 id, Look l = Look::full)  : view (v), session (v.session), trackID (id), look (l)
    {
        name.setColour (juce::Label::textColourId, Colours::text);
        name.setInterceptsMouseClicks (false, false);
        name.setFont (juce::FontOptions (13.5f, juce::Font::bold));

        volume.setRange (-60.0, 6.0, 0.1);
        volume.setSkewFactorFromMidPoint (-12.0);
        volume.setDoubleClickReturnValue (true, 0.0);
        volume.textFromValueFunction = toDecibels;
        volume.onValueChange = [this] { edit ([this] (Track& t) { t.volume = (float) volume.getValue(); }, "volume"); };
        pan.setRange (-1.0, 1.0, 0.01);
        pan.setDoubleClickReturnValue (true, 0.0);
        pan.textFromValueFunction = [] (double value)
        {
            const int percent = juce::roundToInt (std::abs (value) * 100.0);
            return percent == 0 ? juce::String ("Mitte") : (value < 0.0 ? "L " : "R ") + juce::String (percent);
        };
        pan.onValueChange = [this] { edit ([this] (Track& t) { t.pan = (float) pan.getValue(); }, "pan"); };

        for (auto* slider : std::initializer_list<juce::Slider*> { &volume, &pan })
        {
            slider->onDragStart = slider->onDragEnd = [this] { session.finishGesture(); };
            slider->setScrollWheelEnabled (false);
            slider->setPopupDisplayEnabled (true, true, nullptr);
        }

        level.setFont (juce::FontOptions (11.0f));
        level.setColour (juce::Label::textColourId, Colours::dim);
        level.setJustificationType (juce::Justification::centred);
        level.setBorderSize ({});

        mute.setTooltip ("Stumm");
        mute.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
        mute.setColour (juce::TextButton::textColourOnId, Colours::onAccent);
        solo.setTooltip ("Solo");
        solo.setColour (juce::TextButton::buttonOnColourId, Colours::wave);
        solo.setColour (juce::TextButton::textColourOnId, Colours::onAccent);
        mute.onClick = [this] { edit ([] (Track& t) { t.mute = ! t.mute; }, "mute"); session.finishGesture(); };
        solo.onClick = [this] { edit ([] (Track& t) { t.solo = ! t.solo; }, "solo"); session.finishGesture(); };
        arm.setTooltip (utf8 ("Aufnahmebereit (Strg: mehrere Spuren)"));
        arm.setColour (juce::TextButton::buttonOnColourId, Colours::red);
        arm.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        arm.onClick = [this]
        {
            const auto own = trackID;
            const bool several = juce::ModifierKeys::currentModifiers.isCtrlDown();
            session.edit ([=] (Song& s) { s.toggleArmed (own, several); });
            view.select (own);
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
        scroller.setScrollBarThickness (7);

        for (auto* component : std::initializer_list<juce::Component*> { &name, &scroller, &volume, &pan, &level, &mute, &solo, &arm, &automation, &output })
            addAndMakeVisible (component);

        list.addAndMakeVisible (addSend);
        addChildComponent (dropLine);
        putPlugins();

        for (auto* component : std::initializer_list<juce::Component*> { &volume, &pan, &mute, &solo, &arm, &automation, &output, &addPlugin, &addSend, &scroller })
            component->setWantsKeyboardFocus (false);
    }

    juce::int64 getTrackID() const noexcept     { return trackID; }
    void setTrackID (juce::int64 id) noexcept   { trackID = id; }

    void setLook (Look newLook)
    {
        if (std::exchange (look, newLook) != newLook)
        {
            putPlugins();
            resized();
        }
    }

    /** How wide it wants to be on a desk. */
    int getNarrowWidth() const      { return narrowChannel + (int) inserts.size() * tileWidth + addWidth; }

    void setShowsPlugins (bool shouldShow)
    {
        if (std::exchange (showsPlugins, shouldShow) != shouldShow)
        {
            putPlugins();
            resized();
        }
    }

    void refresh (bool isSelected)
    {
        const auto& song = session.getSong();
        const auto* track = song.findTrack (trackID);

        if (track == nullptr)
            return;

        selected = isSelected;
        role = track->role;
        const auto at = std::find_if (song.tracks.begin(), song.tracks.end(), [this] (const auto& t) { return t.id == trackID; });
        const auto channel = at != song.tracks.end() ? "channel/" + juce::String ((int) (at - song.tracks.begin()) + 1) + "/" : juce::String ("master/");
        setControlTarget (volume, channel + "volume");
        setControlTarget (pan, channel + "pan");
        setControlTarget (mute, channel + "mute");
        setControlTarget (solo, channel + "solo");
        setControlTarget (arm, track->isBus() ? juce::String() : channel + "arm");
        colour = track->colour;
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
        solo.setVisible (role != Track::Role::master && look != Look::slots);
        arm.setVisible (! track->isBus() && look != Look::slots);
        arm.setToggleState (track->armed, juce::dontSendNotification);
        arm.setEnabled (! session.isRecording());
        showsInput = track->armed && ! track->isInstrument();
        output.setVisible ((role == Track::Role::track || role == Track::Role::pads) && look != Look::narrow);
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
            row.onDrag = [this, &row] (const juce::MouseEvent& e) { dragInsert (row, e.getEventRelativeTo (this).x); };
            row.onDrop = [this, &row] { dropInsert (row.id); };
            putPlugin (row);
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
            const bool moves = look == Look::narrow && (i > 0 || ! track->playsPlugin());
            inserts[i]->setTooltip (insert.name + utf8 (". Punkt: Bypass, Name: Plugin-Fenster, Rechtsklick: Menü") + (moves ? utf8 (", Ziehen: Reihenfolge") : juce::String()));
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
        if (look == Look::slots)
            return;

        // An armed track shows what comes in, so the level can be set before recording.
        const float in = view.engine.readInputPeak (trackID);
        meter.update (showsInput ? in : view.engine.getTrackPeak (trackID, 0), showsInput ? in : view.engine.getTrackPeak (trackID, 1));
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
        const auto area = getLocalBounds().withTrimmedRight (4);
        g.setColour (selected ? Colours::panel.brighter (0.08f) : Colours::panel);
        g.fillRect (area);
        g.setColour (selected ? Colours::accent : role == Track::Role::track ? Colours::line : Colours::outline);
        g.fillRect (area.withHeight (role == Track::Role::track && ! selected ? 1 : 2));

        if (colour > 0)
        {
            g.setColour (Colours::forTrack (colour));
            g.fillRect (area.withHeight (4));
        }

        if (isTall())
        {
            g.setColour (Colours::dim);
            g.setFont (juce::FontOptions (10.5f));

            for (const int dB : { 6, 0, -6, -12, -24, -36, -60 })
                g.drawText (dB == -60 ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")) : juce::String (std::abs (dB)), 4, volume.getY() + (int) volume.getPositionOfValue (dB) - 6, 20, 12, juce::Justification::centredRight, false);

            // The strip for the name at the bottom, like on a desk
            g.setColour (selected ? Colours::accent : colour > 0 ? Colours::forTrack (colour).darker (0.3f) : Colours::key);
            g.fillRect (name.getBounds().withX (0).withWidth (area.getWidth()));
        }

        if (look == Look::slots)
        {
            g.setColour (Colours::dim);
            g.setFont (juce::FontOptions (11.5f));
            if (output.isVisible())
                g.drawText ("Ausgang", output.getBounds().withX (name.getX()).withWidth (60), juce::Justification::centredLeft, false);

            return;
        }

        // Two upright bars
        auto bars = meterArea;

        for (const float value : meter.levels)
        {
            const auto bar = bars.removeFromLeft (isTall() ? 7 : 4);
            bars.removeFromLeft (1);
            const float dB = juce::Decibels::gainToDecibels (value, -60.0f);
            g.setColour (Colours::lane);
            g.fillRect (bar);
            g.setColour (dB >= 0.0f ? Colours::red : Colours::wave);
            g.fillRect (bar.withTop (bar.getBottom() - juce::roundToInt ((float) bar.getHeight() * juce::jlimit (0.0f, 1.0f, (dB + 60.0f) / 60.0f))));
        }
    }

    bool isTall() const     { return look == Look::full && getHeight() >= tallFrom; }

    void placeRows (juce::Rectangle<int> area)
    {
        scroller.setBounds (area);

        int y = 0;
        const int rows = (showsPlugins ? (int) inserts.size() + 1 : 0) + (int) sends.size() + (addSend.isVisible() ? 1 : 0);
        const int width = area.getWidth() - (rows * rowHeight + 5 > area.getHeight() ? 8 : 0);
        const auto place = [&] (juce::Component& component) { component.setBounds (0, y, width, rowHeight - 1); y += rowHeight; };

        if (showsPlugins)
        {
            for (auto& row : inserts)
                place (*row);

            place (addPlugin);
            y += 5;
        }

        for (auto& row : sends)
            place (*row);

        if (addSend.isVisible())
            place (addSend);

        list.setSize (width, y);
    }

    /** Name, below it the plugins from left to right and then pan, fader with its meter, level, switches. */
    void placeNarrow()
    {
        auto area = getLocalBounds().withTrimmedRight (4).reduced (4, 5);
        name.setBounds (area.removeFromTop (20));
        area.removeFromTop (3);

        auto chain = area.removeFromLeft (juce::jmax (0, area.getWidth() - (narrowChannel - 12)));
        addPlugin.setBounds (chain.removeFromRight (juce::jmin (addWidth, chain.getWidth())).withTrimmedRight (4));
        chainArea = chain;

        // They move together if there is no room, which only the master can come to.
        for (size_t i = 0; i < inserts.size(); ++i)
        {
            const auto edge = [&] (size_t n) { return chain.getX() + chain.getWidth() * (int) n / (int) inserts.size(); };
            inserts[i]->setBounds (edge (i), chain.getY(), edge (i + 1) - edge (i) - 2, chain.getHeight());
        }

        pan.setBounds (area.removeFromTop (18));
        area.removeFromTop (3);
        auto buttons = area.removeFromBottom (20);
        const int width = solo.isVisible() ? (buttons.getWidth() - 2) / 2 : buttons.getWidth();
        mute.setBounds (buttons.removeFromLeft (width));
        buttons.removeFromLeft (2);
        solo.setBounds (buttons);
        area.removeFromBottom (3);
        arm.setBounds (area.removeFromBottom (20)); // stays empty on a bus, so that all faders have one length
        area.removeFromBottom (3);
        level.setBounds (area.removeFromBottom (15));
        meterArea = area.removeFromRight (10).reduced (0, 6);
        area.removeFromRight (3);
        volume.setBounds (area);
    }

    /** Name, plugins and sends, output and automation. */
    void placeSlots()
    {
        auto area = getLocalBounds().withTrimmedRight (4).reduced (8, 6);
        name.setBounds (area.removeFromTop (20));
        area.removeFromTop (4);
        area.setWidth (juce::jmin (area.getWidth(), 340));
        automation.setBounds (area.removeFromBottom (22));

        if (output.isVisible())
        {
            area.removeFromBottom (4);
            output.setBounds (area.removeFromBottom (22).withTrimmedLeft (60));
        }

        area.removeFromBottom (6);
        placeRows (area);
    }

    /** From the top down: plugins and sends, output, pan, switches, fader, name. */
    void placeTall()
    {
        auto area = getLocalBounds().withTrimmedRight (4);
        name.setBounds (area.removeFromBottom (24).withTrimmedLeft (4).withTrimmedRight (4));
        area = area.reduced (6, 5);
        placeRows (area.removeFromTop (juce::jlimit (4 * rowHeight + 5, 12 * rowHeight, area.getHeight() * 36 / 100)));
        area.removeFromTop (5);

        if (role != Track::Role::master)
        {
            output.setBounds (area.removeFromTop (22));
            area.removeFromTop (5);
        }

        pan.setBounds (area.removeFromTop (20));
        area.removeFromTop (4);
        auto buttons = area.removeFromTop (22);
        const int count = arm.isVisible() ? 4 : solo.isVisible() ? 3 : 2, width = (buttons.getWidth() - (count - 1) * 3) / count;

        for (auto* button : { &arm, &mute, &solo, &automation })
            if (button->isVisible())
            {
                button->setBounds (buttons.removeFromLeft (width));
                buttons.removeFromLeft (3);
            }

        area.removeFromTop (6);
        level.setBounds (area.removeFromBottom (18));
        meterArea = area.removeFromRight (15).withTrimmedTop (6).withTrimmedBottom (6);
        area.removeFromRight (4);
        area.removeFromLeft (20);
        volume.setBounds (area);
    }

    void resized() override
    {
        name.setJustificationType (isTall() || look == Look::narrow ? juce::Justification::centred : juce::Justification::centredLeft);
        name.setColour (juce::Label::textColourId, isTall() && selected ? Colours::onAccent : Colours::text);
        name.setFont (juce::FontOptions (look == Look::narrow ? 12.0f : 13.5f, juce::Font::bold));
        name.setMinimumHorizontalScale (look == Look::narrow ? 0.75f : 1.0f);
        name.setBorderSize (look == Look::full ? juce::BorderSize<int> (1, 5, 1, 5) : juce::BorderSize<int> (0));
        automation.setButtonText (look == Look::slots ? "Automation" : "A");
        addPlugin.setTooltip (look == Look::narrow ? utf8 ("Plugin hinzufügen") : juce::String());

        for (auto* component : std::initializer_list<juce::Component*> { &volume, &pan, &level, &mute })
            component->setVisible (look != Look::slots);

        for (auto* component : std::initializer_list<juce::Component*> { &scroller, &automation })
            component->setVisible (look != Look::narrow);

        if (look != Look::full)
        {
            look == Look::narrow ? placeNarrow() : placeSlots();
            return;
        }

        if (isTall())
        {
            placeTall();
            return;
        }

        auto area = getLocalBounds().withTrimmedRight (4).reduced (6, 5);
        name.setBounds (area.removeFromTop (20));
        area.removeFromTop (3);
        auto buttons = area.removeFromBottom (22);

        if (arm.isVisible())
        {
            arm.setBounds (buttons.removeFromLeft (24));
            buttons.removeFromLeft (3);
        }

        mute.setBounds (buttons.removeFromLeft (24));
        buttons.removeFromLeft (3);

        if (solo.isVisible())
        {
            solo.setBounds (buttons.removeFromLeft (24));
            buttons.removeFromLeft (3);
        }

        automation.setBounds (buttons.removeFromLeft (24));
        buttons.removeFromLeft (3);
        output.setBounds (buttons);
        area.removeFromBottom (4);

        auto left = area.removeFromLeft (46);
        area.removeFromLeft (4);
        pan.setBounds (left.removeFromTop (18));
        level.setBounds (left.removeFromBottom (15));
        meterArea = left.removeFromRight (10).reduced (0, 4);
        volume.setBounds (left);
        placeRows (area);
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        if (look != Look::slots)
            view.select (trackID);
    }

private:
    /** On a desk the plugins are in the channel itself, elsewhere in the list with the sends. */
    void putPlugin (InsertRow& row)
    {
        row.upright = row.movable = look == Look::narrow;
        (row.upright ? static_cast<juce::Component&> (*this) : list).addChildComponent (row);
        row.setVisible (showsPlugins);
    }

    void putPlugins()
    {
        for (auto& row : inserts)
            putPlugin (*row);

        (look == Look::narrow ? static_cast<juce::Component&> (*this) : list).addChildComponent (addPlugin);
        addPlugin.upright = look == Look::narrow;
        addPlugin.setVisible (showsPlugins);
    }

    void dragInsert (const InsertRow& row, int x)
    {
        const auto* track = session.getSong().findTrack (trackID);
        dropPlace = -1;

        if (track != nullptr && ! session.isRecording() && ! (track->playsPlugin() && ! inserts.empty() && &row == inserts.front().get()))
        {
            // The gap that is nearest, but none before an instrument
            size_t gap = track->playsPlugin() ? 1 : 0;

            while (gap < inserts.size() && x > inserts[gap]->getBounds().getCentreX())
                ++gap;

            const auto own = (size_t) (std::find_if (inserts.begin(), inserts.end(), [&] (const auto& i) { return i.get() == &row; }) - inserts.begin());
            dropPlace = (int) (gap > own ? gap - 1 : gap);

            const int edge = gap < inserts.size() ? inserts[gap]->getX() - 2 : inserts.back()->getRight();
            dropLine.setBounds (edge, chainArea.getY(), 2, chainArea.getHeight());

            if (dropPlace == (int) own)
                dropPlace = -1;
        }

        dropLine.setVisible (dropPlace >= 0);
        dropLine.toFront (false);
    }

    void dropInsert (juce::int64 insertID)
    {
        dropLine.setVisible (false);

        if (const int place = std::exchange (dropPlace, -1); place >= 0 && ! session.isRecording())
            edit ([=] (Track& t) { t.moveInsert (insertID, place); }, {});
    }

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
    Look look;
    Track::Role role = Track::Role::track;
    int colour = 0;
    bool selected = false, automatedVolume = false, automatedPan = false, showsPlugins = true, showsInput = false;
    int dropPlace = -1;
    juce::Rectangle<int> chainArea;

    juce::Label name, level;
    Fader volume;
    juce::Slider pan { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::TextButton mute { "M" }, solo { "S" }, arm { "R" }, automation { "A" }, output, addSend { "+ Send" };
    AddButton addPlugin;
    juce::Component list;
    MouseViewport scroller;
    std::vector<std::unique_ptr<InsertRow>> inserts;
    std::vector<std::unique_ptr<SendRow>> sends;
    DropLine dropLine;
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
    slots = std::make_unique<Channel> (*this, Song::masterID, Channel::Look::slots);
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

    masterSelected = false;

    for (auto& channel : channels)
        channel->refresh (channel->getTrackID() == selected);

    master->refresh (false);
    refreshSlots();
}

void MixerView::select (juce::int64 trackID)
{
    // The master is not a track of the arrangement, so only the desk selects it.
    if (const bool isMaster = trackID == Song::masterID; isMaster ? desk : masterSelected)
    {
        masterSelected = isMaster;

        for (auto& channel : channels)
            channel->refresh (! isMaster && channel->getTrackID() == trackID);

        master->refresh (isMaster);
        refreshSlots();
    }

    if (trackID != Song::masterID && onSelect)
        onSelect (trackID);
}

void MixerView::refreshSlots()
{
    slots->setTrackID (! masterSelected && session.getSong().findTrack (selected) != nullptr ? selected : Song::masterID);
    slots->refresh (false);
}

juce::Component& MixerView::getSlots()                  { return *slots; }
void MixerView::setSlotsShowPlugins (bool shouldShow)   { slots->setShowsPlugins (shouldShow); }

void MixerView::setDesk (bool isDesk)
{
    if (std::exchange (desk, isDesk) == isDesk)
        return;

    masterSelected = masterSelected && desk;
    master->setLook (desk ? Channel::Look::narrow : Channel::Look::full);

    for (auto& channel : channels)
        channel->setLook (desk ? Channel::Look::narrow : Channel::Look::full);

    refresh();
    resized();
}

void MixerView::refresh()
{
    const auto& tracks = session.getSong().tracks;

    if (! std::equal (tracks.begin(), tracks.end(), channels.begin(), channels.end(), [] (const auto& t, const auto& c) { return t.id == c->getTrackID(); }))
    {
        channels.clear();

        for (const auto& track : tracks)
            strip.addAndMakeVisible (*channels.emplace_back (std::make_unique<Channel> (*this, track.id, desk ? Channel::Look::narrow : Channel::Look::full)));

        resized();
    }

    bool changed = false;

    for (size_t i = 0; i < channels.size(); ++i)
    {
        channels[i]->refresh (! masterSelected && channels[i]->getTrackID() == selected);

        // Pad channels are there for the mixer, so only a group hides them.
        const auto* drums = tracks[i].role == Track::Role::pads ? session.getSong().findTrack (tracks[i].output) : nullptr;

        if (const bool shows = ! session.getSong().isFolded (drums != nullptr ? *drums : tracks[i]); shows != channels[i]->isVisible())
        {
            channels[i]->setVisible (shows);
            changed = true;
        }
    }

    master->refresh (masterSelected);
    refreshSlots();

    // On a desk a channel grows with its plugins.
    if (changed || desk)
        resized();
}

void MixerView::update()
{
    for (auto& channel : channels)
        channel->update();

    master->update();
}

void MixerView::paint (juce::Graphics& g)       { g.fillAll (Colours::lane); }

void MixerView::resized()
{
    auto area = getLocalBounds();
    const int usual = area.getHeight() >= tallFrom + 10 ? tallChannel : wideChannel;
    const auto widthOf = [&] (const Channel& channel) { return desk ? channel.getNarrowWidth() : usual; };
    int width = 0;

    for (const auto& channel : channels)
        width += channel->isVisible() ? widthOf (*channel) : 0;

    if (desk)
    {
        master->setBounds (area.removeFromLeft (juce::jmin (widthOf (*master), juce::jmax (narrowChannel + addWidth, area.getWidth() / 2))));
        area.removeFromLeft (4);
    }
    else
    {
        master->setBounds (area.removeFromRight (usual));
        area.removeFromRight (6);
    }

    viewport.setBounds (area);
    strip.setSize (width, area.getHeight() - (width > area.getWidth() ? 10 : 0));

    int x = 0;

    for (auto& channel : channels)
        if (channel->isVisible())
        {
            const int own = widthOf (*channel);
            channel->setBounds (std::exchange (x, x + own), 0, own, strip.getHeight());
        }
}
