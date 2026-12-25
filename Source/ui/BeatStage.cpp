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
DrumCircle::DrumCircle (Session& s, PlaybackEngine& e)  : NoteGrid (s, e)     { setOpaque (true); }

int DrumCircle::getPad (int group) const
{
    const auto* track = getTrack();
    return track != nullptr ? track->instrument.getPadOrder()[(size_t) (group * 4 + front[(size_t) group])] : 0;
}

juce::String DrumCircle::getPadName (int pad) const
{
    const auto* track = getTrack();
    return track != nullptr && juce::isPositiveAndBelow (pad, (int) track->instrument.pads.size()) ? track->instrument.pads[(size_t) pad].name : juce::String();
}

void DrumCircle::targetChanged()
{
    // In front comes what the pattern uses most.
    front = {};

    if (const auto* clip = getClip(); clip != nullptr && getTrack() != nullptr)
    {
        const auto order = getTrack()->instrument.getPadOrder();

        for (int group = 0; group < 4; ++group)
        {
            int most = 0;

            for (int i = 0; i < 4; ++i)
                if (const auto count = (int) std::count_if (clip->notes.begin(), clip->notes.end(), [&] (const auto& n) { return n.pitch == Instrument::firstPadNote + order[(size_t) (group * 4 + i)]; }); count > most)
                {
                    most = count;
                    front[(size_t) group] = i;
                }
        }
    }
}

void DrumCircle::setBar (int newBar)
{
    if (std::exchange (bar, newBar) != newBar)
        repaint();
}

void DrumCircle::selectPad (int pad)
{
    if (const auto* track = getTrack())
    {
        const auto order = track->instrument.getPadOrder();
        const int slot = (int) (std::find (order.begin(), order.end(), pad) - order.begin());

        if (slot < Instrument::numPads && std::exchange (front[(size_t) (slot / 4)], slot % 4) != slot % 4)
            repaint();
    }
}

void DrumCircle::update()
{
    const double beat = getPatternBeat (session.getSong(), getClip(), engine.getPositionSeconds()) - bar * session.getSong().beatsPerBar;
    const double now = beat >= 0.0 && beat < session.getSong().beatsPerBar ? beat * 4.0 : -1.0;

    if (std::abs (std::exchange (hand, now) - now) > 1.0e-6)
        repaint();
}

float DrumCircle::getRadius() const             { return juce::jmin ((float) getWidth(), (float) getHeight()) * 0.5f - getRingWidth() * 0.5f - 2.0f; }
float DrumCircle::getRingWidth() const          { return juce::jmin ((float) getWidth(), (float) getHeight()) * 0.074f; }
float DrumCircle::getRingRadius (int group) const   { return getRadius() - (float) (group == 0 ? 3 : group == 1 ? 2 : group == 2 ? 0 : 1) * getRingWidth() * 1.16f; }   // hats outside, kicks inside

juce::Point<float> DrumCircle::getPoint (int group, double step) const
{
    return getLocalBounds().toFloat().getCentre().getPointOnCircumference (getRingRadius (group), (float) (step / getNumSteps() * juce::MathConstants<double>::twoPi));
}

DrumCircle::Place DrumCircle::getPlaceAt (juce::Point<float> point) const
{
    const auto centre = getLocalBounds().toFloat().getCentre();
    const float distance = centre.getDistanceFrom (point);

    for (int group = 0; group < 4; ++group)
        if (std::abs (distance - getRingRadius (group)) <= getRingWidth() * 0.58f)
        {
            const double turn = centre.getAngleToPoint (point) / juce::MathConstants<double>::twoPi;
            const int steps = getNumSteps(), step = juce::roundToInt ((turn < 0.0 ? turn + 1.0 : turn) * steps) % steps;
            return { group, step };
        }

    return {};
}

juce::Rectangle<int> DrumCircle::getCorner (int group) const
{
    const auto area = getLocalBounds();
    const int width = juce::jmin (140, juce::jmax (92, (int) ((float) area.getWidth() * 0.27f))), height = 46;
    // hats and the rest on top, kicks and snares below
    const bool left = group == 2 || group == 0, top = group >= 2;
    return { left ? 0 : area.getWidth() - width, top ? 0 : area.getHeight() - height, width, height };
}

const Note* DrumCircle::findNote (int pitch, int step) const
{
    if (const auto* clip = getClip())
        for (const auto& note : clip->notes)
            if (note.pitch == pitch && toStep (note) == step)
                return &note;

    return nullptr;
}

void DrumCircle::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    const auto* track = getTrack();

    if (track == nullptr)
        return;

    const auto bounds = getLocalBounds().toFloat();
    const auto centre = bounds.getCentre();
    const int steps = getNumSteps(), firstStep = bar * steps, now = hand >= 0.0 ? (int) hand : -1;
    const auto order = track->instrument.getPadOrder();
    const auto* clip = getClip();

    for (int group = 0; group < 4; ++group)
    {
        const float radius = getRingRadius (group), width = getRingWidth();
        g.setColour (group % 2 == 0 ? Colours::panel : Colours::panel.brighter (0.04f));
        g.drawEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre), width);
        const auto colour = getPadColour (group * 4);
        const int pitch = Instrument::firstPadNote + getPad (group);

        for (int step = 0; step < steps; ++step)
        {
            const auto point = getPoint (group, step);
            const auto dot = [&] (float size) { return juce::Rectangle<float> (size, size).withCentre (point); };
            const Note* note = findNote (pitch, firstStep + step);
            const bool isHovered = hovered == Place { group, step };

            // Others of the group lie underneath
            for (int i = 0; note == nullptr && i < 4; ++i)
                if (const int other = Instrument::firstPadNote + order[(size_t) (group * 4 + i)]; other != pitch && findNote (other, firstStep + step) != nullptr)
                {
                    g.setColour (colour.withAlpha (0.4f));
                    g.fillEllipse (dot (width * 0.42f));
                    break;
                }

            if (note == nullptr)
            {
                g.setColour (isHovered ? Colours::text : step % 4 == 0 ? Colours::dim : Colours::outline.withAlpha (0.8f));
                g.drawEllipse (dot (width * (isHovered ? 0.62f : 0.46f)), step % 4 == 0 ? 1.5f : 1.0f);
                continue;
            }

            const float size = width * (0.5f + 0.42f * juce::jlimit (0.0f, 1.0f, note->velocity));
            g.setColour (colour.withAlpha (0.35f + 0.6f * getLoudness (*note)));
            g.fillEllipse (dot (size));
            g.setColour (step == now ? juce::Colours::white : isHovered ? Colours::text : colour.brighter (0.25f));
            g.drawEllipse (dot (size), step == now ? 2.5f : 1.3f);

            if (note->rolls > 1)
            {
                g.setColour (Colours::text);
                g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
                g.drawText (juce::String (note->rolls), dot (width), juce::Justification::centred, false);
            }
        }
    }

    if (hand >= 0.0)
    {
        const float angle = (float) (hand / steps * juce::MathConstants<double>::twoPi);
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.drawLine ({ centre.getPointOnCircumference (getRingRadius (0) - getRingWidth() * 0.6f, angle), centre.getPointOnCircumference (getRadius() + getRingWidth() * 0.5f, angle) }, 1.8f);
    }

    // In the middle: where the hand is, or what is under the mouse
    const float inner = getRingRadius (0) - getRingWidth() * 0.8f;
    const auto middle = juce::Rectangle<float> (inner * 1.5f, inner * 1.1f).withCentre (centre);
    const int shownStep = now >= 0 ? now : hovered.step >= 0 ? hovered.step : 0;
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (juce::jmin (32.0f, inner * 0.55f), juce::Font::bold));
    g.drawText (juce::String (shownStep / 4 + 1) + "." + juce::String (shownStep % 4 + 1), middle.withTrimmedBottom (middle.getHeight() * 0.4f), juce::Justification::centred, false);
    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (juce::jmin (15.0f, inner * 0.28f)));
    g.drawFittedText (hovered.group >= 0 ? getPadName (getPad (hovered.group)) : clip == nullptr ? juce::String ("Leeres Pattern") : juce::String(),
                      middle.withTrimmedTop (middle.getHeight() * 0.58f).toNearestInt(), juce::Justification::centredTop, 2, 0.8f);

    for (int group = 0; group < 4; ++group)
    {
        const auto corner = getCorner (group);
        const bool left = corner.getX() == 0, sounding = soundingPitch == Instrument::firstPadNote + getPad (group);
        auto area = corner;
        g.setColour (getPadColour (group * 4).withAlpha (sounding ? 1.0f : 0.8f));
        g.fillRect (left ? area.removeFromLeft (4) : area.removeFromRight (4));
        area.reduce (8, 2);
        g.setColour (hovered.group == group ? juce::Colours::white : Colours::text);
        g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
        g.drawText (getPadName (getPad (group)), area.removeFromTop (22), left ? juce::Justification::centredLeft : juce::Justification::centredRight, true);
        int others = 0;

        for (int i = 0; clip != nullptr && i < 4; ++i)
            if (const int pad = order[(size_t) (group * 4 + i)]; pad != getPad (group))
                others += std::any_of (clip->notes.begin(), clip->notes.end(), [pad] (const auto& n) { return n.pitch == Instrument::firstPadNote + pad; }) ? 1 : 0;

        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (others > 0 ? "+ " + juce::String (others) + (others == 1 ? " weiterer Sound" : " weitere Sounds") : juce::String ("Sound wechseln"), area, left ? juce::Justification::centredLeft : juce::Justification::centredRight, true);
    }
}

void DrumCircle::add (Place place)
{
    const int pitch = Instrument::firstPadNote + getPad (place.group), step = bar * getNumSteps() + place.step;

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

void DrumCircle::showPadMenu (int group)
{
    const auto* track = getTrack();
    juce::PopupMenu menu;
    const auto order = track->instrument.getPadOrder();
    const auto* clip = getClip();

    for (int i = 0; i < 4; ++i)
    {
        const int pad = order[(size_t) (group * 4 + i)];
        const bool used = clip != nullptr && std::any_of (clip->notes.begin(), clip->notes.end(), [pad] (const auto& n) { return n.pitch == Instrument::firstPadNote + pad; });
        menu.addItem (getPadName (pad) + (used ? " (im Pattern)" : ""), true, front[(size_t) group] == i, [this, group, i, pad]
        {
            front[(size_t) group] = i;

            if (onPitchTouched)
                onPitchTouched (Instrument::firstPadNote + pad);

            repaint();
        });
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (getCorner (group))).withDeletionCheck (*this));
}

void DrumCircle::mouseDown (const juce::MouseEvent& e)
{
    session.finishGesture();
    pressed = lastPainted = {};
    adding = changing = false;

    if (getTrack() == nullptr || session.isRecording())
        return;

    if (onTouched)
        onTouched();

    for (int group = 0; group < 4; ++group)
        if (getCorner (group).contains (e.getPosition()) && getPlaceAt (e.position).group < 0)
        {
            playNote (Instrument::firstPadNote + getPad (group), 0.8f);
            showPadMenu (group);
            return;
        }

    pressed = getPlaceAt (e.position);

    if (pressed.group < 0)
        return;

    const int pitch = Instrument::firstPadNote + getPad (pressed.group), step = bar * getNumSteps() + pressed.step;
    const auto* note = findNote (pitch, step);

    if (onPitchTouched)
        onPitchTouched (pitch);

    if (e.mods.isPopupMenu())
    {
        if (note != nullptr)
            showStepMenu (pitch, step);

        pressed = {};
        return;
    }

    if (note != nullptr)
    {
        velocityBefore = note->velocity;
        return;
    }

    adding = true;
    lastPainted = pressed;
    add (pressed);

    if (! engine.isPlaying())
        playNote (pitch, 0.8f);
}

void DrumCircle::mouseDrag (const juce::MouseEvent& e)
{
    if (pressed.group < 0)
        return;

    if (adding)
    {
        // Along the ring, whatever the distance from the middle
        const double turn = getLocalBounds().toFloat().getCentre().getAngleToPoint (e.position) / juce::MathConstants<double>::twoPi;
        const Place place { pressed.group, juce::roundToInt ((turn < 0.0 ? turn + 1.0 : turn) * getNumSteps()) % getNumSteps() };

        if (! (place == std::exchange (lastPainted, place)))
            add (place);

        return;
    }

    if (std::abs (e.getDistanceFromDragStartY()) > 3)
        changing = true;

    if (changing)
        editClip ([&] (Song&, NoteClip& clip)
        {
            for (auto& note : clip.notes)
                if (note.pitch == Instrument::firstPadNote + getPad (pressed.group) && toStep (note) == bar * getNumSteps() + pressed.step)
                    note.velocity = juce::jlimit (0.05f, 1.0f, velocityBefore - (float) e.getDistanceFromDragStartY() / 120.0f);
        });
}

void DrumCircle::mouseUp (const juce::MouseEvent& e)
{
    if (pressed.group >= 0 && ! adding && ! changing && getPlaceAt (e.position) == pressed)
        editClip ([&] (Song&, NoteClip& clip)
        {
            std::erase_if (clip.notes, [&] (const auto& n) { return n.pitch == Instrument::firstPadNote + getPad (pressed.group) && toStep (n) == bar * getNumSteps() + pressed.step; });
        });

    pressed = {};
    NoteGrid::mouseUp (e);
    repaint();
}

void DrumCircle::mouseMove (const juce::MouseEvent& e)
{
    if (const auto place = getPlaceAt (e.position); ! (place == std::exchange (hovered, place)))
        repaint();
}

void DrumCircle::mouseExit (const juce::MouseEvent&)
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
BeatStage::BeatStage (Session& s, PlaybackEngine& e)  : session (s), engine (e), circle (s, e), notes (s, e)
{
    setUpSide (drums, circle);
    setUpSide (melody, notes);
    circle.onTouched = [this] { if (onSelect && drums.trackID != selectedTrack) onSelect (drums.trackID, drums.clipID); };
    notes.onTouched = [this] { if (onSelect && melody.trackID != selectedTrack) onSelect (melody.trackID, melody.clipID); };
    circle.onPitchTouched = [this] (int pitch) { if (onPadTouched) onPadTouched (pitch); };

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

    for (auto* component : std::initializer_list<juce::Component*> { &circle, &notes, &scaleRoot, &scale, &lower, &higher, &addDrums, &addMelody, &editDrums, &editMelody })
        addAndMakeVisible (component);

    for (auto* component : std::initializer_list<juce::Component*> { &scaleRoot, &scale })
        component->setWantsKeyboardFocus (false);

    session.addChangeListener (this);
    refresh();
}

BeatStage::~BeatStage()     { session.removeChangeListener (this); }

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

    for (int i = 0; i < 4; ++i)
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

    refreshSide (drums, circle, true);
    refreshSide (melody, notes, false);

    if (ids != voiceIDs)
    {
        voiceIDs = ids;
        voices.clear();

        for (const auto id : ids)
        {
            auto& button = *voices.emplace_back (std::make_unique<juce::TextButton>());
            Stage::setUp (button, {}, {}, [this, id] { if (onSelect) onSelect (id, 0); });
            button.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
            button.setColour (juce::TextButton::textColourOnId, Colours::onAccent);
            addAndMakeVisible (button);
        }

        resized();
    }

    for (size_t i = 0; i < voices.size(); ++i)
    {
        voices[i]->setButtonText (song.findTrack (ids[i])->name);
        voices[i]->setToggleState (ids[i] == drums.trackID || ids[i] == melody.trackID, juce::dontSendNotification);
    }

    scaleRoot.setSelectedId (song.scaleRoot + 1, juce::dontSendNotification);
    scale.setSelectedId (song.scale + 1, juce::dontSendNotification);
    scaleRoot.setEnabled (song.scale > 0);
    const bool idle = ! session.isRecording();

    for (auto* component : std::initializer_list<juce::Component*> { &addDrums, &addMelody, &drums.length, &melody.length })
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
    const int numBars = juce::jlimit (1, 16, (int) std::ceil (length - 1.0e-6));
    side.length.setTextWhenNothingSelected (juce::String (length, 2).replaceCharacter ('.', ',') + " Takte");
    side.length.setSelectedId (juce::approximatelyEqual (length, std::round (length)) && juce::isPowerOfTwo ((int) length) && length <= 8.0 ? (int) length : 0, juce::dontSendNotification);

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

    grid.setVisible (track != nullptr);
    side.length.setVisible (track != nullptr);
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
        circle.setBar (bar);
    else
        notes.setBar (bar);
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

    circle.update();
    notes.update();
}

void BeatStage::paint (juce::Graphics& g)
{
    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (16.0f));

    for (const auto& [grid, side, text] : { std::tuple<juce::Component*, Side*, const char*> { &circle, &drums, "Keine Drum-Spur" }, { &notes, &melody, "Kein Instrument" } })
        if (side->trackID == 0)
            g.drawText (text, grid->getBounds(), juce::Justification::centred);
}

void BeatStage::layOutBars (Side& side, juce::Rectangle<int> area)
{
    side.barArea = area;

    for (auto& button : side.bars)
    {
        button->setBounds (area.removeFromLeft (juce::jmin (32, side.barArea.getWidth() / juce::jmax (1, (int) side.bars.size()) - 3)));
        area.removeFromLeft (3);
    }
}

void BeatStage::resized()
{
    auto area = getLocalBounds().reduced (6, 0);
    const int left = juce::jlimit (330, juce::jmax (330, area.getWidth() * 44 / 100), area.getHeight() - 74 + 60);
    auto drumSide = area.removeFromLeft (left);
    area.removeFromLeft (30);

    const auto placeVoices = [this] (juce::Rectangle<int> row, size_t from, size_t to, juce::TextButton& add, juce::TextButton& edit)
    {
        edit.setBounds (row.removeFromRight (64));
        row.removeFromRight (5);
        const int addWidth = &add == &addDrums ? 74 : 104, count = (int) (to - from);
        const int width = juce::jlimit (30, 120, count > 0 ? (row.getWidth() - addWidth) / count - 5 : 120);

        for (size_t i = from; i < to; ++i)
        {
            voices[i]->setBounds (row.removeFromLeft (width));
            row.removeFromLeft (5);
        }

        add.setBounds (row.removeFromLeft (juce::jmin (addWidth, row.getWidth())));
    };

    placeVoices (drumSide.removeFromTop (30), 0, juce::jmin (numDrumTracks, voices.size()), addDrums, editDrums);
    placeVoices (area.removeFromTop (30), juce::jmin (numDrumTracks, voices.size()), voices.size(), addMelody, editMelody);
    drumSide.removeFromTop (8);
    area.removeFromTop (8);

    auto below = drumSide.removeFromBottom (28);
    drumSide.removeFromBottom (6);
    drums.length.setBounds (below.removeFromLeft (92));
    below.removeFromLeft (8);
    layOutBars (drums, below);
    circle.setBounds (drumSide);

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
