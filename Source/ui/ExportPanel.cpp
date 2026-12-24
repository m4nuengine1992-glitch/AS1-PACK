#include "ExportPanel.h"
#include "TrackHeader.h"
#include "../engine/Mp3Writer.h"

namespace
{
struct FormatChoice { const char* key; const char* name; ExportSettings::Format format; int bits, kbps; };

constexpr FormatChoice formats[] {
    { "wav16", "WAV, 16 Bit (Upload, CD)", ExportSettings::Format::wav, 16, 0 },
    { "wav24", "WAV, 24 Bit (zum Mischen und Mastern)", ExportSettings::Format::wav, 24, 0 },
    { "wav32", "WAV, 32 Bit Float (kann nicht übersteuern)", ExportSettings::Format::wav, 32, 0 },
    { "flac16", "FLAC, 16 Bit (verlustfrei, halb so groß)", ExportSettings::Format::flac, 16, 0 },
    { "flac24", "FLAC, 24 Bit", ExportSettings::Format::flac, 24, 0 },
    { "mp3320", "MP3, 320 kbit/s (zum Verschicken)", ExportSettings::Format::mp3, 16, 320 },
    { "mp3192", "MP3, 192 kbit/s (kleiner)", ExportSettings::Format::mp3, 16, 192 } };

/** What a song is made for, and what that asks for. */
struct Target { const char* name; int what; const char* format; int rate; bool levelled; };

constexpr Target targets[] {
    { "Streaming (Spotify, Apple Music, YouTube)", 1, "wav24", 44100, true },
    { "Musikvideo", 1, "wav24", 48000, true },
    { "Demo zum Verschicken", 1, "mp3320", 44100, true },
    { "Mastering bei jemand anderem", 1, "wav32", 44100, false },
    { "Stems für jemanden, der mischt", 3, "wav24", 44100, false } };
constexpr int own = 100;

int findFormat (const juce::String& key)
{
    for (int i = 0; i < (int) std::size (formats); ++i)
        if (key == formats[i].key)
            return i + 1;

    return 0;
}
}

ExportPanel::ExportPanel (const Song& song, juce::PropertiesFile& p, std::function<void (const Choice&)> c)  : properties (p), chosen (std::move (c))
{
    const char* const names[] { "Wofür", "Was", "Bereich", "Format", "Abtastrate", "Pegel" };
    juce::ComboBox* const boxes[] { &target, &what, &range, &format, &rate, &level };

    for (size_t i = 0; i < labels.size(); ++i)
    {
        labels[i].setText (utf8 (names[i]), juce::dontSendNotification);
        addAndMakeVisible (labels[i]);
        addAndMakeVisible (*boxes[i]);
        boxes[i]->onChange = [this, i]
        {
            if (i == 0)
                takeTarget();
            else if (i != 2)
                target.setSelectedId (own, juce::dontSendNotification);

            update();
        };
    }

    for (int i = 0; i < (int) std::size (targets); ++i)
        target.addItem (utf8 (targets[i].name), i + 1);

    target.addSeparator();
    target.addItem ("Eigene Einstellungen", own);
    target.setSelectedId (own, juce::dontSendNotification);
    level.addItem ("So wie im Mix", 1);
    level.addItem (utf8 ("Für Streaming: bis −14 LUFS, Luft über den Spitzen"), 2);
    level.setSelectedId (properties.getBoolValue ("exportLevelled", false) ? 2 : 1, juce::dontSendNotification);
    what.addItemList ({ "Fertiger Mix", "Stems: jede Spur einzeln, wie sie im Mix klingt", "Stems roh: ohne Plugins und Regler" }, 1);
    ranges.push_back ({ "Ganzer Song", 0.0, 0.0 });

    if (song.punchOut > song.punchIn)
        ranges.push_back ({ "Markierter Bereich im Lineal", song.punchIn, song.punchOut });

    for (const auto& section : song.sections)
        ranges.push_back ({ "Songteil: " + section.name, song.toSeconds (section.start), song.toSeconds (section.end) });

    for (size_t i = 0; i < ranges.size(); ++i)
        range.addItem (ranges[i].name, (int) i + 1);

    for (int i = 0; i < (int) std::size (formats); ++i)
        if (formats[i].format != ExportSettings::Format::mp3 || Mp3Writer::isAvailable())
        {
            format.addItem (utf8 (formats[i].name), i + 1);

            if (properties.getValue ("exportFormat", "wav16") == formats[i].key)
                format.setSelectedId (i + 1, juce::dontSendNotification);
        }

    if (format.getSelectedId() == 0)
        format.setSelectedId (1, juce::dontSendNotification);

    rate.addItem ("44,1 kHz (Musik)", 44100);
    rate.addItem ("48 kHz (Video)", 48000);
    rate.setSelectedId (properties.getIntValue ("exportRate", 44100) == 48000 ? 48000 : 44100, juce::dontSendNotification);
    what.setSelectedId (juce::jlimit (1, 3, properties.getIntValue ("exportWhat", 1)), juce::dontSendNotification);
    range.setSelectedId (1, juce::dontSendNotification);

    hint.setColour (juce::Label::textColourId, Colours::dim);
    hint.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (hint);
    addAndMakeVisible (start);
    addAndMakeVisible (measure);
    measure.onClick = [this] { choose (true); };
    start.onClick = [this] { choose (false); };

    if (const int id = properties.getIntValue ("exportTarget", 0); id >= 1 && id <= (int) std::size (targets))
    {
        target.setSelectedId (id, juce::dontSendNotification);
        takeTarget();
    }

    setSize (560, 370);
    update();
}

void ExportPanel::takeTarget()
{
    if (target.getSelectedId() == own)
        return;

    const auto& t = targets[(size_t) (target.getSelectedId() - 1)];
    const int id = findFormat (t.format);
    what.setSelectedId (t.what, juce::dontSendNotification);
    format.setSelectedId (format.indexOfItemId (id) >= 0 ? id : findFormat ("wav16"), juce::dontSendNotification); // Windows without MP3
    rate.setSelectedId (t.rate, juce::dontSendNotification);
    level.setSelectedId (t.levelled ? 2 : 1, juce::dontSendNotification);
}

void ExportPanel::choose (bool onlyMeasure)
{
    const auto& f = formats[(size_t) (format.getSelectedId() - 1)];
    const auto& r = ranges[(size_t) (range.getSelectedId() - 1)];
    properties.setValue ("exportTarget", target.getSelectedId());
    properties.setValue ("exportFormat", f.key);
    properties.setValue ("exportRate", rate.getSelectedId());
    properties.setValue ("exportWhat", what.getSelectedId());
    properties.setValue ("exportLevelled", level.getSelectedId() == 2);
    Choice choice;
    choice.what = (What) (what.getSelectedId() - 1);
    choice.settings = { (double) rate.getSelectedId(), f.bits, f.format, f.kbps, r.from, r.to, level.getSelectedId() == 2 && choice.what == What::mix };
    choice.onlyMeasure = onlyMeasure;
    const auto call = chosen; // closing the window takes this along

    if (auto* window = findParentComponentOfClass<juce::DialogWindow>())
        window->exitModalState (0);

    call (choice);
}

void ExportPanel::update()
{
    const bool mix = what.getSelectedId() == 1;
    level.setEnabled (mix);
    measure.setEnabled (mix);
    hint.setText (utf8 (mix && level.getSelectedId() == 2 ? "Der ganze Song wird nur lauter oder leiser gedreht, am Klang ändert sich nichts. Leises geht hoch, so weit die Spitzen es zulassen. Lautes bleibt laut, nur die Spitzen kommen runter, damit beim Umwandeln nichts zerrt."
                      : mix ? "Eine Datei, genau so wie der Song klingt."
                      : what.getSelectedId() == 2 ? "Eine Datei je Spur mit ihren Plugins, Reglern und ihrem Hall, aber ohne Master. Alle fangen am selben Punkt an und ergeben zusammen den Mix."
                                                  : "Eine Datei je Spur mit den nackten Aufnahmen, für jemanden, der selbst mischt. Alle fangen am selben Punkt an."), juce::dontSendNotification);
}

void ExportPanel::resized()
{
    auto area = getLocalBounds().reduced (16);
    juce::Component* const boxes[] { &target, &what, &range, &format, &rate, &level };

    for (size_t i = 0; i < labels.size(); ++i)
    {
        auto line = area.removeFromTop (34).withTrimmedBottom (8);
        labels[i].setBounds (line.removeFromLeft (100));
        boxes[i]->setBounds (line);
    }

    auto buttons = area.removeFromBottom (30);
    start.setBounds (buttons.removeFromRight (140));
    measure.setBounds (buttons.withTrimmedRight (8).removeFromRight (120));
    hint.setBounds (area.withTrimmedTop (4).withTrimmedBottom (6));
}
