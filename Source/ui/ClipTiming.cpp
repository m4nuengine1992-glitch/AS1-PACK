// Timing inside the audio clips of the ArrangeView: moving words, following another track, phase.

#include "ArrangeView.h"
#include "Shortcuts.h"
#include "VocalMenus.h"

namespace
{
struct WaitCursor
{
    WaitCursor()    { juce::MouseCursor::showWaitCursor(); }
    ~WaitCursor()   { juce::MouseCursor::hideWaitCursor(); }
};

std::vector<AudioAnalysis::Onset> readOnsets (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    return reader != nullptr ? AudioAnalysis::findOnsets (*reader) : std::vector<AudioAnalysis::Onset>();
}
}

void ArrangeView::showTiming (bool shouldShow)
{
    timing = shouldShow;
    repaint();
}

const std::vector<AudioAnalysis::Onset>* ArrangeView::findOnsets (const juce::File& file)
{
    const auto path = file.getFullPathName();

    if (const auto found = onsets.find (path); found != onsets.end())
        return &found->second;

    // A long recording takes a moment, so it is done beside.
    if (listening.insert (path).second)
        juce::Thread::launch ([file, path, view = juce::Component::SafePointer<ArrangeView> (this)]
        {
            juce::MessageManager::callAsync ([view, path, found = readOnsets (file)]
            {
                if (view == nullptr)
                    return;

                view->onsets[path] = found;
                view->repaint();

                if (view->onSounds)
                    view->onSounds();
            });
        });

    return nullptr;
}

const std::vector<AudioAnalysis::Onset>& ArrangeView::getOnsets (const juce::File& file)
{
    const auto path = file.getFullPathName();

    if (const auto found = onsets.find (path); found != onsets.end())
        return found->second;

    const WaitCursor wait;
    return onsets[path] = readOnsets (file);
}

ArrangeView::TimingHit ArrangeView::hitTestTiming (const Clip& clip, juce::Rectangle<int> bounds, juce::Point<int> position) const
{
    TimingHit hit;

    if (! timing || bounds.getWidth() < 24 || position.y < bounds.getY() + 14)
        return hit;

    int nearest = 6;
    const auto look = [&] (double file, int point)
    {
        const double time = clip.toTime (file);
        const int distance = std::abs (toX (time) - position.x);

        if (time < clip.start || time > clip.end || distance >= nearest)
            return;

        nearest = distance;
        hit = { true, file, point };
    };

    for (int i = 0; i < (int) clip.warp.size(); ++i)
        if (! clip.warp[(size_t) i].isEnd)
            look (clip.warp[(size_t) i].file, i);

    if (! hit.found)
        if (const auto found = onsets.find (clip.file.getFullPathName()); found != onsets.end())
            for (const auto& onset : found->second)
                look (onset.time, -1);

    return hit;
}

void ArrangeView::startTiming (const juce::MouseEvent& e, const Clip& clip, TimingHit hit)
{
    drag = Drag::none;

    if (e.mods.isPopupMenu() || e.getNumberOfClicks() > 1)
    {
        if (hit.point >= 0)
            session.edit ([&, &found = getOnsets (clip.file)] (Song& s)
            {
                if (auto* c = s.findClip (clip.id))
                {
                    c->warp.erase (c->warp.begin() + hit.point);
                    AudioAnalysis::keepLengths (*c, found);
                }
            });

        return;
    }

    // Only the sound up to the neighbours gives way. So they are pinned where they are.
    constexpr double tooClose = 0.04;
    const auto edges = std::minmax ({ clip.toFileTime (clip.start), clip.toFileTime (clip.end) });
    double before = edges.first, after = edges.second;
    const auto look = [&] (double file)
    {
        if (file < hit.file - tooClose)
            before = juce::jmax (before, file);
        else if (file > hit.file + tooClose)
            after = juce::jmin (after, file);
    };

    for (const auto& point : clip.warp)
        if (! point.isEnd)
            look (point.file);

    for (const auto& onset : getOnsets (clip.file))
        look (onset.time);

    dragOriginal = clip;
    std::erase_if (dragOriginal.warp, [] (const auto& point) { return point.isEnd; });

    for (const double file : { before, after })
        if (file > 0.002 && file < clip.getFileLength() - 0.002)
            dragOriginal.setWarpPoint (file, clip.getPlace (file));

    draggedMoment = hit.file;
    draggedFrom = clip.toTime (hit.file);
    drag = Drag::warp;
}

void ArrangeView::dragTiming (const juce::MouseEvent& e)
{
    if (e.getDistanceFromDragStart() < 3)
        return;

    auto changed = dragOriginal;
    const double target = snap (draggedFrom + toTime (e.x) - dragTime, e.mods);
    changed.setWarpPoint (draggedMoment, dragOriginal.toPlace (juce::jlimit (dragOriginal.start, dragOriginal.end, target)));
    AudioAnalysis::keepLengths (changed, getOnsets (changed.file));
    session.edit ([&] (Song& s)
    {
        if (auto* clip = s.findClip (dragOriginal.id))
            clip->warp = changed.warp;
    }, "warp");
}

void ArrangeView::paintTiming (juce::Graphics& g, const Clip& clip, juce::Rectangle<int> bounds)
{
    if (! timing || bounds.getWidth() < 24)
        return;

    const auto lanes = getLanes();
    const auto area = bounds.withTrimmedTop (15).withTrimmedBottom (1);
    const auto isVisible = [&] (double time, int x) { return time >= clip.start && time <= clip.end && x >= lanes.getX() && x < lanes.getRight(); };

    if (const auto* found = findOnsets (clip.file))
    {
        // From far away the weak ones would only be a grey wall.
        const float weakest = juce::jlimit (0.0f, 0.6f, 0.6f - (float) (pixelsPerSecond / 150.0));

        for (const auto& onset : *found)
        {
            const double time = clip.toTime (onset.time);

            if (const int x = toX (time); isVisible (time, x) && onset.strength >= weakest)
            {
                g.setColour (Colours::lane.withAlpha (0.45f + 0.4f * onset.strength));
                g.fillRect (x, area.getY(), 1, area.getHeight());
            }
        }
    }

    for (const auto& point : clip.warp)
    {
        const double time = clip.toTime (point.file);
        const int x = toX (time);

        if (point.isEnd || ! isVisible (time, x))
            continue;

        const bool held = drag == Drag::warp && clip.id == dragOriginal.id && std::abs (point.file - draggedMoment) < 0.002;
        const auto handle = juce::Rectangle<int> (held ? 11 : 9, held ? 11 : 9).withCentre ({ x, area.getBottom() - 7 });
        g.setColour (Colours::lane.withAlpha (0.8f));
        g.fillRect (x - 1, area.getY(), 3, area.getHeight());
        g.fillRect (handle.expanded (1));
        g.setColour (held ? juce::Colours::white : Colours::text);
        g.fillRect (x, area.getY(), 1, area.getHeight());
        g.fillRect (handle);

        if (held)
            if (const double shift = clip.getPlace (point.file) - point.file; std::abs (shift) >= 0.0005)
            {
                g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
                g.drawText ((shift > 0.0 ? "+" : "") + juce::String (juce::roundToInt (shift * clip.stretch * (clip.reversed ? -1000.0 : 1000.0))) + " ms", juce::Rectangle<int> (x + 6, area.getY() + 1, 80, 14), juce::Justification::centredLeft);
            }
    }
}

//==============================================================================
void ArrangeView::addTimingItems (juce::PopupMenu& menu, const Song::Clips& chosen)
{
    menu.addSeparator();
    menu.addItem (Shortcuts::get().label ("Audio-Editor", Action::spectrum), selection.size() == 1, false, [this] { if (onSpectrum) onSpectrum(); });
    menu.addItem (Shortcuts::get().label ("Timing anzeigen", Action::timing), true, timing, [this] { showTiming (! timing); });

    juce::PopupMenu grids;

    for (const auto& [name, length] : std::initializer_list<std::pair<const char*, double>> { { "Viertel", 1.0 }, { "Achtel", 1.0 / 2.0 }, { "Achteltriolen", 1.0 / 3.0 }, { "Sechzehntel", 1.0 / 4.0 }, { "Sechzehnteltriolen", 1.0 / 6.0 } })
    {
        juce::PopupMenu amounts;

        for (const int percent : { 100, 75, 50, 25 })
            amounts.addItem (percent == 100 ? juce::String ("100 %") : juce::String (percent) + " %", [this, percent, grid = length] { quantiseSelection (grid, percent * 0.01); });

        grids.addSubMenu (name, amounts);
    }

    menu.addSubMenu ("Audio quantisieren", grids);
    menu.addSubMenu ("Pausen entfernen", getPauseMenu());
    menu.addSubMenu ("Atmer absenken", getBreathMenu());

    // The tracks that play something at the same time
    juce::PopupMenu leads, partners;

    for (const auto& track : session.getSong().tracks)
    {
        const bool overlaps = std::any_of (chosen.rows.begin(), chosen.rows.end(), [&] (const auto& row)
        {
            return row.trackID != track.id && std::any_of (row.clips.begin(), row.clips.end(), [&] (const auto& clip)
            {
                return std::any_of (track.clips.begin(), track.clips.end(), [&] (const auto& other) { return ! other.muted && other.end > clip.start && other.start < clip.end; });
            });
        });

        if (! overlaps)
            continue;

        leads.addItem (track.name, [this, id = track.id] { alignSelection (id); });
        partners.addItem (track.name, [this, id = track.id] { checkPhase (id); });
    }

    menu.addSubMenu ("Timing angleichen an", leads, leads.getNumItems() > 0);
    const auto any = [&] (auto test) { return std::any_of (chosen.rows.begin(), chosen.rows.end(), [&] (const auto& row) { return std::any_of (row.clips.begin(), row.clips.end(), test); }); };
    menu.addItem (utf8 ("Timing zurücksetzen"), any ([] (const Clip& clip) { return ! clip.warp.empty(); }), false, [this] { editSelectedAudio ([] (Clip& c) { c.warp.clear(); }); });
    menu.addSubMenu (utf8 ("Phase prüfen gegen"), partners, partners.getNumItems() > 0 && selection.size() == 1);
    menu.addItem (utf8 ("Polarität umkehren"), true, any ([] (const Clip& clip) { return clip.inverted; }), [this] { editSelectedAudio ([] (Clip& c) { c.inverted = ! c.inverted; }); });
}

juce::PopupMenu ArrangeView::getPauseMenu()
{
    return makePauseMenu ([this] (double shortest)
    {
        auto ids = selection;
        int count = 0;
        {
            const WaitCursor wait;
            count = session.removePauses (ids, shortest);
        }

        if (count > 0)
            selectClips (ids); // all that is left, for the next step

        if (onHint)
            onHint (describePauses (count));
    });
}

juce::PopupMenu ArrangeView::getBreathMenu()
{
    return makeBreathMenu ([this] (float decibels)
    {
        std::pair<int, int> done;
        {
            const WaitCursor wait;
            done = session.setBreathLevel (selection, decibels);
        }

        if (onHint)
            onHint (describeBreaths (done.first, decibels));
    });
}

void ArrangeView::alignDoubles (juce::Component& button)
{
    const auto leads = AudioAnalysis::findLeads (session.getSong(), selection);

    if (leads.empty())
    {
        if (onHint)
            onHint (utf8 ("Keine Audiospur im selben Zeitraum. Doubles auswählen, die parallel zur Lead-Spur liegen."));
    }
    else if (leads.size() == 1)
    {
        alignSelection (leads.front());
    }
    else
    {
        juce::PopupMenu menu;
        menu.addSectionHeader ("Lead-Spur");

        for (const auto id : leads)
            menu.addItem (session.getSong().findTrack (id)->name, [this, id] { alignSelection (id); });

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button).withDeletionCheck (*this));
    }
}

void ArrangeView::quantiseSelection (double grid, double amount)
{
    timing = true;
    editSelectedAudio ([&] (Clip& clip) { AudioAnalysis::quantise (clip, getOnsets (clip.file), session.getSong(), grid, amount); });
    repaint();
}

void ArrangeView::alignSelection (juce::int64 leadID)
{
    const auto* found = session.getSong().findTrack (leadID);

    if (found == nullptr)
        return;

    std::map<juce::int64, std::vector<Clip::WarpPoint>> warps;
    {
        const WaitCursor wait;
        warps = AudioAnalysis::alignTo (session.getSong(), selection, leadID, formats);
    }

    if (warps.empty())
    {
        if (onProblem)
            onProblem (utf8 ("Keine Übereinstimmung auf der Referenzspur gefunden. Beide Aufnahmen müssen denselben Inhalt haben und dürfen höchstens 0,3 Sekunden voneinander abweichen."));

        return;
    }

    timing = true;

    if (onHint)
        onHint (juce::String ((int) warps.size()) + (warps.size() == 1 ? " Clip an " : " Clips an ") + found->name + " angeglichen.");

    session.edit ([&] (Song& s)
    {
        for (auto& [id, warp] : warps)
            if (auto* clip = s.findClip (id))
                clip->warp = warp;
    });
    repaint();
}

void ArrangeView::checkPhase (juce::int64 otherID)
{
    auto song = session.getSong();
    const auto* clip = song.findClip (selectedClip);
    const auto* other = song.findTrack (otherID);

    if (clip == nullptr || other == nullptr)
        return;

    AudioAnalysis::Phase phase;
    {
        const WaitCursor wait;
        phase = AudioAnalysis::comparePhase (*clip, other->clips, formats);
    }

    const auto percent = juce::String (juce::roundToInt (phase.match * 100.0f)) + " %";
    const auto samples = std::abs (phase.delay * 48000.0);
    auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::NoIcon).withTitle ("Phase gegen " + other->name).withAssociatedComponent (this);

    if (phase.match < 0.25f)
        options = options.withMessage (utf8 ("Unterschiedliche Aufnahmen (Übereinstimmung ") + percent + utf8 ("). Keine Phasenauslöschung, keine Korrektur erforderlich.")).withButton ("OK", 0);
    else if (samples < 0.75 && ! phase.inverted)
        options = options.withMessage (utf8 ("Phase korrekt, samplegenau ausgerichtet (Übereinstimmung ") + percent + ").").withButton ("OK", 0);
    else
    {
        juce::String text;

        if (samples >= 0.75)
            text << "Der Clip liegt " << juce::String (std::abs (phase.delay) * 1000.0, 2).replaceCharacter ('.', ',') << " ms " << (phase.delay > 0.0 ? "hinter " : "vor ") << other->name << ". ";

        if (phase.inverted)
            text << utf8 ("Die Polarität ist invertiert, es kommt zu Auslöschungen. ");

        options = options.withMessage (text + utf8 ("Übereinstimmung ") + percent + ".").withButton ("Ausrichten", 1).withButton ("Beibehalten", 0);
    }

    if (onQuestion)
        onQuestion (options, [safe = juce::Component::SafePointer<ArrangeView> (this), id = clip->id, phase] (int result)
    {
        if (safe == nullptr || result != 1)
            return;

        safe->session.edit ([&] (Song& s)
        {
            if (auto* c = s.findClip (id))
            {
                // Not before the start of the song
                if (const double shift = -phase.delay; c->start + shift >= 0.0)
                    c->moveBy (shift);
                else
                {
                    c->fileStart += shift;
                    c->end += shift;
                    c->constrain();
                }

                c->inverted = c->inverted != phase.inverted;
            }
        });
    });
}
