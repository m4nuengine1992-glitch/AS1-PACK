#include "ArrangeView.h"
#include "Shortcuts.h"
#include "Stage.h"

ArrangeView::ArrangeView (Session& s, PlaybackEngine& e)  : session (s), engine (e)
{
    setOpaque (true);
    setWantsKeyboardFocus (true); // otherwise a click hands the keys to the next best slider
    formats.registerBasicFormats();
    addAndMakeVisible (headerArea);
    headerArea.setInterceptsMouseClicks (false, true);

    for (auto* bar : { &horizontal, &vertical })
    {
        bar->setAutoHide (false);
        bar->addListener (this);
        addAndMakeVisible (bar);
    }

    sectionName.setColour (juce::Label::textColourId, Colours::text);
    sectionName.setJustificationType (juce::Justification::centredLeft);
    sectionName.onEditorHide = [this]
    {
        sectionName.setVisible (false);

        if (const auto id = std::exchange (renamedSection, 0); id != 0)
            nameSection (id, sectionName.getText().trim());
    };
    addChildComponent (sectionName);

    tempoInput.setColour (juce::Label::textColourId, Colours::text);
    tempoInput.onEditorHide = [this]
    {
        tempoInput.setVisible (false);

        if (const double bpm = tempoInput.getText().replaceCharacter (',', '.').getDoubleValue(); bpm > 0.0 && std::abs (bpm - session.getSong().getTempoAt (typedTempo)) > 0.005)
            editTempo ([&] (BeatMap& map) { map.setTempoAt (typedTempo, juce::jlimit (BeatMap::minBpm, BeatMap::maxBpm, bpm)); });
    };
    addChildComponent (tempoInput);

    Shortcuts::get().setTip (tempoButton, utf8 ("Tempo- und Taktwechsel. Strg+Ziehen im Lineal richtet eine Taktlinie an der Aufnahme aus"), Action::tempo);
    tempoButton.setWantsKeyboardFocus (false);
    tempoButton.onClick = [this] { showTempo (! showsTempo()); };
    addAndMakeVisible (tempoButton);

    Shortcuts::get().setTip (flowButton, utf8 ("Tempospur aus einer ohne Metronom aufgenommenen Vocal-Spur erzeugen"), Action::flow);
    flowButton.setWantsKeyboardFocus (false);
    flowButton.onClick = [this] { if (onFlow) onFlow(); };
    addAndMakeVisible (flowButton);

    session.addChangeListener (this);
    rebuild();
}

ArrangeView::~ArrangeView()
{
    session.removeChangeListener (this);
}

//==============================================================================
void ArrangeView::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &session)
        rebuild();

    repaint(); // thumbnails report here too
}

void ArrangeView::rebuild()
{
    updateLanes();
    const auto& tracks = session.getSong().tracks;
    std::erase_if (shownCurves, [this] (const auto& shown) { return session.getSong().findTrack (shown.first) == nullptr; });
    std::vector<juce::int64> rows;

    for (const auto& track : tracks)
        rows.push_back (track.id);

    if (shownCurves.find (Song::masterID) != shownCurves.end())
        rows.push_back (Song::masterID);

    // From the second take on there is something to choose from.
    for (const auto& track : tracks)
    {
        const auto count = track.takes.size();

        if (const auto before = takeCounts.find (track.id); before != takeCounts.end() && before->second < 2 && count >= 2)
            shownTakes.insert (track.id);
        else if (count == 0)
            shownTakes.erase (track.id);
    }

    takeCounts.clear();

    for (const auto& track : tracks)
        takeCounts[track.id] = track.takes.size();

    const bool same = std::equal (rows.begin(), rows.end(), headers.begin(), headers.end(),
                                  [] (auto id, const auto& header) { return id == header->getTrackID(); });

    for (const auto* chosen = session.getSong().findTrack (selectedTrack); chosen != nullptr && session.getSong().isFolded (*chosen); chosen = session.getSong().findTrack (selectedTrack))
    {
        selectedTrack = chosen->output; // its group stays in sight
        selectedClip = 0;
        selection.clear();
    }

    if (session.getSong().findTrack (selectedTrack) == nullptr)
    {
        selectedTrack = tracks.empty() ? 0 : tracks.front().id;
        selectedClip = 0;
        selection.clear();
    }

    if (! same)
    {
        endTrackDrag(); // its header is about to go
        headers.clear();

        for (const auto id : rows)
        {
            auto& header = headers.emplace_back (std::make_unique<TrackHeader> (session, engine, id));
            header->getInputNames = [this] { return getInputNames ? getInputNames() : juce::StringArray(); };
            header->onSelect = [this, id]
            {
                select (id, 0);
                headerPicked = true;
            };
            header->onInstrument = [this, id] { if (onInstrument) onInstrument (id); };
            header->addInstrumentsTo = [this, id] (juce::PopupMenu& menu) { if (addInstrumentsTo) addInstrumentsTo (menu, id); };
            header->onDelete = [safe = SafePointer<ArrangeView> (this), id] // later, since the header goes with it
            {
                juce::MessageManager::callAsync ([safe, id] { if (safe != nullptr) safe->deleteTrack (id); });
            };
            header->onAutomation = [this, id] (juce::Component& button) { chooseAutomation (id, button); };
            header->onTakes = [this, id]
            {
                if (shownTakes.erase (id) == 0)
                    shownTakes.insert (id);

                rebuild();
                repaint();
            };
            header->onDrag = [this, id] (const juce::MouseEvent& e) { dragTrackTo (id, e.getEventRelativeTo (this).getPosition()); };
            header->onDrop = [this] { dropTrack(); };
            header->addPresetsTo = [this, id] (juce::PopupMenu& menu) { if (addPresetsTo) addPresetsTo (menu, id); };
            header->onFreeze = [this] (const auto& ids) { if (onFreeze) onFreeze (ids); };
            header->onMade = [this] (juce::int64 made) { select (made, 0); };
            header->setPlain (plainHeaders);
            headerArea.addAndMakeVisible (*header);
        }

        resized();
    }

    for (auto& header : headers)
    {
        header->setAutomationShown (shownCurves.find (header->getTrackID()) != shownCurves.end());
        header->setInstrumentShown (header->getTrackID() == openInstrument);
        header->setTakesShown (shownTakes.count (header->getTrackID()) > 0);
        header->refresh (header->getTrackID() == selectedTrack);
    }

    updateScrollBars();
}

void ArrangeView::select (juce::int64 trackID, juce::int64 clipID)
{
    selectedTrack = trackID;
    selectedClip = clipID;
    headerPicked = false;
    selection.clear();

    if (clipID != 0)
        selection.insert (clipID);

    for (auto& header : headers)
        header->refresh (header->getTrackID() == trackID);

    repaint();

    if (onSelectionChanged)
        onSelectionChanged();
}

void ArrangeView::setPlainHeaders (bool shouldBePlain)
{
    if (std::exchange (plainHeaders, shouldBePlain) == shouldBePlain)
        return;

    headerWidth = plainHeaders ? plainHeader : fullHeader;
    flowButton.setVisible (! plainHeaders); // no room

    for (auto& header : headers)
        header->setPlain (plainHeaders);

    resized();
    repaint();
}

void ArrangeView::setOpenInstrument (juce::int64 trackID)
{
    if (std::exchange (openInstrument, trackID) == trackID)
        return;

    for (auto& header : headers)
        header->setInstrumentShown (header->getTrackID() == openInstrument);
}

juce::int64 ArrangeView::getCurrentPattern() const
{
    const auto& song = session.getSong();
    const auto* track = song.findTrack (selectedTrack);

    if (track == nullptr)
        return 0;

    const double beat = song.toBeats (juce::jmax (0.0, engine.getPositionSeconds()));
    juce::int64 atPlayhead = 0;

    for (const auto& clip : track->noteClips)
    {
        if (clip.id == selectedClip)
            return clip.id;

        if (beat >= clip.start - 1.0e-6 && beat < clip.end)
            atPlayhead = clip.id;
    }

    return atPlayhead;
}

juce::Range<double> ArrangeView::getSelectedRange() const
{
    const auto clips = session.getSong().copyClips (selection);
    return { clips.start, clips.start + clips.length };
}

void ArrangeView::selectClips (std::set<juce::int64> ids)
{
    // The track of the first one, unless the selected track has one too.
    juce::int64 track = 0, clip = 0;

    for (const auto& row : session.getSong().copyClips (ids).rows)
        if (track == 0 || row.trackID == selectedTrack)
        {
            track = row.trackID;
            clip = row.clips.empty() ? row.noteClips.front().id : row.clips.front().id;
        }

    select (track != 0 ? track : selectedTrack, clip);

    if (clip != 0)
        selection = std::move (ids);

    repaint();
}

void ArrangeView::selectAllClips()
{
    std::set<juce::int64> all;

    for (const auto& track : session.getSong().tracks)
    {
        for (const auto& clip : track.clips)
            all.insert (clip.id);

        for (const auto& clip : track.noteClips)
            all.insert (clip.id);
    }

    selectClips (std::move (all));
}

void ArrangeView::nudge (double milliseconds)
{
    if (selection.empty() || session.isRecording())
        return;

    session.edit ([&] (Song& s)
    {
        const auto clips = s.copyClips (selection);
        s.moveClips (clips, juce::jmax (0.0, clips.start + milliseconds * 0.001), 0);
        s.updateCrossfades (selection);
    }, "nudge" + juce::String (selectedClip));
}

juce::String ArrangeView::describeSelection() const
{
    const auto& song = session.getSong();
    const auto clips = song.copyClips (selection);

    if (clips.isEmpty())
        return {};

    const auto number = [] (double value, int digits) { return juce::String (value, digits).replaceCharacter ('.', ','); };
    const double rate = engine.getSampleRate();
    juce::String text;

    if (selection.size() > 1)
        text << selection.size() << " Clips  |  ";

    text << "Start " << number (clips.start, 4) << " s = Sample " << (juce::int64) std::llround (clips.start * rate) << utf8 ("  |  Länge ") << number (clips.length, 4) << " s";

    // While something is being moved: how far
    if (drag == Drag::move || drag == Drag::slip)
    {
        double moved = clips.start - dragClips.start;

        if (drag == Drag::slip)
            for (const auto& row : clips.rows)
                for (const auto& clip : row.clips)
                    if (clip.id == selectedClip)
                        moved = clip.fileStart + clips.start - dragOriginal.fileStart;

        text << "  |  " << (moved > 0.0 ? "+" : "") << number (moved * 1000.0, 2) << " ms";
    }

    return text;
}

bool ArrangeView::copySelection()
{
    auto copy = session.getSong().copyClips (selection);

    if (copy.isEmpty())
        return false;

    clipboard = std::move (copy);
    return true;
}

bool ArrangeView::cutSelection()
{
    if (session.isRecording() || ! copySelection())
        return false;

    deleteSelection();
    return true;
}

bool ArrangeView::paste()
{
    if (session.isRecording() || clipboard.isEmpty())
        return false;

    const double time = juce::jmax (0.0, engine.getPositionSeconds());
    std::set<juce::int64> made;
    session.finishGesture();
    session.edit ([&] (Song& s) { made = s.pasteClips (clipboard, time, selectedTrack); s.updateCrossfades (made); });

    if (made.empty())
        return false;

    selectClips (made);

    if (! engine.isPlaying()) // so the next one comes right after it
        engine.seek (getSelectedRange().getEnd());

    return true;
}

void ArrangeView::updateScrollBars()
{
    const auto lanes = getLanes();
    const double visible = juce::jmax (1.0, (double) lanes.getWidth()) / pixelsPerSecond;
    const double total = juce::jmax (session.getSong().getLength() + visible * 0.5, scrollSeconds + visible, visible);
    horizontal.setRangeLimits (0.0, total, juce::dontSendNotification);
    horizontal.setCurrentRange (scrollSeconds, visible, juce::dontSendNotification);

    rowTops.assign (1, 0);

    for (const auto& header : headers)
    {
        const auto* track = session.getSong().findTrack (header->getTrackID());
        const int takes = track != nullptr && shownTakes.count (track->id) > 0 ? (int) track->takes.size() : 0;
        rowTops.push_back (rowTops.back() + (track != nullptr && session.getSong().isFolded (*track) ? 0 : (track != nullptr ? TrackHeader::getMainHeight (*track) : TrackHeader::usualHeight) + takes * takeHeight));
    }

    const int contentHeight = rowTops.back();
    scrollY = juce::jlimit (0, juce::jmax (0, contentHeight - lanes.getHeight()), scrollY);
    vertical.setRangeLimits (0.0, juce::jmax (contentHeight, lanes.getHeight(), 1), juce::dontSendNotification);
    vertical.setCurrentRange (scrollY, juce::jmax (1, lanes.getHeight()), juce::dontSendNotification);

    for (size_t i = 0; i < headers.size(); ++i)
    {
        headers[i]->setVisible (getRowHeight ((int) i) > 0);
        headers[i]->setBounds (0, rowTops[i] - scrollY, headerWidth, getRowHeight ((int) i));
    }
}

int ArrangeView::getMainHeight (int row) const
{
    const auto& song = session.getSong();
    const auto& tracks = song.tracks;

    // Check if this row corresponds to the master track
    if (row == (int) headers.size() - 1 && headers.size() > tracks.size())
    {
        // Last header is the master track
        const auto* masterHeader = headers.back().get();
        if (masterHeader && masterHeader->getTrackID() == Song::masterID)
            return TrackHeader::getMainHeight (song.master);
    }

    return juce::isPositiveAndBelow (row, (int) tracks.size()) ? TrackHeader::getMainHeight (tracks[(size_t) row]) : TrackHeader::usualHeight;
}

/** Track lanes share one height. Alt+Wheel zooms all tracks together. */
void ArrangeView::zoomTracks (double factor)
{
    // Track height is shared across all tracks (TrackHeader::usualHeight).
    // Zoom by adjusting the global usualHeight and triggering a rebuild.
    int newHeight = juce::jlimit (TrackHeader::smallest, TrackHeader::highest,
                                  juce::roundToInt (TrackHeader::usualHeight * factor));

    if (newHeight != TrackHeader::usualHeight)
    {
        // We need to change the static usualHeight. Since it's a static const,
        // we can't change it directly. Instead, we'll use the track's individual
        // height property (Track::height) which overrides the default when non-zero.
        // For a global zoom, we apply the factor to all tracks that don't have
        // a custom height set (height == 0).

        session.edit ([&] (Song& s)
        {
            for (auto& track : s.tracks)
            {
                if (track.height == 0)
                {
                    // Store the zoomed height. 0 means "use default".
                    // We'll use a convention: negative height = use default * -1
                    // But simpler: just use the global usualHeight as base and
                    // let each track scale from there. Since we can't change
                    // the static, we'll set height on tracks explicitly.

                    // Actually, the cleanest approach: Track::height = 0 means default.
                    // For zoom, we set height on ALL tracks proportionally.
                    track.height = juce::jlimit (TrackHeader::smallest, TrackHeader::highest,
                                                  juce::roundToInt (TrackHeader::usualHeight * factor));
                }
                else
                {
                    // Track already has custom height, scale it
                    track.height = juce::jlimit (TrackHeader::smallest, TrackHeader::highest,
                                                  juce::roundToInt (track.height * factor));
                }
            }
        }, "trackHeight");

        // Also update the static usualHeight for new tracks
        // Note: This is a workaround since usualHeight is static const.
        // We'll just let the next rebuild pick up the track heights.
    }
}

int ArrangeView::trackAt (int y) const
{
    if (y < rulerHeight)
        return -1;

    return (int) (std::upper_bound (rowTops.begin() + 1, rowTops.end(), y - rulerHeight + scrollY) - rowTops.begin()) - 1;
}

int ArrangeView::takeAt (juce::Point<int> point) const
{
    const int row = trackAt (point.y);

    if (! getLanes().contains (point) || ! juce::isPositiveAndBelow (row, (int) headers.size()))
        return -1;

    const int below = point.y - getRowY (row) - getMainHeight (row);
    return below < 0 ? -1 : below / takeHeight;
}

void ArrangeView::scrollBarMoved (juce::ScrollBar* bar, double start)
{
    if (bar == &horizontal)
    {
        // If a drag is in progress, update dragTime to reflect the new scroll position
        // so that delta calculations in dragSelection/dragPattern remain correct.
        const double oldScrollSeconds = scrollSeconds;
        scrollSeconds = start;

        if (drag != Drag::none && drag != Drag::seek && drag != Drag::zoomRuler && drag != Drag::range)
        {
            // Adjust dragTime by the same amount the scroll changed
            dragTime += scrollSeconds - oldScrollSeconds;
        }
    }
    else
        scrollY = juce::roundToInt (start);

    updateScrollBars();
    playheadX = getPlayheadX();
    repaint();
}

void ArrangeView::resized()
{
    auto area = getLocalBounds();
    horizontal.setBounds (area.removeFromBottom (barSize).withTrimmedLeft (headerWidth).withTrimmedRight (barSize));
    vertical.setBounds (area.removeFromRight (barSize).withTrimmedTop (rulerHeight));
    headerArea.setBounds (area.withTrimmedTop (rulerHeight).withWidth (headerWidth));
    tempoButton.setBounds (10, sectionHeight + 3, 88, 24);
    flowButton.setBounds (104, sectionHeight + 3, 138, 24);
    updateScrollBars();
}

juce::Rectangle<int> ArrangeView::getLanes() const
{
    return getLocalBounds().withTrimmedLeft (headerWidth).withTrimmedTop (rulerHeight).withTrimmedRight (barSize).withTrimmedBottom (barSize);
}

juce::Rectangle<int> ArrangeView::getClipBounds (double start, double end, int trackIndex) const
{
    const int left = toX (start), right = juce::jmax (left + 2, toX (end));
    return { left, getRowY (trackIndex) + 2, right - left, getMainHeight (trackIndex) - 5 };
}

//==============================================================================
void ArrangeView::update()
{
    const bool recording = session.isRecording();

    for (auto& header : headers)
        header->updateMeters();

    const auto lanes = getLanes();
    const int x = getPlayheadX();

    if (recording)
    {
        const int from = juce::jmax (headerWidth, juce::jmin (playheadX, x) - 40);
        repaint (from, 0, x - from + 6, getHeight());
    }

    if (x != playheadX)
    {
        repaint (playheadX - 6, 0, 13, getHeight());
        playheadX = x;
        repaint (playheadX - 6, 0, 13, getHeight());
    }
}

//==============================================================================
double ArrangeView::getPixelsPerBeat() const
{
    const auto& song = session.getSong();

    if (song.tempos.empty())
        return pixelsPerSecond * (60.0 / song.bpm);

    // A wide look, so that the grid does not jump with every beat.
    const double middle = juce::jmax (0.0, song.toBeats (toTime (headerWidth + getLanes().getWidth() / 2)));
    return pixelsPerSecond * (song.toSeconds (middle + 16.0) - song.toSeconds (middle - 16.0)) / 32.0;
}

double ArrangeView::getSnapGrid() const
{
    return fixedGrid > 0.0 ? fixedGrid : fixedGrid < 0.0 ? (double) session.getSong().beatsPerBar : getGrid();
}

double ArrangeView::getGrid() const
{
    const double beat = getPixelsPerBeat();

    if (! juce::approximatelyEqual (fixedGrid, 0.0) && getSnapGrid() * beat >= 7.0) // closer together it would be a grey mess
        return getSnapGrid();

    for (const double step : { 1.0 / 16.0, 1.0 / 8.0 })
        if (step * beat >= 40.0)
            return step;

    for (const double step : { 0.25, 0.5, 1.0 })
        if (step * beat >= 14.0)
            return step;

    double step = session.getSong().beatsPerBar;

    while (step * beat < 14.0)
        step *= 2.0;

    return step;
}

double ArrangeView::snap (double seconds, const juce::ModifierKeys& mods) const
{
    if (! snapping || mods.isAltDown())
        return seconds;

    const auto& song = session.getSong();
    return song.toSeconds (song.snap (song.toBeats (seconds), getSnapGrid()));
}

ArrangeView::Hit ArrangeView::hitTestClip (juce::Point<int> point) const
{
    const int index = trackAt (point.y);
    const auto& tracks = session.getSong().tracks;

    if (! getLanes().contains (point) || index < 0 || index >= (int) tracks.size() || getShownCurve (index).kind != CurveID::Kind::none)
        return {};

    // The last clip is drawn on top.
    const auto& clips = tracks[(size_t) index].clips;

    for (auto clip = clips.rbegin(); clip != clips.rend(); ++clip)
    {
        const auto bounds = getClipBounds (clip->start, clip->end, index);

        if (! bounds.contains (point))
            continue;

        if (bounds.getWidth() < 24)
            return { clip->id, Drag::move };

        const int fadeInX = toX (clip->start + clip->fadeIn), fadeOutX = toX (clip->end - clip->fadeOut);

        if (point.y < bounds.getY() + 14)
        {
            if (std::abs (point.x - juce::jmax (fadeInX, bounds.getX() + 5)) <= 7)       return { clip->id, Drag::fadeIn };
            if (std::abs (point.x - juce::jmin (fadeOutX, bounds.getRight() - 5)) <= 7)  return { clip->id, Drag::fadeOut };
        }

        if (point.x < bounds.getX() + 7)        return { clip->id, Drag::trimStart };
        if (point.x >= bounds.getRight() - 7)   return { clip->id, Drag::trimEnd };

        return { clip->id, Drag::move };
    }

    const auto& song = session.getSong();

    for (const auto& clip : tracks[(size_t) index].noteClips)
        if (const auto bounds = getClipBounds (song.toSeconds (clip.start), song.toSeconds (clip.end), index); bounds.contains (point))
            return { clip.id, bounds.getWidth() < 24 ? Drag::move
                            : point.x < bounds.getX() + 7 ? Drag::trimStart
                            : point.x >= bounds.getRight() - 7 ? Drag::trimEnd : Drag::move };

    return {};
}

const Clip* ArrangeView::findPiece (int row, int take, double time) const
{
    if (const auto& tracks = session.getSong().tracks; juce::isPositiveAndBelow (row, (int) tracks.size()) && juce::isPositiveAndBelow (take, (int) tracks[(size_t) row].takes.size()))
        for (const auto& piece : tracks[(size_t) row].takes[(size_t) take].clips)
            if (time >= piece.start && time < piece.end)
                return &piece;

    return nullptr;
}

void ArrangeView::mouseMove (const juce::MouseEvent& e)
{
    updateSplitLine (e);

    if (e.y < sectionHeight && e.x >= headerWidth)
    {
        const auto action = hitTestSection (e.x).action;
        setMouseCursor (action == Drag::sectionStart || action == Drag::sectionEnd ? juce::MouseCursor::LeftRightResizeCursor
                      : action == Drag::sectionMove ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        return;
    }

    if (e.y < rulerHeight && e.x >= headerWidth)
    {
        setMouseCursor (getTempoLane().contains (e.getPosition()) ? findTempo (e.getPosition()) >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::CrosshairCursor
                      : e.mods.isCommandDown() ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        return;
    }

    if (takeAt (e.getPosition()) >= 0)
    {
        setMouseCursor (juce::MouseCursor::IBeamCursor);
        return;
    }

    if (const int row = trackAt (e.y); getLanes().contains (e.getPosition()) && getShownCurve (row).kind != CurveID::Kind::none)
    {
        setMouseCursor (findPoint (row, e.getPosition()) >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::CrosshairCursor);
        return;
    }

    if (tool != Tool::select && getLanes().contains (e.getPosition()))
    {
        setMouseCursor (toolCursors[tool]);
        return;
    }

    const auto hit = hitTestClip (e.getPosition());

    if (gainLines && hit.action == Drag::move)
        for (const auto& clip : session.getSong().tracks[(size_t) trackAt (e.y)].clips)
            if (clip.id == hit.clipID)
                if (const auto line = hitTestGainLine (clip, getClipBounds (clip.start, clip.end, trackAt (e.y)), e.getPosition()); line.isOnLine)
                {
                    setMouseCursor (line.point >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::UpDownResizeCursor);
                    return;
                }

    if (timing && hit.action == Drag::move)
        for (const auto& clip : session.getSong().tracks[(size_t) trackAt (e.y)].clips)
            if (clip.id == hit.clipID && hitTestTiming (clip, getClipBounds (clip.start, clip.end, trackAt (e.y)), e.getPosition()).found)
            {
                setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
                return;
            }

    switch (hit.action)
    {
        case Drag::trimStart:
        case Drag::trimEnd:     setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); break;
        case Drag::fadeIn:
        case Drag::fadeOut:     setMouseCursor (juce::MouseCursor::PointingHandCursor); break;
        case Drag::none:
        case Drag::seek:
        case Drag::zoomRuler:
        case Drag::range:
        case Drag::point:
        case Drag::gain:
        case Drag::warp:
        case Drag::take:
        case Drag::marquee:
        case Drag::tempo:
        case Drag::beatLine:
        case Drag::sectionNew:
        case Drag::sectionMove:
        case Drag::sectionStart:
        case Drag::sectionEnd:
        case Drag::slip:
        case Drag::move:
        default:                setMouseCursor (juce::MouseCursor::NormalCursor); break;
    }
}

void ArrangeView::mouseDown (const juce::MouseEvent& e)
{
    drag = Drag::none;
    session.finishGesture();

    if (session.isRecording() || e.x < headerWidth)
        return;

    dragTime = toTime (e.x);

    if (e.y < sectionHeight)
    {
        startSection (e);
        return;
    }

    if (getTempoLane().contains (e.getPosition()))
    {
        startTempo (e);
        return;
    }

    if (getLyricsLane().contains (e.getPosition()))
        return;

    if (e.y < rulerHeight)
    {
        if (e.mods.isCommandDown() && ! e.mods.isPopupMenu() && startBeatLine())
            return;

        drag = e.mods.isRightButtonDown() || e.mods.isShiftDown() ? Drag::range : Drag::seek;
        dragTime = juce::jmax (0.0, snap (dragTime, e.mods));

        if (drag == Drag::seek)
        {
            zoomDragAnchorX = e.x;
            zoomDragStartY = e.y;
            zoomDragLastY = e.y;
            engine.seek (dragTime);
        }

        return;
    }

    const auto& tracks = session.getSong().tracks;
    dragTrack = trackAt (e.y);

    if (const int take = takeAt (e.getPosition()); take >= 0)
    {
        select (tracks[(size_t) dragTrack].id, 0);

        if (e.mods.isPopupMenu())
        {
            const auto* piece = findPiece (dragTrack, take, dragTime);
            headers[(size_t) dragTrack]->showTakeMenu (take, piece != nullptr ? piece->id : 0);
            return;
        }

        drag = Drag::take;
        dragIndex = take;
        swiped = {};
        return;
    }

    if (getLanes().contains (e.getPosition()) && getShownCurve (dragTrack).kind != CurveID::Kind::none)
    {
        startPoint (dragTrack, e);
        return;
    }

    const auto hit = hitTestClip (e.getPosition());
    const auto hitTrack = juce::isPositiveAndBelow (dragTrack, (int) tracks.size()) ? tracks[(size_t) dragTrack].id : selectedTrack;
    clickedInSelection = false;

    if (tool != Tool::select && ! e.mods.isPopupMenu() && useTool (e, hit))
        return;

    if (hit.clipID == 0)
    {
        if (getLanes().contains (e.getPosition())) // before the selection: the pattern at the playhead counts
        {
            engine.seek (juce::jmax (0.0, snap (dragTime, e.mods)));

            if (e.mods.isPopupMenu())
            {
                select (hitTrack, 0);
                showPasteMenu();
                return;
            }

            drag = Drag::marquee;
            marquee = {};
            marqueeStart = { dragTime, e.y + scrollY };
            marqueeKept = e.mods.isCommandDown() ? selection : std::set<juce::int64>();
        }

        select (hitTrack, 0);
        return;
    }

    if (const auto song = session.getSong(); gainLines && hit.action == Drag::move)
        for (const auto& clip : song.tracks[(size_t) dragTrack].clips)
            if (clip.id == hit.clipID)
                if (const auto line = hitTestGainLine (clip, getClipBounds (clip.start, clip.end, dragTrack), e.getPosition()); line.isOnLine && (line.point >= 0 || ! e.mods.isPopupMenu()))
                {
                    select (hitTrack, hit.clipID);
                    startGain (e, clip, line);
                    return;
                }

    if (const auto song = session.getSong(); timing && hit.action == Drag::move && ! e.mods.isShiftDown() && ! e.mods.isCommandDown())
        for (const auto& clip : song.tracks[(size_t) dragTrack].clips)
            if (clip.id == hit.clipID)
                if (const auto moment = hitTestTiming (clip, getClipBounds (clip.start, clip.end, dragTrack), e.getPosition()); moment.found && (moment.point >= 0 || ! e.mods.isPopupMenu()))
                {
                    select (hitTrack, hit.clipID);
                    startTiming (e, clip, moment);
                    return;
                }

    if (e.mods.isCommandDown() && ! e.mods.isPopupMenu())
    {
        auto ids = selection;

        if (ids.erase (hit.clipID) > 0)
        {
            selectClips (std::move (ids));
            return;
        }

        ids.insert (hit.clipID);
        select (hitTrack, hit.clipID);
        selection = std::move (ids);
    }
    else if (isSelected (hit.clipID)) // one of several: they stay together until the mouse goes up without having moved
    {
        clickedInSelection = selection.size() > 1 && ! e.mods.isPopupMenu();
        auto ids = selection;
        select (hitTrack, hit.clipID);
        selection = std::move (ids);
    }
    else
        select (hitTrack, hit.clipID);

    if (e.mods.isPopupMenu())
    {
        showClipMenu();
        return;
    }

    auto song = session.getSong();
    const auto* pattern = song.findNoteClip (hit.clipID);
    draggingPattern = pattern != nullptr;

    if (draggingPattern)
        dragPatternOriginal = *pattern;
    else
        dragOriginal = *song.findClip (hit.clipID);

    drag = hit.action == Drag::move && e.mods.isShiftDown() ? Drag::slip : hit.action;
    dragClips = song.copyClips (selection);
}

void ArrangeView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.y < sectionHeight)
    {
        if (const auto hit = hitTestSection (e.x); hit.clipID != 0 && ! session.isRecording())
            renameSection (hit.clipID);

        return;
    }

    if (getLyricsLane().contains (e.getPosition()) && onLyrics)
        onLyrics (session.getSong().getBar (juce::jmax (0.0, session.getSong().toBeats (toTime (e.x)))).number);

    if (e.y < rulerHeight)
        return;

    const auto& song = session.getSong();
    const int index = trackAt (e.y);

    if (const int take = takeAt (e.getPosition()); take >= 0)
    {
        if (const auto* piece = findPiece (index, take, toTime (e.x)))
            headers[(size_t) index]->useTake (take, piece->start, piece->end);

        return;
    }

    if (getLanes().contains (e.getPosition()) && getShownCurve (index).kind != CurveID::Kind::none)
    {
        // The first of the two clicks may just have made it.
        if (! pointIsNew && ! session.isRecording())
            removePoint (index, findPoint (index, e.getPosition()));

        return;
    }

    if (const auto hit = hitTestClip (e.getPosition()); onOpenClip && ! session.isRecording() && getLanes().contains (e.getPosition()) && hit.clipID != 0 && juce::isPositiveAndBelow (index, (int) song.tracks.size()) && ! gainLines && ! timing)
    {
        onOpenClip (song.tracks[(size_t) index].id, hit.clipID);
        return;
    }

    if (onOpenEmpty && ! session.isRecording() && getLanes().contains (e.getPosition()) && juce::isPositiveAndBelow (index, (int) song.tracks.size())
         && song.canTakeInstrument (song.tracks[(size_t) index].id))
    {
        onOpenEmpty (song.tracks[(size_t) index].id);
        return;
    }

    if (session.isRecording() || ! getLanes().contains (e.getPosition()) || ! juce::isPositiveAndBelow (index, (int) song.tracks.size())
         || ! song.tracks[(size_t) index].isInstrument() || hitTestClip (e.getPosition()).clipID != 0)
        return;

    const double beat = song.toBeats (toTime (e.x));
    const auto bar = song.getBar (beat);
    juce::int64 made = 0;
    session.edit ([&] (Song& s) { made = s.addPattern (s.tracks[(size_t) index], bar.start, bar.start + bar.length, beat).id; });
    engine.seek (song.toSeconds (bar.start));
    select (song.tracks[(size_t) index].id, made);
}

//==============================================================================
void ArrangeView::chooseAutomation (juce::int64 trackID, juce::Component& button)
{
    const auto shown = shownCurves.find (trackID);
    showAutomationMenu (session, engine, trackID, shown != shownCurves.end() ? shown->second : CurveID(), button, [this, trackID] (const CurveID& id)
    {
        if (id.kind == CurveID::Kind::none)
            shownCurves.erase (trackID);
        else
        {
            shownCurves[trackID] = id;

            if (const auto* track = session.getSong().findTrack (trackID); track != nullptr && session.getSong().isFolded (*track))
                session.edit ([=] (Song& s)
                {
                    for (auto& other : s.tracks)
                        if (s.liesIn (*s.findTrack (trackID), other.id))
                            other.folded = false;
                }, "unfold");

            session.finishGesture();
        }

        rebuild();

        for (int i = 0; i < (int) headers.size(); ++i) // scroll there
            if (headers[(size_t) i]->getTrackID() == trackID && id.kind != CurveID::Kind::none)
            {
                scrollY = juce::jlimit (juce::jmax (0, rowTops[(size_t) i] + getMainHeight ((int) i) - getLanes().getHeight()), juce::jmax (0, rowTops[(size_t) i]), scrollY);
                updateScrollBars();
            }

        repaint();
    });
}

CurveID ArrangeView::getShownCurve (int row) const
{
    if (! juce::isPositiveAndBelow (row, (int) headers.size()))
        return {};

    const auto trackID = headers[(size_t) row]->getTrackID();
    const auto shown = shownCurves.find (trackID);
    const auto* track = session.getSong().findTrack (trackID);

    if (shown == shownCurves.end() || track == nullptr)
        return {};

    // The plugin or the send may be gone, and an undo may bring it back.
    const auto& id = shown->second;
    const auto hasTarget = [&id] (const auto& list, auto member) { return std::any_of (list.begin(), list.end(), [&] (const auto& entry) { return entry.*member == id.target; }); };
    const bool exists = id.kind == CurveID::Kind::send ? hasTarget (track->sends, &Send::target)
                      : id.kind == CurveID::Kind::parameter ? hasTarget (track->inserts, &Insert::id) : true;
    return exists ? id : CurveID();
}

juce::Rectangle<int> ArrangeView::getCurveArea (int row) const
{
    const auto lanes = getLanes();
    return { lanes.getX(), getRowY (row) + 8, lanes.getWidth(), getMainHeight (row) - 17 };
}

int ArrangeView::findPoint (int row, juce::Point<int> position) const
{
    const auto id = getShownCurve (row);

    if (id.kind == CurveID::Kind::none)
        return -1;

    const auto trackID = headers[(size_t) row]->getTrackID();
    const auto* curve = session.getSong().findTrack (trackID)->findCurve (id);

    if (curve == nullptr)
        return -1;

    const CurveDisplay display (session.getSong(), engine, trackID, id);
    const auto area = getCurveArea (row).toFloat();
    int best = -1;
    float nearest = 9.0f;

    for (int i = 0; i < (int) curve->points.size(); ++i)
    {
        const auto& point = curve->points[(size_t) i];
        const float distance = position.toFloat().getDistanceFrom ({ (float) toX (point.time), area.getBottom() - display.toHeight (point.value) * area.getHeight() });

        if (distance < nearest)
        {
            nearest = distance;
            best = i;
        }
    }

    return best;
}

void ArrangeView::editCurve (int row, const std::function<void (Curve&)>& change, const juce::String& mergeKey)
{
    const auto trackID = headers[(size_t) row]->getTrackID();
    const auto id = getShownCurve (row);
    const auto parameterName = CurveDisplay (session.getSong(), engine, trackID, id).name.fromFirstOccurrenceOf (": ", false, false);
    session.edit ([&] (Song& s)
    {
        auto* track = s.findTrack (trackID);

        if (auto* curve = track != nullptr ? track->getCurve (id, parameterName) : nullptr)
            change (*curve);
    }, mergeKey);
}

void ArrangeView::startPoint (int row, const juce::MouseEvent& e)
{
    const auto trackID = headers[(size_t) row]->getTrackID();

    if (trackID != selectedTrack)
        select (trackID, 0);

    const int existing = findPoint (row, e.getPosition());

    if (e.mods.isPopupMenu())
    {
        if (existing >= 0)
            removePoint (row, existing);
        else
            chooseAutomation (trackID, *headers[(size_t) row]);

        return;
    }

    if (e.getNumberOfClicks() < 2)
        pointIsNew = existing < 0;

    dragIndex = existing;

    if (existing < 0)
    {
        const auto area = getCurveArea (row);
        const float value = CurveDisplay (session.getSong(), engine, trackID, getShownCurve (row)).fromHeight ((float) (area.getBottom() - e.y) / (float) area.getHeight());
        editCurve (row, [&] (Curve& curve) { dragIndex = (int) curve.add ({ juce::jmax (0.0, snap (dragTime, e.mods)), value }); }, "curve");
    }

    const auto* curve = session.getSong().findTrack (trackID)->findCurve (getShownCurve (row));

    if (curve == nullptr || ! juce::isPositiveAndBelow (dragIndex, (int) curve->points.size()))
        return;

    dragCurve = *curve;
    drag = Drag::point;
}

void ArrangeView::dragPoint (const juce::MouseEvent& e)
{
    const auto area = getCurveArea (dragTrack);
    const auto id = getShownCurve (dragTrack);

    if (id.kind == CurveID::Kind::none)
        return;

    const CurveDisplay display (session.getSong(), engine, headers[(size_t) dragTrack]->getTrackID(), id);
    auto changed = dragCurve;
    auto& points = changed.points;
    const auto index = (size_t) dragIndex;
    const double from = index > 0 ? points[index - 1].time : 0.0, to = index + 1 < points.size() ? points[index + 1].time : 1.0e6;
    points[index].time = juce::jlimit (from, to, snap (toTime (e.x), e.mods));
    points[index].value = display.fromHeight ((float) (area.getBottom() - e.y) / (float) area.getHeight());
    editCurve (dragTrack, [&] (Curve& curve) { curve = changed; }, "curve");
}

void ArrangeView::removePoint (int row, int index)
{
    if (index < 0)
        return;

    session.finishGesture();
    editCurve (row, [index] (Curve& curve)
    {
        if (index < (int) curve.points.size())
            curve.points.erase (curve.points.begin() + index);
    }, {});
    drag = Drag::none;
    dragIndex = -1;
}

void ArrangeView::paintCurve (juce::Graphics& g, int row)
{
    const auto id = getShownCurve (row);

    if (id.kind == CurveID::Kind::none)
        return;

    const auto& song = session.getSong();
    const auto trackID = headers[(size_t) row]->getTrackID();
    const auto* curve = song.findTrack (trackID)->findCurve (id);
    const CurveDisplay display (song, engine, trackID, id);
    const auto lane = juce::Rectangle<int> (getLanes().getX(), getRowY (row), getLanes().getWidth(), getMainHeight (row) - 1);

    if (! lane.intersects (g.getClipBounds()))
        return;

    const auto area = getCurveArea (row).toFloat();
    const auto toY = [&] (float value) { return area.getBottom() - display.toHeight (value) * area.getHeight(); };
    g.setColour (Colours::lane.withAlpha (0.6f)); // the clips step back
    g.fillRect (lane);

    const bool empty = curve == nullptr || curve->isEmpty();
    const float left = area.getX(), right = area.getRight();
    g.setColour (Colours::wave.withAlpha (empty ? 0.45f : 1.0f));

    if (empty)
    {
        const float dashes[] { 6.0f, 5.0f };
        const float y = toY (display.fallback);
        g.drawDashedLine ({ left, y, right, y }, dashes, 2, 1.5f);
    }
    else
    {
        // Straight between the points in value, so on this scale it can be a bow.
        juce::Path line;
        line.startNewSubPath (left, toY (curve->getValue (toTime ((int) left), display.fallback)));

        for (float x = left + 3.0f; x < right + 3.0f; x += 3.0f)
            line.lineTo (x, toY (curve->getValue (toTime ((int) x), display.fallback)));

        g.strokePath (line, juce::PathStrokeType (1.6f));

        for (int i = 0; i < (int) curve->points.size(); ++i)
        {
            const auto& point = curve->points[(size_t) i];
            const auto centre = juce::Point<float> ((float) toX (point.time), toY (point.value));

            if (centre.x < left - 8.0f || centre.x > right + 8.0f)
                continue;

            const bool held = drag == Drag::point && row == dragTrack && i == dragIndex;
            const auto dot = juce::Rectangle<float> (held ? 10.0f : 8.0f, held ? 10.0f : 8.0f).withCentre (centre);
            g.setColour (held ? juce::Colours::white : Colours::wave);
            g.fillEllipse (dot);
            g.setColour (Colours::lane);
            g.drawEllipse (dot, 1.0f);

            if (held)
            {
                const auto text = juce::Rectangle<float> (110.0f, 16.0f).withPosition (juce::jmin (centre.x + 9.0f, right - 112.0f), juce::jlimit ((float) lane.getY(), (float) lane.getBottom() - 16.0f, centre.y - 18.0f));
                g.setColour (Colours::text);
                g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
                g.drawText (display.toText (point.value), text, juce::Justification::centredLeft);
            }
        }
    }

    const auto label = display.name + (empty ? utf8 (": Klick setzt einen Punkt") : juce::String());
    const juce::Font font (juce::FontOptions (12.0f));
    const auto box = lane.withHeight (16).withWidth (juce::GlyphArrangement::getStringWidthInt (font, label) + 12);
    g.setColour (Colours::panel);
    g.fillRect (box);
    g.setColour (Colours::text);
    g.setFont (font);
    g.drawText (label, box, juce::Justification::centred);
}

//==============================================================================
void ArrangeView::showPasteMenu()
{
    juce::PopupMenu menu;
    menu.addItem (Shortcuts::get().label (utf8 ("Einfügen"), Action::paste), ! clipboard.isEmpty(), false, [this] { paste(); });
    menu.addItem (Shortcuts::get().label (utf8 ("Alle Clips auswählen"), Action::selectAll), [this] { selectAllClips(); });
    menu.addItem (utf8 ("Automatische Crossfades"), true, session.getSong().autoCrossfade, [this]
    {
        session.edit ([] (Song& s) { s.autoCrossfade = ! s.autoCrossfade; });
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
}

void ArrangeView::showClipMenu()
{
    juce::PopupMenu menu;
    menu.addItem (Shortcuts::get().label ("Kopieren", Action::copy), [this] { copySelection(); });
    menu.addItem (Shortcuts::get().label ("Ausschneiden", Action::cut), [this] { cutSelection(); });
    menu.addItem (Shortcuts::get().label (utf8 ("Am Abspielkopf einfügen"), Action::paste), ! clipboard.isEmpty(), false, [this] { paste(); });
    menu.addSeparator();
    menu.addItem (Shortcuts::get().label ("Am Abspielkopf teilen", Action::split), [this] { splitAtPlayhead(); });
    menu.addItem (Shortcuts::get().label ("Verdoppeln", Action::duplicate), [this] { duplicateSelection(); });
    menu.addItem ("4-mal wiederholen", [this] { repeatSelection (3); });
    menu.addItem (Shortcuts::get().label (utf8 ("Löschen"), Action::remove), [this] { deleteSelection(); });
    menu.addItem (utf8 ("Automatische Crossfades"), true, session.getSong().autoCrossfade, [this]
    {
        session.edit ([] (Song& s) { s.autoCrossfade = ! s.autoCrossfade; });
    });

    menu.addSeparator();
    const auto chosen = session.getSong().copyClips (selection);
    const bool hasAudio = std::any_of (chosen.rows.begin(), chosen.rows.end(), [] (const auto& row) { return ! row.clips.empty(); });
    const bool hasSeveral = std::any_of (chosen.rows.begin(), chosen.rows.end(), [] (const auto& row) { return row.clips.size() + row.noteClips.size() > 1; });
    const auto isMuted = [] (const auto& clip) { return clip.muted; };
    const bool muted = std::all_of (chosen.rows.begin(), chosen.rows.end(), [&] (const auto& row) { return std::all_of (row.clips.begin(), row.clips.end(), isMuted) && std::all_of (row.noteClips.begin(), row.noteClips.end(), isMuted); });
    menu.addItem (Shortcuts::get().label ("Stumm", Action::mute), true, muted, [this] { muteSelection(); });
    menu.addItem (Shortcuts::get().label ("Konsolidieren", Action::glue), hasSeveral, false, [this] { glueSelection(); });

    if (std::any_of (chosen.rows.begin(), chosen.rows.end(), [] (const auto& row) { return ! row.noteClips.empty(); }))
    {
        juce::PopupMenu variants;
        const auto plays = [&] (int number) { return std::all_of (chosen.rows.begin(), chosen.rows.end(), [=] (const auto& row) { return std::all_of (row.noteClips.begin(), row.noteClips.end(), [=] (const auto& c) { return c.variant == number; }); }); };

        for (int number = 1; number <= Track::numVariants; ++number)
            variants.addItem (juce::String::charToString ((juce::juce_wchar) ('A' + number - 1)), true, plays (number), [this, number]
            {
                session.edit ([this, number] (Song& s) { s.useVariant (selection, number); });
            });

        variants.addSeparator();
        variants.addItem (utf8 ("Lösen"), ! plays (0), false, [this] { session.edit ([this] (Song& s) { s.freeVariant (selection); }); });
        menu.addSubMenu ("Pattern-Variante", variants);
    }

    if (hasAudio)
    {
        juce::PopupMenu gains;
        const auto* only = selection.size() == 1 ? &chosen.rows.front().clips.front() : nullptr;

        for (const int gain : { 12, 9, 6, 3, 2, 1, 0, -1, -2, -3, -6, -9, -12, -18 })
            gains.addItem (gain == 0 ? juce::String ("Original") : (gain > 0 ? "+" : "") + juce::String (gain) + " dB", true, only != nullptr && std::abs (only->gain - (float) gain) < 0.05f, [this, gain]
            {
                editSelectedAudio ([gain] (Clip& c) { c.gain = (float) gain; });
            });

        menu.addSubMenu (utf8 ("Lautstärke"), gains);
        menu.addItem (Shortcuts::get().label (utf8 ("Clip-Automation anzeigen"), Action::gainLines), true, gainLines, [this] { showGainLines (! gainLines); });
        const bool hasLine = std::any_of (chosen.rows.begin(), chosen.rows.end(), [] (const auto& row) { return std::any_of (row.clips.begin(), row.clips.end(), [] (const auto& clip) { return ! clip.gainCurve.isEmpty(); }); });
        menu.addItem (utf8 ("Clip-Automation zurücksetzen"), hasLine, false, [this] { editSelectedAudio ([] (Clip& c) { c.gainCurve = {}; }); });
        menu.addItem (Shortcuts::get().label ("Normalisieren auf -1 dB", Action::normalise), [this] { normaliseSelection(); });
        menu.addItem (Shortcuts::get().label (utf8 ("Umkehren"), Action::reverse), true, only != nullptr && only->reversed, [this] { reverseSelection(); });
        addTimingItems (menu, chosen);
    }

    if (auto song = session.getSong(); const auto* clip = selection.size() == 1 ? song.findClip (selectedClip) : nullptr)
    {
        juce::PopupMenu tempos;

        for (int bars = 1; bars <= 32; bars *= 2)
            if (const double bpm = bars * song.beatsPerBar * 60.0 / clip->getLength(); bpm >= 40.0 && bpm <= 240.0)
                tempos.addItem (juce::String (bars) + (bars == 1 ? " Takt: " : " Takte: ") + juce::String (bpm, 2).replaceCharacter ('.', ',') + " BPM",
                                [this, bpm] { session.edit ([bpm] (Song& s) { s.setTempo (bpm); }); });

        menu.addSeparator();
        menu.addSubMenu (utf8 ("Projekttempo an Loop anpassen. Loop-Länge:"), tempos, tempos.getNumItems() > 0 && ! clip->followsTempo && song.tempos.empty());

        juce::PopupMenu lengths;

        for (int bars = 1; bars <= 32; bars *= 2)
            if (const double factor = song.getBarsLength (clip->start, bars) / clip->getLength(), stretch = clip->stretch * factor; stretch >= 0.4 && stretch <= 2.5)
                lengths.addItem (juce::String (bars) + (bars == 1 ? " Takt: " : " Takte: ") + juce::String (juce::roundToInt (stretch * 100.0)) + utf8 (" % der Länge"),
                                 [this, factor, bars]
                                 {
                                     session.edit ([&] (Song& s)
                                     {
                                         if (auto* c = s.findClip (selectedClip))
                                         {
                                             if (s.tempos.empty())
                                                 c->stretchBy (factor, c->start);
                                             else
                                                 s.fitToBeats (*c, bars);

                                             c->followsTempo = true;
                                         }
                                     });
                                 });

        menu.addSubMenu (utf8 ("Loop an Projekttempo anpassen. Loop-Länge:"), lengths, lengths.getNumItems() > 0);

        juce::PopupMenu pitches;

        for (const int pitch : { 12, 7, 5, 4, 3, 2, 1, 0, -1, -2, -3, -4, -5, -7, -12 })
            pitches.addItem (pitch == 0 ? juce::String ("Original") : (pitch > 0 ? "+" : "") + juce::String (pitch) + (std::abs (pitch) == 1 ? " Halbton" : utf8 (" Halbtöne")),
                             true, juce::roundToInt (clip->pitch) == pitch,
                             [this, pitch]
                             {
                                 session.edit ([&] (Song& s)
                                 {
                                     if (auto* c = s.findClip (selectedClip))
                                         c->pitch = (float) pitch;
                                 });
                             });

        menu.addSubMenu (utf8 ("Tonhöhe"), pitches);
        menu.addItem ("Folgt dem Tempo", true, clip->followsTempo, [this, follows = ! clip->followsTempo]
        {
            session.edit ([&] (Song& s) { s.setFollowsTempo (selectedClip, follows); });
        });
        const bool all = song.allClipsFollowTempo();
        menu.addItem ("Alle Audio-Clips folgen dem Tempo", true, all, [this, all] { session.edit ([&] (Song& s) { s.setFollowsTempo (0, ! all); }); });
        menu.addItem (utf8 ("Original-Länge"), ! juce::exactlyEqual (clip->stretch, 1.0), false, [this]
        {
            session.edit ([&] (Song& s)
            {
                if (auto* c = s.findClip (selectedClip))
                {
                    c->stretchBy (1.0 / c->stretch, c->start);
                    c->stretch = 1.0; // to the last digit, so the file plays untouched
                }
            });
        });
        menu.addSeparator();
        const bool fits = ! clip->reversed && clip->warp.empty() && clip->toFileTime (clip->end) <= SampleStore::maxSeconds; // samples live in memory
        menu.addItem ("In einen Sampler laden", fits, false, [this] { addSamplerFromSelection (false); });
        menu.addItem ("Auf 16 Pads aufteilen (Slicing)", fits, false, [this] { addSamplerFromSelection (true); });
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
}

void ArrangeView::addSamplerFromSelection (bool ontoPads)
{
    juce::int64 made = 0;
    session.edit ([&] (Song& s)
    {
        const auto* found = s.findClip (selectedClip);

        if (found == nullptr)
            return;

        const auto clip = *found; // adding a track moves everything
        const double from = clip.toFileTime (clip.start), to = clip.toFileTime (clip.end);

        for (auto& t : s.tracks)
            t.armed = false;

        auto& track = s.addTrack (clip.file.getFileNameWithoutExtension() + (ontoPads ? " Pads" : " Sampler"));
        track.armed = true;
        track.volume = -6.0f;
        made = track.id;

        if (! ontoPads)
        {
            track.instrument.type = Instrument::Type::sampler;
            track.instrument.sampler.file = clip.file;
            track.instrument.sampler.start = from;
            track.instrument.sampler.end = to;
            return;
        }

        track.instrument.type = Instrument::Type::drums;

        for (int i = 0; i < Instrument::numPads; ++i)
        {
            Pad pad;
            pad.name = "Teil " + juce::String (i + 1);
            pad.file = clip.file;
            pad.start = from + (to - from) * i / Instrument::numPads;
            pad.end = from + (to - from) * (i + 1) / Instrument::numPads;
            pad.chokeGroup = 1;
            track.instrument.pads.push_back (pad);
        }
    });

    if (made != 0)
        select (made, 0);
}

void ArrangeView::mouseDrag (const juce::MouseEvent& e)
{
    if (sweeping != Sweep::none || drawnTrack != 0)
    {
        if (e.getDistanceFromDragStart() >= 3)
        {
            if (drawnTrack != 0)
                dragNewPattern (e);
            else
                sweep (e.getPosition());
        }

        return;
    }

    if (drag == Drag::none || session.isRecording())
        return;

    const double time = toTime (e.x);

    if (drag >= Drag::sectionNew)
    {
        if (e.getDistanceFromDragStart() >= 3)
            dragSection (e);

        return;
    }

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
            engine.seek (juce::jmax (0.0, snap (time, e.mods)));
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

    if (e.getDistanceFromDragStart() < 3)
        return;

    if (drag == Drag::tempo || drag == Drag::beatLine)
    {
        dragTempo (e);
        return;
    }

    if (drag == Drag::range)
    {
        const double other = juce::jmax (0.0, snap (time, e.mods));
        session.edit ([&] (Song& s)
        {
            s.punchIn = juce::jmin (dragTime, other);
            s.punchOut = juce::jmax (dragTime, other);
            s.loop = ! s.punch;
        }, "range");
        return;
    }

    if (drag == Drag::point)
    {
        dragPoint (e);
        return;
    }

    if (drag == Drag::take) // no grid here, words do not care about it
    {
        swiped = juce::Range<double>::between (dragTime, juce::jmax (0.0, time));
        repaint();
        return;
    }

    if (drag == Drag::gain)
    {
        dragGain (e);
        return;
    }

    if (drag == Drag::warp)
    {
        dragTiming (e);
        return;
    }

    if (drag == Drag::marquee)
    {
        dragMarquee (e);
        return;
    }

    if (drag == Drag::move)
    {
        dragSelection (e);
        return;
    }

    if (draggingPattern)
    {
        dragPattern (e);
        return;
    }

    auto changed = dragOriginal;
    const double delta = time - dragTime;
    const double shortest = 0.01;
    const bool fading = drag == Drag::fadeIn || drag == Drag::fadeOut;

    // Up and down bends the line. The first bit does nothing, so it stays as it is while only the length changes.
    const auto bend = [&] (float curve)
    {
        const int distance = -e.getDistanceFromDragStartY();
        const int beyond = distance > 12 ? distance - 12 : distance < -12 ? distance + 12 : 0;
        return juce::jlimit (-1.0f, 1.0f, curve + (float) juce::roundToInt ((float) beyond / 5.0f) * 0.1f);
    };

    switch (drag)
    {
        case Drag::trimStart:
            changed.start = juce::jlimit (0.0, dragOriginal.end - shortest, snap (dragOriginal.start + delta, e.mods));

            if (stretching)
            {
                const double factor = changed.getLength() / dragOriginal.getLength();
                changed = dragOriginal;
                changed.stretchBy (factor, dragOriginal.end);
            }

            break;

        case Drag::trimEnd:
            changed.end = juce::jmax (dragOriginal.start + shortest, snap (dragOriginal.end + delta, e.mods));

            if (e.mods.isShiftDown() || stretching)
            {
                const double factor = changed.getLength() / dragOriginal.getLength();
                changed = dragOriginal;
                changed.stretchBy (factor, dragOriginal.start);
            }

            break;

        case Drag::slip:
            changed.fileStart = juce::jlimit (dragOriginal.end - dragOriginal.fileLength, dragOriginal.start, dragOriginal.fileStart + delta);
            break;

        case Drag::fadeIn:
            changed.autoFadeIn = false;
            changed.fadeIn = juce::jlimit (0.0, changed.getLength() - changed.fadeOut, time - changed.start);
            changed.fadeInCurve = bend (dragOriginal.fadeInCurve);
            break;

        case Drag::fadeOut:
            changed.autoFadeOut = false;
            changed.fadeOut = juce::jlimit (0.0, changed.getLength() - changed.fadeIn, changed.end - time);
            changed.fadeOutCurve = bend (dragOriginal.fadeOutCurve);
            break;

        case Drag::none:
        case Drag::seek:
        case Drag::zoomRuler:
        case Drag::range:
        case Drag::move:
        case Drag::point:
        case Drag::gain:
        case Drag::warp:
        case Drag::take:
        case Drag::marquee:
        case Drag::tempo:
        case Drag::beatLine:
        case Drag::sectionNew:
        case Drag::sectionMove:
        case Drag::sectionStart:
        case Drag::sectionEnd:
        default:
            return;
    }

    changed.constrain();
    session.edit ([&] (Song& s)
    {
        if (auto* clip = s.findClip (changed.id))
            *clip = changed;

        if (! fading)
            s.updateCrossfades ({ changed.id });
    }, "clip" + juce::String (changed.id));
}

void ArrangeView::dragSelection (const juce::MouseEvent& e)
{
    // The clip under the mouse goes to the grid, the others keep their distance to it.
    const double grabbed = draggingPattern ? session.getSong().toSeconds (dragPatternOriginal.start) : dragOriginal.start;
    const double moved = snap (grabbed + toTime (e.x) - dragTime, e.mods) - grabbed;
    const int row = trackAt (juce::jmax (rulerHeight, e.y));

    // Fix: trackAt() returns -1 when mouse is below all tracks (in empty space).
    // Only apply vertical track offset if we're actually over a valid track row.
    // Otherwise keep clips on their original tracks (vertical offset = 0).
    const int verticalOffset = (row >= 0 && row < (int)session.getSong().tracks.size()) ? row - dragTrack : 0;

    session.edit ([&] (Song& s)
    {
        s.moveClips (dragClips, juce::jmax (0.0, dragClips.start + moved), verticalOffset);
        s.updateCrossfades (selection);
    }, "move");

    const auto& tracks = session.getSong().tracks;
    const auto owner = std::find_if (tracks.begin(), tracks.end(), [this] (const auto& t)
    {
        const auto isIt = [this] (const auto& clip) { return clip.id == selectedClip; };
        return std::any_of (t.clips.begin(), t.clips.end(), isIt) || std::any_of (t.noteClips.begin(), t.noteClips.end(), isIt);
    });

    if (owner != tracks.end() && owner->id != selectedTrack)
    {
        selectedTrack = owner->id;

        for (auto& header : headers)
            header->refresh (header->getTrackID() == selectedTrack);
    }
}

void ArrangeView::dragMarquee (const juce::MouseEvent& e)
{
    const auto lanes = getLanes();
    marquee = juce::Rectangle<int> ({ toX (marqueeStart.first), marqueeStart.second - scrollY }, e.getPosition());
    auto ids = marqueeKept;
    const auto& song = session.getSong();

    // Fix: Iterate over headers (which match visible rows) instead of track indices.
    // When groups are folded, track indices don't match visual row indices.
    for (int row = 0; row < (int) headers.size(); ++row)
    {
        if (getRowHeight (row) == 0)
            continue;

        const auto* track = song.findTrack (headers[(size_t) row]->getTrackID());
        if (track == nullptr)
            continue;

        const auto collect = [&] (const auto& clips, auto place)
        {
            for (const auto& clip : clips)
                if (getClipBounds (place (clip.start), place (clip.end), row).intersects (marquee))
                    ids.insert (clip.id);
        };
        collect (track->clips, [] (double seconds) { return seconds; });
        collect (track->noteClips, [&] (double beat) { return song.toSeconds (beat); });
    }

    marquee = marquee.getIntersection (lanes);

    if (ids != selection)
        selectClips (std::move (ids));

    repaint();
}

void ArrangeView::dragPattern (const juce::MouseEvent& e)
{
    const auto& before = dragPatternOriginal;
    auto changed = before;
    const auto& song = session.getSong();
    const double delta = song.toBeats (toTime (e.x)) - song.toBeats (dragTime), shortest = 0.25;
    const auto snapped = [&] (double beats) { return ! snapping || e.mods.isAltDown() ? beats : song.snap (beats, getSnapGrid()); };

    if (drag == Drag::slip)
    {
        const double grid = snapping && ! e.mods.isAltDown() ? getSnapGrid() : 1.0e-6;
        changed.contentStart = before.contentStart + std::round (delta / grid) * grid;
    }
    else if (drag == Drag::trimStart)
        changed.start = juce::jlimit (0.0, before.end - shortest, snapped (before.start + delta));
    else
        changed.end = juce::jmax (before.start + shortest, snapped (before.end + delta));

    session.edit ([&] (Song& s)
    {
        if (auto* clip = s.findNoteClip (changed.id))
            *clip = changed;
    }, "clip" + juce::String (changed.id));
}

void ArrangeView::mouseUp (const juce::MouseEvent& e)
{
    const auto action = std::exchange (drag, Drag::none);
    const bool moved = action == Drag::move;

    if (drawnTrack != 0 && drawnClip == 0 && ! session.isRecording()) // only a click: one bar
    {
        const auto bar = session.getSong().getBar (session.getSong().toBeats (juce::jmax (0.0, dragTime)));
        juce::int64 made = 0;
        session.edit ([&] (Song& s)
        {
            if (auto* track = s.findTrack (drawnTrack))
                made = s.addPattern (*track, bar.start, bar.start + bar.length, s.toBeats (juce::jmax (0.0, dragTime))).id;
        });
        select (drawnTrack, made);
    }

    sweeping = Sweep::none;
    stretching = false;
    drawnTrack = drawnClip = 0;

    if (action >= Drag::sectionNew)
        dropSection (action, e);

    marquee = {};

    if (std::exchange (clickedInSelection, false) && e.getDistanceFromDragStart() < 3)
        select (selectedTrack, selectedClip);

    if (action == Drag::take)
    {
        if (const auto range = std::exchange (swiped, {}); range.isEmpty())
            engine.seek (juce::jmax (0.0, dragTime));
        else
            session.edit ([&] (Song& s)
            {
                if (auto* track = s.findTrack (selectedTrack); track != nullptr && dragIndex < (int) track->takes.size())
                    track->useTake ((size_t) dragIndex, range.getStart(), range.getEnd(), s.nextID);
            });
    }

    dragIndex = lastDragIndex = -1;
    session.finishGesture();
    repaint();

    if (moved && onSelectionChanged)
        onSelectionChanged();
}

void ArrangeView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isAltDown())
        zoomTracks (std::exp (wheel.deltaY * 0.8));
    else if (e.mods.isCtrlDown() || e.y < rulerHeight)
        zoom (std::exp (wheel.deltaY * 1.2), e.x);
    else if (e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
        horizontal.setCurrentRangeStart (scrollSeconds - (e.mods.isShiftDown() ? wheel.deltaY : wheel.deltaX) * 300.0 / pixelsPerSecond, juce::sendNotificationSync);
    else
        vertical.setCurrentRangeStart (scrollY - wheel.deltaY * 200.0, juce::sendNotificationSync);
}

void ArrangeView::zoom (double factor, int aroundX)
{
    aroundX = juce::jmax (headerWidth, aroundX);
    const double fixed = toTime (aroundX);
    pixelsPerSecond = juce::jlimit (0.5, 1.0e6, pixelsPerSecond * factor);
    scrollSeconds = juce::jmax (0.0, fixed - (aroundX - headerWidth) / pixelsPerSecond);
    updateScrollBars();
    playheadX = getPlayheadX();
    repaint();
}

void ArrangeView::zoomToFit()
{
    if (const double length = session.getSong().getLength(); length > 0.0)
    {
        scrollSeconds = 0.0;
        zoom (getLanes().getWidth() * 0.96 / length / pixelsPerSecond, headerWidth);
    }
}

void ArrangeView::zoomAtPlayhead (double factor)
{
    // In the middle, if the playhead is out of sight
    const auto lanes = getLanes();
    const int x = getPlayheadX();
    zoom (factor, x >= headerWidth && x < lanes.getRight() ? x : lanes.getCentreX());
}

void ArrangeView::selectNeighbour (int direction)
{
    std::vector<juce::int64> visible;

    for (const auto& track : session.getSong().tracks)
        if (! session.getSong().isFolded (track))
            visible.push_back (track.id);

    if (visible.empty())
        return;

    const auto it = std::find (visible.begin(), visible.end(), selectedTrack);
    select (visible[(size_t) juce::jlimit (0, (int) visible.size() - 1, it == visible.end() ? 0 : (int) (it - visible.begin()) + direction)], 0);
}

void ArrangeView::normaliseSelection()      { session.normalise (selection); }
void ArrangeView::reverseSelection()        { editSelectedAudio ([] (Clip& c) { c.reverse(); }); }

//==============================================================================
void ArrangeView::splitAtPlayhead()
{
    const double time = engine.getPositionSeconds(), beat = session.getSong().toBeats (time);
    const auto& song = session.getSong();
    std::set<juce::int64> clips, right;

    // The selected clips the playhead is on, otherwise whatever is there on the selected track.
    for (const bool onlySelected : { true, false })
    {
        if (! clips.empty())
            break;

        for (const auto& track : song.tracks)
        {
            if (! onlySelected && track.id != selectedTrack)
                continue;

            for (const auto& clip : track.clips)
                if (time > clip.start && time < clip.end && (! onlySelected || isSelected (clip.id)))
                    clips.insert (clip.id);

            for (const auto& clip : track.noteClips)
                if (beat > clip.start && beat < clip.end && (! onlySelected || isSelected (clip.id)))
                    clips.insert (clip.id);
        }
    }

    if (clips.empty() || session.isRecording())
        return;

    session.edit ([&] (Song& s)
    {
        for (const auto id : clips)
            if (const auto made = s.findClip (id) != nullptr ? s.splitClip (id, time) : s.splitNoteClip (id, beat); made != 0)
                right.insert (made);
    });
    selectClips (std::move (right));
}

void ArrangeView::deleteSelection()
{
    if (selection.empty() && headerPicked)
        deleteTrack (selectedTrack);

    if (selection.empty() || session.isRecording())
        return;

    session.edit ([this] (Song& s)
    {
        for (const auto id : selection)
            s.removeClip (id);

        s.updateCrossfades ({});
    });
    select (selectedTrack, 0);
}

void ArrangeView::deleteTrack (juce::int64 trackID)
{
    const auto* track = session.getSong().findTrack (trackID);

    if (track == nullptr || trackID == Song::masterID || session.isRecording())
        return;

    // Then the one below is selected, or the last one.
    const auto name = track->name;
    const auto& tracks = session.getSong().tracks;
    const auto index = (size_t) (track - tracks.data());
    const bool wasSelected = selectedTrack == trackID;
    session.finishGesture();
    session.edit ([trackID] (Song& s) { s.removeTrack (trackID); });

    if (wasSelected)
        select (tracks.empty() ? 0 : tracks[juce::jmin (index, tracks.size() - 1)].id, 0);

    if (onTrackDeleted)
        onTrackDeleted (name);
}

void ArrangeView::muteSelection()
{
    if (! selection.empty() && ! session.isRecording())
        session.edit ([this] (Song& s) { s.toggleMute (selection); });
}

void ArrangeView::glueSelection()
{
    if (session.isRecording())
        return;

    juce::MouseCursor::showWaitCursor();
    auto ids = selection;
    const auto result = session.glue (ids);
    juce::MouseCursor::hideWaitCursor();

    if (result.wasOk())
        selectClips (std::move (ids));
    else if (onProblem)
        onProblem (result.getErrorMessage());
}

void ArrangeView::editSelectedAudio (const std::function<void (Clip&)>& change)
{
    session.edit ([&] (Song& s)
    {
        for (const auto id : selection)
            if (auto* clip = s.findClip (id))
                change (*clip);
    });
}

void ArrangeView::duplicateSelection()      { repeatSelection (1); }

void ArrangeView::repeatSelection (int times)
{
    const auto clips = session.getSong().copyClips (selection);

    if (clips.isEmpty() || session.isRecording())
        return;

    std::set<juce::int64> last;
    session.edit ([&] (Song& s)
    {
        for (int i = 1; i <= times; ++i)
        {
            last = s.pasteClips (clips, clips.getEnd (i));
            s.updateCrossfades (last);
        }
    });
    selectClips (std::move (last));
}

void ArrangeView::itemDropped (const SourceDetails& details)
{
    const auto* dragged = Browser::getDragged (details);
    if (dragged == nullptr)
        return;

    const auto& tracks = session.getSong().tracks;
    const int index = trackAt (details.localPosition.y);
    const juce::int64 targetTrack = juce::isPositiveAndBelow (index, (int) tracks.size()) ? tracks[(size_t) index].id : 0;

    if (dragged->midi != nullptr)
    {
        if (onMidiDropped)
            onMidiDropped (*dragged->midi, targetTrack, getDropTime (details.localPosition.x));
    }
    else if (dragged->plugin.has_value())
    {
        if (onPluginDropped)
            onPluginDropped (*dragged->plugin, targetTrack);
    }
    else if (! dragged->sound.has_value())
    {
        filesDropped ({ dragged->file.getFullPathName() }, details.localPosition.x, details.localPosition.y);
    }
    else if (onSoundDropped)
    {
        onSoundDropped (*dragged->sound, targetTrack);
    }
}

void ArrangeView::filesDropped (const juce::StringArray& files, int x, int y)
{
    const auto& tracks = session.getSong().tracks;
    const int index = trackAt (y);

    if (onFilesDropped)
        onFilesDropped (files, juce::isPositiveAndBelow (index, (int) tracks.size()) ? tracks[(size_t) index].id : 0, getDropTime (x));
}

double ArrangeView::getDropTime (int x) const
{
    return x < headerWidth ? 0.0 : juce::jmax (0.0, snap (toTime (x), juce::ModifierKeys::currentModifiers));
}

//==============================================================================
juce::AudioThumbnail& ArrangeView::getThumbnail (const juce::File& file)
{
    auto& thumbnail = thumbnails[file.getFullPathName()];

    if (thumbnail == nullptr)
    {
        thumbnail = std::make_unique<juce::AudioThumbnail> (256, formats, thumbnailCache);
        thumbnail->addChangeListener (this);
        thumbnail->setSource (new juce::FileInputSource (file));
    }

    return *thumbnail;
}

bool ArrangeView::paintSamples (juce::Graphics& g, const Clip& clip, juce::Rectangle<int> area, double from, double to)
{
    if (pixelsPerSecond * clip.stretch < 20000.0) // there are more samples than pixels anyway
        return false;

    const auto path = clip.file.getFullPathName();
    const auto range = std::minmax ({ clip.toFileTime (from), clip.toFileTime (to) });

    if (closeUp.path != path || range.first < closeUp.from || range.second > closeUp.to)
    {
        // A bit more than needed, so scrolling does not read the file for every pixel.
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (clip.file));

        if (reader == nullptr || reader->sampleRate <= 0.0)
            return false;

        const double margin = range.second - range.first;
        const auto first = (juce::int64) std::floor ((range.first - margin) * reader->sampleRate) - 2;
        const int count = (int) std::ceil (3.0 * margin * reader->sampleRate) + 5;
        closeUp.samples.setSize (2, count);
        reader->read (&closeUp.samples, 0, count, first, true, true);
        closeUp.path = path;
        closeUp.rate = reader->sampleRate;
        closeUp.first = first;
        closeUp.from = range.first - margin;
        closeUp.to = range.second + margin;
    }

    const double perSample = pixelsPerSecond * clip.stretch / closeUp.rate;

    if (perSample < 1.0)
        return false;

    const float middle = (float) area.getCentreY(), height = (float) area.getHeight() * 0.5f;
    const auto first = juce::jmax ((juce::int64) std::floor (range.first * closeUp.rate) - 1, closeUp.first);
    const auto last = juce::jmin ((juce::int64) std::ceil (range.second * closeUp.rate) + 1, closeUp.first + closeUp.samples.getNumSamples() - 1);
    juce::Path line;

    for (auto i = first; i <= last; ++i)
    {
        const double time = clip.toTime ((double) i / closeUp.rate);
        const auto x = (float) (headerWidth + (time - scrollSeconds) * pixelsPerSecond);
        const float value = juce::jlimit (-1.0f, 1.0f, clip.getGainAt (time) * closeUp.samples.getSample (0, (int) (i - closeUp.first)));
        const float y = middle - value * height;

        if (i == first)
            line.startNewSubPath (x, y);
        else
            line.lineTo (x, y);

        if (perSample >= 7.0)
            g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre ({ x, y }));
    }

    g.fillRect ((float) area.getX(), middle, (float) area.getWidth(), 0.5f);
    g.strokePath (line, juce::PathStrokeType (1.3f));
    return true;
}

void ArrangeView::paintWave (juce::Graphics& g, const Clip& clip, juce::Rectangle<int> area, juce::Rectangle<int> visible)
{
    auto& thumbnail = getThumbnail (clip.file);

    if (thumbnail.getTotalLength() <= 0.0)
        return;

    const double from = juce::jmax (clip.start, toTime (visible.getX())), to = juce::jmin (clip.end, toTime (visible.getRight()));
    const int x = toX (from);
    const juce::Rectangle<int> part (x, area.getY(), juce::jmax (1, toX (to) - x), area.getHeight());
    if (paintSamples (g, clip, part, from, to))
        return;

    const auto drawPart = [&] (juce::Rectangle<int> piece, double start, double end, float zoom)
    {
        if (! clip.reversed)
        {
            thumbnail.drawChannel (g, piece, clip.toFileTime (start), clip.toFileTime (end), 0, zoom);
            return;
        }

        const juce::Graphics::ScopedSaveState state (g);
        g.addTransform (juce::AffineTransform::scale (-1.0f, 1.0f, (float) piece.getCentreX(), 0.0f));
        thumbnail.drawChannel (g, piece, clip.toFileTime (end), clip.toFileTime (start), 0, zoom);
    };

    if (clip.gainCurve.isEmpty() && clip.warp.empty())
    {
        drawPart (part, from, to, juce::Decibels::decibelsToGain (clip.gain));
        return;
    }

    // The wave shows what comes out: pieces of the same volume and speed, in small steps where the volume changes.
    std::vector<int> stops;

    for (const auto& point : clip.warp)
        stops.push_back (toX (clip.toTime (point.file)));

    std::sort (stops.begin(), stops.end());
    const auto gainAt = [&] (int left) { return clip.getGainAt (juce::jlimit (from, to, toTime (left + 1))); };

    for (int left = part.getX(); left < part.getRight();)
    {
        const float gain = gainAt (left);
        const auto stop = std::upper_bound (stops.begin(), stops.end(), left);
        const int end = stop == stops.end() ? part.getRight() : juce::jmin (*stop, part.getRight());
        int right = juce::jmin (left + 3, end);

        while (right < end && juce::approximatelyEqual (gainAt (right), gain))
            right = juce::jmin (right + 3, end);

        drawPart (part.withX (left).withRight (right), juce::jmax (from, toTime (left)), juce::jmin (to, toTime (right)), gain);
        left = right;
    }
}

void ArrangeView::paintTakes (juce::Graphics& g, const Track& track, int row)
{
    const int count = (getRowHeight (row) - getMainHeight (row)) / takeHeight;
    const auto tint = Stage::getTint (track);

    for (int i = 0; i < juce::jmin (count, (int) track.takes.size()); ++i)
    {
        const auto& take = track.takes[(size_t) i];
        const auto lane = getLanes().withY (getRowY (row) + getMainHeight (row) + i * takeHeight).withHeight (takeHeight);
        const auto paintPart = [&] (const Clip& source, double from, double to, juce::Colour fill, juce::Colour wave)
        {
            const auto part = juce::Rectangle<int>::leftTopRightBottom (toX (from), lane.getY() + 1, juce::jmax (toX (from) + 1, toX (to)), lane.getBottom() - 1);
            const auto visible = part.getIntersection (getLanes()).getIntersection (g.getClipBounds());

            if (visible.isEmpty())
                return;

            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (visible);
            g.setColour (fill);
            g.fillRect (part);
            g.setColour (wave);
            paintWave (g, source, part.reduced (0, 2), visible);
        };

        g.setColour (Colours::line);
        g.fillRect (lane.withHeight (1));

        for (const auto& source : take.clips)
        {
            paintPart (source, source.start, source.end, Colours::panel, Colours::outline);

            // What is heard of it is bright.
            for (const auto& clip : track.clips)
                if (take.findSource (clip) == &source)
                    paintPart (source, juce::jmax (clip.start, source.start), juce::jmin (clip.end, source.end), Colours::clipBody (tint, false), Colours::clipContent (tint));

            if (drag == Drag::take && row == dragTrack && i == dragIndex && ! swiped.isEmpty())
                if (const auto part = swiped.getIntersectionWith ({ source.start, source.end }); ! part.isEmpty())
                    paintPart (source, part.getStart(), part.getEnd(), Colours::clipBody (tint, true), Colours::text);
        }
    }
}

void ArrangeView::addFade (juce::Path& path, const Clip& clip, bool atStart, juce::Rectangle<int> area) const
{
    const double length = atStart ? clip.fadeIn : clip.fadeOut;
    const auto lanes = getLanes();
    const int from = juce::jmax (lanes.getX() - 4, toX (atStart ? clip.start : clip.end - length)), to = juce::jmin (lanes.getRight() + 4, toX (atStart ? clip.start + length : clip.end));
    const float curve = atStart ? clip.fadeInCurve : clip.fadeOutCurve;

    for (int x = from; length > 0.0 && from < to; x = juce::jmin (to, x + 3))
    {
        const double time = toTime (x), done = (atStart ? time - clip.start : clip.end - time) / length;
        const float y = (float) area.getBottom() - Clip::getFadeGain ((float) done, curve) * (float) area.getHeight();

        if (x == from)
            path.startNewSubPath ((float) x, y);
        else
            path.lineTo ((float) x, y);

        if (x == to)
            break;
    }
}

void ArrangeView::paintCrossfade (juce::Graphics& g, const Clip& left, const Clip& right, int row)
{
    const auto bounds = getClipBounds (right.start, left.end, row).withTrimmedTop (14).withTrimmedBottom (1);
    const auto visible = bounds.getIntersection (getLanes()).getIntersection (g.getClipBounds());

    if (visible.isEmpty() || bounds.getWidth() < 4)
        return;

    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (visible);
    const auto tint = Stage::getTint (session.getSong().tracks[(size_t) row]);
    g.setColour (Colours::clipBody (tint, isSelected (left.id) || isSelected (right.id)));
    g.fillRect (bounds);
    g.setColour (Colours::clipContent (tint).withAlpha (0.35f));
    paintWave (g, left, bounds.withTrimmedBottom (1), visible);
    paintWave (g, right, bounds.withTrimmedBottom (1), visible);

    juce::Path lines;
    addFade (lines, left, false, bounds);
    addFade (lines, right, true, bounds);
    g.setColour (Colours::text);
    g.strokePath (lines, juce::PathStrokeType (1.5f));
    g.setColour (Colours::line);
    g.drawVerticalLine (bounds.getX(), (float) bounds.getY(), (float) bounds.getBottom());
    g.drawVerticalLine (bounds.getRight() - 1, (float) bounds.getY(), (float) bounds.getBottom());
}

/** What a clip lies on. The strip on top is for its name. */
static void paintBody (juce::Graphics& g, juce::Rectangle<int> bounds, juce::Colour tint, bool isSelected, bool isMuted)
{
    g.setColour (isMuted ? Colours::panel : Colours::clipBody (tint, isSelected));
    g.fillRoundedRectangle (bounds.toFloat(), 8.0f);
    g.setColour (isMuted ? Colours::tinted (Colours::panel, tint, 0.3f) : isSelected ? Colours::accent : tint);
    g.fillRoundedRectangle (bounds.toFloat().withHeight (15.0f), 8.0f);
    if (isSelected)
    {
        g.setColour (Colours::accent);
        g.drawRoundedRectangle (bounds.toFloat().reduced (0.5f), 8.0f, 1.2f);
    }
}

void ArrangeView::paintClip (juce::Graphics& g, const Clip& clip, juce::Rectangle<int> bounds, juce::Colour tint)
{
    const bool selected = isSelected (clip.id);
    const auto visible = bounds.getIntersection (getLanes()).getIntersection (g.getClipBounds());

    if (visible.isEmpty())
        return;

    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (visible);
    paintBody (g, bounds, tint, selected, clip.muted);
    g.setColour (clip.muted ? Colours::outline : Colours::clipContent (tint));
    paintWave (g, clip, bounds.withTrimmedTop (14).withTrimmedBottom (2), visible);
    auto& thumbnail = getThumbnail (clip.file);

    // Fades, with a handle at the top corners
    const float top = (float) bounds.getY();
    const float left = (float) bounds.getX(), right = (float) bounds.getRight();
    const float inX = (float) toX (clip.start + clip.fadeIn), outX = (float) toX (clip.end - clip.fadeOut);

    for (const bool atStart : { true, false })
    {
        juce::Path shade;
        addFade (shade, clip, atStart, bounds);

        if (shade.isEmpty())
            continue;

        const auto extent = shade.getBounds();
        shade.lineTo (extent.getRight(), top);
        shade.lineTo (extent.getX(), top);
        shade.closeSubPath();
        g.setColour (Colours::lane.withAlpha (0.65f));
        g.fillPath (shade);
    }

    paintTiming (g, clip, bounds);
    paintGainLine (g, clip, bounds);
    const bool missing = ! thumbnail.isFullyLoaded() ? false : thumbnail.getTotalLength() <= 0.0;
    const int nameX = juce::jmax (bounds.getX(), getLanes().getX()) + 14;
    g.setColour (missing ? Colours::red.brighter() : Colours::text);
    g.setFont (juce::FontOptions (12.0f));
    auto label = clip.file.getFileNameWithoutExtension();

    if (! juce::exactlyEqual (clip.stretch, 1.0))
        label << "  " << juce::roundToInt (clip.stretch * 100.0) << " %";

    if (! juce::exactlyEqual (clip.pitch, 0.0f))
        label << "  " << (clip.pitch > 0.0f ? "+" : "") << juce::roundToInt (clip.pitch) << " HT";

    if (! juce::exactlyEqual (clip.gain, 0.0f))
        label << "  " << (clip.gain > 0.0f ? "+" : "") << juce::String (clip.gain, 1).replaceCharacter ('.', ',') << " dB";

    if (! clip.warp.empty())
        label << "  Timing";

    if (clip.inverted)
        label << "  invertiert";

    if (clip.reversed)
        label << utf8 ("  rückwärts");

    if (clip.muted)
        label << "  stumm";

    g.drawText (missing ? "Datei fehlt: " + clip.file.getFileName() : label,
                nameX, bounds.getY() + 1, bounds.getRight() - nameX - 14, 14, juce::Justification::centredLeft);

    if (bounds.getWidth() >= 24)
    {
        g.setColour (Colours::text);
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ juce::jmax (inX, left + 5.0f), top + 6.0f }));
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ juce::jmin (outX, right - 5.0f), top + 6.0f }));
    }

    g.setColour (selected ? Colours::text : Colours::lane);
    g.drawRect (bounds);
}

void ArrangeView::paintPattern (juce::Graphics& g, const Track& track, const NoteClip& clip, juce::Rectangle<int> bounds)
{
    const auto visible = bounds.getIntersection (getLanes()).getIntersection (g.getClipBounds());

    if (visible.isEmpty())
        return;

    const bool selected = isSelected (clip.id);
    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (visible);
    const auto tint = Stage::getTint (track);
    paintBody (g, bounds, tint, selected, clip.muted);

    // The notes as the audience hears them, squeezed into the pitch range that is used
    int low = 127, high = 0;

    for (const auto& note : clip.notes)
    {
        low = juce::jmin (low, note.pitch);
        high = juce::jmax (high, note.pitch);
    }

    const auto toBeatX = [&] (double beat) { return toX (session.getSong().toSeconds (beat)); };
    const auto area = bounds.withTrimmedTop (16).withTrimmedBottom (3);
    const int range = juce::jmax (8, high - low + 1);
    const float height = (float) area.getHeight() / (float) range;
    const bool drums = track.instrument.type == Instrument::Type::drums;

    if (! clip.notes.empty())
    {
        for (auto pass = std::floor ((clip.start - clip.contentStart) / clip.patternLength + 1.0e-9); clip.contentStart + pass * clip.patternLength < clip.end - 1.0e-9; pass += 1.0)
        {
            const double origin = clip.contentStart + pass * clip.patternLength;
            const int edge = toBeatX (origin);

            if (edge > visible.getRight() || toBeatX (origin + clip.patternLength) < visible.getX())
                continue;

            if (edge > bounds.getX() + 1)
            {
                g.setColour (Colours::lane.withAlpha (0.6f));
                g.fillRect (edge, bounds.getY(), 1, bounds.getHeight());
            }

            g.setColour (clip.muted ? Colours::outline : Colours::clipContent (tint));

            for (const auto& note : clip.notes)
            {
                const double start = origin + note.start;

                if (note.start >= clip.patternLength || start < clip.start - 1.0e-6 || start >= clip.end)
                    continue;

                const int x = toBeatX (start), right = drums ? x + 3 : toBeatX (juce::jmin (clip.end, start + note.length));
                g.fillRect ((float) x, (float) area.getBottom() - (float) (note.pitch - low + 1) * height, (float) juce::jmax (2, right - x - 1), juce::jmax (1.5f, height - 1.0f));
            }
        }
    }

    const int nameX = juce::jmax (bounds.getX(), getLanes().getX()) + 5;
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (clip.variant != 0 ? juce::String::charToString ((juce::juce_wchar) ('A' + clip.variant - 1)) + "  " + track.name : track.name, nameX, bounds.getY() + 1, bounds.getRight() - nameX - 4, 14, juce::Justification::centredLeft);
    g.setColour (selected ? Colours::text : Colours::lane);
    g.drawRect (bounds);
}

void ArrangeView::paintRuler (juce::Graphics& g)
{
    const auto ruler = getLocalBounds().withHeight (rulerEnd).withTrimmedTop (sectionHeight).withTrimmedLeft (headerWidth).withTrimmedRight (barSize);
    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (ruler);
    g.setColour (Colours::panel);
    g.fillRect (ruler);

    const auto& song = session.getSong();

    if (song.punchOut > song.punchIn)
    {
        g.setColour ((song.punch ? Colours::red : Colours::accent).withAlpha (song.punch || song.loop ? 0.75f : 0.2f));
        g.fillRect (juce::Rectangle<int>::leftTopRightBottom (toX (song.punchIn), rulerEnd - 9, toX (song.punchOut), rulerEnd));
    }

    double step = getPixelsPerBeat() / pixelsPerSecond * song.beatsPerBar;
    int barsPerStep = 1;

    while (step * pixelsPerSecond < 46.0)
    {
        step *= 2.0;
        barsPerStep *= 2;
    }

    g.setFont (juce::FontOptions (12.0f));

    for (int bar = song.getBar (song.toBeats (scrollSeconds)).number / barsPerStep * barsPerStep;; bar += barsPerStep)
    {
        const int x = toX (song.toSeconds (song.getBarStart (bar)));

        if (x >= ruler.getRight())
            break;

        g.setColour (Colours::line.brighter (0.3f));
        g.fillRect (x, sectionHeight, 1, rulerEnd - sectionHeight);
        g.setColour (Colours::dim);
        g.drawText (juce::String (bar + 1), x + 4, sectionHeight + 2, 60, 16, juce::Justification::centredLeft);
    }

    for (const auto& metre : song.metres)
        if (const int x = toX (song.toSeconds (metre.beat)); x > ruler.getX() - 40 && x < ruler.getRight())
        {
            g.setColour (Colours::text);
            g.fillRect (x, sectionHeight, 2, rulerEnd - sectionHeight);
            g.drawText (juce::String (metre.beatsPerBar) + "/4", x + 5, sectionHeight + 15, 30, 14, juce::Justification::centredLeft);
        }

    // Closer than a bar the time in between helps more.
    if (step * pixelsPerSecond < 1500.0)
        return;

    double fine = 1.0;

    for (int i = 0; fine * pixelsPerSecond > (i % 3 == 0 ? 220.0 : 275.0) && fine > 2.0e-5; ++i) // 0.5, 0.2, 0.1 and so on
        fine *= i % 3 == 1 ? 0.4 : 0.5;

    const int digits = juce::jmax (0, (int) std::ceil (-std::log10 (fine) - 1.0e-6));
    g.setFont (juce::FontOptions (11.0f));

    for (auto i = (juce::int64) std::ceil (scrollSeconds / fine); toX ((double) i * fine) < ruler.getRight(); ++i)
    {
        const int x = toX ((double) i * fine);
        g.setColour (Colours::line);
        g.fillRect (x, sectionHeight + 16, 1, 5);
        g.setColour (Colours::dim);

        if (const double inBar = (double) i * fine - song.toSeconds (song.getBar (song.toBeats ((double) i * fine)).start); inBar * pixelsPerSecond < 30.0) // the bar has its number there
            continue;

        g.drawText (juce::String ((double) i * fine, digits).replaceCharacter ('.', ',') + " s", x + 3, sectionHeight + 4, 90, 14, juce::Justification::centredLeft);
    }
}

void ArrangeView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::lane);
    const auto lanes = getLanes();
    paintTrackSurface (g, getLocalBounds().withTrimmedTop (rulerHeight),
                       lanes.getY(), lanes.getX(), true);

    const int headersBottom = headers.empty() ? rulerHeight : juce::jmin (getHeight(), getRowY ((int) headers.size() - 1) + getRowHeight ((int) headers.size() - 1));
    if (headersBottom > rulerHeight)
    {
        g.setColour (Colours::panel);
        g.fillRect (0, rulerHeight, headerWidth, headersBottom - rulerHeight);
    }

    paintRuler (g);
    paintSections (g);
    paintTempo (g);
    paintLyrics (g);
    const auto& song = session.getSong();
    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (lanes);

    for (int i = 0; i < (int) headers.size(); ++i)
    {
        const juce::Rectangle<int> lane (lanes.getX(), getRowY (i), lanes.getWidth(), getRowHeight (i));
        const auto* track = song.findTrack (headers[(size_t) i]->getTrackID());
        const bool selected = headers[(size_t) i]->getTrackID() == selectedTrack;
        g.setColour (Colours::tinted (selected ? Colours::laneSelected : Colours::lane, track != nullptr ? Stage::getTint (*track) : Colours::lane, selected ? 0.24f : 0.12f));
        g.fillRect (lane.withTrimmedBottom (1));
    }

    if (song.tracks.empty())
    {
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (15.0f));
        g.drawText (utf8 ("Noch keine Spur. \"+ Spur\" legt eine an, Audiodateien und Sounds lassen sich hierher ziehen."), lanes, juce::Justification::centred);
    }

    const double grid = getGrid();
    const int bars = juce::jmax (1, juce::roundToInt (grid / song.beatsPerBar));

    for (int bar = song.getBar (song.toBeats (scrollSeconds)).number / bars * bars;; bar += bars)
    {
        const double start = song.getBarStart (bar), next = song.getBarStart (bar + 1);

        if (toX (song.toSeconds (start)) >= lanes.getRight())
            break;

        g.setColour (Colours::line.withAlpha (0.9f));
        g.fillRect (toX (song.toSeconds (start)), lanes.getY(), 1, lanes.getHeight());
        g.setColour (Colours::line.withAlpha (0.35f));

        for (int i = 1; start + i * grid < next - 1.0e-6; ++i)
            if (const int x = toX (song.toSeconds (start + i * grid)); x >= lanes.getRight())
                break;
            else if (x >= lanes.getX())
                g.fillRect (x, lanes.getY(), 1, lanes.getHeight());
    }

    const bool recording = session.isRecording();

    for (int i = 0; i < (int) song.tracks.size(); ++i)
    {
        const auto& track = song.tracks[(size_t) i];

        if (getRowHeight (i) == 0)
            continue;

        if (track.role == Track::Role::group)
            paintGroup (g, track, i);

        for (const auto& clip : track.clips)
            paintClip (g, clip, getClipBounds (clip.start, clip.end, i), Stage::getTint (track));

        for (const auto& clip : track.clips)
            for (const auto& other : track.clips)
                if (clip.start < other.start && clip.end > other.start && clip.end < other.end && ! clip.muted && ! other.muted && other.fadeIn > 0.0 && clip.fadeOut > 0.0)
                    paintCrossfade (g, clip, other, i);

        for (const auto& clip : track.noteClips)
            paintPattern (g, track, clip, getClipBounds (song.toSeconds (clip.start), song.toSeconds (clip.end), i));

        if (track.isFrozen())
        {
            // Everything stays visible, but further away. The line shows how far the file goes, with what rings out.
            g.setColour (Colours::lane.withAlpha (0.55f));
            g.fillRect (lanes.getX(), getRowY (i), lanes.getWidth(), getMainHeight (i) - 1);
            g.setColour (Colours::wave.withAlpha (0.8f));
            g.fillRect (getClipBounds (0.0, track.frozenLength, i).removeFromBottom (2));
        }

        paintTakes (g, track, i);

        if (! recording || ! session.isRecordingTo (track))
            continue;

        const double now = juce::jmin (engine.getPositionSeconds(), session.getRecordEnd());

        if (now <= session.getRecordStart())
            continue;

        const auto area = juce::Rectangle<int>::leftTopRightBottom (toX (session.getRecordStart()), getRowY (i) + 2,
                                                                    toX (now), getRowY (i) + getMainHeight (i) - 3);

        if (! track.isInstrument())
        {
            g.setColour (Colours::red.darker (0.9f));
            g.fillRect (area);
        }

        g.setColour (Colours::red);
        g.drawRect (area);
    }

    for (int i = 0; i < (int) headers.size(); ++i)
        if (getRowHeight (i) > 0)
            paintCurve (g, i);

    if (! song.tracks.empty() && juce::approximatelyEqual (song.getLength(), 0.0) && std::none_of (song.tracks.begin(), song.tracks.end(), [] (const auto& t) { return t.isInstrument(); }))
    {
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (16.0f));
        g.drawText (utf8 ("Audio- oder MIDI-Dateien hier ablegen oder über \"+ Spur\" eine neue Spur anlegen"), lanes, juce::Justification::centred);
    }
}

/** What is in a group, as narrow bars, one line for each track. */
void ArrangeView::paintGroup (juce::Graphics& g, const Track& group, int row)
{
    const auto& song = session.getSong();
    std::vector<const Track*> members;

    for (const auto& track : song.tracks)
        if (track.role == Track::Role::track && track.output == group.id)
            members.push_back (&track);

    if (members.empty())
        return;

    const auto lane = juce::Rectangle<int> (getLanes().getX(), getRowY (row) + 5, getLanes().getWidth(), getMainHeight (row) - 11);
    const float height = juce::jmin (12.0f, (float) lane.getHeight() / (float) members.size());

    for (size_t i = 0; i < members.size(); ++i)
    {
        const auto& track = *members[i];
        const float y = (float) lane.getY() + (float) i * height;
        g.setColour (Stage::getTint (track));
        const auto paintBar = [&] (double from, double to)
        {
            const float x = (float) toX (from);
            g.fillRect (x, y, juce::jmax (2.0f, (float) toX (to) - x - 1.0f), juce::jmax (1.0f, height - 2.0f));
        };

        for (const auto& clip : track.clips)
            paintBar (clip.start, clip.end);

        for (const auto& clip : track.noteClips)
            paintBar (song.toSeconds (clip.start), song.toSeconds (clip.end));
    }
}

void ArrangeView::dragTrackTo (juce::int64 trackID, juce::Point<int> position)
{
    const auto& tracks = session.getSong().tracks;
    const auto lanes = getLanes();

    if (draggedTrack != trackID)
    {
        endTrackDrag();
        draggedTrack = trackID;

        for (auto& header : headers)
            if (const auto* track = session.getSong().findTrack (header->getTrackID()); track != nullptr)
            {
                if (track->id == trackID)
                {
                    draggedHeader = header->createComponentSnapshot (header->getLocalBounds());
                    draggedOffset = juce::jlimit (0, juce::jmax (0, header->getHeight() - 1), position.y - (header->getY() + headerArea.getY()));
                }

                if (track->id == trackID || session.getSong().liesIn (*track, trackID))
                    header->setAlpha (0.35f);
            }
    }

    // Near the edge the list moves along. The mouse repeats its events for that.
    constexpr int edge = 24;
    const int before = scrollY;

    if (position.y < lanes.getY() + edge)
        scrollY -= juce::jmin (edge, lanes.getY() + edge - position.y);
    else if (position.y > lanes.getBottom() - edge)
        scrollY += juce::jmin (edge, position.y - lanes.getBottom() + edge);

    if (scrollY != before)
        updateScrollBars();

    const int y = juce::jlimit (lanes.getY(), juce::jmax (lanes.getY(), lanes.getBottom() - 1), position.y), row = trackAt (y);
    const bool isTrack = juce::isPositiveAndBelow (row, (int) tracks.size());
    dropPlace = session.getSong().getPlaceAt (trackID, isTrack ? tracks[(size_t) row].id : 0, isTrack && y >= getRowY (row) + getRowHeight (row) / 2);
    draggedY = y - draggedOffset;
    repaint();
}

void ArrangeView::endTrackDrag()
{
    draggedTrack = 0;
    draggedHeader = {};

    for (auto& header : headers)
        header->setAlpha (1.0f);

    repaint();
}

void ArrangeView::dropTrack()
{
    const auto id = draggedTrack;
    endTrackDrag();

    if (id != 0 && dropPlace.moves && ! session.isRecording())
        session.edit ([id, place = dropPlace] (Song& s) { s.moveTrack (id, place.before, place.group); });
}

void ArrangeView::moveSelectedTrack (int direction)
{
    if (selectedTrack != 0 && selectedTrack != Song::masterID && ! session.isRecording())
        session.edit ([id = selectedTrack, direction] (Song& s) { s.stepTrack (id, direction); });
}

void ArrangeView::paintOverChildren (juce::Graphics& g)
{
    if (! splitLine.isEmpty())
    {
        g.setColour (Colours::text);
        g.fillRect (splitLine);
    }

    if (! marquee.isEmpty())
    {
        g.setColour (Colours::text.withAlpha (0.15f));
        g.fillRect (marquee);
        g.setColour (Colours::text);
        g.drawRect (marquee);
    }

    if (draggedTrack != 0)
    {
        const juce::Graphics::ScopedSaveState state (g);
        const auto lanes = getLanes();
        g.reduceClipRegion (0, lanes.getY(), lanes.getRight(), lanes.getHeight());

        if (dropPlace.moves)
        {
            int y = lanes.getY() - scrollY;

            for (int row = 0; row < (int) session.getSong().tracks.size(); ++row)
                if (session.getSong().tracks[(size_t) row].id == dropPlace.above)
                    y = getRowY (row) + getRowHeight (row);

            const int left = dropPlace.group != 0 ? 14 : 0;
            g.setColour (Colours::text);
            g.fillRect (left, juce::jmax (lanes.getY(), y - 1), lanes.getRight() - left, 3);
        }

        g.setOpacity (0.92f);
        g.drawImageAt (draggedHeader, 0, draggedY);
        g.setColour (Colours::accent);
        g.drawRect (0, draggedY, draggedHeader.getWidth(), draggedHeader.getHeight());
    }

    if (playheadX < headerWidth || playheadX >= getWidth() - barSize)
        return;

    g.setColour (session.isRecording() ? Colours::red : Colours::text);
    g.fillRect (playheadX, sectionHeight, 1, getHeight() - barSize - sectionHeight);
    juce::Path marker;
    const auto top = (float) sectionHeight;
    marker.addTriangle ((float) playheadX - 5.0f, top, (float) playheadX + 6.0f, top, (float) playheadX + 0.5f, top + 8.0f);
    g.fillPath (marker);
}

//==============================================================================
void ArrangeView::setTool (Tool next)
{
    tool = next;
    repaint (std::exchange (splitLine, {}));

    // The pointer looks like the button, with a dark rim so that it can be seen on light clips.
    if (tool != Tool::select && toolCursors.count (tool) == 0)
    {
        juce::Image image (juce::Image::ARGB, 48, 48, true);
        {
            juce::Graphics g (image);
            const auto scale = juce::AffineTransform::scale (2.0f).translated (4.0f, 4.0f);
            g.setColour (juce::Colours::black);
            g.strokePath (getToolIcon (tool), juce::PathStrokeType (3.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), scale);
            g.setColour (juce::Colours::white);
            g.strokePath (getToolIcon (tool), juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), scale);
        }
        const auto tip = tool == Tool::draw ? juce::Point<int> (5, 19) : tool == Tool::split ? juce::Point<int> (12, 4) : juce::Point<int> (12, 12);
        toolCursors[tool] = juce::MouseCursor (juce::ScaledImage (image, 2.0), tip);
    }

    if (tool == Tool::select)
        setMouseCursor (juce::MouseCursor::NormalCursor);
}

bool ArrangeView::hasSelection() const
{
    if (selection.empty())
        return false;

    const auto isIn = [this] (const auto& clip) { return isSelected (clip.id); };
    const auto& tracks = session.getSong().tracks;
    return std::any_of (tracks.begin(), tracks.end(), [&] (const auto& t) { return std::any_of (t.clips.begin(), t.clips.end(), isIn) || std::any_of (t.noteClips.begin(), t.noteClips.end(), isIn); });
}

const Clip* ArrangeView::getSelectedAudio() const
{
    for (const auto& track : session.getSong().tracks)
        for (const auto& clip : track.clips)
            if (isSelected (clip.id))
                return &clip;

    return nullptr;
}

void ArrangeView::setSelectedGain (float decibels)
{
    session.edit ([&] (Song& s)
    {
        for (const auto id : selection)
            if (auto* clip = s.findClip (id))
                clip->gain = decibels;
    }, "clipGain");
}

void ArrangeView::setSelectedPitch (float semitones)
{
    session.edit ([&] (Song& s)
    {
        for (const auto id : selection)
            if (auto* clip = s.findClip (id))
                clip->pitch = semitones;
    }, "clipPitch");
}

void ArrangeView::mouseExit (const juce::MouseEvent&)       { repaint (std::exchange (splitLine, {})); }

void ArrangeView::updateSplitLine (const juce::MouseEvent& e)
{
    juce::Rectangle<int> next;

    if (tool == Tool::split && ! session.isRecording())
        if (const auto hit = hitTestClip (e.getPosition()); hit.clipID != 0)
        {
            const int row = trackAt (e.y);
            next = juce::Rectangle<int> (toX (juce::jmax (0.0, snap (toTime (e.x), e.mods))), getRowY (row) + 2, 1, getMainHeight (row) - 5).getIntersection (getLanes());
        }

    if (next != splitLine)
    {
        repaint (std::exchange (splitLine, next));
        repaint (splitLine);
    }
}

bool ArrangeView::useTool (const juce::MouseEvent& e, Hit hit)
{
    auto song = session.getSong();

    if (! getLanes().contains (e.getPosition()) || ! juce::isPositiveAndBelow (dragTrack, (int) song.tracks.size()))
        return false;

    const auto& track = song.tracks[(size_t) dragTrack];
    const auto hint = [this] (const char* text) { if (onHint) onHint (utf8 (text)); };

    if (tool == Tool::draw)
    {
        if (hit.clipID != 0)
            return false;

        select (track.id, 0);

        if (track.isInstrument())
            drawnTrack = track.id;
        else
            hint ("Zeichnen legt Patterns an und funktioniert nur auf Instrumentenspuren.");

        return true;
    }

    if (hit.clipID == 0)
        return false;

    const auto* pattern = song.findNoteClip (hit.clipID);
    const auto* audio = song.findClip (hit.clipID);

    if (pattern == nullptr && audio == nullptr)
        return false;

    switch (tool)
    {
        case Tool::split:
        {
            const double time = juce::jmax (0.0, snap (dragTime, e.mods));
            juce::int64 made = 0;
            session.edit ([&] (Song& s) { made = audio != nullptr ? s.splitClip (hit.clipID, time) : s.splitNoteClip (hit.clipID, s.toBeats (time)); });

            if (made != 0)
                select (track.id, made);
            else
                hint ("Der Rasterpunkt liegt am Clip-Rand. Feineres Raster wählen oder Alt halten.");

            repaint (std::exchange (splitLine, {}));
            return true;
        }

        case Tool::erase:
            sweeping = Sweep::erase;
            sweep (e.getPosition());
            return true;

        case Tool::mute:
            sweeping = (audio != nullptr ? audio->muted : pattern->muted) ? Sweep::unmute : Sweep::mute;
            sweep (e.getPosition());
            return true;

        case Tool::glue:
        {
            if (! isSelected (hit.clipID) || selection.size() < 2)
            {
                // With the next one on the track
                juce::int64 next = 0;
                double start = 0.0;
                const auto look = [&] (const auto& clips, double from)
                {
                    for (const auto& clip : clips)
                        if (clip.id != hit.clipID && clip.start >= from && (next == 0 || clip.start < start))
                        {
                            next = clip.id;
                            start = clip.start;
                        }
                };

                if (audio != nullptr)
                    look (track.clips, audio->start);
                else
                    look (track.noteClips, pattern->start);

                if (next == 0)
                {
                    hint ("Rechts davon liegt kein weiterer Clip auf dieser Spur.");
                    return true;
                }

                select (track.id, hit.clipID);
                selection.insert (next);
            }

            glueSelection();
            return true;
        }

        case Tool::slip:
        case Tool::stretch:
        case Tool::fade:
            if (tool != Tool::slip && audio == nullptr)
            {
                hint (tool == Tool::fade ? "Fades gibt es nur bei Audio-Clips." : "Time-Stretch funktioniert nur mit Audio-Clips.");
                return true;
            }

            select (track.id, hit.clipID);
            draggingPattern = pattern != nullptr;

            if (draggingPattern)
                dragPatternOriginal = *pattern;
            else
                dragOriginal = *audio;

            // The nearer end follows the mouse.
            stretching = tool == Tool::stretch;

            if (tool == Tool::slip)
                drag = Drag::slip;
            else if (dragTime < (audio->start + audio->end) * 0.5)
                drag = stretching ? Drag::trimStart : Drag::fadeIn;
            else
                drag = stretching ? Drag::trimEnd : Drag::fadeOut;

            return true;

        case Tool::select:
        case Tool::draw:
        default:
            return false;
    }
}

void ArrangeView::sweep (juce::Point<int> position)
{
    const auto hit = hitTestClip (position);

    if (hit.clipID == 0)
        return;

    session.edit ([&] (Song& s)
    {
        if (sweeping == Sweep::erase)
        {
            s.removeClip (hit.clipID);
            s.updateCrossfades ({});
        }
        else if (auto* clip = s.findClip (hit.clipID))
            clip->muted = sweeping == Sweep::mute;
        else if (auto* pattern = s.findNoteClip (hit.clipID))
            pattern->muted = sweeping == Sweep::mute;
    }, "sweep");

    if (sweeping == Sweep::erase && isSelected (hit.clipID))
        select (selectedTrack, 0);
}

void ArrangeView::dragNewPattern (const juce::MouseEvent& e)
{
    const auto& song = session.getSong();
    const double grid = juce::jmax (0.25, snapping && ! e.mods.isAltDown() ? getSnapGrid() : 0.25);
    const double a = juce::jmax (0.0, song.toBeats (dragTime)), b = juce::jmax (0.0, song.toBeats (toTime (e.x)));
    const double from = std::floor (juce::jmin (a, b) / grid + 1.0e-6) * grid, to = juce::jmax (from + grid, std::ceil (juce::jmax (a, b) / grid - 1.0e-6) * grid);
    juce::int64 made = 0;
    session.edit ([&] (Song& s)
    {
        if (drawnClip != 0)
            s.removeClip (drawnClip);

        if (auto* track = s.findTrack (drawnTrack))
            made = s.addPattern (*track, from, to, a).id;
    }, "draw");
    drawnClip = made;
    select (drawnTrack, made);
}
