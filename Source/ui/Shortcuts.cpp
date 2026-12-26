#include "Shortcuts.h"
#include "TrackHeader.h"

namespace
{
using Key = juce::KeyPress;
constexpr int ctrl = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier, alt = juce::ModifierKeys::altModifier;

const char* const transport = "Abspielen und Aufnehmen";
const char* const editing = "Bearbeiten";
const char* const tracks = "Spuren";
const char* const view = "Ansicht";
const char* const project = "Projekt";
}

Shortcuts::Shortcuts()
{
    const auto k = [] (int code, int modifiers = 0) { return Key (code, modifiers, 0); };

    entries = {
        { Action::play, "play", transport, "Play / Stopp", { k (Key::spaceKey) }, true },
        { Action::record, "record", transport, "Aufnahme", { k ('R'), k ('R', ctrl) }, true },
        { Action::again, "again", transport, "Retake", { k ('P'), k ('P', ctrl) }, true },
        { Action::keepInput, "keepInput", transport, "Letzte 30 s sichern", { k ('R', ctrl | shift) } },
        { Action::recordPanel, "recordPanel", transport, "Aufnahme-Fenster", { k ('R', shift) }, true },
        { Action::toStart, "toStart", transport, "Zum Anfang", { k (Key::homeKey) } },
        { Action::loop, "loop", transport, "Loop", { k ('L', ctrl) } },
        { Action::punch, "punch", transport, "Punch", {} },
        { Action::metronome, "metronome", transport, "Metronom", {}, true },
        { Action::countIn, "countIn", transport, "Vorzähler", {} },
        { Action::monitor, "monitor", transport, "Monitoring", {}, true },

        { Action::undo, "undo", editing, "Rückgängig", { k ('Z', ctrl) } },
        { Action::redo, "redo", editing, "Wiederholen", { k ('Y', ctrl) } },
        { Action::history, "history", editing, "Verlauf", { k ('Z', ctrl | alt) } },
        { Action::copy, "copy", editing, "Kopieren", { k ('C', ctrl) } },
        { Action::cut, "cut", editing, "Ausschneiden", { k ('X', ctrl) } },
        { Action::paste, "paste", editing, "Einfügen", { k ('V', ctrl) } },
        { Action::selectAll, "selectAll", editing, "Alles auswählen", { k ('A', ctrl) } },
        { Action::duplicate, "duplicate", editing, "Verdoppeln", { k ('D', ctrl) } },
        { Action::remove, "remove", editing, "Löschen", { k (Key::deleteKey) } },
        { Action::closeGap, "closeGap", editing, "Löschen und aufrücken (Audio-Editor)", { k (Key::deleteKey, shift) } },
        { Action::marker, "marker", editing, "Marker setzen (Audio-Editor)", { k ('M') } },
        { Action::split, "split", editing, "Am Abspielkopf teilen", { k ('S') } },
        { Action::mute, "mute", editing, "Clip stumm", { k ('M', ctrl) } },
        { Action::glue, "glue", editing, "Konsolidieren", { k ('J', ctrl) } },
        { Action::normalise, "normalise", editing, "Normalisieren auf -1 dB", {} },
        { Action::reverse, "reverse", editing, "Umkehren", {} },
        { Action::toolSelect, "toolSelect", editing, "Werkzeug Auswahl", { k ('1') } },
        { Action::toolDraw, "toolDraw", editing, "Werkzeug Zeichnen", { k ('2') } },
        { Action::toolSplit, "toolSplit", editing, "Werkzeug Teilen", { k ('3') } },
        { Action::toolErase, "toolErase", editing, "Werkzeug Löschen", { k ('4') } },
        { Action::toolGlue, "toolGlue", editing, "Werkzeug Verbinden", { k ('5') } },
        { Action::toolMute, "toolMute", editing, "Werkzeug Stumm", { k ('6') } },
        { Action::toolSlip, "toolSlip", editing, "Werkzeug Slip", { k ('7') } },
        { Action::toolStretch, "toolStretch", editing, "Werkzeug Time-Stretch", { k ('8') } },
        { Action::toolFade, "toolFade", editing, "Werkzeug Fade", { k ('9') } },
        { Action::earlier, "earlier", editing, "1 ms früher", { k (Key::leftKey, alt) } },
        { Action::later, "later", editing, "1 ms später", { k (Key::rightKey, alt) } },
        { Action::muchEarlier, "muchEarlier", editing, "10 ms früher", { k (Key::leftKey, alt | shift) } },
        { Action::muchLater, "muchLater", editing, "10 ms später", { k (Key::rightKey, alt | shift) } },
        { Action::sampleEarlier, "sampleEarlier", editing, "Ein Sample früher", { k (Key::leftKey, ctrl) } },
        { Action::sampleLater, "sampleLater", editing, "Ein Sample später", { k (Key::rightKey, ctrl) } },

        { Action::trackUp, "trackUp", tracks, "Spur darüber wählen", { k (Key::upKey) } },
        { Action::trackDown, "trackDown", tracks, "Spur darunter wählen", { k (Key::downKey) } },
        { Action::moveTrackUp, "moveTrackUp", tracks, "Spur nach oben verschieben", { k (Key::upKey, alt) } },
        { Action::moveTrackDown, "moveTrackDown", tracks, "Spur nach unten verschieben", { k (Key::downKey, alt) } },
        { Action::addTrack, "addTrack", tracks, "Neue Spur...", {} },
        { Action::trackMute, "trackMute", tracks, "Spur stumm", {}, true },
        { Action::trackSolo, "trackSolo", tracks, "Spur solo", {}, true },
        { Action::trackArm, "trackArm", tracks, "Spur scharf schalten", {} },
        { Action::duplicateTrack, "duplicateTrack", tracks, "Spur duplizieren", {} },
        { Action::freezeTrack, "freezeTrack", tracks, "Spur einfrieren / auftauen", {} },

        { Action::tracks, "tracks", view, "Spuren", { k (Key::F2Key) }, true },
        { Action::editor, "editor", view, "Piano Roll", { k (Key::F3Key) }, true },
        { Action::instrument, "instrument", view, "Instrument der Spur", { k (Key::F4Key) }, true },
        { Action::mixer, "mixer", view, "Mix (klassisch: Mixer)", { k (Key::F5Key), k (Key::F9Key) }, true },
        { Action::plugins, "plugins", view, "Sends und Plugins", { k (Key::F6Key) }, true },
        { Action::browser, "browser", view, "Browser", { k (Key::F8Key) }, true },
        { Action::zoomIn, "zoomIn", view, "Vergrößern", { k ('+'), k (Key::numberPadAdd) } },
        { Action::zoomOut, "zoomOut", view, "Verkleinern", { k ('-'), k (Key::numberPadSubtract) } },
        { Action::zoomToFit, "zoomToFit", view, "Gesamten Song anzeigen", { k ('F') } },
        { Action::snap, "snap", view, "Raster", {} },
        { Action::gainLines, "gainLines", view, "Clip-Automation", { k ('V') } },
        { Action::timing, "timing", view, "Timing", { k ('B') } },
        { Action::spectrum, "spectrum", view, "Audio-Editor", { k ('N') } },
        { Action::tempo, "tempo", view, "Tempospur", { k ('T') } },
        { Action::flow, "flow", view, "Tempo aus Vocals", { k ('G') } },
        { Action::pocket, "pocket", view, "Groove", { k ('K') } },
        { Action::lyrics, "lyrics", view, "Lyrics", { k (Key::F7Key) }, true },
        { Action::typing, "typing", view, "Tastatur als MIDI", {} },

        { Action::newProject, "newProject", project, "Neues Projekt", {} },
        { Action::open, "open", project, "Öffnen...", { k ('O', ctrl) } },
        { Action::save, "save", project, "Speichern", { k ('S', ctrl) } },
        { Action::saveAs, "saveAs", project, "Speichern unter...", {} },
        { Action::keepVersion, "keepVersion", project, "Projektstand speichern...", { k ('S', ctrl | shift) } },
        { Action::import, "import", project, "Audio oder MIDI importieren...", { k ('I', ctrl) } },
        { Action::exportAudio, "export", project, "Exportieren...", { k ('E', ctrl) } },
        { Action::shortcuts, "shortcuts", project, "Tastenkürzel...", { k (Key::F1Key) }, true },
        { Action::controllers, "controllers", project, "MIDI-Controller...", {} } };

    for (auto& e : entries)
        e.keys = e.defaults;
}

Shortcuts& Shortcuts::get()
{
    static Shortcuts shortcuts;
    return shortcuts;
}

Shortcuts::Entry& Shortcuts::entry (Action action)
{
    return *std::find_if (entries.begin(), entries.end(), [=] (const auto& e) { return e.action == action; });
}

const Shortcuts::Entry& Shortcuts::getEntry (Action action) const   { return const_cast<Shortcuts*> (this)->entry (action); }

/** Without the letter it types, which depends on where the key press came from */
juce::KeyPress Shortcuts::tidy (const juce::KeyPress& key)
{
    const int code = key.getKeyCode();
    return Key (code > 0 && code < 0x100 ? (int) juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) code) : code,
                key.getModifiers().getRawFlags() & juce::ModifierKeys::allKeyboardModifiers, 0);
}

const Shortcuts::Entry* Shortcuts::find (const juce::KeyPress& key) const
{
    const auto wanted = tidy (key);
    const auto it = std::find_if (entries.begin(), entries.end(), [&] (const auto& e) { return std::find (e.keys.begin(), e.keys.end(), wanted) != e.keys.end(); });
    return it != entries.end() ? &*it : nullptr;
}

std::optional<Action> Shortcuts::add (Action action, const juce::KeyPress& key)
{
    const auto wanted = tidy (key);
    std::optional<Action> before;

    if (! wanted.isValid())
        return before;

    if (const auto* owner = find (wanted))
    {
        if (owner->action == action)
            return before;

        before = owner->action;
        std::erase (entry (*before).keys, wanted);
    }

    entry (action).keys.push_back (wanted);
    changed();
    return before;
}

void Shortcuts::clear (Action action)
{
    entry (action).keys.clear();
    changed();
}

void Shortcuts::reset (Action action)
{
    for (const auto& key : entry (action).defaults)
        for (auto& e : entries)
            std::erase (e.keys, key);

    entry (action).keys = entry (action).defaults;
    changed();
}

void Shortcuts::resetAll()
{
    for (auto& e : entries)
        e.keys = e.defaults;

    changed();
}

bool Shortcuts::isChanged (Action action) const
{
    const auto& e = getEntry (action);
    return e.keys != e.defaults;
}

//==============================================================================
std::unique_ptr<juce::XmlElement> Shortcuts::toXml() const
{
    auto xml = std::make_unique<juce::XmlElement> ("KEYS");

    for (const auto& e : entries)
    {
        if (! isChanged (e.action))
            continue;

        juce::StringArray keys;

        for (const auto& key : e.keys)
            keys.add (juce::String (key.getKeyCode()) + ":" + juce::String (key.getModifiers().getRawFlags()));

        auto* a = xml->createNewChildElement ("ACTION");
        a->setAttribute ("id", e.id);
        a->setAttribute ("keys", keys.joinIntoString (" "));
    }

    return xml;
}

void Shortcuts::fromXml (const juce::XmlElement* xml)
{
    for (auto& e : entries)
        e.keys = e.defaults;

    if (xml != nullptr)
    {
        std::set<Action> chosen;

        for (const auto* a : xml->getChildWithTagNameIterator ("ACTION"))
            for (auto& e : entries)
                if (a->getStringAttribute ("id") == e.id && chosen.insert (e.action).second)
                    e.keys.clear();

        for (const auto* a : xml->getChildWithTagNameIterator ("ACTION"))
            for (auto& e : entries)
            {
                if (a->getStringAttribute ("id") != e.id)
                    continue;

                for (const auto& text : juce::StringArray::fromTokens (a->getStringAttribute ("keys"), " ", ""))
                {
                    const auto key = tidy (Key (text.upToFirstOccurrenceOf (":", false, false).getIntValue(), juce::ModifierKeys (text.fromFirstOccurrenceOf (":", false, false).getIntValue()), 0));

                    if (! key.isValid())
                        continue;

                    // What was chosen wins over a default that came with a newer version.
                    if (const auto* owner = find (key); owner != nullptr && chosen.count (owner->action) == 0)
                        std::erase (entry (owner->action).keys, key);

                    if (find (key) == nullptr)
                        e.keys.push_back (key);
                }
            }
    }

    changed();
}

//==============================================================================
juce::String Shortcuts::describe (const juce::KeyPress& key)
{
    static const std::map<int, const char*> names {
        { Key::spaceKey, "Leertaste" },     { Key::escapeKey, "Esc" },          { Key::returnKey, "Eingabe" },      { Key::tabKey, "Tab" },
        { Key::deleteKey, "Entf" },         { Key::backspaceKey, "Rücktaste" }, { Key::insertKey, "Einfg" },        { Key::homeKey, "Pos1" },
        { Key::endKey, "Ende" },            { Key::pageUpKey, "Bild auf" },     { Key::pageDownKey, "Bild ab" },    { Key::upKey, "Pfeil hoch" },
        { Key::downKey, "Pfeil runter" },   { Key::leftKey, "Pfeil links" },    { Key::rightKey, "Pfeil rechts" },
        { Key::numberPadAdd, "Num +" },     { Key::numberPadSubtract, "Num -" }, { Key::numberPadMultiply, "Num *" }, { Key::numberPadDivide, "Num /" },
        { Key::numberPadDecimalPoint, "Num ," }, { Key::numberPadDelete, "Num Entf" }, { Key::numberPadEquals, "Num =" }, { Key::numberPadSeparator, "Num ." },
        { Key::playKey, "Medien Play" },    { Key::stopKey, "Medien Stopp" },   { Key::fastForwardKey, "Medien vor" }, { Key::rewindKey, "Medien zurück" } };
    static const int pad[] { Key::numberPad0, Key::numberPad1, Key::numberPad2, Key::numberPad3, Key::numberPad4, Key::numberPad5, Key::numberPad6, Key::numberPad7, Key::numberPad8, Key::numberPad9 };
    static const int functions[] { Key::F1Key, Key::F2Key, Key::F3Key, Key::F4Key, Key::F5Key, Key::F6Key, Key::F7Key, Key::F8Key, Key::F9Key, Key::F10Key, Key::F11Key, Key::F12Key };

    const int code = key.getKeyCode();
    const auto mods = key.getModifiers();
    juce::String text;

    if (mods.isCommandDown())   text << "Strg+";
    if (mods.isAltDown())       text << "Alt+";
    if (mods.isShiftDown())     text << "Umschalt+";

    if (const auto name = names.find (code); name != names.end())
        return text + utf8 (name->second);

    for (int i = 0; i < (int) std::size (pad); ++i)
        if (pad[i] == code)
            return text + "Num " + juce::String (i);

    for (int i = 0; i < (int) std::size (functions); ++i)
        if (functions[i] == code)
            return text + "F" + juce::String (i + 1);

    if (code > 32 && code < 0x100)
        return text + juce::String::charToString (juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) code));

    return text + "Taste " + juce::String (code & 0xffff);
}

juce::String Shortcuts::describe (Action action) const
{
    juce::StringArray texts;

    for (const auto& key : getEntry (action).keys)
        texts.add (describe (key));

    return texts.joinIntoString (" oder ");
}

juce::String Shortcuts::label (const juce::String& text, Action action) const
{
    const auto& keys = getEntry (action).keys;
    return keys.empty() ? text : text + " (" + describe (keys.front()) + ")";
}

void Shortcuts::setTip (juce::Component& component, const juce::String& text, Action action)
{
    std::erase_if (tips, [&] (const auto& tip) { return tip.component == nullptr || tip.component == &component; });
    tips.push_back ({ &component, text, action });
    show (tips.back());
}

void Shortcuts::show (const Tip& tip) const
{
    if (auto* client = dynamic_cast<juce::SettableTooltipClient*> (tip.component.getComponent()))
        client->setTooltip (label (tip.text, tip.action));
}

void Shortcuts::changed()
{
    for (const auto& tip : tips)
        show (tip);

    if (onChange)
        onChange();
}

//==============================================================================
struct ShortcutPanel::Row final : public juce::Component
{
    Row (ShortcutPanel& p, const Shortcuts::Entry& e)  : panel (p), action (e.action), name (utf8 (e.name))
    {
        const auto setUp = [this] (juce::TextButton& button, const char* text, const char* tip, std::function<void()> click)
        {
            button.setButtonText (utf8 (text));
            button.setTooltip (utf8 (tip));
            button.setWantsKeyboardFocus (false);
            button.onClick = std::move (click);
            addAndMakeVisible (button);
        };
        setUp (key, "", "Klicken und neue Taste drücken", [this] { panel.waitFor (action); });
        setUp (clear, "x", "Belegung entfernen", [this] { panel.message.clear(); Shortcuts::get().clear (action); panel.waitFor ({}); });
        setUp (standard, "Standard", "Auf Standard zurücksetzen", [this] { panel.message.clear(); Shortcuts::get().reset (action); panel.waitFor ({}); });
        update();
    }

    void update()
    {
        const auto& shortcuts = Shortcuts::get();
        const bool waits = panel.waiting == action;
        const auto text = shortcuts.describe (action);
        key.setButtonText (waits ? juce::String::fromUTF8 ("Taste drücken...") : text.isEmpty() ? juce::String ("-") : text);
        key.setToggleState (waits, juce::dontSendNotification);
        clear.setVisible (text.isNotEmpty());
        standard.setVisible (shortcuts.isChanged (action));
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (10, 2);
        standard.setBounds (area.removeFromRight (80));
        area.removeFromRight (5);
        clear.setBounds (area.removeFromRight (26));
        area.removeFromRight (5);
        key.setBounds (area.removeFromRight (210));
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText (name, getLocalBounds().withTrimmedLeft (12), juce::Justification::centredLeft);
    }

    ShortcutPanel& panel;
    const Action action;
    const juce::String name;
    juce::TextButton key, clear, standard;
};

ShortcutPanel::ShortcutPanel()
{
    search.setTextToShowWhenEmpty ("Suchen: Name oder Taste", Colours::dim);
    search.onTextChange = [this] { rebuild(); };
    addAndMakeVisible (search);
    resetButton.setButtonText (utf8 ("Alle zurücksetzen"));
    resetButton.setWantsKeyboardFocus (false);
    resetButton.onClick = [this]
    {
        Shortcuts::get().resetAll();
        message = utf8 ("Alle Tastenkürzel wurden auf Standard zurückgesetzt.");
        waitFor ({});
    };
    addAndMakeVisible (resetButton);
    hint.setColour (juce::Label::textColourId, Colours::dim);
    hint.setFont (juce::FontOptions (13.0f));
    hint.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (hint);
    viewport.setViewedComponent (&list, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setWantsKeyboardFocus (false);
    addAndMakeVisible (viewport);
    setWantsKeyboardFocus (true);
    setSize (620, 640);
    waitFor ({});
    rebuild();
}

ShortcutPanel::~ShortcutPanel() = default;

void ShortcutPanel::parentHierarchyChanged()
{
    if (isShowing())
        grabKeyboardFocus();
}

void ShortcutPanel::waitFor (std::optional<Action> action)
{
    waiting = action;

    if (waiting && isShowing())
        grabKeyboardFocus();

    hint.setText (waiting ? utf8 ("Neue Taste für \"") + utf8 (Shortcuts::get().getEntry (*waiting).name) + utf8 ("\" drücken. Bestehende Belegungen bleiben erhalten. Esc bricht ab.")
                  : message.isNotEmpty() ? message
                  : utf8 ("Klicken weist eine weitere Taste zu, x entfernt die Belegung. Auf Instrumentspuren lösen Buchstaben Noten aus, solange \"Tastatur als MIDI\" aktiv ist. Kürzel mit Strg bleiben verfügbar."),
                  juce::dontSendNotification);

    for (auto& row : rows)
        row->update();
}

bool ShortcutPanel::keyPressed (const juce::KeyPress& key)
{
    if (! waiting)
        return false; // Esc closes the window

    const auto action = *waiting;
    message.clear();

    if (key != juce::KeyPress::escapeKey)
    {
        auto& shortcuts = Shortcuts::get();

        if (const auto before = shortcuts.add (action, key))
            message = Shortcuts::describe (key) + utf8 (" war zugewiesen zu \"") + utf8 (shortcuts.getEntry (*before).name) + "\""
                    + (shortcuts.getEntry (*before).keys.empty() ? juce::String (". Diese Funktion ist nun nicht belegt.") : juce::String ("."));
    }

    waitFor ({});
    return true;
}

void ShortcutPanel::rebuild()
{
    rows.clear();
    titles.clear();
    const auto wanted = search.getText().trim();
    const char* group = nullptr;
    const int width = getWidth() - 20 - viewport.getScrollBarThickness();
    int y = 0;

    for (const auto& e : Shortcuts::get().getEntries())
    {
        if (wanted.isNotEmpty() && ! utf8 (e.name).containsIgnoreCase (wanted) && ! Shortcuts::get().describe (e.action).containsIgnoreCase (wanted))
            continue;

        if (group != e.group)
        {
            group = e.group;
            auto& title = titles.emplace_back (std::make_unique<juce::Label> (juce::String(), utf8 (group)));
            title->setFont (juce::FontOptions (13.0f, juce::Font::bold));
            title->setColour (juce::Label::textColourId, Colours::dim);
            title->setBounds (6, y + 6, width - 12, 22);
            list.addAndMakeVisible (*title);
            y += 30;
        }

        auto& row = rows.emplace_back (std::make_unique<Row> (*this, e));
        row->setBounds (0, y, width, 28);
        list.addAndMakeVisible (*row);
        y += 28;
    }

    list.setSize (width, juce::jmax (1, y + 8));
}

void ShortcutPanel::resized()
{
    auto area = getLocalBounds().reduced (10);
    auto top = area.removeFromTop (28);
    resetButton.setBounds (top.removeFromRight (150));
    top.removeFromRight (8);
    search.setBounds (top);
    area.removeFromTop (8);
    hint.setBounds (area.removeFromBottom (40));
    area.removeFromBottom (6);
    viewport.setBounds (area);
}

void ShortcutPanel::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    g.setColour (Colours::panel);
    g.fillRect (viewport.getBounds());
}
