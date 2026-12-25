#include "ControlPanel.h"
#include "Shortcuts.h"

namespace
{
const juce::Identifier targetProperty ("controlTarget");
}

void setControlTarget (juce::Component& component, const juce::String& target)
{
    if (target.isEmpty())
        component.getProperties().remove (targetProperty);
    else
        component.getProperties().set (targetProperty, target);
}

juce::String describeTarget (const ControlSurface& surface, const juce::String& target)
{
    if (target.startsWith ("action/"))
        for (const auto& entry : Shortcuts::get().getEntries())
            if (target.substring (7) == entry.id)
                return utf8 (entry.name).trimCharactersAtEnd (".");

    return surface.describe (target);
}

//==============================================================================
ControlOverlay::ControlOverlay (ControlSurface& s)  : surface (s)
{
    setAlwaysOnTop (true);
    setWantsKeyboardFocus (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

juce::String ControlOverlay::getTarget (const juce::Component& component) const
{
    const auto target = component.getProperties()[targetProperty].toString();

    if (! target.startsWith ("channel/"))
        return target;

    const int number = target.substring (8).getIntValue() - surface.getBank();
    return number > 0 ? "channel/" + juce::String (number) + target.substring (8).fromFirstOccurrenceOf ("/", true, false) : juce::String();
}

juce::String ControlOverlay::findTarget (juce::Point<int> place)
{
    auto* parent = getParentComponent();

    if (parent == nullptr)
        return {};

    // What lies under it, as if it were not there
    const juce::ScopedValueSetter<bool> through (looksThrough, true);

    for (auto* c = parent->getComponentAt (place + getPosition()); c != nullptr && c != parent; c = c->getParentComponent())
        if (const auto target = getTarget (*c); target.isNotEmpty())
            return target;

    return {};
}

bool ControlOverlay::hitTest (int x, int y)     { return ! looksThrough && findTarget ({ x, y }).isNotEmpty(); }

void ControlOverlay::mouseDown (const juce::MouseEvent& e)
{
    if (const auto target = findTarget (e.getPosition()); target.isNotEmpty())
    {
        surface.waitFor (target);
        repaint();

        if (onPick)
            onPick();
    }
}

void ControlOverlay::collect (juce::Component& component, std::vector<std::pair<juce::Rectangle<int>, juce::String>>& found)
{
    for (auto* child : component.getChildren())
    {
        if (child == this || ! child->isVisible())
            continue;

        if (const auto target = getTarget (*child); target.isNotEmpty())
        {
            const auto area = getLocalArea (child, child->getLocalBounds());

            if (findTarget (area.getCentre()) == target)
                found.emplace_back (area, target);
        }
        else
            collect (*child, found);
    }
}

void ControlOverlay::paint (juce::Graphics& g)
{
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> found;

    if (auto* parent = getParentComponent())
        collect (*parent, found);

    std::set<juce::String> linked;

    for (const auto& link : surface.getLinks())
        linked.insert (link.target);

    for (const auto& [area, target] : found)
    {
        const bool waits = target == surface.getWaiting();
        g.setColour (Colours::text.withAlpha (waits ? 0.35f : linked.count (target) > 0 ? 0.18f : 0.05f));
        g.fillRoundedRectangle (area.toFloat(), 3.0f);
        g.setColour (Colours::text.withAlpha (waits ? 1.0f : 0.6f));
        g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 3.0f, waits ? 2.0f : 1.0f);
    }
}

//==============================================================================
struct ControlPanel::Row final : public juce::Component
{
    Row (ControlPanel& p, const ControlLink& l)  : panel (p), link (l)
    {
        mode.addItemList ({ "Absolut", "Endlos", "Endlos (64)" }, 1);
        mode.setSelectedId ((int) link.mode + 1, juce::dontSendNotification);
        mode.setTooltip (utf8 ("Absolut: Potis und Fader mit festem Anschlag. Endlos: Encoder ohne Anschlag. Läuft ein Encoder verkehrt, die andere Endlos-Art wählen"));
        mode.setVisible (! ControlSurface::isButton (link.target));
        mode.onChange = [this] { panel.surface.setMode (link.target, toControlMode (mode.getSelectedId() - 1)); };
        remove.setButtonText ("x");
        remove.setTooltip (utf8 ("Zuweisung löschen"));
        remove.onClick = [this] { panel.surface.unlink (link.target); };

        for (auto* component : std::initializer_list<juce::Component*> { &mode, &remove })
        {
            component->setWantsKeyboardFocus (false);
            addChildComponent (component);
        }

        remove.setVisible (true);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8, 2);
        remove.setBounds (area.removeFromRight (26));
        area.removeFromRight (6);
        mode.setBounds (area.removeFromRight (112));
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().reduced (10, 0).withTrimmedRight (150);
        g.setFont (juce::FontOptions (13.5f));
        g.setColour (Colours::dim);
        g.drawText (link.source.describe(), area.removeFromRight (150), juce::Justification::centredLeft);
        g.setColour (Colours::text);
        g.drawText (describeTarget (panel.surface, link.target), area.withTrimmedRight (8), juce::Justification::centredLeft);
    }

    ControlPanel& panel;
    const ControlLink link;
    juce::ComboBox mode;
    juce::TextButton remove;
};

ControlPanel::ControlPanel (ControlSurface& s)  : surface (s)
{
    for (auto* label : { &devices, &received, &hint })
    {
        label->setFont (juce::FontOptions (13.5f));
        label->setJustificationType (juce::Justification::topLeft);
        label->setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (label);
    }

    received.setColour (juce::Label::textColourId, Colours::dim);
    hint.setColour (juce::Label::textColourId, Colours::dim);
    received.setText (utf8 ("Empfangen: noch nichts"), juce::dontSendNotification);

    learnButton.setClickingTogglesState (true);
    learnButton.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
    learnButton.setColour (juce::TextButton::textColourOnId, Colours::onAccent);
    learnButton.onClick = [this] { setLearning (learnButton.getToggleState()); };
    targetButton.setTooltip (utf8 ("Funktion wählen, die im Hauptfenster gerade nicht zu sehen ist"));
    targetButton.onClick = [this] { showTargets(); };
    mackieButton.setTooltip (utf8 ("Zuweisungen für Controller im Modus Mackie Control: Fader, Pan, R, S, M und Transport für acht Kanäle"));
    mackieButton.onClick = [this]
    {
        for (const auto& link : makeMackieLinks())
            surface.link (link);
    };
    clearButton.onClick = [this] { surface.unlinkAll(); };
    pickup.setTooltip (utf8 ("Ein Regler greift erst, wenn er den angezeigten Wert erreicht hat"));
    pickup.onClick = [this] { if (onPickup) onPickup (pickup.getToggleState()); };

    for (auto* component : std::initializer_list<juce::Component*> { &learnButton, &targetButton, &mackieButton, &clearButton, &pickup, &viewport })
    {
        component->setWantsKeyboardFocus (false);
        addAndMakeVisible (component);
    }

    viewport.setViewedComponent (&list, false);
    viewport.setScrollBarsShown (true, false);
    setWantsKeyboardFocus (true);
    setSize (640, 480);
    updateHint();
    refresh();
    startTimerHz (10);
}

ControlPanel::~ControlPanel()
{
    surface.setWatching (false);

    if (surface.isLearning())
        setLearning (false);
}

void ControlPanel::setDevices (const juce::StringArray& open, const juce::StringArray& failed)
{
    auto text = open.isEmpty() ? utf8 ("Kein MIDI-Gerät verbunden") : "Verbunden: " + open.joinIntoString (", ");

    if (! failed.isEmpty())
        text << utf8 (". Nicht verfügbar, eventuell in einem anderen Programm geöffnet: ") << failed.joinIntoString (", ");

    devices.setText (text, juce::dontSendNotification);
}

void ControlPanel::setPickup (bool on)      { pickup.setToggleState (on, juce::dontSendNotification); }

void ControlPanel::hear (const ControlMove& move)
{
    if (move.transport != ControlTransport::none)
        received.setText ("Empfangen: Transporttaste", juce::dontSendNotification);
    else if (move.source.isValid())
        received.setText ("Empfangen: " + move.source.describe() + ", Wert " + juce::String (move.value), juce::dontSendNotification);
}

void ControlPanel::setLearning (bool on)
{
    learnButton.setToggleState (on, juce::dontSendNotification);
    surface.setLearning (on);

    if (onLearn)
        onLearn (on);

    updateHint();
}

void ControlPanel::updateHint()
{
    const auto& waiting = surface.getWaiting();
    hint.setText (! surface.isLearning()   ? utf8 ("Tasten, Pads, Pitchbend, Modulationsrad und Sustain-Pedal funktionieren ohne Zuweisung. Für Regler, Fader und Knöpfe \"Zuweisen\" einschalten.")
                  : waiting.isEmpty()      ? utf8 ("1. Umrandetes Element im Hauptfenster anklicken oder unter \"Funktion\" wählen. Plugin-Parameter im Plugin-Fenster bewegen. 2. Regler am Controller nach rechts drehen oder Taste drücken.")
                  : ControlSurface::isButton (waiting) ? describeTarget (surface, waiting) + ": Taste am Controller " + utf8 ("drücken.")
                                           : describeTarget (surface, waiting) + ": Regler am Controller nach rechts drehen.",
                  juce::dontSendNotification);
}

void ControlPanel::timerCallback()
{
    // Closing the window only hides it.
    const bool shows = isShowing();
    surface.setWatching (shows);

    if (! shows)
    {
        if (surface.isLearning())
            setLearning (false);

        return;
    }

    updateHint();
    refresh();
}

void ControlPanel::refresh()
{
    const auto links = surface.getLinks();
    juce::String names;

    for (const auto& link : links)
        names << describeTarget (surface, link.target) << "\n";

    if (links == shown && names == shownNames && ! rows.empty())
        return;

    shown = links;
    shownNames = names;
    rows.clear();
    const int width = juce::jmax (100, viewport.getWidth() - viewport.getScrollBarThickness());
    int y = 0;

    for (const auto& link : links)
    {
        auto& row = rows.emplace_back (std::make_unique<Row> (*this, link));
        row->setBounds (0, y, width, 28);
        list.addAndMakeVisible (*row);
        y += 28;
    }

    list.setSize (width, juce::jmax (1, y));
    clearButton.setEnabled (! links.empty());
}

void ControlPanel::showTargets()
{
    juce::PopupMenu menu, channels, actions;
    const auto add = [this] (juce::PopupMenu& m, const juce::String& target, const juce::String& name)
    {
        m.addItem (name, [this, target]
        {
            if (! surface.isLearning())
                setLearning (true);

            surface.waitFor (target);
            updateHint();
        });
    };

    for (const auto* target : { "transport/play", "transport/stop" })
        add (menu, target, surface.describe (target));

    add (menu, "action/record", "Aufnahme");
    add (menu, "action/toStart", "Zum Anfang");
    menu.addSeparator();

    for (int channel = 1; channel <= 8; ++channel)
    {
        juce::PopupMenu parts;

        for (const auto* part : { "volume", "pan", "send/1", "send/2", "mute", "solo", "arm", "select" })
        {
            const auto target = "channel/" + juce::String (channel) + "/" + part;
            add (parts, target, surface.describe (target).fromLastOccurrenceOf (": ", false, false));
        }

        channels.addSubMenu ("Kanal " + juce::String (channel), parts);
    }

    channels.addSeparator();

    for (const auto* target : { "bank/previous", "bank/next" })
        add (channels, target, surface.describe (target));

    menu.addSubMenu (utf8 ("Kanäle"), channels);

    for (const auto* target : { "master/volume", "master/mute" })
        add (menu, target, surface.describe (target));

    menu.addSeparator();
    const char* group = nullptr;
    juce::PopupMenu own;

    for (const auto& entry : Shortcuts::get().getEntries())
    {
        if (group != nullptr && group != entry.group)
            actions.addSubMenu (utf8 (group), std::exchange (own, {}));

        group = entry.group;
        add (own, "action/" + juce::String (entry.id), utf8 (entry.name).trimCharactersAtEnd ("."));
    }

    actions.addSubMenu (utf8 (group), own);
    menu.addSubMenu ("Weitere Funktionen", actions);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (targetButton).withDeletionCheck (*this));
}

bool ControlPanel::keyPressed (const juce::KeyPress& key)   { return onKey != nullptr && onKey (key); }

void ControlPanel::resized()
{
    auto area = getLocalBounds().reduced (12);
    devices.setBounds (area.removeFromTop (38));
    received.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);
    auto buttons = area.removeFromTop (28);

    for (const auto& [button, width] : std::initializer_list<std::pair<juce::TextButton*, int>> { { &learnButton, 96 }, { &targetButton, 100 }, { &mackieButton, 124 } })
    {
        button->setBounds (buttons.removeFromLeft (width));
        buttons.removeFromLeft (6);
    }

    clearButton.setBounds (buttons.removeFromRight (106));
    buttons.removeFromRight (6);
    pickup.setBounds (buttons);
    area.removeFromTop (8);
    hint.setBounds (area.removeFromTop (54));
    area.removeFromTop (4);
    viewport.setBounds (area);
    rows.clear();
    refresh();
}

void ControlPanel::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    g.setColour (Colours::panel);
    g.fillRect (viewport.getBounds());
}
