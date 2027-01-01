#include "ExportPanel.h"
#include "TrackHeader.h"
#include "../engine/Mp3Writer.h"

namespace
{
struct FormatChoice { const char* key; const char* name; ExportSettings::Format format; int bits, kbps; };

constexpr FormatChoice formats[] {
    { "wav16", "WAV, 16 Bit (Upload, CD)", ExportSettings::Format::wav, 16, 0 },
    { "wav24", "WAV, 24 Bit (Mixing, Mastering)", ExportSettings::Format::wav, 24, 0 },
    { "wav32", "WAV, 32 Bit Float (ohne Clipping)", ExportSettings::Format::wav, 32, 0 },
    { "flac16", "FLAC, 16 Bit (verlustfrei)", ExportSettings::Format::flac, 16, 0 },
    { "flac24", "FLAC, 24 Bit", ExportSettings::Format::flac, 24, 0 },
    { "mp3320", "MP3, 320 kbit/s", ExportSettings::Format::mp3, 16, 320 },
    { "mp3192", "MP3, 192 kbit/s", ExportSettings::Format::mp3, 16, 192 } };

/** What a song is made for, and what that asks for. */
struct Target { const char* name; int what; const char* format; int rate; bool levelled; };

constexpr Target targets[] {
    { "Streaming (Spotify, Apple Music, YouTube)", 1, "wav24", 44100, true },
    { "Musikvideo", 1, "wav24", 48000, true },
    { "Demo", 1, "mp3320", 44100, true },
    { "Externes Mastering", 1, "wav32", 44100, false },
    { "Stems für externes Mixing", 3, "wav24", 44100, false } };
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
    const char* const names[] { "Ziel", "Inhalt", "Bereich", "Format", "Abtastrate", "Pegel", "Qualität", "Reserve" };
    juce::ComboBox* const boxes[] { &target, &what, &range, &format, &rate, &level, &quality, &headroom };

    for (size_t i = 0; i < labels.size(); ++i)
    {
        labels[i].setText (utf8 (names[i]), juce::dontSendNotification);
        addAndMakeVisible (labels[i]);
        addAndMakeVisible (*boxes[i]);
        boxes[i]->onChange = [this, i]
        {
            if (i == 0)
                takeTarget();
            else if (i != 2 && i < 6)
                target.setSelectedId (own, juce::dontSendNotification);

            update();
        };
    }

    for (int i = 0; i < (int) std::size (targets); ++i)
        target.addItem (utf8 (targets[i].name), i + 1);

    target.addSeparator();
    target.addItem ("Benutzerdefiniert", own);
    target.setSelectedId (own, juce::dontSendNotification);
    level.addItem (utf8 ("Unverändert"), 1);
    level.addItem (utf8 ("Streaming: −14 LUFS mit True-Peak-Reserve"), 2);
    level.setSelectedId (properties.getBoolValue ("exportLevelled", false) ? 2 : 1, juce::dontSendNotification);
    what.addItemList ({ "Stereo-Mix", "Stems mit Effekten", "Stems ohne Effekte" }, 1);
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

    quality.addItem (utf8 ("Standard (TPDF-Dither, FLAC mittel)"), 1);
    quality.addItem (utf8 ("Hoch (Hochpass-TPDF-Dither, FLAC hoch)"), 2);
    quality.addItem (utf8 ("Mastering (Hochpass-TPDF-Dither, FLAC max.)"), 3);
    quality.setSelectedId (juce::jlimit (1, 3, properties.getIntValue ("exportQuality", 1)), juce::dontSendNotification);

    headroom.addItem (utf8 ("Standard (−1 / −2 dBTP, Spotify-Empfehlung)"), 1);
    headroom.addItem (utf8 ("+0,5 dB extra (−1,5 / −2,5 dBTP)"), 2);
    headroom.addItem (utf8 ("+1,0 dB extra (−2,0 / −3,0 dBTP)"), 3);
    headroom.setSelectedId (juce::jlimit (1, 3, properties.getIntValue ("exportHeadroom", 1)), juce::dontSendNotification);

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

    setSize (560, 440);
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
    properties.setValue ("exportQuality", quality.getSelectedId());
    properties.setValue ("exportHeadroom", headroom.getSelectedId());
    Choice choice;
    choice.what = (What) (what.getSelectedId() - 1);
    const bool levelled = level.getSelectedId() == 2 && choice.what == What::mix;
    const float extraHeadroom = headroom.getSelectedId() == 2 ? 0.5f : (headroom.getSelectedId() == 3 ? 1.0f : 0.0f);
    choice.settings = { (double) rate.getSelectedId(), f.bits, f.format, f.kbps, r.from, r.to, levelled,
                        (ExportSettings::Quality) (quality.getSelectedId() - 1), levelled ? extraHeadroom : 0.0f };
    choice.onlyMeasure = onlyMeasure;
    const auto call = chosen; // closing the window takes this along

    if (auto* window = findParentComponentOfClass<juce::DialogWindow>())
        window->exitModalState (0);

    call (choice);
}

void ExportPanel::update()
{
    const bool mix = what.getSelectedId() == 1;
    const bool levelled = mix && level.getSelectedId() == 2;
    level.setEnabled (mix);
    measure.setEnabled (mix);
    quality.setEnabled (true);
    headroom.setEnabled (levelled);
    hint.setText (utf8 (levelled ? "Reine Pegelanpassung ohne Eingriff in die Dynamik. Der Pegel wird bis −14 LUFS angehoben, soweit die True-Peak-Reserve es zulässt. Lautere Mixe werden nur auf die True-Peak-Grenze abgesenkt."
                      : mix ? "Eine Stereodatei mit dem vollständigen Mix."
                      : what.getSelectedId() == 2 ? "Eine Datei je Spur mit Plugins, Pegel und Sends, ohne Master-Bearbeitung. Alle Dateien beginnen am selben Zeitpunkt."
                                                  : "Eine Datei je Spur ohne Plugins, Pegel und Sends. Alle Dateien beginnen am selben Zeitpunkt."), juce::dontSendNotification);
}

void ExportPanel::resized()
{
    auto area = getLocalBounds().reduced (16);
    juce::Component* const boxes[] { &target, &what, &range, &format, &rate, &level, &quality, &headroom };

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
