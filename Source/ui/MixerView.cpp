#include "MixerView.h"
#include "Stage.h"

namespace
{
constexpr int wideChannel = 132, tallChannel = 104, tallFrom = 220, rowHeight = 17;
const juce::Colour ledGreen { 0xff3fbe74 }, ledAmber { 0xffd2ae4e }, capSteel { 0xffc5cedd };
const juce::Colour plate { 0xff252B35 }, plateDark { 0xff1B1F27 }, recess { 0xff101217 };

juce::String toDecibels (double v)
{
    return v <= Song::silentDb ? juce::String ("aus") : juce::String (v, 1).replaceCharacter ('.', ',') + " dB";
}

juce::Colour meterLed (float along)
{
    return along > 0.93f ? Colours::red : along > 0.78f ? ledAmber : ledGreen;
}

void paintUprightMeter (juce::Graphics& g, juce::Rectangle<int> bar, float level, float peak)
{
    const auto well = bar.toFloat();
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillRoundedRectangle (well.translated (0.0f, 1.0f), 2.0f);
    g.setColour (juce::Colour (0xff0c1018));
    g.fillRoundedRectangle (well, 2.0f);
    g.setColour (Colours::line.darker (0.2f));
    g.drawRoundedRectangle (well.reduced (0.5f), 2.0f, 1.0f);

    auto face = bar.reduced (2, 2);
    const auto clip = face.removeFromTop (juce::jmin (5, face.getHeight() / 8));
    face.removeFromTop (1);
    const bool clipped = peak >= 0.99f || level >= 0.99f;
    g.setColour (clipped ? Colours::red : juce::Colour (0xff2a1216));
    g.fillRoundedRectangle (clip.toFloat(), 1.0f);

    const int segments = juce::jmax (12, face.getHeight() / 5);
    const float lit = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (level, -60.0f) + 60.0f) / 60.0f) * (float) segments;
    const float held = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (peak, -60.0f) + 60.0f) / 60.0f);
    const float gap = 1.0f;
    const float height = juce::jmax (1.0f, ((float) face.getHeight() - gap * (float) (segments - 1)) / (float) segments);

    for (int i = 0; i < segments; ++i)
    {
        const float along = ((float) i + 0.5f) / (float) segments;
        auto led = juce::Rectangle<float> ((float) face.getX(), (float) face.getBottom() - (float) (i + 1) * height - (float) i * gap, (float) face.getWidth(), height);
        const bool on = (float) i < lit;
        const auto colour = meterLed (along);
        g.setColour (on ? colour : colour.withMultipliedBrightness (0.18f));
        g.fillRect (led);

        if (on)
        {
            g.setColour (colour.brighter (0.35f).withAlpha (0.55f));
            g.fillRect (led.withHeight (juce::jmin (1.2f, led.getHeight())));
        }
    }

    if (held > 0.02f)
    {
        const float y = (float) face.getBottom() - held * (float) face.getHeight();
        g.setColour (held > 0.93f ? Colours::red : Colours::text);
        g.fillRect ((float) face.getX(), y, (float) face.getWidth(), 1.5f);
    }
}

/** A desk fader: groove, scale and a steel cap with a grip. */
struct Fader final : public juce::Slider
{
    Fader()  : Slider (LinearVertical, NoTextBox) {}

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds();
        const int middle = area.getCentreX();
        const auto slot = juce::Rectangle<float> ((float) middle - 3.5f, 10.0f, 7.0f, (float) juce::jmax (0, area.getHeight() - 20));
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillRoundedRectangle (slot.translated (0.0f, 1.0f), 3.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0b0e14), slot.getX(), 0.0f, Colours::lane.brighter (0.12f), slot.getRight(), 0.0f, false));
        g.fillRoundedRectangle (slot, 3.0f);
        g.setColour (Colours::outline.withAlpha (0.45f));
        g.drawRoundedRectangle (slot.reduced (0.5f), 3.0f, 1.0f);

        if (area.getWidth() >= 36)
            for (const int dB : { 6, 3, 0, -3, -6, -12, -18, -24, -36, -60 })
            {
                g.setColour (dB == 0 ? Colours::text : Colours::outline.withAlpha (0.85f));
                const auto y = (int) getPositionOfValue (dB);
                const int tick = dB == 0 ? 9 : dB % 6 == 0 ? 7 : 4;
                g.fillRect (middle - 5 - tick, y, tick, dB == 0 ? 2 : 1);
                g.fillRect (middle + 5, y, tick, dB == 0 ? 2 : 1);
            }

        const int capH = area.getWidth() >= 36 ? 28 : 22;
        const int capW = juce::jmin (area.getWidth() >= 36 ? 26 : 22, area.getWidth() - 2);
        const auto cap = juce::Rectangle<int> (capW, capH).withCentre ({ middle, (int) getPositionOfValue (getValue()) }).toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillRoundedRectangle (cap.translated (0.0f, 1.4f), 2.0f);
        const auto body = isEnabled() ? (isMouseOverOrDragging() ? juce::Colour (0xff3a4252) : juce::Colour (0xff2c3340)) : Colours::outline;
        g.setGradientFill (juce::ColourGradient::vertical (body.brighter (0.18f), cap.getY(), body.darker (0.35f), cap.getBottom()));
        g.fillRoundedRectangle (cap, 2.0f);
        g.setColour (capSteel.withAlpha (isEnabled() ? 0.85f : 0.4f));
        g.fillRect (cap.getX() + 1.0f, cap.getY() + 2.0f, 2.0f, cap.getHeight() - 4.0f);
        g.fillRect (cap.getRight() - 3.0f, cap.getY() + 2.0f, 2.0f, cap.getHeight() - 4.0f);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawRoundedRectangle (cap.reduced (0.5f), 2.0f, 1.0f);
        g.setColour (isEnabled() ? juce::Colours::white : Colours::dim);
        g.fillRect (cap.withSizeKeepingCentre (cap.getWidth() - 8.0f, 2.0f));
    }
};

/** Pan as a desk knob, with a tick ring and the pointer at the value. */
struct PanKnob final : public juce::Slider
{
    PanKnob()  : Slider (RotaryHorizontalVerticalDrag, NoTextBox)
    {
        setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().toFloat().reduced (1.0f);
        const float size = juce::jmin (area.getWidth(), area.getHeight());
        auto ring = juce::Rectangle<float> (size, size).withCentre (area.getCentre());
        const auto centre = ring.getCentre();
        const auto start = getRotaryParameters().startAngleRadians, end = getRotaryParameters().endAngleRadians;

        for (int i = 0; i <= 10; ++i)
        {
            const float angle = start + (end - start) * (float) i / 10.0f;
            const bool major = i == 0 || i == 5 || i == 10;
            g.setColour (major ? Colours::text.withAlpha (0.8f) : Colours::outline.withAlpha (0.7f));
            g.drawLine ({ centre.getPointOnCircumference (size * (major ? 0.42f : 0.45f), angle), centre.getPointOnCircumference (size * 0.50f, angle) }, major ? 1.6f : 1.0f);
        }

        auto knob = ring.reduced (size * 0.18f);
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.fillEllipse (knob.translated (0.0f, 1.4f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4a5568), knob.getX(), knob.getY(), juce::Colour (0xff171c27), knob.getRight(), knob.getBottom(), false));
        g.fillEllipse (knob);
        g.setColour (juce::Colour (0xff0e121a));
        g.drawEllipse (knob.reduced (knob.getWidth() * 0.22f), 1.2f);
        g.setColour (isEnabled() ? juce::Colour (0xff6d7a90) : Colours::line);
        g.drawEllipse (knob.reduced (0.6f), 1.1f);

        const auto angle = juce::jmap ((float) valueToProportionOfLength (getValue()), 0.0f, 1.0f, start, end);
        const auto tip = centre.getPointOnCircumference (knob.getWidth() * 0.40f, angle);
        const auto root = centre.getPointOnCircumference (knob.getWidth() * 0.10f, angle);
        g.setColour (isEnabled() ? capSteel : Colours::dim);
        g.drawLine ({ root, tip }, 2.2f);
        g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (centre));
    }
};

/** Mute, solo, arm and automation as desk switches with a lamp. */
struct DeskButton final : public juce::TextButton
{
    using TextButton::TextButton;

    void paintButton (juce::Graphics& g, bool isOver, bool isDown) override
    {
        auto key = getLocalBounds().toFloat().reduced (0.5f);
        const bool on = getToggleState();
        auto lamp = findColour (buttonOnColourId);
        auto fill = on ? lamp.darker (0.15f) : juce::Colour (0xff232a38);

        if (! isEnabled())
            fill = fill.withMultipliedAlpha (0.45f);
        else if (isDown)
            fill = fill.darker (0.12f);
        else if (isOver)
            fill = fill.brighter (0.08f);

        g.setColour (juce::Colour (0xff0c1018));
        g.fillRoundedRectangle (key, 1.5f);
        g.setColour (fill);
        g.fillRoundedRectangle (key.reduced (1.0f), 1.2f);
        const auto led = juce::Rectangle<float> (4.0f, 4.0f).withCentre ({ key.getCentreX(), key.getY() + 4.5f });
        g.setColour (on ? lamp.brighter (0.2f) : lamp.withMultipliedBrightness (0.28f));
        g.fillEllipse (led);
        g.setColour ((on ? findColour (textColourOnId) : Colours::dim).withMultipliedAlpha (isEnabled() ? 1.0f : 0.5f));
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText (getButtonText(), getLocalBounds().withTrimmedTop (6), juce::Justification::centred);
    }
};

/** Empty insert and routing text on the channel plate. */
struct SlotButton final : public juce::TextButton
{
    using TextButton::TextButton;

    void paintButton (juce::Graphics& g, bool isOver, bool isDown) override
    {
        if (isOver || isDown)
        {
            g.setColour (juce::Colours::white.withAlpha (isDown ? 0.08f : 0.04f));
            g.fillRect (getLocalBounds());
        }

        g.setColour (isEnabled() ? (isOver ? Colours::text : Colours::dim) : Colours::outline);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (getButtonText(), getLocalBounds().reduced (3, 0), juce::Justification::centredLeft);
    }
};

/** A plugin: switch on the left, name on the right. */
struct InsertRow final : public juce::Component,
                         public juce::SettableTooltipClient
{
    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds();
        g.setColour (isMouseOver() ? plate.brighter (0.08f) : plateDark);
        g.fillRect (area);
        g.setColour (recess);
        g.fillRect (area.withHeight (1));

        const bool on = ! bypass && ! failed;
        const auto light = juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ 10.0f, (float) area.getCentreY() });
        g.setColour (on ? juce::Colour (0xff3fbe74) : Colours::outline);

        if (on)
        {
            g.setColour (juce::Colour (0xff3fbe74).withAlpha (0.35f));
            g.fillEllipse (light.expanded (2.0f));
            g.setColour (juce::Colour (0xff3fbe74));
            g.fillEllipse (light);
        }
        else
            g.drawEllipse (light, 1.2f);

        g.setColour (on ? Colours::text : Colours::dim);
        g.setFont (juce::FontOptions (12.5f));
        g.drawText (failed ? "fehlt: " + name : name, area.withTrimmedLeft (20).withTrimmedRight (4), juce::Justification::centredLeft);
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
void buildPluginAddMenu (juce::PopupMenu& menu, PluginRack& rack, juce::int64 trackID)
{
    if (rack.addPresetsTo)
    {
        rack.addPresetsTo (menu, trackID);
        menu.addSeparator();
    }

    rack.addToMenu (menu, false, [&rack, trackID] (const auto& entry) { rack.add (trackID, entry); });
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

void buildInsertMenu (juce::PopupMenu& menu, Session& session, PlaybackEngine& engine, PluginRack& rack, juce::int64 trackID, juce::int64 insertID)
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
}

//==============================================================================
class MixerView::Channel final : public juce::Component
{
public:
    Channel (MixerView& v, juce::int64 id)  : view (v), session (v.session), trackID (id)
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
        pan.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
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
        mute.setColour (juce::TextButton::buttonColourId, findColour (juce::TextButton::buttonColourId));
        mute.setColour (juce::TextButton::buttonOnColourId, findColour (juce::TextButton::buttonOnColourId));
        mute.setColour (juce::TextButton::textColourOnId, findColour (juce::TextButton::textColourOnId));
        solo.setTooltip ("Solo");
        solo.setColour (juce::TextButton::buttonColourId, findColour (juce::TextButton::buttonColourId));
        solo.setColour (juce::TextButton::buttonOnColourId, findColour (juce::TextButton::buttonOnColourId));
        solo.setColour (juce::TextButton::textColourOnId, findColour (juce::TextButton::textColourOnId));
        mute.onClick = [this] { edit ([] (Track& t) { t.mute = ! t.mute; }, "mute"); session.finishGesture(); };
        solo.onClick = [this] { edit ([] (Track& t) { t.solo = ! t.solo; }, "solo"); session.finishGesture(); };
        arm.setTooltip (utf8 ("Aufnahmebereit (Strg: mehrere Spuren)"));
        arm.setColour (juce::TextButton::buttonColourId, findColour (juce::TextButton::buttonColourId));
        arm.setColour (juce::TextButton::buttonOnColourId, findColour (juce::TextButton::buttonOnColourId));
        arm.setColour (juce::TextButton::textColourOnId, findColour (juce::TextButton::textColourOnId));
        automation.setColour (juce::TextButton::buttonColourId, findColour (juce::TextButton::buttonColourId));
        automation.setColour (juce::TextButton::buttonOnColourId, findColour (juce::TextButton::buttonOnColourId));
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
        scroller.setScrollBarsShown (false, false);
        scroller.setScrollBarThickness (7);

        for (auto* component : std::initializer_list<juce::Component*> { &name, &scroller, &volume, &pan, &level, &mute, &solo, &arm, &automation, &output })
            addAndMakeVisible (component);

        if (trackID != Song::masterID)
        {
            closeBtn.setButtonText (juce::String::fromUTF8 ("\xc3\x97"));
            closeBtn.setTooltip ("Kanal ausblenden (Audio bleibt aktiv)");
            closeBtn.setWantsKeyboardFocus (false);
            closeBtn.onClick = [this] { view.setChannelCollapsed (trackID, true); };
            addAndMakeVisible (closeBtn);
        }

        list.addAndMakeVisible (addSend);
        list.addAndMakeVisible (addPlugin);

        for (auto* component : std::initializer_list<juce::Component*> { &volume, &pan, &mute, &solo, &arm, &automation, &output, &addPlugin, &addSend, &scroller })
            component->setWantsKeyboardFocus (false);
    }

    juce::int64 getTrackID() const noexcept     { return trackID; }
    float slideProgress = 0.0f; // 0 = visible, 1 = slid down below bottom edge

    void refresh (bool isSelected)
    {
        const auto& song = session.getSong();
        const auto* track = song.findTrack (trackID);

        if (track == nullptr)
            return;

        selected = isSelected;
        role = track->role;
        const auto at = std::find_if (song.tracks.begin(), song.tracks.end(), [this] (const auto& t) { return t.id == trackID; });
        channelNumber = at != song.tracks.end() ? (int) (at - song.tracks.begin()) + 1 : 0;
        const auto channel = at != song.tracks.end() ? "channel/" + juce::String (channelNumber) + "/" : juce::String ("master/");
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
        addPlugin.setEnabled (idle || ! track->inserts.empty());
        addSend.setEnabled (idle);
        output.setEnabled (idle);

        // Keep inserts in a submenu so every mixer channel keeps a uniform layout.
        inserts.clear();

        if (track->inserts.empty())
        {
            addPlugin.setButtonText ("+ Plugin");
            addPlugin.setTooltip (utf8 ("Plugin hinzufügen"));
        }
        else
        {
            addPlugin.setButtonText ("Plugins (" + juce::String ((int) track->inserts.size()) + ")");
            juce::StringArray names;
            for (const auto& insert : track->inserts)
                names.add (insert.name + (insert.bypass || track->isFrozen() ? " (Bypass)" : ""));
            addPlugin.setTooltip (names.joinIntoString (", "));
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
        // An armed track shows what comes in, so the level can be set before recording.
        const float in = view.engine.readInputPeak (trackID);
        const float left = showsInput ? in : view.engine.getTrackPeak (trackID, 0);
        const float right = showsInput ? in : view.engine.getTrackPeak (trackID, 1);
        const float prevL = held[0], prevR = held[1];
        meter.update (left, right);
        held[0] = juce::jmax (left, held[0] * 0.96f);
        held[1] = juce::jmax (right, held[1] * 0.96f);
        if (left > 0.001f || right > 0.001f || prevL > 0.001f || prevR > 0.001f)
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
        const auto topCol = Colours::tinted (Colours::raised, tint, selected ? 0.24f : 0.10f);
        const auto botCol = Colours::tinted (Colours::panel, tint, selected ? 0.16f : 0.06f);
        g.setGradientFill (juce::ColourGradient::vertical (topCol, 0.0f, botCol, (float) area.getHeight()));
        g.fillRoundedRectangle (area.toFloat(), 2.0f);

        g.setColour (selected ? Colours::accent : Colours::line);
        g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 2.0f, 1.0f);

        g.setColour (tint);
        g.fillRect (area.getX() + 1, area.getY() + 1, area.getWidth() - 2, 3);
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillRect (area.getX() + 1, area.getY() + 4, area.getWidth() - 2, 1);

        auto scribble = (isTall() ? name.getBounds().withX (area.getX() + 1).withWidth (area.getWidth() - 2)
                                  : juce::Rectangle<int> (area.getX() + 1, area.getY() + 4, area.getWidth() - 2, 20));
        g.setColour (tint.darker (selected ? 0.05f : 0.28f));
        g.fillRect (scribble);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.fillRect (scribble.withHeight (1));
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText (channelNumber > 0 ? juce::String (channelNumber) : juce::String ("M"), scribble.removeFromLeft (16), juce::Justification::centred);

        auto bank = mute.getBounds().getUnion (solo.getBounds()).getUnion (arm.getBounds()).getUnion (automation.getBounds()).expanded (3, 2);
        g.setColour (recess);
        g.fillRect (bank);
        g.setColour (Colours::line.withAlpha (0.6f));
        g.drawRect (bank, 1);

        if (isTall() || volume.getWidth() >= 28)
        {
            g.setFont (juce::FontOptions (9.5f));

            for (const int dB : { 6, 0, -6, -12, -24, -36, -60 })
            {
                const int y = volume.getY() + (int) volume.getPositionOfValue (dB);
                g.setColour (dB == 0 ? Colours::text : Colours::dim);
                g.fillRect (volume.getX() - 4, y, 3, 1);
                g.drawText (dB == -60 ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")) : juce::String (std::abs (dB)),
                            volume.getX() - 22, y - 6, 17, 12, juce::Justification::centredRight, false);
            }
        }

        auto bars = meterArea;
        const int gap = 2, barW = juce::jmax (6, (bars.getWidth() - gap) / 2);

        for (int channel = 0; channel < 2; ++channel)
        {
            paintUprightMeter (g, bars.removeFromLeft (barW), meter.levels[(size_t) channel], held[(size_t) channel]);
            bars.removeFromLeft (gap);
        }
    }

    bool isTall() const     { return getHeight() >= tallFrom; }

    void placeRows (juce::Rectangle<int> area)
    {
        scroller.setBounds (area);

        int y = 0;
        const int rows = (int) inserts.size() + 1 + (int) sends.size() + (addSend.isVisible() ? 1 : 0);
        const int width = area.getWidth() - (rows * rowHeight + 5 > area.getHeight() ? 8 : 0);
        const auto place = [&] (juce::Component& component) { component.setBounds (0, y, width, rowHeight - 1); y += rowHeight; };

        for (auto& row : inserts)
            place (*row);

        place (addPlugin);
        y += 5;

        for (auto& row : sends)
            place (*row);

        if (addSend.isVisible())
            place (addSend);

        list.setSize (width, y);
    }

    /** From the top down: plugins and sends, output, pan, fader, switches, name. */
    void placeTall()
    {
        auto area = getLocalBounds().withTrimmedRight (1);
        auto nameRow = area.removeFromBottom (22).withTrimmedLeft (16).withTrimmedRight (3);
        if (role != Track::Role::master)
            closeBtn.setBounds (nameRow.removeFromRight (18).reduced (1, 2));
        name.setBounds (nameRow);
        area = area.reduced (5, 6);
        auto buttons = area.removeFromBottom (20);
        int x = buttons.getX();

        for (auto* button : { &arm, &mute, &solo, &automation })
            if (button->isVisible())
            {
                button->setBounds (x, buttons.getY(), 18, 20);
                x += 19;
            }

        area.removeFromBottom (4);
        const int minRows = area.getHeight() >= 260 ? (rowHeight * 2 + 5) : (rowHeight + 4);
        placeRows (area.removeFromTop (minRows));
        area.removeFromTop (4);

        auto outRow = area.removeFromTop (15);
        if (role != Track::Role::master)
            output.setBounds (outRow);
        area.removeFromTop (4);

        const int panSize = juce::jlimit (26, 36, getHeight() / 9);
        pan.setBounds (area.removeFromTop (panSize).withSizeKeepingCentre (panSize, panSize));
        area.removeFromTop (4);
        level.setBounds (area.removeFromBottom (16));
        meterArea = area.removeFromRight (22).withTrimmedTop (4).withTrimmedBottom (4);
        area.removeFromRight (4);
        area.removeFromLeft (18);
        volume.setBounds (area);
    }

    void resized() override
    {
        name.setJustificationType (juce::Justification::centredLeft);
        name.setColour (juce::Label::textColourId, Colours::text);
        if (isTall())
        {
            placeTall();
            return;
        }

        auto area = getLocalBounds().withTrimmedRight (1).reduced (5, 5);
        name.setBounds (area.removeFromTop (18).withTrimmedLeft (16));
        area.removeFromTop (4);
        auto buttons = area.removeFromBottom (20);

        if (arm.isVisible())
        {
            arm.setBounds (buttons.removeFromLeft (18));
            buttons.removeFromLeft (2);
        }

        mute.setBounds (buttons.removeFromLeft (18));
        buttons.removeFromLeft (2);

        if (solo.isVisible())
        {
            solo.setBounds (buttons.removeFromLeft (18));
            buttons.removeFromLeft (2);
        }

        automation.setBounds (buttons.removeFromLeft (18));
        buttons.removeFromLeft (3);
        output.setBounds (buttons);
        area.removeFromBottom (4);

        auto left = area.removeFromLeft (92);
        area.removeFromLeft (5);
        pan.setBounds (left.removeFromTop (40).withSizeKeepingCentre (40, 40));
        level.setBounds (left.removeFromBottom (15));
        meterArea = left.removeFromRight (26).reduced (0, 2);
        left.removeFromLeft (18);
        volume.setBounds (left);
        placeRows (area);
    }

    enum class DragMode { none, move, left, right, top, bottom, topLeft, topRight, bottomLeft, bottomRight };

    DragMode hitEdge (juce::Point<int> p) const noexcept
    {
        constexpr int edge = 6;
        const bool l = p.x < edge;
        const bool r = p.x >= getWidth() - edge;
        const bool t = p.y < edge;
        const bool b = p.y >= getHeight() - edge;

        if (t && l) return DragMode::topLeft;
        if (t && r) return DragMode::topRight;
        if (b && l) return DragMode::bottomLeft;
        if (b && r) return DragMode::bottomRight;
        if (l) return DragMode::left;
        if (r) return DragMode::right;
        if (t) return DragMode::top;
        if (b) return DragMode::bottom;
        return DragMode::none;
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        switch (hitEdge (e.getPosition()))
        {
            case DragMode::left:
            case DragMode::right:       setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); break;
            case DragMode::top:
            case DragMode::bottom:      setMouseCursor (juce::MouseCursor::UpDownResizeCursor); break;
            case DragMode::topLeft:
            case DragMode::bottomRight: setMouseCursor (juce::MouseCursor::TopLeftCornerResizeCursor); break;
            case DragMode::topRight:
            case DragMode::bottomLeft:  setMouseCursor (juce::MouseCursor::TopRightCornerResizeCursor); break;
            case DragMode::none:
            default:                    setMouseCursor (juce::MouseCursor::DraggingHandCursor); break;
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        view.select (trackID);
        toFront (false);

        if (auto* parent = getParentComponent())
            dragStartParentPos = e.getEventRelativeTo (parent).getPosition();

        dragStartBounds = getBounds();
        dragMode = hitEdge (e.getPosition());
        if (dragMode == DragMode::none)
            dragMode = DragMode::move;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto* parent = getParentComponent();
        if (parent == nullptr || dragMode == DragMode::none)
            return;

        const auto pos = e.getEventRelativeTo (parent).getPosition();
        const int dx = pos.x - dragStartParentPos.x;
        const int dy = pos.y - dragStartParentPos.y;
        const int maxH = juce::jmax (140, parent->getHeight());

        auto b = dragStartBounds;
        if (dragMode == DragMode::move)
        {
            b.setX (juce::jmax (0, b.getX() + dx));
            b.setY (juce::jlimit (0, juce::jmax (0, maxH - b.getHeight()), b.getY() + dy));
        }
        else
        {
            const bool hasL = dragMode == DragMode::left || dragMode == DragMode::topLeft || dragMode == DragMode::bottomLeft;
            const bool hasR = dragMode == DragMode::right || dragMode == DragMode::topRight || dragMode == DragMode::bottomRight;
            const bool hasT = dragMode == DragMode::top || dragMode == DragMode::topLeft || dragMode == DragMode::topRight;
            const bool hasB = dragMode == DragMode::bottom || dragMode == DragMode::bottomLeft || dragMode == DragMode::bottomRight;

            if (hasL)
            {
                const int newW = juce::jlimit (76, 320, dragStartBounds.getWidth() - dx);
                b.setX (juce::jmax (0, dragStartBounds.getRight() - newW));
                b.setWidth (newW);
            }
            if (hasR)
                b.setWidth (juce::jlimit (76, 320, dragStartBounds.getWidth() + dx));
            if (hasT)
            {
                const int newH = juce::jlimit (140, maxH, dragStartBounds.getHeight() - dy);
                b.setY (juce::jlimit (0, juce::jmax (0, maxH - newH), dragStartBounds.getBottom() - newH));
                b.setHeight (newH);
            }
            if (hasB)
                b.setHeight (juce::jlimit (140, juce::jmax (140, maxH - b.getY()), dragStartBounds.getHeight() + dy));
        }

        auto& layout = view.customLayouts[trackID];
        layout.x = b.getX();
        layout.y = b.getY();
        layout.width = b.getWidth();
        layout.height = b.getHeight();
        layout.custom = true;
        view.resized();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        const bool hadDrag = dragMode != DragMode::none;
        dragMode = DragMode::none;
        if (hadDrag && view.onLayoutChanged)
            view.onLayoutChanged();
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

    void showPluginMenu()
    {
        const auto* track = session.getSong().findTrack (trackID);
        juce::PopupMenu menu;

        if (track == nullptr || track->inserts.empty())
        {
            buildPluginAddMenu (menu, view.rack, trackID);
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addPlugin).withDeletionCheck (addPlugin));
            return;
        }

        const auto& song = session.getSong();

        for (const auto& insert : track->inserts)
        {
            const auto slot = view.engine.getPlugins().find (insert.id);
            const auto* source = insert.sidechain != 0 ? song.findTrack (insert.sidechain) : nullptr;
            auto label = (source != nullptr ? source->name + utf8 (" → ") : juce::String()) + insert.name;

            if (slot != nullptr && slot->getProcessor() == nullptr)
                label += " (!)";
            else if (insert.bypass || track->isFrozen())
                label += " (Bypass)";

            juce::PopupMenu sub;
            buildInsertMenu (sub, session, view.engine, view.rack, trackID, insert.id);
            menu.addSubMenu (label, sub);
        }

        if (! session.isRecording())
        {
            menu.addSeparator();
            juce::PopupMenu addSub;
            buildPluginAddMenu (addSub, view.rack, trackID);
            menu.addSubMenu ("+ Plugin", addSub);
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addPlugin).withDeletionCheck (addPlugin));
    }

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

    juce::Label name, level;
    Fader volume;
    PanKnob pan;
    std::array<float, 2> held {};
    DeskButton mute { "M" }, solo { "S" }, arm { "R" }, automation { "A" }, closeBtn;
    SlotButton output, addPlugin { "+ Plugin" }, addSend { "+ Send" };
    int channelNumber = 0;
    juce::Component list;
    MouseViewport scroller;
    std::vector<std::unique_ptr<InsertRow>> inserts;
    std::vector<std::unique_ptr<SendRow>> sends;
    LevelMeter meter;
    juce::Rectangle<int> meterArea;
    DragMode dragMode = DragMode::none;
    juce::Rectangle<int> dragStartBounds;
    juce::Point<int> dragStartParentPos;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Channel)
};

//==============================================================================
class MixerView::DeskStrip final : public juce::Component
{
public:
    int usedWidth = 0, slotWidth = tallChannel;

    void paint (juce::Graphics& g) override
    {
        paintTrackSurface (g, getLocalBounds());
    }
};

MixerView::MixerView (Session& s, PlaybackEngine& e, PluginRack& r)  : session (s), engine (e), rack (r)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);
    strip = std::make_unique<DeskStrip>();
    strip->setOpaque (true);
    viewport.setViewedComponent (strip.get(), false);
    viewport.setScrollBarsShown (false, false);
    viewport.setScrollBarThickness (10);
    addAndMakeVisible (viewport);
    master = std::make_unique<Channel> (*this, Song::masterID);
    strip->addAndMakeVisible (*master);

    session.addChangeListener (this);
    refresh();
    startTimerHz (60);
}

MixerView::~MixerView()
{
    session.removeChangeListener (this);
    viewport.setViewedComponent (nullptr, false);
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

int MixerView::getChannelWidth() const noexcept
{
    static constexpr int widths[] { 84, 104, 132 };
    return widths[juce::jlimit (0, 2, widthMode)];
}

juce::String MixerView::currentWidthLabel() const
{
    static const char* names[] { "Schmal", "Normal", "Breit" };
    return names[juce::jlimit (0, 2, widthMode)];
}

juce::String MixerView::cycleWidth()
{
    widthMode = (widthMode + 1) % 3;
    resized();
    if (onLayoutChanged)
        onLayoutChanged();
    return currentWidthLabel();
}

void MixerView::setChannelCollapsed (juce::int64 trackID, bool collapsed)
{
    if (collapsed)
        collapsedIds.insert (trackID);
    else
        collapsedIds.erase (trackID);

    if (onLayoutChanged)
        onLayoutChanged();
}

juce::String MixerView::saveLayout() const
{
    juce::XmlElement xml ("mixerLayout");
    xml.setAttribute ("widthMode", widthMode);

    for (const auto id : collapsedIds)
    {
        auto* item = xml.createNewChildElement ("collapsed");
        item->setAttribute ("id", juce::String (id));
    }

    for (const auto& [id, layout] : customLayouts)
    {
        if (! layout.custom)
            continue;
        auto* item = xml.createNewChildElement ("channel");
        item->setAttribute ("id", juce::String (id));
        item->setAttribute ("x", layout.x);
        item->setAttribute ("y", layout.y);
        item->setAttribute ("w", layout.width);
        item->setAttribute ("h", layout.height);
    }

    return xml.toString();
}

void MixerView::loadLayout (const juce::String& text)
{
    if (text.isEmpty())
        return;

    auto xml = juce::parseXML (text);
    if (xml == nullptr || ! xml->hasTagName ("mixerLayout"))
        return;

    widthMode = juce::jlimit (0, 2, xml->getIntAttribute ("widthMode", 1));
    collapsedIds.clear();
    customLayouts.clear();

    for (auto* item : xml->getChildWithTagNameIterator ("collapsed"))
        collapsedIds.insert (item->getStringAttribute ("id").getLargeIntValue());

    for (auto* item : xml->getChildWithTagNameIterator ("channel"))
    {
        const auto id = item->getStringAttribute ("id").getLargeIntValue();
        ChannelLayout l;
        l.x = item->getIntAttribute ("x");
        l.y = item->getIntAttribute ("y");
        l.width = juce::jlimit (76, 320, item->getIntAttribute ("w", 104));
        l.height = juce::jmax (140, item->getIntAttribute ("h", 260));
        l.custom = true;
        customLayouts[id] = l;
    }

    resized();
}

void MixerView::showChannelsMenu (juce::Component& target)
{
    juce::PopupMenu menu;
    const auto& tracks = session.getSong().tracks;
    int hiddenCount = 0;

    for (size_t i = 0; i < tracks.size(); ++i)
    {
        const auto id = tracks[i].id;
        const bool isHidden = collapsedIds.count (id) > 0;
        if (isHidden) ++hiddenCount;
        menu.addItem (juce::String ((int) i + 1) + "  " + tracks[i].name, true, ! isHidden, [this, id, isHidden]
        {
            setChannelCollapsed (id, ! isHidden);
        });
    }

    if (hiddenCount > 0 || ! customLayouts.empty())
    {
        menu.addSeparator();
        if (hiddenCount > 0)
            menu.addItem ("Alle einblenden", [this] { collapsedIds.clear(); if (onLayoutChanged) onLayoutChanged(); });
        if (! customLayouts.empty())
            menu.addItem (utf8 ("Mixer-Layout zurücksetzen"), [this] { customLayouts.clear(); resized(); if (onLayoutChanged) onLayoutChanged(); });
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target).withDeletionCheck (*this));
}

void MixerView::timerCallback()
{
    bool moved = false;
    for (auto& channel : channels)
    {
        const float target = collapsedIds.count (channel->getTrackID()) > 0 ? 1.0f : 0.0f;
        const float next = channel->slideProgress + (target - channel->slideProgress) * 0.28f;
        const float snapped = std::abs (target - next) < 0.005f ? target : next;
        if (snapped != channel->slideProgress)
        {
            channel->slideProgress = snapped;
            moved = true;
        }
    }
    if (moved)
        resized();
}

void MixerView::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    const float delta = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
    viewport.setViewPosition (juce::jmax (0, viewport.getViewPositionX() - juce::roundToInt (delta * 180.0f)), 0);
}

void MixerView::refresh()
{
    const auto& tracks = session.getSong().tracks;

    if (! std::equal (tracks.begin(), tracks.end(), channels.begin(), channels.end(), [] (const auto& t, const auto& c) { return t.id == c->getTrackID(); }))
    {
        channels.clear();

        for (const auto& track : tracks)
            strip->addAndMakeVisible (*channels.emplace_back (std::make_unique<Channel> (*this, track.id)));

        const auto trackExists = [&] (juce::int64 id)
        {
            return id == Song::masterID || std::any_of (tracks.begin(), tracks.end(), [id] (const Track& t) { return t.id == id; });
        };
        std::erase_if (collapsedIds, [&] (juce::int64 id) { return ! trackExists (id); });
        std::erase_if (customLayouts, [&] (const auto& kv) { return ! trackExists (kv.first); });

        resized();
    }

    bool changed = false;

    for (size_t i = 0; i < channels.size(); ++i)
    {
        channels[i]->refresh (channels[i]->getTrackID() == selected);

        // Pad channels are there for the mixer, so only a group hides them.
        const auto* drums = tracks[i].role == Track::Role::pads ? session.getSong().findTrack (tracks[i].output) : nullptr;

        const bool shows = ! session.getSong().isFolded (drums != nullptr ? *drums : tracks[i]);

        if (shows != channels[i]->isVisible())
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

void MixerView::paint (juce::Graphics& g)
{
    paintTrackSurface (g, getLocalBounds());
}

void MixerView::resized()
{
    auto area = getLocalBounds();
    const int usual = getChannelWidth();
    constexpr int gap = 8;

    int visibleCount = 0;
    for (const auto& channel : channels)
        visibleCount += channel->isVisible() ? 1 : 0;

    const int stripHeight = juce::jmax (140, area.getHeight());
    const int defaultTotalW = (visibleCount + 1) * (usual + gap) + gap;
    int maxRight = juce::jmax (area.getWidth(), defaultTotalW);

    for (const auto& [id, layout] : customLayouts)
        if (layout.custom)
            maxRight = juce::jmax (maxRight, layout.x + layout.width + gap);

    viewport.setVisible (true);
    viewport.setBounds (area);
    strip->usedWidth = defaultTotalW;
    strip->slotWidth = usual;
    strip->setSize (maxRight, stripHeight);

    // Fix: Ensure master channel is never positioned off-screen left on narrow windows.
    // maxRight can be < usual + gap when viewport is narrow, making autoX negative.
    // Clamp to at least 0 so master stays within strip bounds (viewport can scroll if needed).
    int autoX = juce::jmax (0, maxRight - usual - gap);

    const auto placeStrip = [&] (Channel& ch)
    {
        const auto it = customLayouts.find (ch.getTrackID());
        if (it != customLayouts.end() && it->second.custom)
        {
            const auto& l = it->second;
            const int chW = juce::jlimit (76, juce::jmax (76, area.getWidth()), l.width);
            const int minChH = juce::jmin (140, stripHeight);
            const int chH = juce::jlimit (minChH, stripHeight, l.height > 0 ? l.height : stripHeight);
            const int chX = juce::jlimit (0, juce::jmax (0, maxRight - chW), l.x);
            const int chY = juce::jlimit (0, juce::jmax (0, stripHeight - chH), l.y);
            const int yOffset = juce::roundToInt (ch.slideProgress * (float) stripHeight);
            ch.setBounds (chX, chY + yOffset, chW, chH);
        }
        else
        {
            const int yOffset = juce::roundToInt (ch.slideProgress * (float) stripHeight);
            ch.setBounds (autoX, yOffset, usual, stripHeight);
            autoX -= (usual + gap);
        }
    };

    master->setVisible (true);
    placeStrip (*master);

    for (int i = (int) channels.size() - 1; i >= 0; --i)
    {
        auto& channel = channels[(size_t) i];
        if (! channel->isVisible())
            continue;
        placeStrip (*channel);
    }

    strip->repaint();
}
