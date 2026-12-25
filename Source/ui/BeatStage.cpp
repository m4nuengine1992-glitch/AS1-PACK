#include "BeatStage.h"

#include <algorithm>
#include <cmath>

namespace
{
int toStep (const Note& note)               { return juce::roundToInt (note.start * 4.0); }

/** Where a pattern is at the moment, in beats from its start. -1: not at all. */
double getPatternBeat (const Song& song, const NoteClip* clip, double seconds)
{
    if (clip == nullptr)
        return -1.0;

    const double beat = song.toBeats (seconds);

    if (beat < clip->start || beat >= clip->end)
        return -1.0;

    const double offset = beat - clip->contentStart;
    return offset - std::floor (offset / clip->patternLength) * clip->patternLength;
}

float getLoudness (const Note& note)        { return juce::jlimit (0.0f, 1.0f, note.velocity) * (0.4f + 0.6f * note.chance); }
}

//==============================================================================
DrumRows::DrumRows (Session& s, PlaybackEngine& e)  : NoteGrid (s, e)     { setOpaque (true); }

int DrumRows::getPad (int row) const
{
    const auto* track = getTrack();
    return track != nullptr ? track->instrument.getPadOrder()[(size_t) row] : row;
}

void DrumRows::setBar (int newBar)
{
    if (std::exchange (bar, newBar) != newBar)
        repaint();
}

void DrumRows::selectPad (int newPad)
{
    if (std::exchange (pad, newPad) != newPad)
        repaint();
}

void DrumRows::update()
{
    const double beat = getPatternBeat (session.getSong(), getClip(), engine.getPositionSeconds()) - bar * session.getSong().beatsPerBar;
    const int step = beat >= 0.0 && beat < session.getSong().beatsPerBar ? (int) (beat * 4.0) : -1;

    if (std::exchange (now, step) != step)
        repaint();
}

juce::Rectangle<int> DrumRows::getRowArea (int row) const
{
    const int height = getHeight() - 3 * groupGap, offset = (row / 4) * groupGap;
    return juce::Rectangle<int>::leftTopRightBottom (0, offset + row * height / numRows, getWidth(), offset + (row + 1) * height / numRows).withTrimmedBottom (3);
}

int DrumRows::toX (int step) const          { return nameWidth + step * (getWidth() - nameWidth) / getNumSteps(); }

juce::Rectangle<int> DrumRows::getCell (Place place) const
{
    const auto row = getRowArea (place.row);
    return { toX (place.step), row.getY(), toX (place.step + 1) - toX (place.step) - 3, row.getHeight() };
}

juce::Rectangle<int> DrumRows::getButton (int row, int step) const
{
    const auto area = getRowArea (row);
    return { nameWidth - (step == soloStep ? 26 : 48), area.getY(), 20, area.getHeight() };
}

DrumRows::Place DrumRows::getPlaceAt (juce::Point<int> point) const
{
    for (int row = 0; row < numRows; ++row)
        if (getRowArea (row).expanded (0, 2).contains (point))
            return { row, point.x < nameWidth ? (point.x >= nameWidth - 27 ? soloStep : point.x >= nameWidth - 50 ? muteStep : -1) : juce::jmin (getNumSteps() - 1, (point.x - nameWidth) * getNumSteps() / juce::jmax (1, getWidth() - nameWidth)) };

    return {};
}

const Note* DrumRows::findNote (int pitch, int step) const
{
    if (const auto* clip = getClip())
        for (const auto& note : clip->notes)
            if (note.pitch == pitch && toStep (note) == step)
                return &note;

    return nullptr;
}

void DrumRows::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    const auto* track = getTrack();

    if (track == nullptr)
        return;

    const int steps = getNumSteps(), firstStep = bar * steps;
    const auto* clip = getClip();

    for (int row = 0; row < numRows; ++row)
    {
        const int rowPad = getPad (row), pitch = Instrument::firstPadNote + rowPad;
        const auto colour = getPadColour (row);
        const auto area = getRowArea (row);
        const bool used = clip != nullptr && std::any_of (clip->notes.begin(), clip->notes.end(), [pitch] (const auto& n) { return n.pitch == pitch; });
        const bool exists = juce::isPositiveAndBelow (rowPad, (int) track->instrument.pads.size()), heard = track->instrument.isPadHeard (rowPad);
        const auto name = area.withWidth (nameWidth - 50);
        g.setColour (soundingPitch == pitch ? Colours::outline : rowPad == pad ? Colours::key : Colours::panel);
        g.fillRoundedRectangle (name.toFloat(), 3.0f);
        g.setColour (colour.withMultipliedAlpha (heard ? 1.0f : 0.4f));
        g.fillRect (name.withWidth (3));
        g.setColour ((used || rowPad == pad ? Colours::text : Colours::dim).withMultipliedAlpha (heard ? 1.0f : 0.5f));
        g.setFont (juce::FontOptions (15.0f, used ? juce::Font::bold : juce::Font::plain));
        g.drawText (exists ? track->instrument.pads[(size_t) rowPad].name : juce::String(),
                    name.withTrimmedLeft (11).withTrimmedRight (17), juce::Justification::centredLeft, true);
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (padKeys.substring (row, row + 1).toUpperCase(), name.withTrimmedRight (6), juce::Justification::centredRight, false);

        for (const int button : { muteStep, soloStep })
        {
            const auto bounds = getButton (row, button).toFloat();
            const bool on = exists && (button == muteStep ? track->instrument.pads[(size_t) rowPad].mute : track->instrument.pads[(size_t) rowPad].solo);
            g.setColour (on ? (button == muteStep ? Colours::accent : Colours::wave) : hovered == Place { row, button } ? Colours::outline : Colours::panel);
            g.fillRoundedRectangle (bounds, 3.0f);
            g.setColour (on ? Colours::onAccent : Colours::dim);
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (button == muteStep ? "M" : "S", bounds, juce::Justification::centred, false);
        }

        for (int step = 0; step < steps; ++step)
        {
            const auto cell = getCell ({ row, step }).toFloat();
            const auto* note = findNote (pitch, firstStep + step);
            g.setColour ((step / 4) % 2 == 0 ? Colours::key : Colours::panel);
            g.fillRoundedRectangle (cell, 3.0f);

            if (step == now)
            {
                g.setColour (juce::Colours::white.withAlpha (0.1f));
                g.fillRoundedRectangle (cell, 3.0f);
            }

            if (note != nullptr)
            {
                // The louder, the higher
                const auto fill = getPadColour (row).withMultipliedSaturation (heard ? 1.0f : 0.25f).withMultipliedBrightness (heard ? 1.0f : 0.55f);
                g.setColour (fill.withAlpha (0.3f));
                g.fillRoundedRectangle (cell, 3.0f);
                g.setColour (fill.withAlpha (0.45f + 0.5f * note->chance));
                g.fillRoundedRectangle (cell.withTop (cell.getBottom() - cell.getHeight() * juce::jlimit (0.12f, 1.0f, note->velocity)), 3.0f);

                if (note->rolls > 1)
                {
                    g.setColour (Colours::text);
                    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
                    g.drawText (juce::String (note->rolls), cell, juce::Justification::centred, false);
                }
            }

            // Not on the grid: show to which side
            if (const double off = note != nullptr ? note->start * 4.0 - (firstStep + step) : 0.0; std::abs (off) > 0.02)
            {
                g.setColour (Colours::text);
                g.fillRect (juce::Rectangle<float> (2.0f, cell.getHeight() / 3.0f).withCentre ({ cell.getCentreX() + (float) off * cell.getWidth(), cell.getBottom() - cell.getHeight() / 6.0f }));
            }

            if (note != nullptr && step == now)
            {
                g.setColour (juce::Colours::white);
                g.drawRoundedRectangle (cell.reduced (0.75f), 3.0f, 1.5f);
            }
            else if (hovered == Place { row, step })
            {
                g.setColour (Colours::dim);
                g.drawRoundedRectangle (cell.reduced (0.5f), 3.0f, 1.0f);
            }
        }
    }
}

void DrumRows::add (Place place)
{
    const int pitch = Instrument::firstPadNote + getPad (place.row), step = bar * getNumSteps() + place.step;

    if (findNote (pitch, step) != nullptr)
        return;

    editClip ([=] (Song& song, NoteClip& clip)
    {
        Note note;
        note.id = song.nextID++;
        note.start = step * 0.25;
        note.pitch = pitch;
        clip.notes.push_back (note);
    });
}

void DrumRows::mouseDown (const juce::MouseEvent& e)
{
    session.finishGesture();
    pressed = {};
    adding = changing = false;

    if (getTrack() == nullptr || session.isRecording())
        return;

    if (onTouched)
        onTouched();

    const auto place = getPlaceAt (e.getPosition());

    if (place.row < 0)
        return;

    if (place.step == muteStep || place.step == soloStep)
    {
        session.edit ([&] (Song& song)
        {
            auto* track = song.findTrack (trackID);

            if (const auto index = (size_t) getPad (place.row); track != nullptr && index < track->instrument.pads.size())
            {
                auto& target = track->instrument.pads[index];
                auto& value = place.step == muteStep ? target.mute : target.solo;
                value = ! value;
            }
        });
        return;
    }

    const int pitch = Instrument::firstPadNote + getPad (place.row), step = bar * getNumSteps() + place.step;
    selectPad (getPad (place.row));

    if (onPitchTouched)
        onPitchTouched (pitch);

    if (place.step < 0)
    {
        playNote (pitch, 0.8f);
        return;
    }

    const auto* note = findNote (pitch, step);

    if (e.mods.isPopupMenu())
    {
        if (note != nullptr)
            showStepMenu (pitch, step);

        return;
    }

    pressed = place;

    if (note != nullptr)
    {
        velocityBefore = note->velocity;
        return;
    }

    adding = true;
    lastStep = place.step;
    add (place);

    if (! engine.isPlaying())
        playNote (pitch, 0.8f);
}

void DrumRows::mouseDrag (const juce::MouseEvent& e)
{
    if (pressed.row < 0)
        return;

    if (adding)
    {
        // Along the row, wherever the mouse goes
        const int step = juce::jlimit (0, getNumSteps() - 1, (e.x - nameWidth) * getNumSteps() / juce::jmax (1, getWidth() - nameWidth));

        // A quick hand leaves nothing out.
        while (lastStep != step)
            add ({ pressed.row, lastStep += step > lastStep ? 1 : -1 });

        return;
    }

    if (std::abs (e.getDistanceFromDragStartY()) > 3)
        changing = true;

    if (changing)
        editClip ([&] (Song&, NoteClip& clip)
        {
            for (auto& note : clip.notes)
                if (note.pitch == Instrument::firstPadNote + getPad (pressed.row) && toStep (note) == bar * getNumSteps() + pressed.step)
                    note.velocity = juce::jlimit (0.05f, 1.0f, velocityBefore - (float) e.getDistanceFromDragStartY() / 120.0f);
        });
}

void DrumRows::mouseUp (const juce::MouseEvent& e)
{
    if (pressed.row >= 0 && ! adding && ! changing && getPlaceAt (e.getPosition()) == pressed)
        editClip ([&] (Song&, NoteClip& clip)
        {
            std::erase_if (clip.notes, [&] (const auto& n) { return n.pitch == Instrument::firstPadNote + getPad (pressed.row) && toStep (n) == bar * getNumSteps() + pressed.step; });
        });

    pressed = {};
    NoteGrid::mouseUp (e);
    repaint();
}

void DrumRows::mouseMove (const juce::MouseEvent& e)
{
    if (const auto place = getPlaceAt (e.getPosition()); ! (place == std::exchange (hovered, place)))
        repaint();
}

void DrumRows::mouseExit (const juce::MouseEvent&)
{
    hovered = {};
    repaint();
}

//==============================================================================
void ScaleGrid::targetChanged()
{
    if (std::exchange (placedTrack, trackID) == trackID && (getClip() == nullptr || getClip()->notes.empty()))
        return;

    // So that the notes are in sight. Without any, low for a bass and in the middle for the rest.
    const auto* track = getTrack();

    if (track == nullptr)
        return;

    const auto* clip = getClip();
    int low = Stage::getTint (*track) == Colours::berry ? 24 : 48;

    if (clip != nullptr && ! clip->notes.empty())
        low = std::min_element (clip->notes.begin(), clip->notes.end(), [] (const auto& a, const auto& b) { return a.pitch < b.pitch; })->pitch;

    const auto rows = getRows();

    if (clip == nullptr || clip->notes.empty() || rows.empty() || low < rows.back() || low > rows.front())
    {
        const int root = session.getSong().scaleRoot;
        lowest = juce::jlimit (0, 108, low - ((low - root) % 12 + 12) % 12);
    }
}

void ScaleGrid::setBar (int newBar)
{
    if (std::exchange (bar, newBar) != newBar)
        repaint();
}

void ScaleGrid::moveOctave (int direction)
{
    lowest = juce::jlimit (0, 108, lowest + 12 * direction);
    repaint();
}

void ScaleGrid::update()
{
    const double beat = getPatternBeat (session.getSong(), getClip(), engine.getPositionSeconds()) - bar * session.getSong().beatsPerBar;
    const double now = beat >= 0.0 && beat < session.getSong().beatsPerBar ? beat * 4.0 : -1.0;

    if (std::abs (std::exchange (hand, now) - now) > 1.0e-6)
        repaint();
}

std::vector<int> ScaleGrid::getAllPitches() const
{
    const auto& song = session.getSong();
    const auto* clip = getClip();
    std::vector<int> pitches;

    for (int pitch = 0; pitch < 128; ++pitch)
        if (NoteTools::isInScale (pitch, song.scaleRoot, song.scale) || (clip != nullptr && std::any_of (clip->notes.begin(), clip->notes.end(), [=] (const auto& n) { return n.pitch == pitch; })))
            pitches.push_back (pitch);

    return pitches;
}

std::vector<int> ScaleGrid::getRows() const
{
    const auto all = getAllPitches();
    const int count = juce::jlimit (1, (int) all.size(), getHeight() / wantedRow);
    auto first = std::lower_bound (all.begin(), all.end(), lowest) - all.begin();
    first = juce::jlimit ((std::ptrdiff_t) 0, (std::ptrdiff_t) all.size() - count, first);
    std::vector<int> rows (all.begin() + first, all.begin() + first + count);
    std::reverse (rows.begin(), rows.end());
    return rows;
}

int ScaleGrid::toX (double step) const          { return nameWidth + juce::roundToInt (step / getNumSteps() * (getWidth() - nameWidth)); }
double ScaleGrid::toStep (int x) const          { return (x - nameWidth) * getNumSteps() / (double) juce::jmax (1, getWidth() - nameWidth); }

juce::Rectangle<int> ScaleGrid::getRowArea (int row, int count) const
{
    return juce::Rectangle<int>::leftTopRightBottom (0, getHeight() * row / count, getWidth(), getHeight() * (row + 1) / count).withTrimmedBottom (3);
}

juce::Rectangle<int> ScaleGrid::getBounds (const Note& note, const std::vector<int>& rows) const
{
    const auto found = std::find (rows.begin(), rows.end(), note.pitch);
    const double from = note.start * 4.0 - bar * getNumSteps(), to = from + note.length * 4.0;

    if (found == rows.end() || to <= 0.0 || from >= getNumSteps())
        return {};

    const auto area = getRowArea ((int) (found - rows.begin()), (int) rows.size());
    const int x = toX (juce::jmax (0.0, from));
    return area.withX (x).withRight (juce::jmax (x + 5, toX (juce::jmin ((double) getNumSteps(), to)) - 2));
}

const Note* ScaleGrid::findNoteAt (juce::Point<int> point) const
{
    const auto rows = getRows();

    if (const auto* clip = getClip())
        for (const auto& note : clip->notes)
            if (getBounds (note, rows).contains (point))
                return &note;

    return nullptr;
}

void ScaleGrid::paint (juce::Graphics& g)
{
    const auto* track = getTrack();

    if (track == nullptr)
        return;

    const auto& song = session.getSong();
    const auto rows = getRows();
    const int count = (int) rows.size(), steps = getNumSteps(), now = hand >= 0.0 ? (int) hand : -1;
    const auto tint = Stage::getTint (*track);

    for (int row = 0; row < count; ++row)
    {
        const auto area = getRowArea (row, count);
        const int pitch = rows[(size_t) row];
        const bool isRoot = (pitch - song.scaleRoot + 120) % 12 == 0, inScale = NoteTools::isInScale (pitch, song.scaleRoot, song.scale);
        const bool sounding = std::find (soundingPitches.begin(), soundingPitches.end(), pitch) != soundingPitches.end();
        g.setColour (sounding ? tint.brighter (0.5f) : isRoot ? juce::Colours::white : inScale ? Colours::text : Colours::dim);
        g.setFont (juce::FontOptions (juce::jmin (16.0f, (float) area.getHeight()), isRoot ? juce::Font::bold : juce::Font::plain));
        g.drawText (getNoteName (pitch), area.withWidth (nameWidth - 8), juce::Justification::centredLeft, false);

        for (int step = 0; step < steps; ++step)
        {
            const auto cell = juce::Rectangle<int>::leftTopRightBottom (toX (step), area.getY(), toX (step + 1) - 3, area.getBottom()).toFloat();
            const auto base = step / 4 % 2 == 0 ? Colours::key : Colours::panel;
            g.setColour (step == now ? base.brighter (0.25f) : inScale ? base : base.darker (0.35f));
            g.fillRoundedRectangle (cell, 4.0f);
        }
    }

    if (const auto* clip = getClip())
        for (const auto& note : clip->notes)
            if (const auto bounds = getBounds (note, rows).toFloat(); ! bounds.isEmpty())
            {
                const bool playing = hand >= 0.0 && note.start * 4.0 - bar * steps <= hand && (note.start + note.length) * 4.0 - bar * steps > hand;
                g.setColour (tint.withAlpha (0.35f + 0.6f * getLoudness (note)));
                g.fillRoundedRectangle (bounds, 5.0f);
                g.setColour (playing ? juce::Colours::white : tint.brighter (0.3f));
                g.drawRoundedRectangle (bounds.reduced (0.7f), 5.0f, playing ? 2.0f : 1.2f);
                g.setColour (Colours::lane.withAlpha (0.8f));

                for (int hit = 1; hit < note.rolls; ++hit)
                    g.fillRect (bounds.getX() + bounds.getWidth() * (float) hit / (float) note.rolls, bounds.getY() + 3.0f, 1.0f, bounds.getHeight() - 6.0f);
            }
}

void ScaleGrid::mouseDown (const juce::MouseEvent& e)
{
    session.finishGesture();
    drag = Drag::none;
    moved = false;

    if (getTrack() == nullptr || session.isRecording())
        return;

    if (onTouched)
        onTouched();

    const auto rows = getRows();
    const int row = juce::jlimit (0, (int) rows.size() - 1, e.y * (int) rows.size() / juce::jmax (1, getHeight())), pitch = rows[(size_t) row];

    if (e.x < nameWidth)
    {
        playNote (pitch, 0.8f);
        repaint();
        return;
    }

    if (const auto* note = findNoteAt (e.getPosition()))
    {
        if (e.mods.isPopupMenu())
        {
            showStepMenu (note->pitch, ::toStep (*note));
            return;
        }

        dragOriginal = *note;
        dragNote = note->id;
        const auto bounds = getBounds (*note, rows);
        drag = e.x > bounds.getRight() - juce::jmin (12, bounds.getWidth() / 3) ? Drag::resize : Drag::move;
        dragStart = toStep (e.x);
        return;
    }

    if (e.mods.isPopupMenu())
        return;

    const int step = juce::jlimit (0, getNumSteps() - 1, (int) toStep (e.x));
    editClip ([&] (Song& song, NoteClip& clip)
    {
        Note note;
        note.id = dragNote = song.nextID++;
        note.start = (bar * getNumSteps() + step) * 0.25;
        note.length = juce::jmin (lastLength, clip.patternLength - note.start);
        note.pitch = pitch;
        clip.notes.push_back (note);
        dragOriginal = note;
    });
    drag = Drag::add;
    dragStart = toStep (e.x);

    if (! engine.isPlaying())
        playNote (pitch, 0.8f);
}

void ScaleGrid::changeDragged (const std::function<void (Note&)>& change)
{
    editClip ([&] (Song&, NoteClip& clip)
    {
        for (auto& note : clip.notes)
            if (note.id == dragNote)
                change (note);
    });
}

void ScaleGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Drag::none || (! moved && e.getDistanceFromDragStart() < 4))
        return;

    moved = true;
    const double end = getPatternLength();

    if (drag == Drag::move)
    {
        const auto rows = getRows();
        const int row = juce::jlimit (0, (int) rows.size() - 1, e.y * (int) rows.size() / juce::jmax (1, getHeight())), pitch = rows[(size_t) row];
        const double steps = std::round (toStep (e.x) - dragStart);
        const bool newPitch = getClip() != nullptr && std::any_of (getClip()->notes.begin(), getClip()->notes.end(), [&] (const auto& n) { return n.id == dragNote && n.pitch != pitch; });
        changeDragged ([&] (Note& note)
        {
            note.pitch = pitch;
            note.start = juce::jlimit (0.0, juce::jmax (0.0, end - 0.25), dragOriginal.start + steps * 0.25);
        });

        if (newPitch && ! engine.isPlaying())
            playNote (pitch, 0.8f);

        return;
    }

    const double stop = (bar * getNumSteps() + std::ceil (toStep (e.x))) * 0.25;
    changeDragged ([&] (Note& note) { note.length = juce::jlimit (0.25, juce::jmax (0.25, end - note.start), stop - note.start); });
}

void ScaleGrid::mouseUp (const juce::MouseEvent& e)
{
    // A click without moving takes a note away again.
    if (! moved && (drag == Drag::move || drag == Drag::resize))
        editClip ([&] (Song&, NoteClip& clip) { std::erase_if (clip.notes, [&] (const auto& n) { return n.id == dragNote; }); });
    else if (moved && drag != Drag::move && getClip() != nullptr)
        for (const auto& note : getClip()->notes)
            if (note.id == dragNote)
                lastLength = note.length;

    drag = Drag::none;
    NoteGrid::mouseUp (e);
    repaint();
}

void ScaleGrid::mouseMove (const juce::MouseEvent& e)
{
    const auto* note = findNoteAt (e.getPosition());
    const auto bounds = note != nullptr ? getBounds (*note, getRows()) : juce::Rectangle<int>();
    setMouseCursor (note != nullptr && e.x > bounds.getRight() - juce::jmin (12, bounds.getWidth() / 3) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void ScaleGrid::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    const auto all = getAllPitches();
    const auto rows = getRows();

    if (all.empty() || rows.empty() || juce::approximatelyEqual (wheel.deltaY, 0.0f))
        return;

    const auto at = std::lower_bound (all.begin(), all.end(), rows.back()) - all.begin() + (wheel.deltaY > 0.0f ? 1 : -1);
    lowest = all[(size_t) juce::jlimit ((std::ptrdiff_t) 0, (std::ptrdiff_t) (all.size() - rows.size()), at)];
    repaint();
}

//==============================================================================
BeatStage::BeatStage (Session& s, PlaybackEngine& e)  : session (s), engine (e), steps (s, e), notes (s, e)
{
    setUpSide (drums, steps);
    setUpSide (melody, notes);
    steps.onTouched = [this] { if (onSelect && drums.trackID != selectedTrack) onSelect (drums.trackID, drums.clipID); };
    notes.onTouched = [this] { if (onSelect && melody.trackID != selectedTrack) onSelect (melody.trackID, melody.clipID); };
    steps.onSound = notes.onSound = [this] (juce::int64 id) { if (onSound) onSound (id); };
    steps.onPitchTouched = [this] (int pitch) { refreshPad(); if (onPadTouched) onPadTouched (pitch); };
    setUpPadValue (padVolume, "Pegel", " dB", &Pad::volume, -60.0, 12.0);
    setUpPadValue (padTune, utf8 ("Tonhöhe"), " HT", &Pad::tune, -24.0, 24.0);
    padVolume.setSkewFactorFromMidPoint (-6.0);
    padVolume.setTooltip (utf8 ("Pegel des ausgewählten Sounds. Doppelklick setzt zurück"));
    padTune.setTooltip (utf8 ("Tonhöhe des ausgewählten Sounds in Halbtönen. Doppelklick setzt zurück"));

    for (int i = 0; i < 12; ++i)
        scaleRoot.addItem (getNoteName (i).upToFirstOccurrenceOf ("-", false, false), i + 1);

    for (int i = 0; i < (int) NoteTools::getScales().size(); ++i)
        scale.addItem (utf8 (NoteTools::getScales()[(size_t) i].name), i + 1);

    scaleRoot.setTooltip ("Grundton");
    scale.setTooltip (utf8 ("Tonart des Projekts. Das Raster zeigt nur ihre Töne"));
    scaleRoot.onChange = scale.onChange = [this]
    {
        session.edit ([this] (Song& song)
        {
            song.scaleRoot = juce::jmax (0, scaleRoot.getSelectedId() - 1);
            song.scale = juce::jmax (0, scale.getSelectedId() - 1);
        }, "scale");
    };

    Stage::setUp (lower, "Okt. -", "Eine Oktave tiefer anzeigen (Mausrad: tonweise)", [this] { notes.moveOctave (-1); });
    Stage::setUp (higher, "Okt. +", utf8 ("Eine Oktave höher anzeigen (Mausrad: tonweise)"), [this] { notes.moveOctave (1); });
    Stage::setUp (addDrums, "+ Drums", utf8 ("Drum-Spur hinzufügen"), [this] { if (onAddDrums) onAddDrums (addDrums); });
    Stage::setUp (addMelody, "+ Instrument", utf8 ("Synth, Sampler oder Plugin hinzufügen"), [this] { if (onAddMelody) onAddMelody (addMelody); });
    const auto edit = [this] (Side& side) { if (onSelect) onSelect (side.trackID, side.clipID); if (onEditor) onEditor(); };
    Stage::setUp (editDrums, "Editor", "Sounds, Step-Sequencer und Swing der Drum-Spur", [this, edit] { edit (drums); });
    Stage::setUp (editMelody, "Editor", "Klang, Piano Roll, Akkorde und Arpeggio der Spur", [this, edit] { edit (melody); });

    for (auto* component : std::initializer_list<juce::Component*> { &steps, &notes, &scaleRoot, &scale, &lower, &higher, &addDrums, &addMelody, &editDrums, &editMelody })
        addAndMakeVisible (component);

    for (auto* component : std::initializer_list<juce::Component*> { &scaleRoot, &scale })
        component->setWantsKeyboardFocus (false);

    session.addChangeListener (this);
    refresh();
}

BeatStage::~BeatStage()     { session.removeChangeListener (this); }

void BeatStage::setUpPadValue (juce::Slider& slider, const juce::String& name, const char* unit, float Pad::* member, double low, double high)
{
    slider.setSliderStyle (juce::Slider::LinearBar);
    slider.setRange (low, high, 0.1);
    slider.setColour (juce::Slider::trackColourId, Colours::clip);
    slider.textFromValueFunction = [name, unit, low, isVolume = member == &Pad::volume] (double v)
    {
        return name + " " + (isVolume && v <= low + 0.05 ? juce::String ("aus") : juce::String (v, 1).replaceCharacter ('.', ',') + unit);
    };
    slider.setDoubleClickReturnValue (true, 0.0);
    slider.setTextBoxIsEditable (false);
    slider.setScrollWheelEnabled (false);
    slider.setWantsKeyboardFocus (false);
    slider.onDragStart = slider.onDragEnd = [this] { session.finishGesture(); };
    slider.onValueChange = [this, &slider, name, member]
    {
        const int pad = steps.getSelectedPad();
        session.edit ([&] (Song& song)
        {
            if (auto* track = song.findTrack (drums.trackID); track != nullptr && juce::isPositiveAndBelow (pad, (int) track->instrument.pads.size()))
                track->instrument.pads[(size_t) pad].*member = (float) slider.getValue();
        }, "pad" + name + juce::String (drums.trackID) + "/" + juce::String (pad));
    };
    addAndMakeVisible (slider);
}

void BeatStage::refreshPad()
{
    const auto* track = session.getSong().findTrack (drums.trackID);
    const int pad = steps.getSelectedPad();
    const bool exists = track != nullptr && juce::isPositiveAndBelow (pad, (int) track->instrument.pads.size());

    for (auto* slider : { &padVolume, &padTune })
    {
        slider->setVisible (exists);
        slider->setEnabled (! session.isRecording());
    }

    if (exists)
    {
        padVolume.setValue (track->instrument.pads[(size_t) pad].volume, juce::dontSendNotification);
        padTune.setValue (track->instrument.pads[(size_t) pad].tune, juce::dontSendNotification);
        padVolume.updateText();
        padTune.updateText();
    }
}

bool BeatStage::belongs (const Track& track, bool isDrums) const
{
    return track.isInstrument() && (track.instrument.type == Instrument::Type::drums) == isDrums;
}

void BeatStage::setUpSide (Side& side, NoteGrid& grid)
{
    grid.createClip = [this, &side]
    {
        side.clipID = Stage::addPattern (session, side.trackID, session.getSong().toBeats (juce::jmax (0.0, engine.getPositionSeconds())));

        if (onSelect)
            onSelect (side.trackID, side.clipID);

        return side.clipID;
    };

    for (int i = 0; i < 5; ++i)
        side.length.addItem (juce::String (1 << i) + (i == 0 ? " Takt" : " Takte"), 1 << i);

    side.length.setTooltip (utf8 ("Pattern-Länge. Beim Verlängern wird der Inhalt wiederholt."));
    side.length.setWantsKeyboardFocus (false);
    side.length.onChange = [this, &side, &grid]
    {
        const int bars = side.length.getSelectedId();

        if (bars <= 0 || session.isRecording())
            return;

        if (side.clipID == 0)
            grid.createClip();

        setPatternLength (session, side.clipID, bars);
    };
    addAndMakeVisible (side.length);
    Stage::setUp (side.addBar, "+", utf8 ("Leeren Takt anhängen. Strg: Inhalt wiederholen"), [this, &side, &grid]
    {
        const int bars = side.numBars + 1;

        if (session.isRecording() || bars > maxPatternBars)
            return;

        if (side.clipID == 0)
            grid.createClip();

        session.finishGesture();
        setPatternLength (session, side.clipID, bars, juce::ModifierKeys::currentModifiers.isCtrlDown());
        side.bar = bars - 1;
        refresh();
    });
    addChildComponent (side.addBar);

    for (int number = 1; number <= Track::numVariants; ++number)
    {
        auto& button = side.variants[(size_t) number - 1];
        Stage::setUp (button, juce::String::charToString ((juce::juce_wchar) ('A' + number - 1)),
                      utf8 ("Pattern-Variante für diesen Clip. Eine unbenutzte beginnt als Kopie. Rechtsklick: Kopieren, Leeren, Lösen"), [this, &side, number] { useVariant (side, number); });
        button.onMenu = [this, &side, number] { showVariantMenu (side, number); };
        addAndMakeVisible (button);
    }
}

void BeatStage::useVariant (Side& side, int number)
{
    if (side.clipID != 0 && ! session.isRecording())
        session.edit ([&] (Song& song) { song.useVariant ({ side.clipID }, number); });
}

void BeatStage::showVariantMenu (Side& side, int number)
{
    const auto* track = session.getSong().findTrack (side.trackID);

    if (track == nullptr || side.clipID == 0 || session.isRecording())
        return;

    const auto getName = [] (int n) { return juce::String::charToString ((juce::juce_wchar) ('A' + n - 1)); };
    const bool used = track->variants[(size_t) number - 1].used;
    juce::PopupMenu menu, sources;

    for (int other = 1; other <= Track::numVariants; ++other)
        if (other != number)
            sources.addItem (getName (other), track->variants[(size_t) other - 1].used, false, [this, id = side.trackID, other, number]
            {
                session.edit ([=] (Song& song) { song.copyVariant (id, other, number); });
            });

    menu.addSectionHeader ("Variante " + getName (number));
    menu.addSubMenu ("Inhalt kopieren von", sources);
    menu.addItem ("Leeren", used, false, [this, id = side.trackID, number]
    {
        session.edit ([=] (Song& song) { song.clearVariant (id, number); });
    });
    menu.addItem (utf8 ("Löschen, Clips behalten ihre Noten"), used, false, [this, id = side.trackID, number]
    {
        session.edit ([=] (Song& song) { song.removeVariant (id, number); });
    });
    menu.addSeparator();
    const auto isFree = std::none_of (track->noteClips.begin(), track->noteClips.end(), [&] (const auto& c) { return c.id == side.clipID && c.variant != 0; });
    menu.addItem (utf8 ("Diesen Clip von der Variante lösen"), ! isFree, false, [this, id = side.clipID]
    {
        session.edit ([=] (Song& song) { song.freeVariant ({ id }); });
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (side.variants[(size_t) number - 1]));
}

void BeatStage::setSelected (juce::int64 trackID, juce::int64 clipID)
{
    selectedTrack = trackID;
    selectedClip = clipID;
    refresh();
}

void BeatStage::refresh()
{
    const auto& song = session.getSong();
    std::vector<juce::int64> ids;

    for (const bool isDrums : { true, false })
    {
        for (const auto& track : song.tracks)
            if (belongs (track, isDrums))
                ids.push_back (track.id);

        if (isDrums)
            numDrumTracks = ids.size();
    }

    refreshSide (drums, steps, true);
    refreshSide (melody, notes, false);
    refreshPad();

    if (ids != voiceIDs)
    {
        voiceIDs = ids;
        voices.clear();

        for (const auto id : ids)
        {
            auto& button = *voices.emplace_back (std::make_unique<juce::TextButton>());
            Stage::setUp (button, {}, utf8 ("Klick wählt die Spur, ein weiterer Klick ihr Instrument"), [this, id, &button]
            {
                const bool wasShown = id == drums.trackID || id == melody.trackID;

                if (onSelect && selectedTrack != id)
                    onSelect (id, 0);

                if (wasShown && onInstrument)
                    onInstrument (id, button);
            });
            button.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
            button.setColour (juce::TextButton::textColourOnId, Colours::onAccent);
            addAndMakeVisible (button);
        }

        resized();
    }

    for (size_t i = 0; i < voices.size(); ++i)
    {
        const bool shown = ids[i] == drums.trackID || ids[i] == melody.trackID;
        voices[i]->setButtonText (song.findTrack (ids[i])->name + (shown ? " " + juce::String::charToString ((juce::juce_wchar) 0x25be) : juce::String()));
        voices[i]->setToggleState (shown, juce::dontSendNotification);
    }

    scaleRoot.setSelectedId (song.scaleRoot + 1, juce::dontSendNotification);
    scale.setSelectedId (song.scale + 1, juce::dontSendNotification);
    scaleRoot.setEnabled (song.scale > 0);
    const bool idle = ! session.isRecording();

    for (auto* component : std::initializer_list<juce::Component*> { &addDrums, &addMelody, &drums.length, &melody.length, &drums.addBar, &melody.addBar })
        component->setEnabled (idle);

    repaint();
}

void BeatStage::refreshSide (Side& side, NoteGrid& grid, bool isDrums)
{
    const auto& song = session.getSong();
    const auto* track = song.findTrack (selectedTrack);

    if (track == nullptr || ! belongs (*track, isDrums))
        track = song.findTrack (side.trackID);

    if (track == nullptr || ! belongs (*track, isDrums))
    {
        track = nullptr;

        for (const auto& t : song.tracks)
            if (track == nullptr && belongs (t, isDrums))
                track = &t;
    }

    side.trackID = track != nullptr ? track->id : 0;
    side.clipID = track != nullptr ? Stage::findPattern (*track, selectedClip, song.toBeats (juce::jmax (0.0, engine.getPositionSeconds()))) : 0;
    const NoteClip* clip = nullptr;

    if (track != nullptr)
        for (const auto& c : track->noteClips)
            if (c.id == side.clipID)
                clip = &c;

    const double length = (clip != nullptr ? clip->patternLength : (double) song.beatsPerBar) / song.beatsPerBar;
    const int numBars = juce::jlimit (1, maxPatternBars, (int) std::ceil (length - 1.0e-6));
    side.length.setTextWhenNothingSelected (juce::String (length, 2).replaceCharacter ('.', ',') + " Takte");
    side.length.setSelectedId (juce::approximatelyEqual (length, std::round (length)) && juce::isPowerOfTwo ((int) length) && length <= 16.0 ? (int) length : 0, juce::dontSendNotification);

    if (std::exchange (side.numBars, numBars) != numBars || (int) side.bars.size() != (numBars > 1 ? numBars : 0))
    {
        side.bars.clear();

        for (int bar = 0; numBars > 1 && bar < numBars; ++bar)
        {
            auto& button = *side.bars.emplace_back (std::make_unique<juce::TextButton>());
            Stage::setUp (button, juce::String (bar + 1), "Takt " + juce::String (bar + 1) + " im Pattern", [this, &side, bar] { showBar (side, bar); });
            addAndMakeVisible (button);
        }

        layOutBars (side, side.barArea);
    }

    for (size_t i = 0; i < side.variants.size(); ++i)
    {
        auto& button = side.variants[i];
        button.setVisible (track != nullptr);
        button.setEnabled (clip != nullptr && ! session.isRecording());
        button.setToggleState (clip != nullptr && clip->variant == (int) i + 1, juce::dontSendNotification);
        button.setColour (juce::TextButton::textColourOffId, track != nullptr && track->variants[i].used ? Colours::text : Colours::dim.withAlpha (0.6f));
        button.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
        button.setColour (juce::TextButton::textColourOnId, Colours::onAccent);
    }

    grid.setVisible (track != nullptr);
    side.length.setVisible (track != nullptr);
    side.addBar.setVisible (track != nullptr);
    grid.setTarget (side.trackID, side.clipID);
    showBar (side, juce::jmin (side.bar, numBars - 1));

    if (isDrums)
        editDrums.setVisible (track != nullptr);
    else
        for (auto* component : std::initializer_list<juce::Component*> { &editMelody, &scaleRoot, &scale, &lower, &higher })
            component->setVisible (track != nullptr);
}

void BeatStage::showBar (Side& side, int bar)
{
    side.bar = bar;

    for (int i = 0; i < (int) side.bars.size(); ++i)
        side.bars[(size_t) i]->setToggleState (i == bar, juce::dontSendNotification);

    if (&side == &drums)
        steps.setBar (bar);
    else
        notes.setBar (bar);

    layOutBars (side, side.barArea);
}

void BeatStage::update()
{
    if (! isMouseButtonDownAnywhere())
    {
        const auto& song = session.getSong();
        const double beat = song.toBeats (juce::jmax (0.0, engine.getPositionSeconds()));

        for (auto* side : { &drums, &melody })
            if (const auto* track = song.findTrack (side->trackID))
            {
                // While playing, the pattern at the playhead comes up. The chosen one stays otherwise.
                const auto wanted = Stage::findPattern (*track, engine.isPlaying() ? 0 : selectedClip, beat);

                if (wanted != side->clipID)
                {
                    if (engine.isPlaying())
                        selectedClip = 0;

                    refresh();
                    break;
                }

                if (engine.isPlaying() && side->numBars > 1)
                    for (const auto& clip : track->noteClips)
                        if (clip.id == side->clipID)
                            if (const double at = getPatternBeat (song, &clip, engine.getPositionSeconds()); at >= 0.0)
                                if (const int bar = juce::jmin (side->numBars - 1, (int) (at / song.beatsPerBar)); bar != side->bar)
                                    showBar (*side, bar);
            }
    }

    steps.update();
    notes.update();
}

void BeatStage::paint (juce::Graphics& g)
{
    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (16.0f));

    for (const auto& [grid, side, text] : { std::tuple<juce::Component*, Side*, const char*> { &steps, &drums, "Keine Drum-Spur" }, { &notes, &melody, "Kein Instrument" } })
        if (side->trackID == 0)
            g.drawText (text, grid->getBounds(), juce::Justification::centred);
}

void BeatStage::layOutBars (Side& side, juce::Rectangle<int> area)
{
    side.barArea = area;
    constexpr int gap = 3, smallest = 24;
    const int count = (int) side.bars.size(), room = area.getWidth() - 28 - gap;
    const int shown = juce::jlimit (0, count, room / (smallest + gap));

    // Of a long pattern only those around the current bar
    const int first = juce::jlimit (0, juce::jmax (0, count - shown), side.bar - shown / 2);
    const int width = shown > 0 ? juce::jmin (32, room / shown - gap) : 0;

    for (int i = 0; i < count; ++i)
    {
        auto& button = *side.bars[(size_t) i];
        button.setVisible (i >= first && i < first + shown);

        if (button.isVisible())
        {
            button.setBounds (area.removeFromLeft (width));
            area.removeFromLeft (gap);
        }
    }

    side.addBar.setBounds (area.removeFromLeft (juce::jmin (28, area.getWidth())));
}

void BeatStage::paintOverChildren (juce::Graphics& g)
{
    g.setColour (isMouseOver() && divider.contains (getMouseXYRelative()) ? Colours::text : Colours::outline);
    g.fillRoundedRectangle (divider.withSizeKeepingCentre (3, 60).toFloat(), 1.5f);

    if (! dropArea.isEmpty())
    {
        g.setColour (Colours::text);
        g.drawRect (dropArea, 2);
    }
}

void BeatStage::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (divider.contains (e.getPosition()) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    repaint (divider);
}

void BeatStage::mouseDrag (const juce::MouseEvent& e)
{
    if (divider.contains (e.getMouseDownPosition()) || dragsDivider)
    {
        dragsDivider = true;
        setSplit ((double) e.x / juce::jmax (1, getWidth()));
    }
}

void BeatStage::mouseUp (const juce::MouseEvent&)
{
    if (std::exchange (dragsDivider, false) && onSplit)
        onSplit (split);
}

void BeatStage::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! divider.contains (e.getPosition()))
        return;

    setSplit (0.5);

    if (onSplit)
        onSplit (split);
}

void BeatStage::showDrop (juce::Point<int> point)
{
    juce::Rectangle<int> area;

    if (melody.trackID != 0 && notes.getBounds().contains (point))
        area = notes.getBounds();
    else if (drums.trackID != 0 && steps.getBounds().contains (point))
        area = steps.getAreaOf (point - steps.getPosition()) + steps.getPosition();

    if (std::exchange (dropArea, area) != area)
        repaint();
}

bool BeatStage::isInterestedInFileDrag (const juce::StringArray& files)
{
    return ! session.isRecording() && files.size() == 1 && SampleIndex::isSample (juce::File (files[0]));
}

void BeatStage::filesDropped (const juce::StringArray& files, int x, int y)
{
    showDrop ({ -1, -1 });
    const juce::Point<int> point (x, y);

    if (onFileDropped == nullptr || onSelect == nullptr)
        return;

    if (melody.trackID != 0 && notes.getBounds().contains (point))
    {
        const auto id = melody.trackID;
        onSelect (id, melody.clipID);
        onFileDropped (id, juce::File (files[0]));
    }
    else if (drums.trackID != 0 && steps.getBounds().contains (point))
    {
        if (const int pad = steps.getPadAt (point - steps.getPosition()); pad >= 0)
        {
            const auto id = drums.trackID;
            onSelect (id, drums.clipID);
            steps.selectPad (pad);
            refreshPad();

            if (onPadDropped)
                onPadDropped (id, pad, juce::File (files[0]));
        }
    }
}

bool BeatStage::isInterestedInDragSource (const SourceDetails& details)
{
    const auto* dragged = Browser::getDragged (details);
    return dragged != nullptr && ! session.isRecording() && (dragged->sound.has_value() || SampleIndex::isSample (dragged->file));
}

void BeatStage::itemDropped (const SourceDetails& details)
{
    const auto* dragged = Browser::getDragged (details);

    if (! dragged->sound.has_value())
    {
        filesDropped ({ dragged->file.getFullPathName() }, details.localPosition.x, details.localPosition.y);
        return;
    }

    showDrop ({ -1, -1 });
    const auto id = dragged->sound->instrument.type == Instrument::Type::drums ? drums.trackID : melody.trackID;

    if (onSoundDropped)
        onSoundDropped (id, *dragged->sound);
}

void BeatStage::resized()
{
    auto area = getLocalBounds().reduced (6, 0);
    auto drumSide = area.removeFromLeft (juce::roundToInt (area.getWidth() * split) - 12);
    divider = area.removeFromLeft (24);

    const auto placeVoices = [this] (juce::Rectangle<int> row, size_t from, size_t to, juce::TextButton& add, juce::TextButton& edit, Side& side)
    {
        edit.setBounds (row.removeFromRight (64));
        row.removeFromRight (12);

        for (auto button = side.variants.rbegin(); button != side.variants.rend(); ++button)
        {
            button->setBounds (row.removeFromRight (28));
            row.removeFromRight (2);
        }

        row.removeFromRight (10);
        const int addWidth = &add == &addDrums ? 74 : 104, count = (int) (to - from);
        const int width = juce::jlimit (30, 120, count > 0 ? (row.getWidth() - addWidth) / count - 5 : 120);

        for (size_t i = from; i < to; ++i)
        {
            voices[i]->setBounds (row.removeFromLeft (width));
            row.removeFromLeft (5);
        }

        add.setBounds (row.removeFromLeft (juce::jmin (addWidth, row.getWidth())));
    };

    placeVoices (drumSide.removeFromTop (30), 0, juce::jmin (numDrumTracks, voices.size()), addDrums, editDrums, drums);
    placeVoices (area.removeFromTop (30), juce::jmin (numDrumTracks, voices.size()), voices.size(), addMelody, editMelody, melody);
    drumSide.removeFromTop (8);
    area.removeFromTop (8);

    auto below = drumSide.removeFromBottom (28);
    drumSide.removeFromBottom (6);
    drums.length.setBounds (below.removeFromLeft (92));
    below.removeFromLeft (8);
    padTune.setBounds (below.removeFromRight (122));
    below.removeFromRight (4);
    padVolume.setBounds (below.removeFromRight (122));
    below.removeFromRight (8);
    layOutBars (drums, below);
    steps.setBounds (drumSide);

    below = area.removeFromBottom (28);
    area.removeFromBottom (6);
    melody.length.setBounds (below.removeFromLeft (92));
    below.removeFromLeft (8);
    higher.setBounds (below.removeFromRight (56));
    below.removeFromRight (4);
    lower.setBounds (below.removeFromRight (56));
    below.removeFromRight (12);
    scale.setBounds (below.removeFromRight (150));
    below.removeFromRight (4);
    scaleRoot.setBounds (below.removeFromRight (58));
    below.removeFromRight (8);
    layOutBars (melody, below);
    notes.setBounds (area);
}
