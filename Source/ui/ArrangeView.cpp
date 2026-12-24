#include "ArrangeView.h"

ArrangeView::ArrangeView (Session& s, PlaybackEngine& e)  : session (s), engine (e)
{
    formats.registerBasicFormats();
    addAndMakeVisible (headerArea);
    headerArea.setInterceptsMouseClicks (false, true);

    for (auto* bar : { &horizontal, &vertical })
    {
        bar->setAutoHide (false);
        bar->addListener (this);
        addAndMakeVisible (bar);
    }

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
    const auto& tracks = session.getSong().tracks;
    const bool same = std::equal (tracks.begin(), tracks.end(), headers.begin(), headers.end(),
                                  [] (const auto& track, const auto& header) { return track.id == header->getTrackID(); });

    if (session.getSong().findTrack (selectedTrack) == nullptr)
        selectedTrack = tracks.empty() ? 0 : tracks.front().id;

    if (! same)
    {
        headers.clear();

        for (const auto& track : tracks)
        {
            auto& header = headers.emplace_back (std::make_unique<TrackHeader> (session, engine, track.id));
            header->getInputNames = [this] { return getInputNames ? getInputNames() : juce::StringArray(); };
            header->onSelect = [this, id = track.id]
            {
                selectedTrack = id;

                for (auto& h : headers)
                    h->refresh (h->getTrackID() == id);

                repaint();
            };
            headerArea.addAndMakeVisible (*header);
        }

        resized();
    }

    for (auto& header : headers)
        header->refresh (header->getTrackID() == selectedTrack);

    updateScrollBars();
}

void ArrangeView::updateScrollBars()
{
    const auto lanes = getLanes();
    const double visible = juce::jmax (1.0, lanes.getWidth() / pixelsPerSecond);
    const double total = juce::jmax (session.getSong().getLength() + visible * 0.5, scrollSeconds + visible, visible);
    horizontal.setRangeLimits (0.0, total, juce::dontSendNotification);
    horizontal.setCurrentRange (scrollSeconds, visible, juce::dontSendNotification);

    const int contentHeight = (int) headers.size() * trackHeight;
    scrollY = juce::jlimit (0, juce::jmax (0, contentHeight - lanes.getHeight()), scrollY);
    vertical.setRangeLimits (0.0, juce::jmax (contentHeight, lanes.getHeight(), 1), juce::dontSendNotification);
    vertical.setCurrentRange (scrollY, juce::jmax (1, lanes.getHeight()), juce::dontSendNotification);

    for (size_t i = 0; i < headers.size(); ++i)
        headers[i]->setBounds (0, (int) i * trackHeight - scrollY, headerWidth, trackHeight);
}

void ArrangeView::scrollBarMoved (juce::ScrollBar* bar, double start)
{
    if (bar == &horizontal)
        scrollSeconds = start;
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
    updateScrollBars();
}

juce::Rectangle<int> ArrangeView::getLanes() const
{
    return getLocalBounds().withTrimmedLeft (headerWidth).withTrimmedTop (rulerHeight).withTrimmedRight (barSize).withTrimmedBottom (barSize);
}

juce::Rectangle<int> ArrangeView::getClipBounds (const Clip& clip, int trackIndex) const
{
    const int left = toX (clip.start), right = juce::jmax (left + 2, toX (clip.end));
    return { left, rulerHeight + trackIndex * trackHeight - scrollY + 2, right - left, trackHeight - 5 };
}

//==============================================================================
void ArrangeView::update()
{
    const bool recording = engine.isRecording();

    for (auto& header : headers)
        header->updateMeters();

    const auto lanes = getLanes();
    const int x = getPlayheadX();

    // Turn the page when the playhead runs out of view.
    if (engine.isPlaying() && drag == Drag::none && (x > lanes.getRight() || x < lanes.getX() - 1) && engine.getPositionSeconds() >= 0.0)
    {
        scrollSeconds = juce::jmax (0.0, engine.getPositionSeconds());
        updateScrollBars();
        playheadX = getPlayheadX();
        repaint();
        return;
    }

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
double ArrangeView::getGrid() const
{
    const double beat = session.getSong().getBeatLength(), bar = session.getSong().getBarLength();

    for (const double step : { beat / 4.0, beat / 2.0, beat })
        if (step * pixelsPerSecond >= 14.0)
            return step;

    double step = bar;

    while (step * pixelsPerSecond < 14.0)
        step *= 2.0;

    return step;
}

double ArrangeView::snap (double seconds, const juce::ModifierKeys& mods) const
{
    if (! snapping || mods.isAltDown())
        return seconds;

    const double grid = getGrid();
    return std::round (seconds / grid) * grid;
}

ArrangeView::Hit ArrangeView::hitTestClip (juce::Point<int> point) const
{
    const int index = trackAt (point.y);
    const auto& tracks = session.getSong().tracks;

    if (! getLanes().contains (point) || index < 0 || index >= (int) tracks.size())
        return {};

    // The last clip is drawn on top.
    const auto& clips = tracks[(size_t) index].clips;

    for (auto clip = clips.rbegin(); clip != clips.rend(); ++clip)
    {
        const auto bounds = getClipBounds (*clip, index);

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

    return {};
}

void ArrangeView::mouseMove (const juce::MouseEvent& e)
{
    switch (hitTestClip (e.getPosition()).action)
    {
        case Drag::trimStart:
        case Drag::trimEnd:     setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); break;
        case Drag::fadeIn:
        case Drag::fadeOut:     setMouseCursor (juce::MouseCursor::PointingHandCursor); break;
        case Drag::none:
        case Drag::seek:
        case Drag::punch:
        case Drag::move:
        default:                setMouseCursor (juce::MouseCursor::NormalCursor); break;
    }
}

void ArrangeView::mouseDown (const juce::MouseEvent& e)
{
    drag = Drag::none;
    session.finishGesture();

    if (engine.isRecording() || e.x < headerWidth)
        return;

    dragTime = toTime (e.x);

    if (e.y < rulerHeight)
    {
        drag = e.mods.isRightButtonDown() || e.mods.isShiftDown() ? Drag::punch : Drag::seek;
        dragTime = juce::jmax (0.0, snap (dragTime, e.mods));

        if (drag == Drag::seek)
            engine.seek (dragTime);

        return;
    }

    const auto& tracks = session.getSong().tracks;
    dragTrack = trackAt (e.y);

    if (juce::isPositiveAndBelow (dragTrack, (int) tracks.size()))
        selectedTrack = tracks[(size_t) dragTrack].id;

    const auto hit = hitTestClip (e.getPosition());
    selectedClip = hit.clipID;
    rebuild();
    repaint();

    if (hit.clipID == 0)
    {
        if (getLanes().contains (e.getPosition()))
            engine.seek (juce::jmax (0.0, snap (dragTime, e.mods)));

        return;
    }

    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu menu;
        menu.addItem ("Am Abspielkopf teilen (S)", [this] { splitAtPlayhead(); });
        menu.addItem ("Verdoppeln (Strg+D)", [this] { duplicateSelection(); });
        menu.addItem (utf8 ("Löschen (Entf)"), [this] { deleteSelection(); });
        menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
        return;
    }

    auto song = session.getSong();
    dragOriginal = *song.findClip (hit.clipID);
    drag = hit.action;
}

void ArrangeView::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Drag::none || engine.isRecording())
        return;

    const double time = toTime (e.x);

    if (drag == Drag::seek)
    {
        engine.seek (juce::jmax (0.0, snap (time, e.mods)));
        return;
    }

    if (e.getDistanceFromDragStart() < 3)
        return;

    if (drag == Drag::punch)
    {
        const double other = juce::jmax (0.0, snap (time, e.mods));
        session.edit ([&] (Song& s)
        {
            s.punchIn = juce::jmin (dragTime, other);
            s.punchOut = juce::jmax (dragTime, other);
            s.punch = s.punchOut > s.punchIn;
        }, "punch");
        return;
    }

    auto changed = dragOriginal;
    const double delta = time - dragTime;
    const double shortest = 0.01;

    switch (drag)
    {
        case Drag::move:
            changed.moveBy (juce::jmax (0.0, snap (dragOriginal.start + delta, e.mods)) - dragOriginal.start);
            break;

        case Drag::trimStart:
            changed.start = juce::jlimit (0.0, dragOriginal.end - shortest, snap (dragOriginal.start + delta, e.mods));
            break;

        case Drag::trimEnd:
            changed.end = juce::jmax (dragOriginal.start + shortest, snap (dragOriginal.end + delta, e.mods));
            break;

        case Drag::fadeIn:
            changed.fadeIn = juce::jlimit (0.0, changed.getLength() - changed.fadeOut, time - changed.start);
            break;

        case Drag::fadeOut:
            changed.fadeOut = juce::jlimit (0.0, changed.getLength() - changed.fadeIn, changed.end - time);
            break;

        case Drag::none:
        case Drag::seek:
        case Drag::punch:
        default:
            return;
    }

    changed.constrain();
    const int target = drag == Drag::move ? trackAt (juce::jmax (rulerHeight, e.y)) : -1;

    session.edit ([&] (Song& s)
    {
        Track* owner = nullptr;
        auto* clip = s.findClip (changed.id, &owner);

        if (clip == nullptr)
            return;

        *clip = changed;

        if (juce::isPositiveAndBelow (target, (int) s.tracks.size()) && &s.tracks[(size_t) target] != owner)
        {
            s.removeClip (changed.id);
            s.tracks[(size_t) target].clips.push_back (changed);
        }
    }, "clip" + juce::String (changed.id));
}

void ArrangeView::mouseUp (const juce::MouseEvent&)
{
    drag = Drag::none;
    session.finishGesture();
}

void ArrangeView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCtrlDown())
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
    pixelsPerSecond = juce::jlimit (0.5, 20000.0, pixelsPerSecond * factor);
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

//==============================================================================
void ArrangeView::splitAtPlayhead()
{
    const double time = engine.getPositionSeconds();
    const auto trackID = selectedTrack;
    auto song = session.getSong();
    juce::int64 clipID = 0;

    // The selected clip if the playhead is on it, otherwise whatever is there on the selected track.
    if (const auto* clip = song.findClip (selectedClip); clip != nullptr && time > clip->start && time < clip->end)
        clipID = clip->id;
    else if (const auto* track = song.findTrack (trackID))
        for (const auto& c : track->clips)
            if (time > c.start && time < c.end)
                clipID = c.id;

    if (clipID != 0)
        session.edit ([&] (Song& s) { selectedClip = s.splitClip (clipID, time); });
}

void ArrangeView::deleteSelection()
{
    if (selectedClip != 0 && ! engine.isRecording())
        session.edit ([id = std::exchange (selectedClip, 0)] (Song& s) { s.removeClip (id); });
}

void ArrangeView::duplicateSelection()
{
    if (auto current = session.getSong(); current.findClip (selectedClip) == nullptr)
        return;

    session.edit ([this] (Song& s)
    {
        Track* track = nullptr;

        if (const auto* clip = s.findClip (selectedClip, &track))
        {
            auto copy = *clip;
            copy.id = s.nextID++;
            copy.moveBy (clip->getLength());
            track->clips.push_back (copy);
            selectedClip = copy.id;
        }
    });
}

void ArrangeView::filesDropped (const juce::StringArray& files, int x, int y)
{
    const auto& tracks = session.getSong().tracks;
    const int index = trackAt (y);
    const double time = x < headerWidth ? 0.0 : juce::jmax (0.0, snap (toTime (x), juce::ModifierKeys::currentModifiers));

    if (onFilesDropped)
        onFilesDropped (files, juce::isPositiveAndBelow (index, (int) tracks.size()) ? tracks[(size_t) index].id : 0, time);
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

void ArrangeView::paintClip (juce::Graphics& g, const Clip& clip, juce::Rectangle<int> bounds)
{
    const bool selected = clip.id == selectedClip;
    const auto visible = bounds.getIntersection (getLanes()).getIntersection (g.getClipBounds());

    if (visible.isEmpty())
        return;

    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (visible);
    g.setColour (selected ? Colours::clipSelected : Colours::clip);
    g.fillRect (bounds);

    auto& thumbnail = getThumbnail (clip.file);

    if (thumbnail.getTotalLength() > 0.0)
    {
        const double from = juce::jmax (clip.start, toTime (visible.getX())), to = juce::jmin (clip.end, toTime (visible.getRight()));
        const int x = toX (from);
        g.setColour (Colours::wave);
        thumbnail.drawChannel (g, { x, bounds.getY() + 14, juce::jmax (1, toX (to) - x), bounds.getHeight() - 16 },
                               from - clip.fileStart, to - clip.fileStart, 0, 1.0f);
    }

    // Fades, with a handle at the top corners
    const float top = (float) bounds.getY(), bottom = (float) bounds.getBottom();
    const float left = (float) bounds.getX(), right = (float) bounds.getRight();
    const float inX = (float) toX (clip.start + clip.fadeIn), outX = (float) toX (clip.end - clip.fadeOut);
    juce::Path shade;
    shade.addTriangle (left, top, inX, top, left, bottom);
    shade.addTriangle (right, top, outX, top, right, bottom);
    g.setColour (Colours::lane.withAlpha (0.65f));
    g.fillPath (shade);

    const bool missing = ! thumbnail.isFullyLoaded() ? false : thumbnail.getTotalLength() <= 0.0;
    const int nameX = juce::jmax (bounds.getX(), getLanes().getX()) + 14;
    g.setColour (missing ? Colours::red.brighter() : Colours::text);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (missing ? "Datei fehlt: " + clip.file.getFileName() : clip.file.getFileNameWithoutExtension(),
                nameX, bounds.getY() + 1, bounds.getRight() - nameX - 14, 14, juce::Justification::centredLeft);

    if (bounds.getWidth() >= 24)
    {
        g.setColour (Colours::text);
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ juce::jmax (inX, left + 5.0f), top + 6.0f }));
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ juce::jmin (outX, right - 5.0f), top + 6.0f }));
    }

    g.setColour (selected ? Colours::text : Colours::line);
    g.drawRect (bounds);
}

void ArrangeView::paintRuler (juce::Graphics& g)
{
    const auto ruler = getLocalBounds().withHeight (rulerHeight).withTrimmedLeft (headerWidth).withTrimmedRight (barSize);
    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (ruler);
    g.setColour (Colours::panel);
    g.fillRect (ruler);

    const auto& song = session.getSong();

    if (song.punchOut > song.punchIn)
    {
        g.setColour (Colours::red.withAlpha (song.punch ? 0.6f : 0.2f));
        g.fillRect (juce::Rectangle<int>::leftTopRightBottom (toX (song.punchIn), rulerHeight - 9, toX (song.punchOut), rulerHeight));
    }

    double step = song.getBarLength();
    int barsPerStep = 1;

    while (step * pixelsPerSecond < 46.0)
    {
        step *= 2.0;
        barsPerStep *= 2;
    }

    g.setFont (juce::FontOptions (12.0f));

    for (int i = (int) (scrollSeconds / step); toX (i * step) < ruler.getRight(); ++i)
    {
        const int x = toX (i * step);
        g.setColour (Colours::line.brighter (0.3f));
        g.fillRect (x, 0, 1, rulerHeight);
        g.setColour (Colours::dim);
        g.drawText (juce::String (i * barsPerStep + 1), x + 4, 2, 60, 16, juce::Justification::centredLeft);
    }
}

void ArrangeView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    paintRuler (g);

    const auto lanes = getLanes();
    const auto& song = session.getSong();
    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (lanes);

    for (int i = 0; i < (int) song.tracks.size(); ++i)
    {
        const juce::Rectangle<int> lane (lanes.getX(), rulerHeight + i * trackHeight - scrollY, lanes.getWidth(), trackHeight);
        g.setColour (song.tracks[(size_t) i].id == selectedTrack ? Colours::laneSelected : Colours::lane);
        g.fillRect (lane.withTrimmedBottom (1));
    }

    const double grid = getGrid(), bar = song.getBarLength();

    for (auto i = (juce::int64) (scrollSeconds / grid); toX ((double) i * grid) < lanes.getRight(); ++i)
    {
        const double position = (double) i * grid / bar;
        const bool isBar = std::abs (position - std::round (position)) < 1.0e-6;
        g.setColour (Colours::line.withAlpha (isBar ? 0.9f : 0.35f));
        g.fillRect (toX ((double) i * grid), lanes.getY(), 1, lanes.getHeight());
    }

    const bool recording = engine.isRecording();

    for (int i = 0; i < (int) song.tracks.size(); ++i)
    {
        const auto& track = song.tracks[(size_t) i];

        for (const auto& clip : track.clips)
            paintClip (g, clip, getClipBounds (clip, i));

        if (! recording || ! track.armed)
            continue;

        const double now = juce::jmin (engine.getPositionSeconds(), session.getRecordEnd());

        if (now <= session.getRecordStart())
            continue;

        const auto area = juce::Rectangle<int>::leftTopRightBottom (toX (session.getRecordStart()), rulerHeight + i * trackHeight - scrollY + 2,
                                                                    toX (now), rulerHeight + (i + 1) * trackHeight - scrollY - 3);
        g.setColour (Colours::red.darker (0.9f));
        g.fillRect (area);
        g.setColour (Colours::red);
        g.drawRect (area);
    }

    if (song.tracks.empty() || juce::approximatelyEqual (song.getLength(), 0.0))
    {
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (16.0f));
        g.drawText (utf8 ("Zieh deinen Beat hier rein"), lanes, juce::Justification::centred);
    }
}

void ArrangeView::paintOverChildren (juce::Graphics& g)
{
    if (playheadX < headerWidth || playheadX >= getWidth() - barSize)
        return;

    g.setColour (engine.isRecording() ? Colours::red : Colours::text);
    g.fillRect (playheadX, 0, 1, getHeight() - barSize);
    juce::Path marker;
    marker.addTriangle ((float) playheadX - 5.0f, 0.0f, (float) playheadX + 6.0f, 0.0f, (float) playheadX + 0.5f, 8.0f);
    g.fillPath (marker);
}
