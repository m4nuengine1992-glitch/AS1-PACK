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

const std::initializer_list<int> rollCounts { 1, 2, 3, 4, 6, 8 }, chances { 100, 75, 50, 25, 10 };

juce::String getRollName (int count)        { return count == 1 ? juce::String ("Kein Roll") : "Roll " + juce::String (count) + "x"; }
juce::String getChanceName (int percent)    { return percent == 100 ? juce::String ("100 % Wahrscheinlichkeit") : "Wahrscheinlichkeit " + juce::String (percent) + " %"; }

int toStep (const Note& note)   { return juce::roundToInt (note.start * 4.0); }
}

void setPatternLength (Session& session, juce::int64 clipID, int bars)
{
    session.edit ([&] (Song& song)
    {
        Track* track = nullptr;
        auto* clip = song.findNoteClip (clipID, &track);

        if (clip == nullptr)
            return;

        const double before = clip->patternLength, after = bars * song.beatsPerBar;
        const bool onePass = clip->getLength() <= before + 1.0e-6;
        const auto original = clip->notes;

        // Something may still be there from before it was shortened. Then that comes back.
        if (after > before && std::none_of (original.begin(), original.end(), [&] (const auto& n) { return n.start >= before - 1.0e-6; }))
            for (double offset = before; offset < after - 1.0e-6; offset += before)
                for (auto note : original)
                    if (note.start + offset < after - 1.0e-6)
                    {
                        note.id = song.nextID++;
                        note.start += offset;
                        clip->notes.push_back (note);
                    }

        clip->patternLength = after;

        if (onePass)
        {
            clip->end = clip->start + after;

            for (const auto& other : track->noteClips)
                if (other.id != clip->id && other.start >= clip->start + 1.0e-6)
                    clip->end = juce::jmin (clip->end, other.start);
        }
    });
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
            x = getPlayheadX (offset - std::floor (offset / clip->patternLength) * clip->patternLength);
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
        const juce::Rectangle<int> name (0, first.getY(), nameWidth - 4, first.getHeight() - 2);
        const bool selected = index == pad, sounding = soundingPitch == Instrument::firstPadNote + index;
        const bool used = clip != nullptr && std::any_of (clip->notes.begin(), clip->notes.end(), [&] (const auto& n) { return n.pitch == Instrument::firstPadNote + index && toStep (n) < numSteps; });

        g.setColour (sounding ? colour.darker (0.3f) : selected ? Colours::clip : Colours::panel);
        g.fillRect (name);
        g.setColour (colour);
        g.fillRect (name.withWidth (3));
        g.setColour (used || selected ? Colours::text : Colours::dim);
        g.setFont (juce::FontOptions (12.5f, used ? juce::Font::bold : juce::Font::plain));

        if (index < (int) track->instrument.pads.size())
            g.drawText (track->instrument.pads[(size_t) index].name, name.withTrimmedLeft (10).withTrimmedRight (18), juce::Justification::centredLeft);

        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (padKeys.substring (row, row + 1).toUpperCase(), name.withTrimmedLeft (name.getWidth() - 16), juce::Justification::centredLeft);

        for (int step = 0; step < numSteps; ++step)
        {
            const auto base = step / 4 % 2 == 0 ? Colours::line : Colours::panel;
            g.setColour (selected ? base.brighter (0.12f) : base);
            g.fillRect (shape (row, step));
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
            g.setColour (colour.withAlpha (0.25f));
            g.fillRect (cell);
            g.setColour (colour.brighter (0.2f));
            g.drawRect (cell);
            g.setColour (colour.withAlpha ((note.velocity > 0.9f ? 1.0f : 0.65f) * (0.4f + 0.6f * note.chance)));
            g.fillRect (cell.withTrimmedTop (juce::roundToInt ((1.0f - juce::jlimit (0.2f, 1.0f, note.velocity * 1.25f)) * (float) cell.getHeight())));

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

    const int pitch = Instrument::firstPadNote + getPad (getRowAt (e.y));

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
    scrollBar.setAutoHide (false);
    scrollBar.addListener (this);
    addAndMakeVisible (scrollBar);
}

juce::Rectangle<int> PianoGrid::getNoteArea() const
{
    return getLocalBounds().withTrimmedLeft (keyWidth).withTrimmedRight (barSize).withTrimmedBottom (velocityHeight);
}

int PianoGrid::toX (double beat) const          { return keyWidth + juce::roundToInt (beat / getPatternLength() * getNoteArea().getWidth()); }
double PianoGrid::toBeat (int x) const          { return (x - keyWidth) * getPatternLength() / juce::jmax (1, getNoteArea().getWidth()); }
int PianoGrid::toY (int pitch) const            { return (127 - pitch) * rowHeight - scrollY; }
int PianoGrid::toPitch (int y) const            { return juce::jlimit (0, 127, 127 - (y + scrollY) / rowHeight); }
int PianoGrid::getPlayheadX (double beat) const { return toX (beat); }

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
    scrollBar.setBounds (getWidth() - barSize, 0, barSize, getHeight() - velocityHeight);
    scrollBar.setRangeLimits (0.0, total, juce::dontSendNotification);
    scrollBar.setCurrentRange (scrollY, visible, juce::dontSendNotification);
}

void PianoGrid::scrollBarMoved (juce::ScrollBar*, double start)
{
    scrollY = juce::roundToInt (start);
    repaint();
}

void PianoGrid::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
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
    const double pattern = getPatternLength();
    const int barBeats = session.getSong().beatsPerBar;
    const bool drums = track->instrument.type == Instrument::Type::drums;
    g.setFont (juce::FontOptions (11.0f));

    {
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area.withLeft (0));

        for (int pitch = toPitch (area.getBottom()); pitch <= toPitch (0); ++pitch)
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
            g.setColour (soundingPitch == pitch ? Colours::accent : drums ? Colours::panel : black ? juce::Colour (0xff101214) : Colours::wave);
            g.fillRect (key.withTrimmedBottom (1));

            if (named || (! drums && pitch % 12 == 0))
            {
                g.setColour (drums ? Colours::text : juce::Colour (0xff101214));
                g.drawText (named ? track->instrument.pads[(size_t) pad].name : getNoteName (pitch), key.reduced (3, 0), juce::Justification::centredLeft);
            }
        }

        g.reduceClipRegion (area);

        for (int i = 0; i * grid < pattern - 1.0e-6; ++i)
        {
            const double beat = i * grid;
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
            g.drawText (utf8 ("Klick setzt eine Note, Rechtsklick löscht sie"), area, juce::Justification::centred);
        }
    }

    // How hard each note is hit
    const auto lane = getLocalBounds().removeFromBottom (velocityHeight).withTrimmedLeft (keyWidth).withTrimmedRight (barSize);
    g.setColour (Colours::panel);
    g.fillRect (lane.withLeft (0).withTrimmedTop (2));
    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (utf8 ("Stärke"), lane.withLeft (4).withWidth (keyWidth - 6), juce::Justification::centredLeft);

    if (clip != nullptr)
        for (const auto& note : clip->notes)
            if (note.start < pattern)
            {
                const int height = juce::roundToInt (note.velocity * (float) (velocityHeight - 6));
                g.setColour (isSelected (note.id) ? juce::Colours::white : getNoteColour (track->instrument, note));
                g.fillRect (toX (note.start), lane.getBottom() - height, 5, height);
            }

    if (playhead >= 0)
    {
        g.setColour (Colours::text);
        g.fillRect (playhead, 0, 1, getHeight());
    }
}

void PianoGrid::mouseMove (const juce::MouseEvent& e)
{
    const auto* note = findNoteAt (e.getPosition());
    setMouseCursor (note != nullptr && e.x >= getBounds (*note).getRight() - 6 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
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

    const float velocity = juce::jlimit (0.05f, 1.0f, (float) (getHeight() - point.y) / (float) (velocityHeight - 6));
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
    const auto area = getNoteArea();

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

        if (note.start < 0.0 || note.start >= getPatternLength())
            return;

        const auto* track = getTrack();
        const bool drums = track != nullptr && track->instrument.type == Instrument::Type::drums;
        const auto pitches = drums ? std::vector<int> { note.pitch } : NoteTools::getChordPitches (note.pitch, chord, root, scale);
        selection.clear();
        editClip ([&] (Song& song, NoteClip& clip)
        {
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
    }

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

    const double step = e.mods.isAltDown() ? 0.001 : grid, pattern = getPatternLength();
    const auto snapped = [step] (double beat) { return std::round (beat / step) * step; };
    double beats = toBeat (e.x) - toBeat (dragStart.x);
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
    NoteGrid::mouseUp (e);
    drag = Drag::none;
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

void PianoGrid::addNotes (std::vector<Note> notes, double start)
{
    const double length = getPatternLength();
    std::erase_if (notes, [&] (const auto& n) { return start + n.start > length - 0.01; });

    if (notes.empty())
        return;

    session.finishGesture();
    std::vector<juce::int64> made;
    editClip ([&] (Song& song, NoteClip& clip)
    {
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

    addNotes (clipboard, start);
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

    addNotes (clipboard, std::floor (from / grid + 1.0e-6) * grid + clipboardLength);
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
        target->onPitchTouched = [this] (int pitch)
        {
            if (onPitchTouched)
                onPitchTouched (pitch);
        };
        addChildComponent (target);
    }

    stepsButton.onClick = [this] { showGrid (true); };
    rollButton.onClick = [this] { showGrid (false); };

    for (int i = 0; i < 4; ++i)
        length.addItem (juce::String (1 << i) + (i == 0 ? " Takt" : " Takte"), 1 << i);

    length.setTooltip (utf8 ("Pattern-Länge. Beim Verlängern wird der Inhalt wiederholt."));
    length.onChange = [this]
    {
        if (length.getSelectedId() > 0)
            setPatternBars (length.getSelectedId());
    };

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

    for (auto* component : std::initializer_list<juce::Component*> { &scaleRoot, &scale, &fitButton, &chord, &rolls, &chance, &arpeggioButton, &humaniseButton, &midiButton, &stepHint })
    {
        component->setWantsKeyboardFocus (false);
        addAndMakeVisible (component);
    }

    title.setColour (juce::Label::textColourId, Colours::dim);

    for (auto* component : std::initializer_list<juce::Component*> { &stepsButton, &rollButton, &length, &grid, &quantiseButton, &recordGridButton, &swingLabel, &swing, &title })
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

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (arpeggioButton).withDeletionCheck (*this));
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

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (humaniseButton).withDeletionCheck (*this));
}

void PatternEditor::showMidiMenu()
{
    juce::PopupMenu menu;
    menu.addItem ("MIDI-Datei importieren...", [this] { if (onLoadMidi) onLoadMidi(); });
    menu.addSeparator();
    menu.addItem ("Pattern exportieren...", clipID != 0, false, [this] { if (onSaveMidi) onSaveMidi (false); });
    menu.addItem ("Alle Spuren exportieren...", [this] { if (onSaveMidi) onSaveMidi (true); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (midiButton).withDeletionCheck (*this));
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

    const bool drums = track != nullptr && track->instrument.type == Instrument::Type::drums;
    const bool showSteps = drums && stepsForDrums;
    stepsButton.setEnabled (drums);
    stepsButton.setToggleState (showSteps, juce::dontSendNotification);
    rollButton.setToggleState (! showSteps, juce::dontSendNotification);
    steps.setVisible (showSteps);
    roll.setVisible (! showSteps);
    quantiseButton.setEnabled (clip != nullptr);

    const auto& song = session.getSong();
    scaleRoot.setSelectedId (song.scaleRoot + 1, juce::dontSendNotification);
    scale.setSelectedId (song.scale + 1, juce::dontSendNotification);
    scaleRoot.setEnabled (song.scale > 0);
    fitButton.setEnabled (song.scale > 0 && clip != nullptr);
    arpeggioButton.setEnabled (clip != nullptr && ! clip->notes.empty());
    humaniseButton.setEnabled (clip != nullptr && ! clip->notes.empty());

    for (auto* component : std::initializer_list<juce::Component*> { &scaleRoot, &scale, &fitButton, &chord, &arpeggioButton })
        component->setVisible (! drums);

    rolls.setVisible (! showSteps);
    chance.setVisible (! showSteps);
    stepHint.setVisible (showSteps);
    resized();
    swing.setEnabled (clip != nullptr);
    swing.setValue (clip != nullptr ? clip->swing * 200.0f : 0.0f, juce::dontSendNotification);
    title.setText (clip != nullptr ? juce::String() : juce::String ("Leeres Pattern"), juce::dontSendNotification);

    const double bars = (clip != nullptr ? clip->patternLength : session.getSong().beatsPerBar) / session.getSong().beatsPerBar;
    length.setTextWhenNothingSelected (juce::String (bars, 2).replaceCharacter ('.', ',') + " Takte");
    length.setSelectedId (juce::approximatelyEqual (bars, std::round (bars)) && juce::isPowerOfTwo ((int) bars) && bars <= 8.0 ? (int) bars : 0, juce::dontSendNotification);
    steps.setTarget (trackID, clipID);
    roll.setTarget (trackID, clipID);
    refreshNoteControls();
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
    g.fillAll (Colours::background);
}

void PatternEditor::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop (26);
    area.removeFromTop (4);

    const auto place = [&top] (juce::Component& component, int width, int gap = 5)
    {
        component.setBounds (top.removeFromLeft (width));
        top.removeFromLeft (gap);
    };

    place (stepsButton, 56, 2);
    place (rollButton, 80, 10);
    place (length, 88);
    place (grid, 100);
    place (quantiseButton, 96);
    place (recordGridButton, 116, 8);
    place (swingLabel, 46, 0);
    place (swing, 130);
    title.setBounds (top);

    top = area.removeFromTop (26);
    area.removeFromTop (4);

    for (const auto& [component, width] : std::initializer_list<std::pair<juce::Component*, int>> { { &scaleRoot, 58 }, { &scale, 130 }, { &fitButton, 78 }, { &chord, 140 }, { &rolls, 88 },
                                                                                                    { &chance, 116 }, { &arpeggioButton, 76 }, { &humaniseButton, 78 }, { &midiButton, 48 }, { &stepHint, 400 } })
        if (component->isVisible())
            place (*component, width, 4);

    steps.setBounds (area);
    roll.setBounds (area);
}
