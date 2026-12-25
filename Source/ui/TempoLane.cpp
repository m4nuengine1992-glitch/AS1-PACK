// The tempo of the song: a lane below the ruler, and the lines of the ruler themselves.

#include "ArrangeView.h"

namespace
{
juce::String withComma (double bpm)
{
    const auto text = juce::String (bpm, 2);
    return (text.endsWith (".00") ? text.dropLastCharacters (3) : text).replaceCharacter ('.', ',');
}
}

void ArrangeView::showTempo (bool shouldShow)
{
    tempoShown = shouldShow;
    tempoButton.setToggleState (shouldShow, juce::dontSendNotification);
    updateLanes();
    repaint();
}

void ArrangeView::updateLanes()
{
    if (const int height = rulerEnd + (tempoShown ? tempoHeight : 0) + (session.getSong().lyrics.empty() ? 0 : lyricsHeight); std::exchange (rulerHeight, height) != height)
        resized();
}

juce::Rectangle<int> ArrangeView::getLyricsLane() const
{
    return getTempoLane().withY (getTempoLane().getBottom()).withBottom (rulerHeight);
}

void ArrangeView::paintLyrics (juce::Graphics& g)
{
    const auto lane = getLyricsLane();
    const auto& song = session.getSong();

    if (lane.isEmpty())
        return;

    const juce::Graphics::ScopedSaveState state (g);
    g.setColour (Colours::panel);
    g.fillRect (lane.withX (0).withRight (lane.getX()));
    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (utf8 ("Lyrics (Doppelklick: bearbeiten)"), lane.withX (12).withRight (lane.getX() - 6), juce::Justification::centredLeft);
    g.reduceClipRegion (lane);
    g.setColour (Colours::lane);
    g.fillRect (lane);
    g.setFont (juce::FontOptions (13.0f));

    for (size_t i = 0; i < song.lyrics.size(); ++i)
    {
        const auto& line = song.lyrics[i];
        const int x = toX (song.toSeconds (line.beat)), next = i + 1 < song.lyrics.size() ? toX (song.toSeconds (song.lyrics[i + 1].beat)) : lane.getRight();

        if (x >= lane.getRight() || next <= lane.getX())
            continue;

        g.setColour (Colours::line);
        g.fillRect (x, lane.getY(), 1, lane.getHeight());

        if (next - x > 24)
        {
            g.setColour (Colours::text);
            g.drawText (line.text, juce::Rectangle<int>::leftTopRightBottom (x + 5, lane.getY(), next - 3, lane.getBottom()), juce::Justification::centredLeft, true);
        }
    }

    g.setColour (Colours::line);
    g.fillRect (lane.withTop (lane.getBottom() - 1));
}

juce::Rectangle<int> ArrangeView::getTempoLane() const
{
    return getLocalBounds().withHeight (rulerEnd + (tempoShown ? tempoHeight : 0)).withTrimmedTop (rulerEnd).withTrimmedLeft (headerWidth).withTrimmedRight (barSize);
}

juce::Range<double> ArrangeView::getTempoRange() const
{
    if (drag == Drag::tempo) // it must not run away from the mouse
        return dragTempoRange;

    const auto& song = session.getSong();
    double low = song.bpm, high = song.bpm;

    for (const auto& tempo : song.tempos)
    {
        low = juce::jmin (low, tempo.bpm);
        high = juce::jmax (high, tempo.bpm);
    }

    const double room = juce::jmax (15.0, (high - low) * 0.2);
    return { low - room, high + room };
}

int ArrangeView::toTempoY (double bpm) const
{
    const auto lane = getTempoLane().reduced (0, 6);
    const auto range = getTempoRange();
    return juce::roundToInt (juce::jlimit ((double) lane.getY(), (double) lane.getBottom(), lane.getBottom() - (bpm - range.getStart()) / range.getLength() * lane.getHeight()));
}

int ArrangeView::findTempo (juce::Point<int> position) const
{
    const auto& song = session.getSong();
    int found = -1, nearest = 8;

    const auto look = [&] (int index, double beat)
    {
        if (const int distance = std::abs (toX (song.toSeconds (beat)) - position.x); distance <= nearest)
        {
            nearest = distance;
            found = index;
        }
    };
    look (0, 0.0);

    for (int i = 0; i < (int) song.tempos.size(); ++i)
        look (i + 1, song.tempos[(size_t) i].beat);

    return found;
}

double ArrangeView::findTempoBeat (int x, const juce::ModifierKeys& mods) const
{
    const auto& song = session.getSong();
    const double beat = juce::jmax (0.0, song.toBeats (toTime (x)));
    return mods.isAltDown() ? beat : song.snap (beat, juce::jmax (1.0, getGrid()));
}

void ArrangeView::editTempo (const std::function<void (BeatMap&)>& change, const juce::String& mergeKey)
{
    if (! session.isRecording())
        session.edit ([&] (Song& s)
        {
            BeatMap map = s;
            change (map);
            s.setBeats (map);
        }, mergeKey);
}

void ArrangeView::typeTempo (double beat)
{
    const auto& song = session.getSong();
    typedTempo = beat;
    tempoInput.setText (withComma (song.getTempoAt (beat)), juce::dontSendNotification);
    tempoInput.setBounds (juce::jlimit (headerWidth, juce::jmax (headerWidth, getWidth() - 90), toX (song.toSeconds (beat))), getTempoLane().getY() + 4, 70, 22);
    tempoInput.setVisible (true);
    tempoInput.showEditor();
}

void ArrangeView::startTempo (const juce::MouseEvent& e)
{
    const auto& song = session.getSong();
    const int found = findTempo (e.getPosition());
    const double beat = found < 0 ? findTempoBeat (e.x, e.mods) : found == 0 ? 0.0 : song.tempos[(size_t) found - 1].beat;

    if (e.mods.isPopupMenu())
    {
        const double barStart = song.snapToBar (beat);
        const int bar = song.getBar (barStart).number + 1;
        juce::PopupMenu menu, metres;
        menu.addItem ("Tempo eingeben...", [this, beat] { typeTempo (beat); });

        if (found > 0)
            menu.addItem (utf8 ("Diesen Tempowechsel löschen"), [this, found] { editTempo ([=] (BeatMap& map)
            {
                auto changes = map.tempos;
                changes.erase (changes.begin() + (found - 1));
                map.setTempos (std::move (changes), false);
            }); });

        menu.addItem (utf8 ("Alle Tempowechsel löschen"), ! song.tempos.empty(), false, [this] { editTempo ([] (BeatMap& map) { map.tempos.clear(); }); });
        menu.addSeparator();

        for (int beats = 2; beats <= 7; ++beats)
            metres.addItem (juce::String (beats) + "/4", true, song.getBar (barStart).length == beats, [this, beats, barStart] { editTempo ([=] (BeatMap& map) { map.setMetreAt (barStart, beats); }); });

        menu.addSubMenu ("Taktart ab Takt " + juce::String (bar), metres);
        const bool changes = std::any_of (song.metres.begin(), song.metres.end(), [=] (const auto& m) { return std::abs (m.beat - barStart) < 0.5; });
        menu.addItem (utf8 ("Taktwechsel an Takt ") + juce::String (bar) + utf8 (" löschen"), changes, false, [this, barStart] { editTempo ([=] (BeatMap& map)
        {
            auto kept = map.metres;
            std::erase_if (kept, [=] (const auto& m) { return std::abs (m.beat - barStart) < 0.5; });
            map.setMetres (std::move (kept));
        }); });
        menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
        return;
    }

    if (e.getNumberOfClicks() > 1)
    {
        typeTempo (beat);
        return;
    }

    dragTempoRange = getTempoRange();
    dragSong = std::make_unique<Song> (song);
    dragBeat = beat;
    drag = Drag::tempo;

    if (found < 0)
    {
        dragSong->setTempoAt (beat, song.getTempoAt (beat));
        editTempo ([&] (BeatMap& map) { map.setTempoAt (beat, map.getTempoAt (beat)); }, "tempo");
    }
}

void ArrangeView::dragTempo (const juce::MouseEvent& e)
{
    if (dragSong == nullptr)
        return;

    BeatMap map = *dragSong;

    if (drag == Drag::beatLine)
    {
        const double seconds = juce::jmax (0.0, toTime (e.x));

        if (e.mods.isShiftDown())
            map.shift (dragBeat, seconds, dragBeats.getStart());
        else
            map.bend (dragBeat, seconds, dragBeats.getStart(), dragBeats.getEnd());
    }
    else
    {
        const double before = map.getTempoAt (dragBeat), height = getTempoLane().getHeight() - 12.0, fine = e.mods.isShiftDown() ? 0.1 : 1.0;
        const double raw = before - e.getDistanceFromDragStartY() / height * dragTempoRange.getLength() * fine;
        const double bpm = std::abs (e.getDistanceFromDragStartY()) < 3 ? before : e.mods.isShiftDown() ? std::round (raw * 100.0) / 100.0 : std::round (raw);
        double beat = dragBeat;

        if (dragBeat > 0.0 && std::abs (e.getDistanceFromDragStartX()) > 10)
        {
            // Not past its neighbours
            double low = 1.0, high = 1.0e9;

            for (const auto& tempo : map.tempos)
            {
                if (tempo.beat < dragBeat - 1.0e-6)
                    low = tempo.beat + 1.0;
                else if (tempo.beat > dragBeat + 1.0e-6)
                    high = juce::jmin (high, tempo.beat - 1.0);
            }

            if (low <= high)
                beat = juce::jlimit (low, high, findTempoBeat (e.x, e.mods));
        }

        auto changes = map.tempos;
        std::erase_if (changes, [this] (const auto& t) { return std::abs (t.beat - dragBeat) < 1.0e-6; });
        changes.push_back ({ beat, bpm });
        map.setTempos (std::move (changes), false);
    }

    // From how it was at the start, so nothing adds up on the way.
    session.edit ([&] (Song& s)
    {
        s = *dragSong;
        s.setBeats (map);
    }, "tempo");
}

bool ArrangeView::startBeatLine()
{
    const auto& song = session.getSong();
    const double nearestBar = song.snapToBar (song.toBeats (dragTime));
    const bool onBar = getPixelsPerBeat() < 30.0 || std::abs (toX (song.toSeconds (nearestBar)) - toX (dragTime)) <= 8;
    const double beat = onBar ? nearestBar : std::round (song.toBeats (dragTime));

    if (beat < 0.5)
        return false;

    // A bar line bends between its neighbours, a beat inside a bar between the beats next to it.
    const int bar = song.getBar (beat).number;
    dragBeats = onBar ? juce::Range<double> (song.getBarStart (bar - 1), song.getBarStart (bar + 1)) : juce::Range<double> (beat - 1.0, beat + 1.0);
    dragSong = std::make_unique<Song> (song);
    dragBeat = beat;
    drag = Drag::beatLine;
    return true;
}

void ArrangeView::paintTempo (juce::Graphics& g)
{
    const auto lane = getTempoLane();

    if (lane.isEmpty())
        return;

    const auto& song = session.getSong();
    const juce::Graphics::ScopedSaveState state (g);
    g.setColour (Colours::panel);
    g.fillRect (lane.withX (0).withRight (lane.getX()));
    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawFittedText (utf8 ("Klicken und ziehen: Tempo ändern\nDoppelklick: Wert eingeben\nRechtsklick: Taktart, löschen"), lane.withX (12).withRight (lane.getX() - 6), juce::Justification::centredLeft, 3);
    g.reduceClipRegion (lane);
    g.setColour (Colours::lane);
    g.fillRect (lane);
    g.setColour (Colours::line);
    g.fillRect (lane.withTop (lane.getBottom() - 1));

    juce::Path line;
    int lastLabel = -1000;
    double bpm = song.bpm;
    const auto add = [&] (double beat, double next, double to)
    {
        const int x = toX (song.toSeconds (beat)), y = toTempoY (next);

        if (beat <= 0.0)
            line.startNewSubPath ((float) x, (float) y);
        else
        {
            line.lineTo ((float) x, (float) toTempoY (bpm));
            line.lineTo ((float) x, (float) y);
        }

        if (x > lane.getRight() || toX (to) < lane.getX())
            return;

        g.setColour (Colours::text);
        g.fillEllipse ((float) x - 3.5f, (float) y - 3.5f, 7.0f, 7.0f);

        // The first one stays readable while its start is out of view.
        if (const int textX = juce::jmax (x, lane.getX()) + 7; textX > lastLabel + 44)
        {
            const bool above = y > lane.getCentreY();
            g.setFont (juce::FontOptions (12.0f));
            g.drawText (withComma (next), textX, above ? y - 17 : y + 2, 60, 15, juce::Justification::centredLeft);
            lastLabel = textX;
        }
    };
    const auto end = [&] (size_t next) { return next < song.tempos.size() ? song.toSeconds (song.tempos[next].beat) : 1.0e9; };
    add (0.0, bpm, end (0));

    for (size_t i = 0; i < song.tempos.size(); ++i)
    {
        add (song.tempos[i].beat, song.tempos[i].bpm, end (i + 1));
        bpm = song.tempos[i].bpm;
    }

    line.lineTo ((float) lane.getRight() + 10.0f, (float) toTempoY (bpm));
    g.setColour (Colours::accent);
    g.strokePath (line, juce::PathStrokeType (1.6f));
}
