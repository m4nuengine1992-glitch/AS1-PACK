#include "PatternEditor.h"

#include <algorithm>
#include <cmath>

juce::String getNoteName (int pitch)
{
    static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "H" };
    return juce::String (names[pitch % 12]) + juce::String (pitch / 12 - 2); // middle C is C3
}

juce::Colour getPadColour (int slot)
{
    static const juce::Colour colours[] { Colours::wine, Colours::berry, Colours::violet, Colours::plum };
    return colours[juce::jlimit (0, 3, slot / 4)];
}

namespace
{
bool isDrumTrack (const Track* t)
{
    return t != nullptr && (t->instrument.type == Instrument::Type::drums
        || (t->playsPlugin() && ! t->inserts.empty() && t->inserts.front().plugin == "m4nu:drumpad"));
}

/** Drums have the colour of their pad. The harder the hit, the less transparent. */
juce::Colour getNoteColour (const Instrument& instrument, const Note& note)
{
    auto colour = Colours::violet;

    if (const int pad = note.pitch - Instrument::firstPadNote; instrument.type == Instrument::Type::drums && juce::isPositiveAndBelow (pad, Instrument::numPads))
    {
        const auto order = instrument.getPadOrder();
        colour = getPadColour ((int) (std::find (order.begin(), order.end(), pad) - order.begin()));
    }

    return colour.withAlpha ((0.25f + 0.6f * juce::jlimit (0.0f, 1.0f, note.velocity)) * (0.4f + 0.6f * note.chance));
}

/** Rolls as lines, and how often the note plays, if not always. */
void paintDetails (juce::Graphics& g, const Note& note, juce::Rectangle<int> bounds)
{
    g.setColour (Colours::lane);

    for (int hit = 1; hit < note.rolls; ++hit)
        g.fillRect (bounds.getX() + bounds.getWidth() * hit / note.rolls, bounds.getY() + 1, 1, bounds.getHeight() - 2);

    if (note.chance < 1.0f && bounds.getWidth() >= 16)
    {
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (juce::String (juce::roundToInt (note.chance * 100.0f)) + (bounds.getWidth() >= 28 ? "%" : ""), bounds, juce::Justification::centred, false);
    }
}

const std::initializer_list<int> rollCounts { 1, 2, 3, 4, 6, 8, 12, 16 }, chances { 100, 75, 50, 25, 10 };

juce::String getRollName (int count)        { return count == 1 ? juce::String ("Kein Roll") : "Roll " + juce::String (count) + "x"; }
juce::String getChanceName (int percent)    { return percent == 100 ? juce::String ("100 % Wahrscheinlichkeit") : "Wahrscheinlichkeit " + juce::String (percent) + " %"; }

int toStep (const Note& note)   { return juce::roundToInt (note.start * 4.0); }
}

void setPatternLength (Session& session, juce::int64 clipID, int bars, bool repeat)
{
    session.edit ([&] (Song& song) { song.setPatternLength (clipID, bars * song.beatsPerBar, repeat); });
}

//==============================================================================
void NoteGrid::setTarget (juce::int64 newTrack, juce::int64 newClip)
{
    if (std::exchange (trackID, newTrack) != newTrack || std::exchange (clipID, newClip) != newClip)
    {
        clipID = newClip;
        targetChanged();
    }

    repaint();
}

const Track* NoteGrid::getTrack() const         { return session.getSong().findTrack (trackID); }

const NoteClip* NoteGrid::getClip() const
{
    if (const auto* track = getTrack())
        for (const auto& clip : track->noteClips)
            if (clip.id == clipID)
                return &clip;

    return nullptr;
}

double NoteGrid::getPatternLength() const
{
    const auto* clip = getClip();
    return clip != nullptr ? clip->patternLength : session.getSong().beatsPerBar;
}

void NoteGrid::editClip (const std::function<void (Song&, NoteClip&)>& change)
{
    if (clipID == 0 && createClip)
        clipID = createClip();

    session.edit ([&] (Song& song)
    {
        if (auto* clip = song.findNoteClip (clipID))
            change (song, *clip);
    }, "notes" + juce::String (clipID));
}

void NoteGrid::playNotes (const std::vector<int>& pitches, float velocity)
{
    for (const int pitch : std::exchange (soundingPitches, {}))
        engine.handleMidi (juce::MidiMessage::noteOff (1, pitch));

    soundingPitch = -1;

    if (velocity <= 0.0f || pitches.empty())
        return;

    soundingPitches = pitches;
    soundingPitch = pitches.front();

    if (onSound)
        onSound (trackID);

    for (const int pitch : pitches)
        engine.handleMidi (juce::MidiMessage::noteOn (1, pitch, velocity));
}

void NoteGrid::mouseUp (const juce::MouseEvent&)
{
    playNote (0, 0.0f);
    session.finishGesture();
}

void NoteGrid::update()
{
    int x = -1;

    if (const auto* clip = getClip())
    {
        const double beat = session.getSong().toBeats (engine.getPositionSeconds());

        if (beat >= clip->start && beat < clip->end)
        {
            const double offset = beat - clip->contentStart;
            const double inPattern = offset - std::floor (offset / clip->patternLength) * clip->patternLength;

            if (engine.isPlaying())
                playheadMoved (inPattern);

            x = getPlayheadX (inPattern);
        }
    }

    if (x != playhead)
    {
        const int old = std::exchange (playhead, x);
        repaint (old - 40, 0, 80, getHeight());
        repaint (x - 40, 0, 80, getHeight());
    }
}

//==============================================================================
int StepGrid::getNumSteps() const           { return juce::jmax (1, juce::roundToInt (std::ceil (getPatternLength() * 4.0 - 1.0e-6))); }

juce::Rectangle<int> StepGrid::getCell (int row, int step) const
{
    const auto edge = [] (int size, int index, int count) { return (int) ((juce::int64) size * index / count); };
    const int width = getWidth() - nameWidth, count = getNumSteps();
    const int height = getHeight() - headerHeight - 3 * groupGap, top = headerHeight + row / 4 * groupGap;
    return juce::Rectangle<int>::leftTopRightBottom (nameWidth + edge (width, step, count), top + edge (height, row, Instrument::numPads),
                                                     nameWidth + edge (width, step + 1, count), top + edge (height, row + 1, Instrument::numPads));
}

int StepGrid::getRowAt (int y) const
{
    for (int row = 0; row < Instrument::numPads; ++row)
        if (y < getCell (row, 0).getBottom())
            return row;

    return Instrument::numPads - 1;
}

int StepGrid::getPad (int row) const
{
    const auto* track = getTrack();
    return track != nullptr ? track->instrument.getPadOrder()[(size_t) row] : row;
}

juce::Rectangle<int> StepGrid::getButton (int row, bool isSolo) const
{
    const auto cell = getCell (row, 0);
    return { nameWidth - 4 - (isSolo ? 1 : 2) * (buttonWidth + 2), cell.getY(), buttonWidth, cell.getHeight() - 2 };
}

int StepGrid::getPlayheadX (double beat) const
{
    return getCell (0, juce::jmin ((int) (beat * 4.0), getNumSteps() - 1)).getCentreX();
}

void StepGrid::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    const auto* track = getTrack();

    if (track == nullptr)
        return;

    const auto* clip = getClip();
    const int numSteps = getNumSteps(), beatsPerBar = session.getSong().beatsPerBar;

    // Where the beats are
    g.setFont (juce::FontOptions (11.0f));

    for (int step = 0; step < numSteps; step += 4)
    {
        const int beat = step / 4, bar = beat / beatsPerBar + 1;
        const bool isBar = beat % beatsPerBar == 0;
        const int left = getCell (0, step).getX(), right = getCell (0, juce::jmin (step + 3, numSteps - 1)).getRight();

        if (! isBar && right - left < 30)
            continue;

        g.setColour (isBar ? Colours::text : Colours::dim);
        g.drawText (numSteps > beatsPerBar * 4 ? juce::String (bar) + (isBar ? juce::String() : "." + juce::String (beat % beatsPerBar + 1)) : juce::String (beat + 1),
                    left + 2, 0, juce::jmax (30, right - left), headerHeight - 2, juce::Justification::centredLeft);
    }

    const auto shape = [&] (int row, int step) { return getCell (row, step).withTrimmedBottom (2).withTrimmedRight (step % 4 == 3 ? 4 : 1); };

    for (int row = 0; row < Instrument::numPads; ++row)
    {
        const int index = getPad (row);
        const auto first = getCell (row, 0);
        const auto colour = getPadColour (row).withMultipliedAlpha (track->instrument.isPadHeard (index) ? 1.0f : 0.4f);
        const juce::Rectangle<int> name (0, first.getY(), nameWidth - 6 - 2 * (buttonWidth + 2), first.getHeight() - 2);
        const bool selected = index == pad, sounding = soundingPitch == Instrument::firstPadNote + index;
        const bool used = clip != nullptr && std::any_of (clip->notes.begin(), clip->notes.end(), [&] (const auto& n) { return n.pitch == Instrument::firstPadNote + index && toStep (n) < numSteps; });

        g.setColour (sounding ? colour.darker (0.3f) : selected ? Colours::clip : Colours::panel);
        g.fillRoundedRectangle (name.toFloat(), 3.0f);
        g.setColour (colour);
        g.fillRect (name.withWidth (3));
        g.setColour (used || selected ? Colours::text : Colours::dim);
        g.setFont (juce::FontOptions (13.5f, used ? juce::Font::bold : juce::Font::plain));

        if (index < (int) track->instrument.pads.size())
            g.drawText (track->instrument.pads[(size_t) index].name, name.withTrimmedLeft (10).withTrimmedRight (18), juce::Justification::centredLeft);
        else
            g.drawText ("Pad " + juce::String (index + 1) + "  (" + getNoteName (Instrument::firstPadNote + index) + ")",
                        name.withTrimmedLeft (10).withTrimmedRight (18), juce::Justification::centredLeft);

        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (padKeys.substring (row, row + 1).toUpperCase(), name.withTrimmedLeft (name.getWidth() - 16), juce::Justification::centredLeft);

        for (const bool isSolo : { false, true })
        {
            const auto bounds = getButton (row, isSolo).toFloat();
            const bool on = index < (int) track->instrument.pads.size() && (isSolo ? track->instrument.pads[(size_t) index].solo : track->instrument.pads[(size_t) index].mute);
            g.setColour (on ? (isSolo ? Colours::wave : Colours::accent) : Colours::panel);
            g.fillRoundedRectangle (bounds, 3.0f);
            g.setColour (on ? Colours::onAccent : Colours::dim);
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText (isSolo ? "S" : "M", bounds, juce::Justification::centred, false);
        }

        for (int step = 0; step < numSteps; ++step)
        {
            const auto base = step / 4 % 2 == 0 ? Colours::key : Colours::panel;
            g.setColour (Colours::tinted (base, getPadColour (row), selected ? 0.24f : 0.1f));
            g.fillRoundedRectangle (shape (row, step).toFloat(), 3.0f);
        }

        if (clip == nullptr)
            continue;

        for (const auto& note : clip->notes)
        {
            const int step = toStep (note);

            if (note.pitch != Instrument::firstPadNote + index || ! juce::isPositiveAndBelow (step, numSteps))
                continue;

            // The quieter, the lower the bar
            const auto cell = shape (row, step);
            g.setColour (colour.withAlpha (0.3f));
            g.fillRoundedRectangle (cell.toFloat(), 3.0f);
            g.setColour (colour.withAlpha ((note.velocity > 0.9f ? 1.0f : 0.65f) * (0.4f + 0.6f * note.chance)));
            g.fillRoundedRectangle (cell.withTrimmedTop (juce::roundToInt ((1.0f - juce::jlimit (0.2f, 1.0f, note.velocity * 1.25f)) * (float) cell.getHeight())).toFloat(), 3.0f);

            paintDetails (g, note, cell);

            // Not on the grid: show to which side
            if (const double off = note.start * 4.0 - step; std::abs (off) > 0.02)
            {
                g.setColour (Colours::lane);
                g.fillRect (cell.getCentreX() + juce::roundToInt (off * cell.getWidth()) - 1, cell.getBottom() - cell.getHeight() / 3, 2, cell.getHeight() / 3);
            }
        }
    }

    if (playhead >= 0)
    {
        const auto column = getCell (0, juce::jlimit (0, numSteps - 1, (playhead - nameWidth) * numSteps / juce::jmax (1, getWidth() - nameWidth)));
        g.setColour (Colours::text.withAlpha (0.18f));
        g.fillRect (column.withY (headerHeight).withBottom (getHeight()));
    }
}

void StepGrid::mouseDown (const juce::MouseEvent& e)
{
    session.finishGesture();
    painting = Paint::none;
    lastRow = lastStep = -1;

    if (e.y < headerHeight)
        return;

    const int row = getRowAt (e.y);

    for (const bool isSolo : { false, true })
        if (getButton (row, isSolo).contains (e.getPosition()) && ! session.isRecording())
        {
            session.edit ([&] (Song& song)
            {
                if (auto* track = song.findTrack (trackID); track != nullptr && getPad (row) < (int) track->instrument.pads.size())
                {
                    auto& target = track->instrument.pads[(size_t) getPad (row)];
                    auto& value = isSolo ? target.solo : target.mute;
                    value = ! value;
                }
            });
            return;
        }

    const int pitch = Instrument::firstPadNote + getPad (row);

    if (onPitchTouched)
        onPitchTouched (pitch);

    if (e.x < nameWidth)
    {
        playNote (pitch, 0.8f);
        repaint();
        return;
    }

    const int step = juce::jlimit (0, getNumSteps() - 1, (e.x - nameWidth) * getNumSteps() / juce::jmax (1, getWidth() - nameWidth));
    const auto* clip = getClip();
    const auto isHere = [&] (const Note& n) { return n.pitch == pitch && toStep (n) == step; };
    const bool there = clip != nullptr && std::any_of (clip->notes.begin(), clip->notes.end(), isHere);

    if (e.mods.isPopupMenu())
    {
        if (there)
            showStepMenu (pitch, step);

        return;
    }

    painting = there ? Paint::erase : Paint::add;
    applyAt (e.getPosition());

    if (painting == Paint::add && ! engine.isPlaying())
        playNote (pitch, 0.8f);
}

void NoteGrid::showStepMenu (int pitch, int step)
{
    const auto isHere = [=] (const Note& n) { return n.pitch == pitch && toStep (n) == step; };
    Note shown;

    if (const auto* clip = getClip())
        for (const auto& note : clip->notes)
            if (isHere (note))
                shown = note;

    const auto change = [this, isHere, shownClip = clipID] (std::function<void (Note&)> apply)
    {
        return [this, isHere, shownClip, apply]
        {
            if (clipID != shownClip) // another pattern came up meanwhile
                return;

            session.finishGesture();
            editClip ([&] (Song&, NoteClip& clip)
            {
                for (auto& note : clip.notes)
                    if (isHere (note))
                        apply (note);
            });
            session.finishGesture();
        };
    };

    juce::PopupMenu menu;

    for (const auto& [name, velocity] : std::initializer_list<std::pair<const char*, float>> { { "Leise", 0.4f }, { "Normal", 0.8f }, { "Hart", 1.0f } })
        menu.addItem (name, true, std::abs (shown.velocity - velocity) < 0.01f, change ([v = velocity] (Note& note) { note.velocity = v; }));

    menu.addSeparator();

    for (const int count : rollCounts)
        menu.addItem (getRollName (count), true, shown.rolls == count, change ([count] (Note& note)
        {
            note.rolls = count;

            if (count > 1) // drums ignore the length, but a roll fills it
                note.length = 0.25;
        }));

    menu.addSeparator();

    for (const int percent : chances)
        menu.addItem (getChanceName (percent), true, juce::roundToInt (shown.chance * 100.0f) == percent, change ([percent] (Note& note) { note.chance = (float) percent / 100.0f; }));

    menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
}

void StepGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (painting != Paint::none)
        applyAt (e.getPosition());
}

void StepGrid::applyAt (juce::Point<int> point)
{
    if (point.x < nameWidth || point.x >= getWidth() || point.y < headerHeight || point.y >= getHeight())
        return;

    const int numSteps = getNumSteps();
    const int row = getRowAt (point.y), step = (point.x - nameWidth) * numSteps / (getWidth() - nameWidth);

    // A fast mouse jumps over cells. On the same row they are filled in.
    const bool sameRow = std::exchange (lastRow, row) == row;
    const int from = std::exchange (lastStep, step);

    if (sameRow && from == step)
        return;

    const int first = sameRow ? juce::jmin (from, step) : step, last = sameRow ? juce::jmax (from, step) : step;
    editClip ([&] (Song& song, NoteClip& clip)
    {
        const int pitch = Instrument::firstPadNote + getPad (row);

        for (int s = first; s <= last; ++s)
        {
            const auto isHere = [=] (const Note& n) { return n.pitch == pitch && toStep (n) == s; };

            if (painting == Paint::erase)
            {
                std::erase_if (clip.notes, isHere);
            }
            else if (std::none_of (clip.notes.begin(), clip.notes.end(), isHere))
            {
                Note note;
                note.id = song.nextID++;
                note.start = s * 0.25;
                note.pitch = pitch;
                clip.notes.push_back (note);
            }
        }
    });
}

//==============================================================================
PianoGrid::PianoGrid (Session& s, PlaybackEngine& e)  : NoteGrid (s, e)
{
    for (auto* bar : { &scrollBar, &timeBar })
    {
        bar->setAutoHide (false);
        bar->addListener (this);
        addAndMakeVisible (bar);
    }
}

juce::Rectangle<int> PianoGrid::getNoteArea() const
{
    return getLocalBounds().withTrimmedLeft (keyWidth).withTrimmedRight (barSize).withTrimmedTop (rulerHeight).withTrimmedBottom (velocityHeight + barSize);
}

juce::Rectangle<int> PianoGrid::getVelocityArea() const     { return getNoteArea().withY (getHeight() - velocityHeight - barSize).withHeight (velocityHeight); }
juce::Rectangle<int> PianoGrid::getRuler() const            { return getNoteArea().withY (0).withHeight (rulerHeight); }
double PianoGrid::getShownLength() const                    { return drag == Drag::length ? newLength : getPatternLength(); }

int PianoGrid::toX (double beat) const          { return keyWidth + juce::roundToInt ((beat - viewStart) / juce::jmax (0.01, viewLength) * getNoteArea().getWidth()); }
double PianoGrid::toBeat (int x) const          { return viewStart + (x - keyWidth) * viewLength / juce::jmax (1, getNoteArea().getWidth()); }
int PianoGrid::toY (int pitch) const            { return rulerHeight + (127 - pitch) * rowHeight - scrollY; }
int PianoGrid::toPitch (int y) const            { return juce::jlimit (0, 127, 127 - (y - rulerHeight + scrollY) / rowHeight); }

int PianoGrid::getPlayheadX (double beat) const
{
    return beat >= viewStart && beat <= viewStart + viewLength ? toX (beat) : -1;
}

/** The end of the pattern can be taken in the ruler and right behind the last bar. */
bool PianoGrid::isOnGrip (juce::Point<int> point) const
{
    const int end = toX (getPatternLength());

    if (point.x < keyWidth || point.x >= getNoteArea().getRight() || point.y >= getNoteArea().getBottom())
        return false;

    return point.y < rulerHeight ? std::abs (point.x - end) <= 9 : point.x >= end && point.x <= end + 7;
}

void PianoGrid::setView (double start, double length)
{
    const int bar = session.getSong().beatsPerBar;
    viewLength = juce::jlimit (1.0, (double) maxPatternBars * bar, length);

    // There is always room behind the end.
    const double total = juce::jmax (getShownLength() + 2.0 * bar, viewLength);
    viewStart = juce::jlimit (0.0, juce::jmax (0.0, total - viewLength), start);
    timeBar.setRangeLimits (0.0, total, juce::dontSendNotification);
    timeBar.setCurrentRange (viewStart, viewLength, juce::dontSendNotification);
    repaint();
}

void PianoGrid::zoom (double factor, int x)
{
    const double beat = toBeat (juce::jlimit (keyWidth, juce::jmax (keyWidth, getNoteArea().getRight()), x)), before = viewLength;
    const double after = juce::jlimit (1.0, (double) maxPatternBars * session.getSong().beatsPerBar, viewLength / factor);
    setView (beat - (beat - viewStart) * after / before, after);
}

void PianoGrid::showAll()
{
    const int bar = session.getSong().beatsPerBar;
    setView (0.0, getPatternLength() + bar);
}

void PianoGrid::scrollAtEdge (int x)
{
    const auto area = getNoteArea();
    const int over = x > area.getRight() - 12 ? x - area.getRight() + 12 : x < area.getX() ? x - area.getX() : 0;

    if (over != 0)
        setView (viewStart + juce::jlimit (-1.0, 1.0, over / 40.0) * viewLength / 24.0, viewLength);
}

void PianoGrid::playheadMoved (double beat)
{
    // Turns the page when the playhead leaves the view, but only then: whoever looks elsewhere is left alone.
    const auto isInside = [this] (double b) { return b >= viewStart && b < viewStart + viewLength; };
    const bool wasInside = isInside (std::exchange (lastBeat, beat));

    if (wasInside && ! isInside (beat) && ! isMouseButtonDown())
    {
        const int bar = session.getSong().beatsPerBar;
        setView (std::floor (beat / bar) * bar, viewLength);
    }
}

void PianoGrid::seekTo (int x)
{
    if (const auto* clip = getClip(); clip != nullptr && ! session.isRecording())
    {
        const double step = juce::jmax (grid, 0.25);
        const double beat = clip->contentStart + juce::jlimit (0.0, clip->patternLength, std::round (toBeat (x) / step) * step);
        engine.seek (session.getSong().toSeconds (juce::jlimit (clip->start, juce::jmax (clip->start, clip->end - 0.01), beat)));
    }
}

void PianoGrid::finishLength (bool repeat)
{
    if (std::abs (newLength - getPatternLength()) < 1.0e-6)
        return;

    if (clipID == 0 && createClip)
        clipID = createClip();

    session.edit ([&] (Song& song) { song.setPatternLength (clipID, newLength, repeat); });
}

juce::Rectangle<int> PianoGrid::getBounds (const Note& note) const
{
    const int left = toX (note.start);
    return { left, toY (note.pitch), juce::jmax (4, toX (note.start + note.length) - left), rowHeight };
}

const Note* PianoGrid::findNoteAt (juce::Point<int> point) const
{
    if (const auto* clip = getClip(); clip != nullptr && getNoteArea().contains (point))
        for (auto note = clip->notes.rbegin(); note != clip->notes.rend(); ++note)
            if (note->start < clip->patternLength && getBounds (*note).contains (point))
                return &*note;

    return nullptr;
}

bool PianoGrid::isSelected (juce::int64 noteID) const
{
    return std::find (selection.begin(), selection.end(), noteID) != selection.end();
}

int PianoGrid::getScale() const
{
    const auto* track = getTrack();
    return track != nullptr && track->instrument.type != Instrument::Type::drums ? session.getSong().scale : 0;
}

void PianoGrid::targetChanged()
{
    selection.clear();
    drag = Drag::none;
    const int bar = session.getSong().beatsPerBar;
    setView (0.0, juce::jlimit (2.0 * bar, 8.0 * bar, getPatternLength() + bar));

    // Show what is there, otherwise the range the letter keys play.
    const bool sameTrack = std::exchange (scrolledTrack, trackID) == trackID;
    int middle = 60;

    if (const auto* clip = getClip(); clip != nullptr && ! clip->notes.empty())
    {
        const auto [low, high] = std::minmax_element (clip->notes.begin(), clip->notes.end(), [] (const auto& a, const auto& b) { return a.pitch < b.pitch; });
        middle = (low->pitch + high->pitch) / 2;
    }
    else if (sameTrack)
    {
        return;
    }
    else if (const auto* track = getTrack(); track != nullptr && track->instrument.type == Instrument::Type::drums)
    {
        middle = Instrument::firstPadNote + 8;
    }

    middlePitch = middle;
    resized();
}

void PianoGrid::resized()
{
    const int visible = juce::jmax (1, getNoteArea().getHeight()), total = 128 * rowHeight;

    if (middlePitch >= 0 && visible > rowHeight) // not before there is any room
        scrollY = (127 - std::exchange (middlePitch, -1)) * rowHeight - visible / 2;

    scrollY = juce::jlimit (0, juce::jmax (0, total - visible), scrollY);
    scrollBar.setBounds (getWidth() - barSize, rulerHeight, barSize, visible);
    timeBar.setBounds (getNoteArea().withY (getHeight() - barSize).withHeight (barSize));
    scrollBar.setRangeLimits (0.0, total, juce::dontSendNotification);
    scrollBar.setCurrentRange (scrollY, visible, juce::dontSendNotification);
}

void PianoGrid::scrollBarMoved (juce::ScrollBar* moved, double start)
{
    if (moved == &timeBar)
        viewStart = start;
    else
        scrollY = juce::roundToInt (start);

    repaint();
}

void PianoGrid::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCtrlDown() || e.y < rulerHeight)
        zoom (std::exp2 ((double) wheel.deltaY * 1.5), e.x);
    else if (e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
        setView (viewStart - (std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY) * viewLength * 0.5, viewLength);
    else
        scrollBar.setCurrentRangeStart (scrollY - wheel.deltaY * 200.0, juce::sendNotificationSync);
}

void PianoGrid::paint (juce::Graphics& g)
{
    g.fillAll (Colours::lane);
    const auto area = getNoteArea();
    const auto* track = getTrack();

    if (track == nullptr)
        return;

    const auto* clip = getClip();
    const double pattern = getShownLength();
    const int barBeats = session.getSong().beatsPerBar;
    const bool drums = track->instrument.type == Instrument::Type::drums;
    g.setFont (juce::FontOptions (11.0f));

    {
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area.withLeft (0));

        for (int pitch = toPitch (area.getBottom()); pitch <= toPitch (area.getY()); ++pitch)
        {
            const bool black = juce::MidiMessage::isMidiNoteBlack (pitch);
            const juce::Rectangle<int> row (area.getX(), toY (pitch), area.getWidth(), rowHeight);
            const int scale = getScale(), root = session.getSong().scaleRoot;
            const bool bright = scale > 0 ? NoteTools::isInScale (pitch, root, scale) : ! black;
            g.setColour (! bright ? Colours::lane : scale == 0 ? Colours::laneSelected : pitch % 12 == root ? Colours::panel.brighter (0.12f) : Colours::panel.darker (0.12f));
            g.fillRect (row.withTrimmedBottom (1));

            const juce::Rectangle<int> key (0, row.getY(), keyWidth - 2, rowHeight);
            const int pad = pitch - Instrument::firstPadNote;
            const bool named = drums && juce::isPositiveAndBelow (pad, (int) track->instrument.pads.size());
            g.setColour (soundingPitch == pitch ? Colours::accent : drums ? Colours::panel : black ? Colours::background : juce::Colour (0xffC8CDD5));
            g.fillRect (key.withTrimmedBottom (1));

            if (named || (! drums && pitch % 12 == 0))
            {
                g.setColour (drums ? Colours::text : Colours::background);
                g.drawText (named ? track->instrument.pads[(size_t) pad].name : getNoteName (pitch), key.reduced (3, 0), juce::Justification::centredLeft);
            }
        }

        g.reduceClipRegion (area);

        // Lines closer than that would only be a grey area.
        double step = grid;

        while (toX (viewStart + step) - toX (viewStart) < 6 && step < barBeats)
            step = step < 1.0 ? (step * 2.0 > 1.0 - 1.0e-6 ? 1.0 : step * 2.0) : barBeats;

        for (auto i = (int) std::floor (viewStart / step); i * step < viewStart + viewLength; ++i)
        {
            const double beat = i * step;
            const bool isBar = std::abs (std::remainder (beat, (double) barBeats)) < 1.0e-6, isBeat = std::abs (std::remainder (beat, 1.0)) < 1.0e-6;
            g.setColour (Colours::line.brighter (isBar ? 0.6f : 0.0f).withAlpha (isBeat ? 1.0f : 0.5f));
            g.fillRect (toX (beat), area.getY(), 1, area.getHeight());
        }

        if (clip != nullptr)
        {
            for (const auto& note : clip->notes)
            {
                if (note.start >= pattern)
                    continue;

                const auto bounds = getBounds (note).withTrimmedBottom (1);
                g.setColour (getNoteColour (track->instrument, note));
                g.fillRect (bounds);
                g.setColour (isSelected (note.id) ? juce::Colours::white : getNoteColour (track->instrument, note).withAlpha (1.0f).brighter (0.2f));
                g.drawRect (bounds);
                paintDetails (g, note, bounds);
            }
        }

        // Behind the end
        if (const auto rest = area.withLeft (juce::jmax (area.getX(), toX (pattern))); ! rest.isEmpty())
        {
            g.setColour (Colours::lane.withAlpha (0.72f));
            g.fillRect (rest);
        }

        g.setColour (Colours::text.withAlpha (0.7f));
        g.fillRect (toX (pattern), area.getY(), 2, area.getHeight());

        if (drag == Drag::select)
        {
            g.setColour (Colours::text.withAlpha (0.15f));
            g.fillRect (marquee);
            g.setColour (Colours::text);
            g.drawRect (marquee);
        }

        if (clip == nullptr || clip->notes.empty())
        {
            g.setColour (Colours::dim);
            g.setFont (juce::FontOptions (14.0f));
            g.drawFittedText (utf8 ("Klick setzt eine Note, Rechtsklick löscht sie.\nDas Pattern-Ende lässt sich ziehen."), area.withRight (juce::jlimit (area.getX(), area.getRight(), toX (pattern))).reduced (8, 0), juce::Justification::centred, 3);
        }
    }

    // How hard each note is hit
    const auto lane = getVelocityArea();
    g.setColour (Colours::panel);
    g.fillRect (lane.withLeft (0).withTrimmedTop (2));
    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (utf8 ("Stärke"), lane.withLeft (4).withWidth (keyWidth - 6), juce::Justification::centredLeft);

    if (clip != nullptr)
        for (const auto& note : clip->notes)
            if (note.start < pattern && toX (note.start) >= lane.getX() && toX (note.start) < lane.getRight())
            {
                const int height = juce::roundToInt (note.velocity * (float) (velocityHeight - 6));
                g.setColour (isSelected (note.id) ? juce::Colours::white : getNoteColour (track->instrument, note));
                g.fillRect (toX (note.start), lane.getBottom() - height, 5, height);
            }

    paintRuler (g);

    if (playhead >= keyWidth)
    {
        g.setColour (Colours::text);
        g.fillRect (playhead, 0, 1, getHeight() - barSize);
    }
}

void PianoGrid::paintRuler (juce::Graphics& g)
{
    const auto ruler = getRuler();
    const int barBeats = session.getSong().beatsPerBar;
    const double pattern = getShownLength();
    g.setColour (Colours::panel);
    g.fillRect (ruler.withLeft (0).withRight (getWidth()));

    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (ruler);
    const int end = toX (pattern);
    g.setColour (Colours::clipBody (getTrack() != nullptr ? Stage::getTint (*getTrack()) : Colours::clip, false));
    g.fillRect (ruler.withLeft (toX (0.0)).withRight (end).withTrimmedBottom (1));
    g.setFont (juce::FontOptions (11.0f));

    // Every bar has its number as long as there is room for it.
    const int barWidth = juce::jmax (1, toX (viewStart + barBeats) - toX (viewStart));
    int every = 1;

    while (barWidth * every < 26)
        every *= 2;

    for (int bar = (int) std::floor (viewStart / barBeats); bar * barBeats < viewStart + viewLength; ++bar)
    {
        const int x = toX (bar * barBeats);
        g.setColour (Colours::outline);
        g.fillRect (x, ruler.getY(), 1, ruler.getHeight());

        if (bar % every == 0)
        {
            g.setColour (bar * barBeats < pattern ? Colours::text : Colours::dim);
            g.drawText (juce::String (bar + 1), x + 4, ruler.getY(), 40, ruler.getHeight(), juce::Justification::centredLeft, false);
        }
    }

    g.setColour (gripHovered || drag == Drag::length ? juce::Colours::white : Colours::wave);
    g.fillRoundedRectangle ((float) end - 5.0f, 2.0f, 11.0f, (float) rulerHeight - 4.0f, 2.0f);
    g.setColour (Colours::lane);
    g.fillRect (end - 2, 6, 1, rulerHeight - 12);
    g.fillRect (end + 2, 6, 1, rulerHeight - 12);

    if (drag == Drag::length)
    {
        const double bars = pattern / barBeats;
        g.setColour (juce::Colours::white);
        g.drawText (juce::String (bars, juce::approximatelyEqual (bars, std::round (bars)) ? 0 : 2).replaceCharacter ('.', ',') + (juce::approximatelyEqual (bars, 1.0) ? " Takt" : " Takte"),
                    end + 10, ruler.getY(), 90, ruler.getHeight(), juce::Justification::centredLeft, false);
    }
}

void PianoGrid::mouseMove (const juce::MouseEvent& e)
{
    const auto* note = findNoteAt (e.getPosition());
    const bool onGrip = note == nullptr && isOnGrip (e.getPosition()) && ! session.isRecording();
    setMouseCursor (onGrip || (note != nullptr && e.x >= getBounds (*note).getRight() - 6) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);

    if (std::exchange (gripHovered, onGrip) != onGrip)
        repaint (getRuler());
}

void PianoGrid::mouseExit (const juce::MouseEvent&)
{
    if (std::exchange (gripHovered, false))
        repaint (getRuler());
}

juce::String PianoGrid::getTooltip()
{
    return gripHovered ? utf8 ("Pattern-Länge ziehen. Strg: Inhalt wiederholen, Alt: in Zählzeiten")
         : getMouseXYRelative().y < rulerHeight ? utf8 ("Klick setzt die Abspielposition. Strg + Mausrad zoomt, Umschalt + Mausrad scrollt, Doppelklick zeigt alles") : juce::String();
}

void PianoGrid::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.y < rulerHeight && e.x >= keyWidth)
        showAll();
}

void PianoGrid::eraseAt (juce::Point<int> point)
{
    if (const auto* note = findNoteAt (point))
        editClip ([id = note->id] (Song&, NoteClip& clip) { std::erase_if (clip.notes, [id] (const auto& n) { return n.id == id; }); });
}

void PianoGrid::setVelocityAt (juce::Point<int> point)
{
    const auto* clip = getClip();

    if (clip == nullptr)
        return;

    // The nearest bar, or every selected one if it is part of the selection
    const Note* nearest = nullptr;

    for (const auto& note : clip->notes)
        if (nearest == nullptr || std::abs (toX (note.start) + 2 - point.x) < std::abs (toX (nearest->start) + 2 - point.x))
            nearest = &note;

    if (nearest == nullptr || std::abs (toX (nearest->start) + 2 - point.x) > 10)
        return;

    const float velocity = juce::jlimit (0.05f, 1.0f, (float) (getVelocityArea().getBottom() - point.y) / (float) (velocityHeight - 6));
    const bool all = isSelected (nearest->id);
    editClip ([&, id = nearest->id, start = nearest->start] (Song&, NoteClip& c)
    {
        for (auto& note : c.notes)
            if (all ? isSelected (note.id) : selection.empty() ? std::abs (note.start - start) < 1.0e-6 : note.id == id)
                note.velocity = velocity;
    });
}

void PianoGrid::mouseDown (const juce::MouseEvent& e)
{
    session.finishGesture();
    drag = Drag::none;
    dragStart = e.getPosition();
    dragStartBeat = toBeat (e.x);
    const auto area = getNoteArea();

    if (getTrack() == nullptr)
        return;

    if (isOnGrip (dragStart) && findNoteAt (dragStart) == nullptr)
    {
        if (session.isRecording() || e.mods.isPopupMenu())
            return;

        newLength = getPatternLength();
        drag = Drag::length;
        beginDragAutoRepeat (40);
        repaint();
        return;
    }

    if (e.y < rulerHeight)
    {
        if (e.x >= keyWidth)
        {
            drag = Drag::seek;
            zoomDragAnchorX = e.x;
            zoomDragStartY = e.y;
            zoomDragLastY = e.y;
            seekTo (e.x);
        }

        return;
    }

    if (e.y >= area.getBottom())
    {
        drag = Drag::velocity;
        setVelocityAt (dragStart);
        return;
    }

    if (e.x < keyWidth)
    {
        drag = Drag::keys;
        playNote (toPitch (e.y), 0.8f);

        if (onPitchTouched)
            onPitchTouched (soundingPitch);

        repaint();
        return;
    }

    if (e.mods.isPopupMenu())
    {
        drag = Drag::erase;
        eraseAt (dragStart);
        return;
    }

    const auto* hit = findNoteAt (dragStart);

    if (hit == nullptr && (e.mods.isCtrlDown() || e.mods.isShiftDown()))
    {
        drag = Drag::select;
        selection.clear();
        marquee = {};
        repaint();
        return;
    }

    if (hit != nullptr)
    {
        if (e.mods.isCtrlDown() || e.mods.isShiftDown())
        {
            if (isSelected (hit->id))
                std::erase (selection, hit->id);
            else
                selection.push_back (hit->id);

            repaint();
            return;
        }

        if (! isSelected (hit->id))
            selection = { hit->id };

        drag = e.x >= getBounds (*hit).getRight() - 6 ? Drag::resize : Drag::move;
        dragNote = hit->id;
        lastLength = hit->length;
        playNote (hit->pitch, hit->velocity);
    }
    else
    {
        // A new note. Dragging right away sets its length.
        Note note;
        note.start = std::floor (toBeat (e.x) / (e.mods.isAltDown() ? 0.001 : grid)) * (e.mods.isAltDown() ? 0.001 : grid);
        note.length = lastLength;
        const int root = session.getSong().scaleRoot, scale = getScale();
        note.pitch = NoteTools::toScale (toPitch (e.y), root, scale);

        const double length = session.getSong().beatsPerBar, limit = maxPatternBars * length;

        if (note.start < 0.0 || note.start >= limit || (note.start >= getPatternLength() && session.isRecording()))
            return;

        const auto* track = getTrack();
        const bool drums = isDrumTrack (track);
        const auto pitches = drums ? std::vector<int> { note.pitch } : NoteTools::getChordPitches (note.pitch, chord, root, scale);
        selection.clear();
        editClip ([&] (Song& song, NoteClip& clip)
        {
            // Behind the end, the pattern grows up to there.
            if (note.start >= clip.patternLength - 1.0e-6)
                song.setPatternLength (clip.id, (std::floor (note.start / length + 1.0e-6) + 1.0) * length, false);

            for (const int pitch : pitches)
            {
                note.id = song.nextID++;
                note.pitch = pitch;
                clip.notes.push_back (note);
                selection.push_back (note.id);
            }
        });
        dragNote = selection.empty() ? 0 : selection.front();
        drag = Drag::resize;
        playNotes (pitches, note.velocity);
        setView (viewStart, viewLength);
    }

    beginDragAutoRepeat (40);

    if (onPitchTouched)
        onPitchTouched (toPitch (e.y));

    dragOriginals.clear();

    if (const auto* clip = getClip())
        for (const auto& note : clip->notes)
            if (isSelected (note.id))
                dragOriginals.push_back (note);

    repaint();
}

void PianoGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Drag::seek)
    {
        if (std::abs (e.y - zoomDragStartY) > 4 && std::abs (e.y - zoomDragStartY) >= std::abs (e.x - zoomDragAnchorX))
        {
            drag = Drag::zoomRuler;
            zoomDragLastY = e.y;
            setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        }
        else
        {
            seekTo (e.x);
            return;
        }
    }

    if (drag == Drag::zoomRuler)
    {
        const int dy = e.y - zoomDragLastY;
        zoomDragLastY = e.y;
        if (dy != 0)
            zoom (std::exp ((double) dy * 0.015), zoomDragAnchorX);
        return;
    }

    if (drag == Drag::length)
    {
        if (e.getDistanceFromDragStart() < 4)
            return;

        const double bar = session.getSong().beatsPerBar, step = e.mods.isAltDown() ? 1.0 : bar;
        newLength = juce::jlimit (step, maxPatternBars * bar, std::round (toBeat (e.x) / step) * step);
        scrollAtEdge (e.x);
        repaint();
        return;
    }

    if (drag == Drag::erase)
    {
        eraseAt (e.getPosition());
        return;
    }

    if (drag == Drag::velocity)
    {
        setVelocityAt (e.getPosition());
        return;
    }

    if (drag == Drag::keys)
    {
        if (toPitch (e.y) != soundingPitch)
        {
            playNote (toPitch (e.y), 0.8f);
            repaint();
        }

        return;
    }

    if (drag == Drag::select)
    {
        marquee = juce::Rectangle<int> (dragStart, e.getPosition());
        selection.clear();

        if (const auto* clip = getClip())
            for (const auto& note : clip->notes)
                if (getBounds (note).intersects (marquee))
                    selection.push_back (note.id);

        repaint();
        return;
    }

    if (drag == Drag::none || e.getDistanceFromDragStart() < 4)
        return;

    const auto original = std::find_if (dragOriginals.begin(), dragOriginals.end(), [this] (const auto& n) { return n.id == dragNote; });

    if (original == dragOriginals.end())
        return;

    scrollAtEdge (e.x);
    const double step = e.mods.isAltDown() ? 0.001 : grid, pattern = getPatternLength();
    const auto snapped = [step] (double beat) { return std::round (beat / step) * step; };
    double beats = toBeat (e.x) - dragStartBeat;
    int semitones = 0;

    if (drag == Drag::move)
    {
        beats = snapped (original->start + beats) - original->start;
        semitones = toPitch (e.y) - toPitch (dragStart.y);

        // The whole selection stays inside.
        for (const auto& note : dragOriginals)
        {
            beats = juce::jlimit (-note.start, juce::jmax (-note.start, pattern - 0.01 - note.start), beats);
            semitones = juce::jlimit (-note.pitch, 127 - note.pitch, semitones);
        }

        if (const int pitch = semitones == 0 ? original->pitch : NoteTools::toScale (original->pitch + semitones, session.getSong().scaleRoot, getScale()); pitch != soundingPitch)
            playNote (pitch, original->velocity);
    }
    else
    {
        const double end = juce::jmax (original->start + juce::jmin (step, 0.25), snapped (original->start + original->length + beats));
        beats = end - original->start - original->length;
        lastLength = original->length + beats;
    }

    editClip ([&, scale = getScale()] (Song& song, NoteClip& clip)
    {
        for (const auto& before : dragOriginals)
            for (auto& note : clip.notes)
                if (note.id == before.id)
                {
                    note.start = before.start + (drag == Drag::move ? beats : 0.0);
                    note.pitch = semitones == 0 ? before.pitch : NoteTools::toScale (before.pitch + semitones, song.scaleRoot, scale);
                    note.length = juce::jmax (0.02, before.length + (drag == Drag::resize ? beats : 0.0));
                }
    });
}

void PianoGrid::mouseUp (const juce::MouseEvent& e)
{
    if (drag == Drag::length)
        finishLength (e.mods.isCtrlDown());

    NoteGrid::mouseUp (e);
    drag = Drag::none;
    setView (viewStart, viewLength);
    repaint();
}

bool PianoGrid::deleteSelection()
{
    if (selection.empty() || getClip() == nullptr)
        return false;

    session.finishGesture();
    editClip ([this] (Song&, NoteClip& clip) { std::erase_if (clip.notes, [this] (const auto& n) { return isSelected (n.id); }); });
    session.finishGesture();
    selection.clear();
    repaint();
    return true;
}

bool PianoGrid::selectAll()
{
    const auto* clip = getClip();

    if (clip == nullptr)
        return false;

    selection.clear();

    for (const auto& note : clip->notes)
        selection.push_back (note.id);

    repaint();
    return true;
}

bool PianoGrid::copySelection()
{
    const auto* clip = getClip();

    if (clip == nullptr)
        return false;

    std::vector<Note> notes;
    std::copy_if (clip->notes.begin(), clip->notes.end(), std::back_inserter (notes), [this] (const auto& n) { return isSelected (n.id); });

    if (notes.empty())
        return false;

    double from = 1.0e9, to = 0.0;

    for (const auto& note : notes)
    {
        from = juce::jmin (from, note.start);
        to = juce::jmax (to, note.start + note.length);
    }

    // Notes that were played a bit off the grid stay that way.
    from = std::floor (from / grid + 1.0e-6) * grid;

    for (auto& note : notes)
        note.start -= from;

    clipboard = std::move (notes);
    clipboardLength = juce::jmax (grid, std::ceil ((to - from) / grid - 1.0e-6) * grid);
    return true;
}

void PianoGrid::addNotes (std::vector<Note> notes, double start, bool makeRoom)
{
    const double bar = session.getSong().beatsPerBar;
    double length = getPatternLength();

    if (makeRoom && ! session.isRecording())
        for (const auto& n : notes)
            if (start + n.start > length - 0.01)
                length = juce::jmin (maxPatternBars * bar, (std::floor ((start + n.start) / bar + 1.0e-6) + 1.0) * bar);

    std::erase_if (notes, [&] (const auto& n) { return start + n.start > length - 0.01; });

    if (notes.empty())
        return;

    session.finishGesture();
    std::vector<juce::int64> made;
    editClip ([&] (Song& song, NoteClip& clip)
    {
        if (length > clip.patternLength + 1.0e-6)
            song.setPatternLength (clip.id, length, false);

        for (auto note : notes)
        {
            note.id = song.nextID++;
            note.start += start;
            made.push_back (note.id);
            clip.notes.push_back (note);
        }
    });
    session.finishGesture();
    setSelection (std::move (made));
}

bool PianoGrid::paste()
{
    if (clipboard.empty())
        return false;

    double start = 0.0;

    if (const auto* clip = getClip())
        if (const double beat = session.getSong().toBeats (engine.getPositionSeconds()); beat >= clip->start - 1.0e-6 && beat < clip->end)
            start = std::round (std::fmod (juce::jmax (0.0, beat - clip->contentStart), clip->patternLength) / grid) * grid;

    addNotes (clipboard, start, false);
    return true;
}

bool PianoGrid::duplicateSelection()
{
    const auto before = clipboard;
    const double lengthBefore = clipboardLength;

    if (! copySelection())
        return false;

    double from = 1.0e9;

    for (const auto& note : getClip()->notes)
        if (isSelected (note.id))
            from = juce::jmin (from, note.start);

    addNotes (clipboard, std::floor (from / grid + 1.0e-6) * grid + clipboardLength, true);
    clipboard = before;
    clipboardLength = lengthBefore;
    return true;
}

bool PianoGrid::transposeSelection (int semitones)
{
    if (selection.empty() || getClip() == nullptr)
        return false;

    for (const auto& note : getClip()->notes)
        if (isSelected (note.id) && ! juce::isPositiveAndBelow (note.pitch + semitones, 128))
            return true;

    session.finishGesture();
    editClip ([&, scale = getScale()] (Song& song, NoteClip& clip)
    {
        for (auto& note : clip.notes)
            if (isSelected (note.id))
                note.pitch = std::abs (semitones) == 1 ? NoteTools::moveInScale (note.pitch, semitones, song.scaleRoot, scale) : note.pitch + semitones;
    });
    session.finishGesture();
    return true;
}

//==============================================================================
PatternEditor::PatternEditor (Session& s, PlaybackEngine& e)  : session (s), engine (e), steps (s, e), roll (s, e)
{
    setWantsKeyboardFocus (true); // otherwise a click hands the keys to the next best slider
    for (auto* target : std::initializer_list<NoteGrid*> { &steps, &roll })
    {
        target->createClip = [this] { return createClip(); };
        target->onSound = [this] (juce::int64 id) { if (onSound) onSound (id); };
        target->onPitchTouched = [this] (int pitch)
        {
            if (onPitchTouched)
                onPitchTouched (pitch);
        };
        addChildComponent (target);
    }

    instrumentButton.setTooltip (utf8 ("Instrument aus Bibliothek oder Instrument Rack für diese Spur wählen"));
    instrumentButton.onClick = [this] { if (onInstrumentButton) onInstrumentButton (trackID, instrumentButton); };
    instrumentButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    stepsButton.onClick = [this] { showGrid (true); };
    rollButton.onClick = [this] { showGrid (false); };
    transposeButton.setTooltip (utf8 ("Ausgewählte oder alle Noten transponieren (±1 HT / ±1 Oktave)"));
    transposeButton.onClick = [this] { showTransposeMenu(); };

    for (int i = 0; i < 5; ++i)
        length.addItem (juce::String (1 << i) + (i == 0 ? " Takt" : " Takte"), 1 << i);

    length.setTooltip (utf8 ("Pattern-Länge. Beim Verlängern wird der Inhalt wiederholt."));
    length.onChange = [this]
    {
        if (length.getSelectedId() > 0)
            setPatternBars (length.getSelectedId());
    };

    for (int number = 1; number <= Track::numVariants; ++number)
    {
        auto& button = variants[(size_t) number - 1];
        Stage::setUp (button, juce::String::charToString ((juce::juce_wchar) ('A' + number - 1)),
                      utf8 ("Pattern-Variante für diesen Clip. Eine unbenutzte beginnt als Kopie. Rechtsklick: Kopieren, Leeren, Lösen"), [this, number]
        {
            if (clipID != 0 && ! session.isRecording())
                session.edit ([&] (Song& song) { song.useVariant ({ clipID }, number); });
        });
        button.onMenu = [this, number] { showVariantMenu (number); };
        addAndMakeVisible (button);
    }

    for (const auto& [name, id] : std::initializer_list<std::pair<const char*, int>> { { "1/4", 1 }, { "1/8", 2 }, { "1/8 Triole", 3 }, { "1/16", 4 }, { "1/16 Triole", 6 }, { "1/32", 8 } })
        grid.addItem (name, id);

    grid.setTooltip (utf8 ("Raster für Piano Roll und Quantisierung"));
    grid.setSelectedId (4, juce::dontSendNotification);
    grid.onChange = recordGridButton.onClick = [this]
    {
        roll.setGrid (getGrid());
        session.setRecordGrid (recordGridButton.getToggleState() ? getGrid() : 0.0);
    };

    quantiseButton.setTooltip (utf8 ("Ausgewählte Noten quantisieren, ohne Auswahl alle Noten"));
    quantiseButton.onClick = [this]
    {
        session.edit ([this] (Song& song)
        {
            if (auto* clip = song.findNoteClip (clipID))
                song.quantise (*clip, getGrid(), roll.isVisible() ? roll.getSelection() : std::vector<juce::int64>());
        });
    };

    recordGridButton.setButtonText ("Eingabequantisierung");
    recordGridButton.setTooltip (utf8 ("Eingespielte Noten bei der Aufnahme quantisieren"));
    recordGridButton.setClickingTogglesState (true);
    recordGridButton.setToggleState (true, juce::dontSendNotification);

    swingLabel.setText ("Swing", juce::dontSendNotification);
    swing.setRange (0.0, 100.0, 1.0);
    swing.setTextValueSuffix (" %");
    swing.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 20);
    swing.setDoubleClickReturnValue (true, 0.0);
    swing.setScrollWheelEnabled (false);
    swing.setTooltip (utf8 ("Verzögert jede zweite Sechzehntel"));
    swing.onDragStart = swing.onDragEnd = [this] { session.finishGesture(); };
    swing.onValueChange = [this]
    {
        session.edit ([this] (Song& song)
        {
            if (auto* clip = song.findNoteClip (clipID))
                clip->swing = (float) (swing.getValue() / 200.0);
        }, "swing" + juce::String (clipID));
    };

    //==============================================================================
    for (int i = 0; i < 12; ++i)
        scaleRoot.addItem (getNoteName (i).upToFirstOccurrenceOf ("-", false, false), i + 1);

    for (int i = 0; i < (int) NoteTools::getScales().size(); ++i)
        scale.addItem (utf8 (NoteTools::getScales()[(size_t) i].name), i + 1);

    for (int i = 0; i < (int) NoteTools::getChords().size(); ++i)
        chord.addItem (utf8 (NoteTools::getChords()[(size_t) i].name), i + 1);

    for (const int count : rollCounts)
        rolls.addItem (getRollName (count), count);

    for (const int percent : chances)
        chance.addItem (getChanceName (percent), percent);

    scaleRoot.setTooltip ("Grundton");
    scale.setTooltip (utf8 ("Skala: beschränkt neue und verschobene Noten auf die gewählte Tonleiter (projektweit)"));
    scaleRoot.onChange = scale.onChange = [this]
    {
        session.edit ([this] (Song& song)
        {
            song.scaleRoot = juce::jmax (0, scaleRoot.getSelectedId() - 1);
            song.scale = juce::jmax (0, scale.getSelectedId() - 1);
        }, "scale");
    };

    fitButton.setTooltip (utf8 ("Ausgewählte Noten an die Skala anpassen, ohne Auswahl alle Noten"));
    fitButton.onClick = [this]
    {
        editClip ([this] (Song& song, NoteClip& clip) { NoteTools::pullIntoScale (clip, roll.getSelection(), song.scaleRoot, song.scale); });
    };

    chord.setSelectedId (1, juce::dontSendNotification);
    chord.setTooltip (utf8 ("Akkordtyp beim Einfügen von Noten"));
    chord.onChange = [this] { roll.setChord (juce::jmax (0, chord.getSelectedId() - 1)); };

    rolls.setTextWhenNothingSelected ("Roll");
    rolls.setTooltip (utf8 ("Anzahl der Wiederholungen innerhalb der Notenlänge"));
    rolls.onChange = [this] { editSelected ([count = juce::jmax (1, rolls.getSelectedId())] (Note& note) { note.rolls = count; }); };

    chance.setTextWhenNothingSelected ("Wahrscheinlichkeit");
    chance.setTooltip (utf8 ("Wahrscheinlichkeit, mit der die Note je Durchlauf gespielt wird. Wiedergabe und Export sind identisch"));
    chance.onChange = [this]
    {
        if (chance.getSelectedId() > 0)
            editSelected ([percent = chance.getSelectedId()] (Note& note) { note.chance = (float) percent / 100.0f; });
    };

    arpeggioButton.setTooltip (utf8 ("Akkorde im eingestellten Raster arpeggieren (Auswahl oder alle Noten)"));
    arpeggioButton.onClick = [this] { showArpeggioMenu(); };
    humaniseButton.setTooltip (utf8 ("Timing und Velocity leicht variieren (Auswahl oder alle Noten)"));
    humaniseButton.onClick = [this] { showHumaniseMenu(); };
    midiButton.setTooltip ("MIDI-Dateien importieren und exportieren");
    midiButton.onClick = [this] { showMidiMenu(); };

    stepHint.setText (utf8 ("Rechtsklick auf einen Step: Velocity, Roll und Wahrscheinlichkeit"), juce::dontSendNotification);
    stepHint.setColour (juce::Label::textColourId, Colours::dim);

    for (auto* component : std::initializer_list<juce::Component*> { &scaleRoot, &scale, &fitButton, &chord, &rolls, &chance, &arpeggioButton, &humaniseButton, &midiButton,
                                                                    &quantiseButton, &transposeButton, &recordGridButton, &swingLabel, &swing })
    {
        component->setWantsKeyboardFocus (false);
        addChildComponent (component);
    }

    stepHint.setWantsKeyboardFocus (false);
    addAndMakeVisible (stepHint);
    moreButton.setTooltip (utf8 ("Quantisieren, Skala, Akkord, Roll, Arpeggio, Humanize und MIDI"));
    moreButton.onClick = [this] { showNoteMenu(); };
    moreButton.setWantsKeyboardFocus (false);
    addAndMakeVisible (moreButton);

    title.setColour (juce::Label::textColourId, Colours::dim);

    for (auto* component : std::initializer_list<juce::Component*> { &instrumentButton, &stepsButton, &rollButton, &length, &grid, &title })
    {
        component->setWantsKeyboardFocus (false);
        addAndMakeVisible (component);
    }
}

double PatternEditor::getGrid() const       { return 1.0 / juce::jmax (1, grid.getSelectedId()); }

void PatternEditor::editClip (const std::function<void (Song&, NoteClip&)>& change)
{
    session.finishGesture();
    session.edit ([&] (Song& song)
    {
        if (auto* clip = song.findNoteClip (clipID))
            change (song, *clip);
    });
}

void PatternEditor::editSelected (const std::function<void (Note&)>& change)
{
    editClip ([&] (Song&, NoteClip& clip)
    {
        for (auto& note : clip.notes)
            if (const auto& ids = roll.getSelection(); std::find (ids.begin(), ids.end(), note.id) != ids.end())
                change (note);
    });
}

void PatternEditor::showArpeggioMenu()
{
    juce::PopupMenu menu;

    for (const auto& [name, pattern] : std::initializer_list<std::pair<const char*, NoteTools::Arpeggio>> { { "Aufwärts", NoteTools::Arpeggio::up }, { "Abwärts", NoteTools::Arpeggio::down },
                                                                                                          { "Auf- und abwärts", NoteTools::Arpeggio::upAndDown }, { "Zufällig", NoteTools::Arpeggio::random } })
        menu.addItem (utf8 (name), [this, p = pattern]
        {
            NoteTools::IDs made;
            editClip ([&] (Song& song, NoteClip& clip) { made = NoteTools::arpeggiate (clip, roll.getSelection(), p, getGrid(), song.nextID, juce::Random::getSystemRandom()); });
            roll.setSelection (made);
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (moreButton).withDeletionCheck (*this));
}

void PatternEditor::showHumaniseMenu()
{
    juce::PopupMenu menu;

    for (const auto& [name, amount] : std::initializer_list<std::pair<const char*, float>> { { "Leicht", 0.25f }, { "Mittel", 0.5f }, { "Stark", 1.0f } })
        menu.addItem (name, [this, a = amount]
        {
            editClip ([&] (Song&, NoteClip& clip)
            {
                NoteTools::humanise (clip, roll.isVisible() ? roll.getSelection() : NoteTools::IDs(), 0.08 * a, 0.25f * a, juce::Random::getSystemRandom());
            });
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (moreButton).withDeletionCheck (*this));
}

void PatternEditor::showMidiMenu()
{
    juce::PopupMenu menu;
    menu.addItem ("MIDI-Datei importieren...", [this] { if (onLoadMidi) onLoadMidi(); });
    menu.addSeparator();
    menu.addItem ("Pattern exportieren...", clipID != 0, false, [this] { if (onSaveMidi) onSaveMidi (false); });
    menu.addItem ("Alle Spuren exportieren...", [this] { if (onSaveMidi) onSaveMidi (true); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (moreButton).withDeletionCheck (*this));
}

void PatternEditor::showTransposeMenu()
{
    if (clipID == 0 || session.isRecording())
        return;

    const auto apply = [this] (int semitones)
    {
        if (roll.isVisible() && ! roll.getSelection().empty())
        {
            roll.transposeSelection (semitones);
            return;
        }

        editClip ([semitones] (Song&, NoteClip& clip)
        {
            for (auto& n : clip.notes)
                n.pitch = juce::jlimit (0, 127, n.pitch + semitones);
        });
    };

    juce::PopupMenu menu;
    menu.addItem ("+12 Halbtöne (1 Oktave hoch)",  [apply] { apply (12); });
    menu.addItem ("+1 Halbton hoch",               [apply] { apply (1); });
    menu.addItem ("-1 Halbton tief",               [apply] { apply (-1); });
    menu.addItem ("-12 Halbtöne (1 Oktave tief)",  [apply] { apply (-12); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (transposeButton).withDeletionCheck (*this));
}

void PatternEditor::showNoteMenu()
{
    const auto& song = session.getSong();
    const bool drums = session.getSong().findTrack (trackID) != nullptr && session.getSong().findTrack (trackID)->instrument.type == Instrument::Type::drums;
    const bool hasNotes = clipID != 0;
    juce::PopupMenu menu;

    menu.addItem ("Quantisieren", hasNotes && ! session.isRecording(), false, [this] { quantiseButton.triggerClick(); });
    menu.addItem (utf8 ("Eingabequantisierung"), true, recordGridButton.getToggleState(), [this]
    {
        recordGridButton.setToggleState (! recordGridButton.getToggleState(), juce::dontSendNotification);
        session.setRecordGrid (recordGridButton.getToggleState() ? getGrid() : 0.0);
    });

    juce::PopupMenu swingMenu;
    const int swingNow = juce::roundToInt (swing.getValue());

    for (const int amount : { 0, 25, 50, 75, 100 })
        swingMenu.addItem (juce::String (amount) + " %", hasNotes, amount == swingNow, [this, amount]
        {
            swing.setValue (amount, juce::sendNotificationSync);
        });

    menu.addSubMenu ("Swing", swingMenu, hasNotes);

    if (! drums)
    {
        juce::PopupMenu rootMenu, scaleMenu, chordMenu;

        for (int i = 0; i < scaleRoot.getNumItems(); ++i)
            rootMenu.addItem (scaleRoot.getItemText (i), song.scale > 0, i + 1 == scaleRoot.getSelectedId(), [this, id = scaleRoot.getItemId (i)]
            {
                scaleRoot.setSelectedId (id, juce::sendNotificationSync);
            });

        for (int i = 0; i < scale.getNumItems(); ++i)
            scaleMenu.addItem (scale.getItemText (i), true, i + 1 == scale.getSelectedId(), [this, id = scale.getItemId (i)]
            {
                scale.setSelectedId (id, juce::sendNotificationSync);
            });

        for (int i = 0; i < chord.getNumItems(); ++i)
            chordMenu.addItem (chord.getItemText (i), true, i + 1 == chord.getSelectedId(), [this, id = chord.getItemId (i)]
            {
                chord.setSelectedId (id, juce::sendNotificationSync);
            });

        menu.addSeparator();
        menu.addSubMenu ("Grundton", rootMenu, song.scale > 0);
        menu.addSubMenu ("Skala", scaleMenu);
        menu.addItem ("An Skala anpassen", song.scale > 0 && hasNotes, false, [this] { fitButton.triggerClick(); });
        menu.addSubMenu ("Akkord", chordMenu);
    }

    if (roll.isVisible())
    {
        juce::PopupMenu rollMenu, chanceMenu;
        const bool selected = rolls.isEnabled();

        for (int i = 0; i < rolls.getNumItems(); ++i)
            rollMenu.addItem (rolls.getItemText (i), selected, rolls.getItemId (i) == rolls.getSelectedId(), [this, id = rolls.getItemId (i)]
            {
                rolls.setSelectedId (id, juce::sendNotificationSync);
            });

        for (int i = 0; i < chance.getNumItems(); ++i)
            chanceMenu.addItem (chance.getItemText (i), selected, chance.getItemId (i) == chance.getSelectedId(), [this, id = chance.getItemId (i)]
            {
                chance.setSelectedId (id, juce::sendNotificationSync);
            });

        menu.addSeparator();
        menu.addSubMenu ("Roll", rollMenu, selected);
        menu.addSubMenu (utf8 ("Wahrscheinlichkeit"), chanceMenu, selected);
    }

    menu.addSeparator();
    menu.addItem ("Arpeggio", arpeggioButton.isEnabled(), false, [this] { showArpeggioMenu(); });
    menu.addItem ("Humanize", humaniseButton.isEnabled(), false, [this] { showHumaniseMenu(); });
    menu.addItem ("MIDI...", [this] { showMidiMenu(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (moreButton).withDeletionCheck (*this));
}

void PatternEditor::refreshNoteControls()
{
    int count = 0, percent = 0;
    bool any = false;

    if (const auto* track = session.getSong().findTrack (trackID); track != nullptr && roll.isVisible())
        for (const auto& clip : track->noteClips)
            if (clip.id == clipID)
                for (const auto& note : clip.notes)
                    if (const auto& ids = roll.getSelection(); std::find (ids.begin(), ids.end(), note.id) != ids.end())
                    {
                        const int p = juce::roundToInt (note.chance * 100.0f);
                        count = any && count != note.rolls ? 0 : note.rolls; // 0: not all the same
                        percent = any && percent != p ? 0 : p;
                        any = true;
                    }

    for (auto* box : { &rolls, &chance })
        if (box->isEnabled() != any)
            box->setEnabled (any);

    if (! rolls.isPopupActive() && rolls.getSelectedId() != count)
        rolls.setSelectedId (count, juce::dontSendNotification);

    if (! chance.isPopupActive() && chance.getSelectedId() != percent)
        chance.setSelectedId (percent, juce::dontSendNotification);
}

juce::int64 PatternEditor::createClip()
{
    if (session.getSong().findTrack (trackID) == nullptr) // an empty track has no sound yet
        return 0;

    const double beat = session.getSong().toBeats (juce::jmax (0.0, engine.getPositionSeconds()));
    juce::int64 made = 0;
    session.edit ([&] (Song& song)
    {
        if (auto* track = song.findTrack (trackID))
        {
            const auto bar = song.getBar (beat);
            made = song.addPattern (*track, bar.start, bar.start + bar.length, beat).id;
        }
    });

    clipID = made;

    if (onClipCreated)
        onClipCreated (made);

    return made;
}

void PatternEditor::setPatternBars (int bars)
{
    if (clipID == 0)
        createClip();

    setPatternLength (session, clipID, bars);
}

void PatternEditor::showGrid (bool showSteps)
{
    stepsForDrums = showSteps;
    refresh();
}

void PatternEditor::showVariantMenu (int number)
{
    const auto* track = session.getSong().findTrack (trackID);

    if (track == nullptr || clipID == 0 || session.isRecording())
        return;

    const auto getName = [] (int n) { return juce::String::charToString ((juce::juce_wchar) ('A' + n - 1)); };
    const bool used = track->variants[(size_t) number - 1].used;
    juce::PopupMenu menu, sources;

    for (int other = 1; other <= Track::numVariants; ++other)
        if (other != number)
            sources.addItem (getName (other), track->variants[(size_t) other - 1].used, false, [this, id = trackID, other, number]
            {
                session.edit ([=] (Song& song) { song.copyVariant (id, other, number); });
            });

    menu.addSectionHeader ("Variante " + getName (number));
    menu.addSubMenu ("Inhalt kopieren von", sources);
    menu.addItem ("Leeren", used, false, [this, id = trackID, number]
    {
        session.edit ([=] (Song& song) { song.clearVariant (id, number); });
    });
    menu.addItem (utf8 ("Löschen, Clips behalten ihre Noten"), used, false, [this, id = trackID, number]
    {
        session.edit ([=] (Song& song) { song.removeVariant (id, number); });
    });
    menu.addSeparator();
    const auto isFree = std::none_of (track->noteClips.begin(), track->noteClips.end(), [&] (const auto& c) { return c.id == clipID && c.variant != 0; });
    menu.addItem (utf8 ("Diesen Clip von der Variante lösen"), ! isFree, false, [this, id = clipID]
    {
        session.edit ([=] (Song& song) { song.freeVariant ({ id }); });
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (variants[(size_t) number - 1]).withDeletionCheck (*this));
}

void PatternEditor::setTarget (juce::int64 newTrack, juce::int64 newClip)
{
    trackID = newTrack;
    clipID = newClip;
    refresh();
}

void PatternEditor::refresh()
{
    const auto* track = session.getSong().findTrack (trackID);
    const NoteClip* clip = nullptr;

    if (track != nullptr)
        for (const auto& c : track->noteClips)
            if (c.id == clipID)
                clip = &c;

    if (clip == nullptr)
        clipID = 0;

    const bool drums = isDrumTrack (track);
    const bool showSteps = drums && stepsForDrums;
    stepsButton.setVisible (drums);
    rollButton.setVisible (drums);
    instrumentButton.setEnabled (! session.isRecording());

    juce::String activeInstrumentText = utf8 ("Instrument / Sound wählen");
    bool hasLoadedInstrument = false;
    if (track != nullptr && ! track->isEmptyInstrument())
    {
        hasLoadedInstrument = true;
        if (const auto* inst = session.getSong().findInstrumentInstance (track->instrumentInstanceId))
        {
            activeInstrumentText = inst->name;
            if (inst->presetName.isNotEmpty() && inst->presetName != inst->name && inst->presetName != "Init")
                activeInstrumentText << utf8 (" · ") << inst->presetName;
        }
        else if (track->playsPlugin())
            activeInstrumentText = track->inserts.empty() ? juce::String ("Plugin") : track->inserts.front().name;
        else
            activeInstrumentText = track->instrument.getSoundName();
    }
    instrumentButton.setButtonText (activeInstrumentText);
    instrumentButton.setTooltip (utf8 (hasLoadedInstrument
        ? "Aktives Instrument & Preset wechseln oder im Instrument Rack öffnen (MIDI-Noten bleiben erhalten)"
        : "Instrument aus Bibliothek oder Instrument Rack für diese Spur wählen"));

    stepsButton.setToggleState (showSteps, juce::dontSendNotification);
    rollButton.setToggleState (! showSteps, juce::dontSendNotification);
    steps.setVisible (showSteps);
    roll.setVisible (! showSteps);
    quantiseButton.setEnabled (clip != nullptr);
    transposeButton.setEnabled (clip != nullptr && ! drums);

    for (size_t i = 0; i < variants.size(); ++i)
    {
        variants[i].setEnabled (clip != nullptr && ! session.isRecording());
        variants[i].setToggleState (clip != nullptr && clip->variant == (int) i + 1, juce::dontSendNotification);
        variants[i].setColour (juce::TextButton::textColourOffId, track != nullptr && track->variants[i].used ? Colours::text : Colours::dim.withAlpha (0.6f));
    }

    const auto& song = session.getSong();
    scaleRoot.setSelectedId (song.scaleRoot + 1, juce::dontSendNotification);
    scale.setSelectedId (song.scale + 1, juce::dontSendNotification);
    scaleRoot.setEnabled (song.scale > 0);
    fitButton.setEnabled (song.scale > 0 && clip != nullptr);
    arpeggioButton.setEnabled (clip != nullptr && ! clip->notes.empty());
    humaniseButton.setEnabled (clip != nullptr && ! clip->notes.empty());

    const bool showMidiAssist = ! showSteps && ! drums;
    quantiseButton.setVisible (true);
    swingLabel.setVisible (true);
    swing.setVisible (true);
    transposeButton.setVisible (showMidiAssist);
    scaleRoot.setVisible (showMidiAssist);
    scale.setVisible (showMidiAssist);
    fitButton.setVisible (showMidiAssist);
    chord.setVisible (showMidiAssist);

    for (auto* component : std::initializer_list<juce::Component*> { &arpeggioButton, &rolls, &chance, &recordGridButton, &humaniseButton, &midiButton })
        component->setVisible (false);

    stepHint.setVisible (showSteps);
    resized();
    swing.setEnabled (clip != nullptr);
    swing.setValue (clip != nullptr ? clip->swing * 200.0f : 0.0f, juce::dontSendNotification);
    title.setText (clip != nullptr || track == nullptr ? juce::String() : juce::String ("Leeres Pattern"), juce::dontSendNotification);

    const double bars = (clip != nullptr ? clip->patternLength : session.getSong().beatsPerBar) / session.getSong().beatsPerBar;
    length.setTextWhenNothingSelected (juce::String (bars, 2).replaceCharacter ('.', ',') + " Takte");
    length.setSelectedId (juce::approximatelyEqual (bars, std::round (bars)) && juce::isPowerOfTwo ((int) bars) && bars <= 16.0 ? (int) bars : 0, juce::dontSendNotification);
    steps.setTarget (trackID, clipID);
    roll.setTarget (trackID, clipID);
    refreshNoteControls();
}

void PatternEditor::quantise()
{
    quantiseButton.triggerClick();
}

void PatternEditor::update()
{
    refreshNoteControls();

    if (steps.isVisible())
        steps.update();
    else
        roll.update();
}

bool PatternEditor::handleKey (const juce::KeyPress& key)
{
    if (! isVisible() || ! roll.isVisible())
        return false;

    if (key == juce::KeyPress::upKey)           return roll.transposeSelection (1);
    if (key == juce::KeyPress::downKey)         return roll.transposeSelection (-1);
    if (key == juce::KeyPress (juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0))    return roll.transposeSelection (12);
    if (key == juce::KeyPress (juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0))  return roll.transposeSelection (-12);

    return false;
}

bool PatternEditor::copyNotes (bool andDelete)
{
    if (! isVisible() || ! roll.isVisible() || ! roll.copySelection())
        return false;

    if (andDelete)
        roll.deleteSelection();

    return true;
}

bool PatternEditor::deleteNotes()       { return isVisible() && roll.isVisible() && roll.deleteSelection(); }
bool PatternEditor::selectAllNotes()    { return isVisible() && roll.isVisible() && roll.selectAll(); }
bool PatternEditor::duplicateNotes()    { return isVisible() && roll.isVisible() && roll.duplicateSelection(); }
bool PatternEditor::pasteNotes()        { return isVisible() && roll.isVisible() && roll.paste(); }

void PatternEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
}

void PatternEditor::paintOverChildren (juce::Graphics& g)
{
    if (trackID == 0)
    {
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText (utf8 ("Instrumenten- oder MIDI-Spur wählen, um MIDI-Noten zu bearbeiten."), roll.juce::Component::getBounds(), juce::Justification::centred);
    }

    if (dropping)
    {
        g.setColour (Colours::text);
        g.drawRect (getLocalBounds(), 2);
    }
}

bool PatternEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    // Piano Roll is strictly for MIDI editing, never audio sample or instrument browsing.
    return ! session.isRecording() && files.size() == 1 && SampleIndex::isMidi (juce::File (files[0]));
}

void PatternEditor::filesDropped (const juce::StringArray& files, int, int)
{
    showDrop (false);

    if (onFileDropped && ! files.isEmpty() && SampleIndex::isMidi (juce::File (files[0])))
        onFileDropped (juce::File (files[0]));
}

bool PatternEditor::isInterestedInDragSource (const SourceDetails& details)
{
    const auto* dragged = Browser::getDragged (details);
    return dragged != nullptr && ! session.isRecording() && (dragged->midi != nullptr || SampleIndex::isMidi (dragged->file));
}

void PatternEditor::itemDropped (const SourceDetails& details)
{
    showDrop (false);
    const auto* dragged = Browser::getDragged (details);

    if (dragged == nullptr)
        return;

    if (dragged->midi != nullptr)
    {
        if (onMidiDropped)
            onMidiDropped (*dragged->midi);
    }
    else if (SampleIndex::isMidi (dragged->file))
        filesDropped ({ dragged->file.getFullPathName() }, 0, 0);
}

void PatternEditor::resized()
{
    auto area = getLocalBounds();
    juce::Rectangle<int> row;

    // In a narrow window the controls wrap cleanly to the next line.
    const auto place = [&] (juce::Component& component, int width, int gap = 5)
    {
        if (row.getWidth() < width && row.getWidth() < getWidth())
        {
            row = area.removeFromTop (24);
            area.removeFromTop (4);
        }

        component.setBounds (row.removeFromLeft (width));
        row.removeFromLeft (gap);
    };

    place (instrumentButton, juce::jlimit (100, 155, getWidth() / 7), 8);

    if (stepsButton.isVisible())
        place (stepsButton, 52, 2);

    if (rollButton.isVisible())
        place (rollButton, 76, 8);

    place (length, 82);

    for (size_t i = 0; i < variants.size(); ++i)
        place (variants[i], 24, i + 1 < variants.size() ? 2 : 6);

    place (grid, 88);
    place (quantiseButton, 56);
    place (swingLabel, 40, 2);
    place (swing, 92, 6);

    if (transposeButton.isVisible())
        place (transposeButton, 58, 6);

    place (moreButton, 56, 6);

    // Second row: Scale Highlighting & Chord Assistance when editing MIDI notes
    if (scale.isVisible())
    {
        row = area.removeFromTop (24);
        area.removeFromTop (4);
        scaleRoot.setBounds (row.removeFromLeft (52));
        row.removeFromLeft (4);
        scale.setBounds (row.removeFromLeft (124));
        row.removeFromLeft (4);
        fitButton.setBounds (row.removeFromLeft (74));
        row.removeFromLeft (8);
        chord.setBounds (row.removeFromLeft (120));
        row.removeFromLeft (8);
        title.setBounds (row);
    }
    else
    {
        title.setBounds (row);
    }

    if (stepHint.isVisible())
    {
        row = area.removeFromTop (20);
        stepHint.setBounds (row);
    }

    steps.setBounds (area);
    roll.setBounds (area);
}
