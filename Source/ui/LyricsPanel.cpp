#include "LyricsPanel.h"

namespace
{
constexpr int rowHeight = 28, numberWidth = 120, prompterHeight = 104, maxRows = 1000;
}

struct LyricsPanel::Row final : juce::Component
{
    Row (LyricsPanel& p, int number) : panel (p), bar (number)
    {
        text.setMultiLine (false);
        text.setFont (juce::FontOptions (15.0f));
        text.setSelectAllWhenFocused (false);
        text.setColour (juce::TextEditor::backgroundColourId, Colours::lane);
        text.setColour (juce::TextEditor::outlineColourId, Colours::line);
        text.setColour (juce::TextEditor::textColourId, Colours::text);
        text.setInputFilter (&paste, false);
        text.onTextChange = [this] { write ({ text.getText() }); };
        text.onReturnKey = [this] { panel.edit (bar + 1); };
        text.onEscapeKey = [this] { panel.grabKeyboardFocus(); };
        text.onFocusLost = [this] { panel.session.finishGesture(); };
        addAndMakeVisible (text);
    }

    void write (const juce::StringArray& lines)
    {
        panel.session.edit ([&] (Song& s) { s.setLyrics (bar, lines); }, "lyrics" + juce::String (bar));
    }

    void resized() override     { text.setBounds (getLocalBounds().withTrimmedLeft (numberWidth).reduced (0, 2)); }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().withWidth (numberWidth - 8);

        if (isCurrent)
        {
            g.setColour (Colours::accent);
            g.fillRect (area.removeFromLeft (3).reduced (0, 2));
        }

        g.setFont (juce::FontOptions (13.0f));
        g.setColour (isCurrent ? Colours::text : Colours::dim);
        g.drawText (juce::String (bar + 1), area, juce::Justification::centredRight);
        g.setColour (Colours::text);
        g.drawText (section, area.withTrimmedLeft (8).withTrimmedRight (32), juce::Justification::centredLeft, true);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto& project = panel.session;

        if (! e.mods.isPopupMenu())
        {
            if (! project.isRecording())
                panel.engine.seek (project.getSong().toSeconds (project.getSong().getBarStart (bar)));

            return;
        }

        const auto move = [&project, number = bar] (bool later) { project.finishGesture(); project.edit ([=] (Song& s) { s.moveLyrics (number, later); }); };
        const bool idle = ! project.isRecording();
        juce::PopupMenu menu;
        menu.addItem (utf8 ("Ab hier um einen Takt nach hinten verschieben"), idle, false, [move] { move (true); });
        menu.addItem (utf8 ("Leeren Takt entfernen"), idle && project.getSong().getLyric (bar).isEmpty(), false, [move] { move (false); });
        menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
    }

    /** Several lines at once go into the bars that follow. */
    struct PasteFilter final : juce::TextEditor::InputFilter
    {
        explicit PasteFilter (Row& r) : row (r) {}

        juce::String filterNewText (juce::TextEditor& editor, const juce::String& input) override
        {
            auto lines = juce::StringArray::fromLines (input.trimEnd());

            if (lines.size() < 2)
                return input.trimCharactersAtEnd ("\r\n");

            const auto selected = editor.getHighlightedRegion();
            const auto old = editor.getText();
            lines.set (0, old.substring (0, selected.getStart()) + lines[0]);
            lines.set (lines.size() - 1, lines[lines.size() - 1] + old.substring (selected.getEnd()));

            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer (&row), lines]
            {
                if (safe == nullptr)
                    return;

                auto& panel = safe->panel;
                const int last = safe->bar + lines.size() - 1;
                panel.session.finishGesture();
                safe->write (lines);
                panel.session.finishGesture();
                panel.refresh();
                panel.edit (last);
            });
            return {};
        }

        Row& row;
    };

    LyricsPanel& panel;
    const int bar;
    PasteFilter paste { *this };
    juce::TextEditor text;
    juce::String section;       // begins here
    bool isCurrent = false;
};

//==============================================================================
LyricsPanel::LyricsPanel (Session& s, PlaybackEngine& e) : session (s), engine (e)
{
    viewport.setViewedComponent (&list, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    setWantsKeyboardFocus (true);
    session.addChangeListener (this);
    setSize (680, 560);
    refresh();
}

LyricsPanel::~LyricsPanel()     { session.removeChangeListener (this); }

void LyricsPanel::refresh()
{
    const auto& song = session.getSong();
    const auto getBarAt = [&] (double beat) { return song.getBar (juce::jmax (0.0, beat)).number; };
    int needed = juce::jmax (15, getBarAt (song.toBeats (song.getLength())));

    if (! song.lyrics.empty())
        needed = juce::jmax (needed, getBarAt (song.lyrics.back().beat + 0.01));

    if (! song.sections.empty())
        needed = juce::jmax (needed, getBarAt (song.sections.back().end - 0.01));

    needed = juce::jmin (maxRows, needed + 9); // room to go on

    // Not fewer again while somebody may be writing in one of them.
    if (needed > (int) rows.size())
    {
        while ((int) rows.size() < needed)
            list.addAndMakeVisible (*rows.emplace_back (std::make_unique<Row> (*this, (int) rows.size())));

        resized();
    }

    for (auto& row : rows)
    {
        if (const auto text = song.getLyric (row->bar); text != row->text.getText().trimEnd())
            row->text.setText (text, false);

        juce::String section;

        for (const auto& s : song.sections)
            if (getBarAt (s.start + 0.01) == row->bar)
                section = s.name;

        if (std::exchange (row->section, section) != section)
            row->repaint();
    }

    repaint (0, 0, getWidth(), prompterHeight);
}

void LyricsPanel::update()
{
    const auto& song = session.getSong();

    // One beat ahead, to be read in time
    const double ahead = engine.isPlaying() ? 1.0 : 0.01;
    const int bar = song.getBar (juce::jmax (0.0, song.toBeats (engine.getPositionSeconds()) + ahead)).number;

    if (std::exchange (current, bar) == bar)
        return;

    for (auto& row : rows)
        if (const bool now = row->bar == bar; now != std::exchange (row->isCurrent, now))
            row->repaint();

    if (engine.isPlaying() && std::none_of (rows.begin(), rows.end(), [] (const auto& row) { return row->text.hasKeyboardFocus (true); }))
        show (bar);

    repaint (0, 0, getWidth(), prompterHeight);
}

void LyricsPanel::show (int bar)
{
    viewport.setViewPosition (0, juce::jmax (0, bar * rowHeight - viewport.getHeight() / 3));
}

void LyricsPanel::edit (int bar)
{
    if (! juce::isPositiveAndBelow (bar, (int) rows.size()))
        return;

    if (const int y = bar * rowHeight; y < viewport.getViewPositionY() || y + rowHeight > viewport.getViewPositionY() + viewport.getHeight())
        show (bar);

    rows[(size_t) bar]->text.grabKeyboardFocus();
    rows[(size_t) bar]->text.moveCaretToEnd();
}

void LyricsPanel::resized()
{
    viewport.setBounds (getLocalBounds().withTrimmedTop (prompterHeight).reduced (10, 6));
    list.setSize (viewport.getWidth() - viewport.getScrollBarThickness() - 4, (int) rows.size() * rowHeight);

    for (size_t i = 0; i < rows.size(); ++i)
        rows[i]->setBounds (0, (int) i * rowHeight, list.getWidth(), rowHeight);
}

void LyricsPanel::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    auto area = getLocalBounds().withHeight (prompterHeight);
    g.setColour (Colours::panel);
    g.fillRect (area);
    area.reduce (18, 10);
    const auto& song = session.getSong();

    if (song.lyrics.empty())
    {
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (15.0f));
        g.drawFittedText (utf8 ("Eine Zeile je Takt, Enter wechselt zum nächsten Takt. Mehrzeiliger Text wird beim Einfügen auf die Takte verteilt.\nWährend der Wiedergabe wird hier die aktuelle Zeile angezeigt."), area, juce::Justification::centredLeft, 3);
        return;
    }

    const int bar = juce::jmax (0, current);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (28.0f, juce::Font::bold));
    g.drawFittedText (song.getLyric (bar), area.removeFromTop (50), juce::Justification::centredLeft, 1, 0.5f);
    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (20.0f));
    g.drawFittedText (song.getLyric (bar + 1), area, juce::Justification::centredLeft, 1, 0.5f);
}

bool LyricsPanel::keyPressed (const juce::KeyPress& key)   { return onKey != nullptr && onKey (key); }
