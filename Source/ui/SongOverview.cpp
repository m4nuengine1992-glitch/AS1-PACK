#include "SongOverview.h"

#include <algorithm>
#include <cmath>

juce::Colour Stage::getTint (const Track& track)
{
    if (track.colour > 0)
        return Colours::forTrack (track.colour);

    if (track.role != Track::Role::track)
        return track.role == Track::Role::group ? Colours::plum : track.role == Track::Role::effect ? Colours::slate : track.role == Track::Role::pads ? Colours::wine : Colours::outline;

    if (track.instrument.type == Instrument::Type::drums)
        return Colours::wine;

    if (! track.isInstrument())
        return Colours::smoke;

    const auto name = track.name.toLowerCase();
    return name.contains ("808") || name.contains ("bass") ? Colours::berry : Colours::violet;
}

void Stage::ArrowButton::paintButton (juce::Graphics& g, bool isOver, bool isDown)
{
    TextButton::paintButton (g, isOver, isDown);
    const auto area = getLocalBounds().toFloat().withSizeKeepingCentre (9.0f, 5.0f);
    juce::Path triangle;
    triangle.addTriangle (area.getTopLeft(), area.getTopRight(), { area.getCentreX(), area.getBottom() });
    g.setColour (findColour (getToggleState() ? textColourOnId : textColourOffId));
    g.fillPath (triangle);
}

juce::Colour Stage::getTint (const Song& song, const Section& section)
{
    static const std::array<juce::Colour, 6> tints { Colours::plum, Colours::wine, Colours::smoke, Colours::berry, Colours::slate, Colours::violet };
    juce::StringArray names;

    for (const auto& other : song.sections)
        names.addIfNotAlreadyThere (other.name.trim(), true);

    names.addIfNotAlreadyThere (section.name.trim(), true);
    return tints[(size_t) names.indexOf (section.name.trim(), true) % tints.size()];
}

void Stage::paintWave (juce::Graphics& g, juce::AudioThumbnail& thumbnail, const Clip& clip, juce::Rectangle<int> area, double pixelsPerSecond, double startSeconds)
{
    if (thumbnail.getTotalLength() <= 0.0)
        return;

    const auto toTime = [&] (int x) { return startSeconds + (x - area.getX()) / pixelsPerSecond; };
    const auto toX = [&] (double time) { return area.getX() + (int) std::floor ((time - startSeconds) * pixelsPerSecond); };
    const auto visible = area.getIntersection (g.getClipBounds());
    const int step = area.getHeight() >= 40 ? 4 : 2, first = juce::jmax (visible.getX(), toX (clip.start)), last = juce::jmin (visible.getRight(), toX (clip.end) + 1);
    const float middle = (float) area.getCentreY(), half = (float) area.getHeight() * 0.48f;
    juce::RectangleList<float> bars;

    for (int x = first - (first - area.getX()) % step; x < last; x += step)
    {
        const double from = juce::jmax (clip.start, toTime (x)), to = juce::jmin (clip.end, toTime (x + step));

        if (to <= from)
            continue;

        const auto range = std::minmax ({ clip.toFileTime (from), clip.toFileTime (to) });
        float low = 0.0f, high = 0.0f;
        thumbnail.getApproximateMinMax (range.first, juce::jmax (range.first + 0.0005, range.second), 0, low, high);
        const float loud = juce::jmin (1.0f, juce::jmax (-low, high) * clip.getGainAt ((from + to) * 0.5));
        const float height = juce::jmax (0.7f, loud * half);
        bars.addWithoutMerging ({ (float) x, middle - height, (float) step * 0.7f, height * 2.0f });
    }

    g.fillRectList (bars);
}

juce::int64 Stage::findPattern (const Track& track, juce::int64 chosenClip, double beat)
{
    juce::int64 found = 0;

    for (const auto& clip : track.noteClips)
    {
        if (clip.id == chosenClip)
            return clip.id;

        if (beat >= clip.start - 1.0e-6 && beat < clip.end)
            found = clip.id;
    }

    return found;
}

juce::int64 Stage::addPattern (Session& session, juce::int64 trackID, double beat)
{
    juce::int64 made = 0;
    session.edit ([&] (Song& song)
    {
        if (auto* track = song.findTrack (trackID))
        {
            const auto bar = song.getBar (juce::jmax (0.0, beat));
            double from = bar.start, to = bar.start + bar.length;

            for (const auto& section : song.sections)
                if (beat >= section.start && beat < section.end)
                {
                    from = section.start;
                    to = section.end;
                }

            auto& clip = song.addPattern (*track, from, to, beat);
            clip.patternLength = juce::jmin (clip.patternLength, (double) bar.length);
            made = clip.id;
        }
    });
    return made;
}

void Stage::setUp (juce::Button& button, const juce::String& text, const juce::String& tooltip, std::function<void()> action)
{
    button.setButtonText (text);
    button.setTooltip (tooltip);
    button.onClick = std::move (action);
    button.setWantsKeyboardFocus (false);
}

//=======================================================================}

SongOverview::SongOverview (Session& s, PlaybackEngine& e)  : session (s), engine (e)
{
    addAndMakeVisible (picture);
    session.addChangeListener (this);
}

SongOverview::~SongOverview()       { session.removeChangeListener (this); }

void SongOverview::changeListenerCallback (juce::ChangeBroadcaster*)    { picture.repaint(); }

std::vector<const Track*> SongOverview::getRows() const
{
    std::vector<const Track*> rows;
    const auto& song = session.getSong();

    for (const auto& track : song.tracks)
        if (! track.isBus() && ! song.isFolded (track))
            rows.push_back (&track);

    return rows;
}

int SongOverview::getIdealHeight() const        { return headHeight + gap + juce::jlimit (2, 9, (int) getRows().size()) * wantedRow; }

double SongOverview::getSongLength() const
{
    // Asked for every note while painting, so it is only worked out after a change.
    if (const auto count = session.getChangeCount(); knownLength <= 0.0 || knownCount != count)
    {
        knownLength = findSongLength();
        knownCount = count;
    }

    // A recording goes on beyond the end.
    return session.isRecording() ? juce::jmax (knownLength, engine.getPositionSeconds() * 1.1) : knownLength;
}

double SongOverview::findSongLength() const
{
    const auto& song = session.getSong();
    double length = juce::jmax (song.getLength(), song.toSeconds (song.getBarStart (8)));

    if (! song.sections.empty())
        length = juce::jmax (length, song.toSeconds (song.sections.back().end));

    return length;
}

int SongOverview::toX (double seconds) const
{
    return nameWidth + juce::roundToInt (juce::jlimit (-1.0, 2.0, seconds / getSongLength()) * (getWidth() - nameWidth));
}

double SongOverview::toTime (int x) const
{
    return juce::jlimit (0.0, 1.0, (x - nameWidth) / (double) juce::jmax (1, getWidth() - nameWidth)) * getSongLength();
}

juce::Rectangle<int> SongOverview::getRow (int index, int count) const
{
    const int top = headHeight + gap, height = juce::jmin (count * wantedRow, getHeight() - top);
    return juce::Rectangle<int>::leftTopRightBottom (0, top + height * index / count, getWidth(), top + height * (index + 1) / count);
}

void SongOverview::setSelectedTrack (juce::int64 trackID)
{
    if (std::exchange (selected, trackID) != trackID)
        picture.repaint();
}

void SongOverview::update()
{
    const auto& sections = session.getSong().sections;
    const double beat = session.getSong().toBeats (juce::jmax (0.0, engine.getPositionSeconds())) + 0.001;
    const auto found = std::find_if (sections.begin(), sections.end(), [beat] (const auto& s) { return beat >= s.start && beat < s.end; });

    if (const int lit = engine.isPlaying() || found == sections.end() ? -1 : (int) (found - sections.begin()); std::exchange (litSection, lit) != lit)
        picture.repaint();

    const int x = toX (engine.getPositionSeconds());

    if (session.isRecording())
        repaint();
    else if (x != playhead)
    {
        repaint (playhead - 2, 0, 5, getHeight());
        repaint (x - 2, 0, 5, getHeight());
    }

    playhead = x;
}

void SongOverview::resized()        { picture.setBounds (getLocalBounds()); }

void SongOverview::paintSong (juce::Graphics& g)
{
    const auto& song = session.getSong();
    const auto lanes = getLocalBounds().withTrimmedLeft (nameWidth);
    g.fillAll (Colours::panel);

    // The parts, and bar numbers where there are none
    const double position = juce::jmax (0.0, engine.getPositionSeconds());
    const int numBars = song.getBar (juce::jmax (0.0, song.toBeats (getSongLength()) - 0.01)).number + 1;
    const double perBar = lanes.getWidth() / (double) numBars;
    const int every = perBar >= 34.0 ? 1 : perBar * 4.0 >= 34.0 ? 4 : perBar * 8.0 >= 34.0 ? 8 : 16;

    for (int bar = 0; bar < numBars; bar += every)
    {
        const int x = toX (song.toSeconds (song.getBarStart (bar)));
        g.setColour (Colours::line);
        g.fillRect (x, 0, 1, getHeight());
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (juce::String (bar + 1), x + 5, 0, 40, headHeight, juce::Justification::centredLeft);
    }

    for (const auto& section : song.sections)
    {
        const auto block = juce::Rectangle<int>::leftTopRightBottom (toX (song.toSeconds (section.start)), 2, toX (song.toSeconds (section.end)) - gap, headHeight).toFloat();
        const bool current = position >= song.toSeconds (section.start) - 0.001 && position < song.toSeconds (section.end) - 0.001;
        g.setColour (current && ! engine.isPlaying() ? Colours::accent : Colours::clipBody (Stage::getTint (song, section), false));
        g.fillRoundedRectangle (block, 4.0f);
        g.setColour (current && ! engine.isPlaying() ? Colours::onAccent : Colours::text);
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawText (section.name, block.reduced (8.0f, 0.0f), juce::Justification::centredLeft, true);
    }

    const auto rows = getRows();
    const double perSecond = lanes.getWidth() / getSongLength();

    for (int i = 0; i < (int) rows.size(); ++i)
    {
        const auto& track = *rows[(size_t) i];
        const auto row = getRow (i, (int) rows.size()).withTrimmedBottom (gap);
        const auto tint = Stage::getTint (track);
        const bool heard = song.isAudible (track);
        const auto area = row.withTrimmedLeft (nameWidth);
        g.setColour (Colours::tinted (Colours::lane, tint, track.id == selected ? 0.3f : 0.12f));
        g.fillRoundedRectangle (area.toFloat(), 3.0f);

        if (row.getHeight() >= 10)
        {
            g.setColour (track.id == selected ? juce::Colours::white : heard ? Colours::text : Colours::dim);
            g.setFont (juce::FontOptions (juce::jmin (14.0f, (float) row.getHeight()), track.id == selected ? juce::Font::bold : juce::Font::plain));
            g.drawText (track.name, row.withWidth (nameWidth).withTrimmedLeft (10).withTrimmedRight (8), juce::Justification::centredLeft, true);
        }

        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area);

        const auto paintBlock = [&] (double from, double to, bool muted)
        {
            const auto block = juce::Rectangle<int>::leftTopRightBottom (toX (from), area.getY(), juce::jmax (toX (from) + 2, toX (to) - 1), area.getBottom());
            g.setColour (tint.withAlpha (muted || ! heard ? 0.15f : 0.5f));
            g.fillRoundedRectangle (block.toFloat(), 3.0f);
            g.setColour (Colours::clipContent (tint).withAlpha (muted || ! heard ? 0.35f : 1.0f));
            return block;
        };

        for (const auto& clip : track.clips)
        {
            paintBlock (clip.start, clip.end, clip.muted);

            if (getThumbnail)
                Stage::paintWave (g, getThumbnail (clip.file), clip, area.reduced (0, 1), perSecond, 0.0);
        }

        for (const auto& clip : track.noteClips)
        {
            const auto block = paintBlock (song.toSeconds (clip.start), song.toSeconds (clip.end), clip.muted).reduced (0, 2);
            int low = 127, high = 0;

            for (const auto& note : clip.notes)
            {
                low = juce::jmin (low, note.pitch);
                high = juce::jmax (high, note.pitch);
            }

            const float height = (float) block.getHeight() / (float) juce::jmax (5, high - low + 1);
            std::vector<PlayedBeat> beats;
            addPlayedBeats (clip, beats);
            juce::RectangleList<float> marks;

            for (const auto& beat : beats)
            {
                const auto x = (float) toX (song.toSeconds (beat.start)), right = (float) toX (song.toSeconds (beat.end));
                marks.addWithoutMerging ({ x, (float) block.getBottom() - (float) (beat.pitch - low + 1) * height, juce::jmax (1.5f, track.instrument.type == Instrument::Type::drums ? 1.5f : right - x - 0.5f), juce::jmax (1.2f, height - 0.5f) });
            }

            g.fillRectList (marks);
        }
    }

    if (rows.empty())
    {
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText ("Keine Spuren", lanes.withTrimmedTop (headHeight), juce::Justification::centred);
    }
}

void SongOverview::paintOverChildren (juce::Graphics& g)
{
    const auto rows = getRows();
    const int count = (int) rows.size();

    if (session.isRecording())
        for (int i = 0; i < count; ++i)
            if (const double now = juce::jmin (engine.getPositionSeconds(), session.getRecordEnd()), from = session.getRecordStart(); session.isRecordingTo (*rows[(size_t) i]) && now > from)
            {
                g.setColour (Colours::red.withAlpha (0.55f));
                g.fillRect (getRow (i, count).withTrimmedBottom (gap).withLeft (toX (from)).withRight (toX (now)));
            }

    if (juce::isPositiveAndBelow (hoveredRow, count))
    {
        g.setColour (Colours::text.withAlpha (0.06f));
        g.fillRect (getRow (hoveredRow, count).withTrimmedBottom (gap));
    }

    if (playhead >= nameWidth)
    {
        g.setColour (session.isRecording() ? Colours::red : juce::Colours::white);
        g.fillRect (playhead - 1, 0, 2, getHeight());
    }
}

void SongOverview::mouseMove (const juce::MouseEvent& e)
{
    const int count = (int) getRows().size();
    int row = -1;

    for (int i = 0; i < count; ++i)
        if (getRow (i, count).contains (e.getPosition()))
            row = i;

    if (std::exchange (hoveredRow, row) != row)
        repaint();
}

void SongOverview::mouseExit (const juce::MouseEvent&)
{
    if (std::exchange (hoveredRow, -1) != -1)
        repaint();
}

void SongOverview::mouseDown (const juce::MouseEvent& e)
{
    const auto& song = session.getSong();
    const double time = toTime (e.x), beat = song.toBeats (time);

    if (session.isRecording())
        return;

    if (e.y < headHeight && e.x >= nameWidth)
    {
        double from = song.toSeconds (song.getBar (beat).start), to = 0.0;

        for (const auto& section : song.sections)
            if (beat >= section.start && beat < section.end)
            {
                from = song.toSeconds (section.start);
                to = song.toSeconds (section.end);
            }

        // The loop goes along to the part.
        if (song.loop && to > from)
            session.edit ([=] (Song& s) { s.punchIn = from; s.punchOut = to; });

        if (onSeek)
            onSeek (from);

        picture.repaint();
        return;
    }

    const auto rows = getRows();

    for (int i = 0; i < (int) rows.size(); ++i)
        if (getRow (i, (int) rows.size()).contains (e.getPosition()) && onOpen)
        {
            const auto& track = *rows[(size_t) i];
            juce::int64 clip = 0;

            if (e.x >= nameWidth)
            {
                for (const auto& c : track.clips)
                    if (time >= c.start && time < c.end)
                        clip = c.id;

                clip = clip != 0 ? clip : Stage::findPattern (track, 0, beat);
            }

            onOpen (track.id, clip, e.x >= nameWidth ? song.toSeconds (song.getBar (beat).start) : -1.0);
            picture.repaint();
            return;
        }
}
