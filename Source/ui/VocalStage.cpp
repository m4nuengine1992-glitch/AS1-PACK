#include "VocalStage.h"

#include <algorithm>
#include <cmath>

//==============================================================================
struct VocalStage::Sheet final : public juce::Component
{
    explicit Sheet (VocalStage& s) : stage (s)
    {
        editor.setFont (juce::FontOptions (18.0f));
        editor.setMultiLine (false);
        editor.setColour (juce::TextEditor::backgroundColourId, Colours::background);
        editor.onReturnKey = [this]
        {
            const int next = editedLine + 1;
            finish (true);

            if (juce::isPositiveAndBelow (next, (int) stage.lines.size()))
                edit (next);
        };
        editor.onEscapeKey = [this] { finish (false); };
        editor.onFocusLost = [this] { finish (true); };
        addChildComponent (editor);
    }

    juce::Rectangle<int> getLineArea (int line) const       { return { 0, line * stage.lineHeight, getWidth(), stage.lineHeight - 8 }; }
    juce::Rectangle<int> getSoundArea (int line) const      { return getLineArea (line).withTrimmedLeft (numberWidth).withTrimmedRight (takeWidth); }

    double getScale (const Line& line) const                { return getSoundArea (0).getWidth() / juce::jmax (0.01, line.end - line.start); }
    int toX (const Line& line, double seconds) const        { return numberWidth + juce::roundToInt ((seconds - line.start) * getScale (line)); }

    juce::Rectangle<int> getTakeArea (int line, int index) const
    {
        const auto& takes = stage.lines[(size_t) line].takes;
        const int shown = juce::jmin (4, (int) takes.size());
        auto area = getLineArea (line).removeFromRight (takeWidth).withTrimmedLeft (12);
        const int width = juce::jmin (40, area.getWidth() / juce::jmax (1, shown));
        return juce::Rectangle<int> (area.getX() + index * width, area.getCentreY() - 17, width - 4, 34);
    }

    juce::Rectangle<int> getWordArea (int index, const VocalWords::Word& word) const
    {
        const auto& line = stage.lines[(size_t) index];
        const auto* track = stage.getTrack();

        if (track != nullptr)
            for (const auto& clip : track->clips)
                if (clip.id == word.clipID)
                {
                    const auto times = std::minmax ({ clip.toTime (word.from), clip.toTime (word.to) });
                    const auto area = getSoundArea (index);
                    const int left = juce::jlimit (area.getX(), area.getRight() - 6, toX (line, times.first));
                    return area.withLeft (left).withRight (juce::jlimit (left + 6, area.getRight(), toX (line, times.second)));
                }

        return {};
    }

    void paint (juce::Graphics& g) override
    {
        const auto* track = stage.getTrack();

        if (track == nullptr)
            return;

        const auto tint = Stage::getTint (*track);
        const auto visible = g.getClipBounds();
        const double now = stage.engine.getPositionSeconds();

        for (int i = juce::jmax (0, visible.getY() / stage.lineHeight); i < (int) stage.lines.size() && i * stage.lineHeight < visible.getBottom(); ++i)
        {
            const auto& line = stage.lines[(size_t) i];
            const auto area = getSoundArea (i);
            const bool current = i == stage.currentLine;
            auto left = getLineArea (i).withWidth (numberWidth - 8);
            g.setColour (current ? juce::Colours::white : Colours::dim);
            g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
            g.drawText (juce::String (line.bar + 1), left, juce::Justification::centredLeft, false);
            g.setColour (Colours::text);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText (line.section, left.withHeight (16), juce::Justification::centredLeft, true);
            g.setColour (current ? Colours::panel.brighter (0.05f) : Colours::panel);
            g.fillRoundedRectangle (area.toFloat(), 5.0f);

            {
                const juce::Graphics::ScopedSaveState state (g);
                g.reduceClipRegion (area);
                g.setColour (Colours::line);

                for (int beat = 1; beat < stage.session.getSong().beatsPerBar; ++beat)
                    g.fillRect (area.getX() + area.getWidth() * beat / stage.session.getSong().beatsPerBar, area.getY(), 1, area.getHeight());

                for (const auto& clip : track->clips)
                    if (clip.end > line.start && clip.start < line.end && stage.getThumbnail)
                    {
                        g.setColour (tint.brighter (0.15f).withAlpha (clip.muted ? 0.3f : 0.9f));
                        Stage::paintWave (g, stage.getThumbnail (clip.file), clip, area.withTrimmedTop (12), getScale (line), line.start);
                    }

                paintRecording (g, line, area, *track);

                for (const auto& word : line.words)
                {
                    const auto bounds = getWordArea (i, word);
                    const bool chosen = stage.picked.matches (word);

                    if (chosen)
                    {
                        g.setColour (Colours::text.withAlpha (0.2f));
                        g.fillRect (bounds);
                    }

                    g.setColour (chosen ? juce::Colours::white : Colours::dim.withAlpha (0.55f));
                    g.fillRect (bounds.getX(), bounds.getY(), chosen ? 2 : 1, bounds.getHeight());
                }

                paintWords (g, i, area);

                if (now >= line.start && now < line.end)
                {
                    g.setColour (stage.session.isRecording() ? Colours::red : juce::Colours::white);
                    g.fillRect (toX (line, now) - 1, area.getY(), 2, area.getHeight());
                }
            }

            paintTakes (g, i);
        }
    }

    void paintRecording (juce::Graphics& g, const Line& line, juce::Rectangle<int> area, const Track& track) const
    {
        if (! stage.session.isRecording() || ! stage.session.isRecordingTo (track))
            return;

        const double from = juce::jmax (line.start, stage.session.getRecordStart()), to = juce::jmin (line.end, stage.engine.getPositionSeconds(), stage.session.getRecordEnd());

        if (to > from)
        {
            g.setColour (Colours::red.withAlpha (0.35f));
            g.fillRect (area.withLeft (toX (line, from)).withRight (toX (line, to)));
        }
    }

    /** The words above their sound. Without any sound, or before it is known, the line as it is written. */
    void paintWords (juce::Graphics& g, int index, juce::Rectangle<int> area) const
    {
        const auto& line = stage.lines[(size_t) index];
        const juce::Font font (juce::FontOptions (18.0f, juce::Font::bold));
        g.setFont (font);

        if (line.words.empty() || line.words.front().text.isEmpty())
        {
            g.setColour (line.text.isEmpty() ? Colours::outline : Colours::text);
            g.drawText (line.text.isNotEmpty() ? line.text : index == hoveredLine ? juce::String ("Doppelklick: Lyrics eingeben") : juce::String(), area.reduced (10, 4).withHeight (24), juce::Justification::centredLeft, true);
            return;
        }

        // Each word starts at its sound, or right behind the one before if that takes more room.
        int free = area.getX();

        for (const auto& word : line.words)
        {
            const int x = juce::jmax (free, getWordArea (index, word).getX() + 5), width = juce::roundToInt (std::ceil (juce::GlyphArrangement::getStringWidth (font, word.text)));
            const juce::Rectangle<int> place (x, area.getY() + 4, width + 4, 24);
            g.setColour (Colours::lane.withAlpha (0.55f));
            g.fillRoundedRectangle (place.toFloat().expanded (2.0f, 0.0f), 3.0f);
            g.setColour (stage.picked.matches (word) ? juce::Colours::white : Colours::text);
            g.drawText (word.text, place, juce::Justification::centredLeft, false);
            free = x + width + 9;
        }
    }

    void paintTakes (juce::Graphics& g, int index) const
    {
        const auto& line = stage.lines[(size_t) index];
        const int count = (int) line.takes.size();

        for (int i = 0; i < juce::jmin (4, count); ++i)
        {
            const bool more = count > 4 && i == 3;
            const int take = line.takes[(size_t) i];
            const bool on = more ? std::find (line.takes.begin() + 3, line.takes.end(), line.playing) != line.takes.end() : take == line.playing;
            const auto area = getTakeArea (index, i).toFloat();
            g.setColour (on ? Colours::accent : Colours::key);
            g.fillRoundedRectangle (area, 4.0f);
            g.setColour (on ? Colours::onAccent : Colours::text);
            g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
            g.drawText (more ? (on ? juce::String (line.playing + 1) : juce::String ("...")) : juce::String (take + 1), area, juce::Justification::centred, false);
        }
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (e.mods.isCtrlDown() || e.mods.isAltDown())
        {
            // The line under the mouse stays there.
            const double line = (double) e.y / stage.lineHeight;
            const int above = e.y - stage.viewport.getViewPositionY();
            stage.setLineHeight (juce::roundToInt (stage.lineHeight * std::exp (wheel.deltaY * 0.8)));
            stage.viewport.setViewPosition (0, juce::jmax (0, juce::roundToInt (line * stage.lineHeight) - above));

            if (stage.onLineHeight)
                stage.onLineHeight (stage.lineHeight);
        }
        else
        {
            Component::mouseWheelMove (e, wheel);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        stage.session.finishGesture();
        dragged = {};
        const int index = e.y / stage.lineHeight;

        if (! juce::isPositiveAndBelow (index, (int) stage.lines.size()) || stage.session.isRecording())
            return;

        const auto line = stage.lines[(size_t) index];

        for (int i = 0; i < juce::jmin (4, (int) line.takes.size()); ++i)
            if (getTakeArea (index, i).contains (e.getPosition()))
            {
                if (i == 3 && line.takes.size() > 4)
                    showTakes (line);
                else
                    stage.useTake (line, line.takes[(size_t) i]);

                return;
            }

        const auto area = getSoundArea (index);

        if (e.x >= area.getRight())
            return;

        if (e.x < area.getX())
        {
            stage.engine.seek (line.start);
            return;
        }

        stage.engine.seek (line.start + (e.x - area.getX()) / getScale (line));
        stage.picked = {};

        for (const auto& word : line.words)
            if (getWordArea (index, word).contains (e.getPosition()))
            {
                stage.picked = { word.clipID, word.from, word.to };
                dragged = stage.picked;
                scale = getScale (line);

                if (const auto* track = stage.getTrack())
                    for (const auto& clip : track->clips)
                        if (clip.id == word.clipID)
                            shiftBefore = VocalWords::getShift (clip, word);
            }

        stage.refreshControls();
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged.clipID == 0 || e.getDistanceFromDragStart() < 4 || stage.session.isRecording())
            return;

        const double seconds = juce::jlimit (-0.3, 0.3, shiftBefore + e.getDistanceFromDragStartX() / scale);
        stage.editWord ([=] (Clip& clip, const auto& word, const auto* before, const auto* after) { VocalWords::setShift (clip, word, before, after, seconds); }, "wordshift");
    }

    void mouseUp (const juce::MouseEvent&) override         { stage.session.finishGesture(); }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (const int index = e.y / stage.lineHeight; juce::isPositiveAndBelow (index, (int) stage.lines.size()) && getSoundArea (index).contains (e.getPosition()))
            edit (index);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int line = e.y / stage.lineHeight;

        if (std::exchange (hoveredLine, line) != line)
            repaint();
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hoveredLine = -1;
        repaint();
    }

    void showTakes (const Line& line)
    {
        juce::PopupMenu menu;
        const auto* track = stage.getTrack();

        for (const int take : line.takes)
            menu.addItem (track->takes[(size_t) take].name, true, take == line.playing, [this, line, take] { stage.useTake (line, take); });

        menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
    }

    void edit (int index)
    {
        if (stage.session.isRecording())
            return;

        finish (true);
        editedLine = index;
        editedBar = stage.lines[(size_t) index].bar;
        editor.setText (stage.lines[(size_t) index].text, false);
        editor.setBounds (getSoundArea (index).withHeight (32));
        editor.setVisible (true);
        editor.grabKeyboardFocus();
        editor.moveCaretToEnd();

        if (const int y = index * stage.lineHeight; y < stage.viewport.getViewPositionY() || y + stage.lineHeight > stage.viewport.getViewPositionY() + stage.viewport.getHeight())
            stage.viewport.setViewPosition (0, y);
    }

    void finish (bool keep)
    {
        if (std::exchange (editedLine, -1) < 0)
            return;

        editor.setVisible (false);

        if (const auto text = editor.getText().trim(); keep && text != stage.session.getSong().getLyric (editedBar))
            stage.session.edit ([&] (Song& s) { s.setLyrics (editedBar, { text }); });

        stage.grabKeyboardFocus();
    }

    VocalStage& stage;
    juce::TextEditor editor;
    int editedLine = -1, editedBar = 0, hoveredLine = -1;
    Picked dragged;
    double scale = 1.0, shiftBefore = 0.0;
};

//==============================================================================
VocalStage::VocalStage (Session& s, PlaybackEngine& e)  : session (s), engine (e), sheet (std::make_unique<Sheet> (*this))
{
    setWantsKeyboardFocus (true);
    viewport.setViewedComponent (sheet.get(), false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (10);
    addAndMakeVisible (viewport);

    Stage::setUp (addTrack, "+ Audiospur", utf8 ("Audiospur hinzufügen"), [this] { if (onAddTrack) onAddTrack(); });
    Stage::setUp (arm, "Aufnahmebereit", utf8 ("Spur für die Aufnahme aktivieren"), [this]
    {
        session.edit ([this] (Song& song) { if (auto* track = song.findTrack (trackID)) track->armed = ! track->armed; });
    });
    arm.setColour (juce::TextButton::buttonOnColourId, Colours::red);
    Stage::setUp (lyrics, "Alle Lyrics...", utf8 ("Ganzen Text einfügen und auf die Takte verteilen"), [this] { if (onLyrics) onLyrics(); });
    Stage::setUp (retake, "Retake ab hier", utf8 ("Ab der aktuellen Zeile mit Pre-Roll neu aufnehmen. Vorherige Takes bleiben erhalten"), [this]
    {
        const int line = findLineAt (engine.getPositionSeconds() + 0.001);

        if (onRetake && trackID != 0)
            onRetake (trackID, juce::isPositiveAndBelow (line, (int) lines.size()) ? lines[(size_t) line].start : juce::jmax (0.0, engine.getPositionSeconds()));
    });

    shiftLabel.setText ("Timing", juce::dontSendNotification);
    gainLabel.setText ("Pegel", juce::dontSendNotification);
    wordName.setFont (juce::FontOptions (19.0f, juce::Font::bold));

    shift.setRange (-150.0, 150.0, 1.0);
    shift.setTextValueSuffix (" ms");
    gain.setRange (-24.0, 12.0, 0.1);
    gain.setTextValueSuffix (" dB");
    gain.setNumDecimalPlacesToDisplay (1);
    shift.onValueChange = [this]
    {
        editWord ([seconds = shift.getValue() * 0.001] (Clip& clip, const auto& word, const auto* before, const auto* after) { VocalWords::setShift (clip, word, before, after, seconds); }, "wordshift");
    };
    gain.onValueChange = [this]
    {
        editWord ([level = (float) gain.getValue()] (Clip& clip, const auto& word, const auto*, const auto*) { VocalWords::setGain (clip, word, level); }, "wordgain");
    };

    for (auto* slider : { &shift, &gain })
    {
        slider->setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 24);
        slider->setDoubleClickReturnValue (true, 0.0);
        slider->setScrollWheelEnabled (false);
        slider->setWantsKeyboardFocus (false);
        slider->onDragStart = slider->onDragEnd = [this] { session.finishGesture(); };
    }

    for (auto* component : std::initializer_list<juce::Component*> { &addTrack, &arm, &lyrics, &retake, &wordName, &shiftLabel, &gainLabel, &shift, &gain })
        addAndMakeVisible (component);

    session.addChangeListener (this);
}

VocalStage::~VocalStage()       { session.removeChangeListener (this); }

const Track* VocalStage::getTrack() const       { return session.getSong().findTrack (trackID); }

void VocalStage::setSelected (juce::int64 id)
{
    const auto* track = session.getSong().findTrack (id);

    if (track != nullptr && ! track->isBus() && ! track->isInstrument() && std::exchange (trackID, id) != id)
        picked = {};

    refresh();
}

void VocalStage::soundsFound()
{
    refreshLines();
    refreshControls();
    sheet->repaint();
}

void VocalStage::refresh()
{
    if (! isVisible())
        return;

    const auto& song = session.getSong();
    std::vector<juce::int64> ids;

    for (const auto& track : song.tracks)
        if (! track.isBus() && ! track.isInstrument())
            ids.push_back (track.id);

    if (std::find (ids.begin(), ids.end(), trackID) == ids.end())
    {
        // The one that is ready to record is most likely the voice, not the beat.
        trackID = ids.empty() ? 0 : ids.front();
        picked = {};

        for (const auto id : ids)
            if (song.findTrack (id)->armed)
                trackID = id;
    }

    if (ids != voiceIDs)
    {
        voiceIDs = ids;
        voices.clear();

        for (const auto id : ids)
        {
            auto& button = *voices.emplace_back (std::make_unique<juce::TextButton>());
            Stage::setUp (button, {}, {}, [this, id] { if (onSelect) onSelect (id); });
            button.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
            button.setColour (juce::TextButton::textColourOnId, Colours::onAccent);
            addAndMakeVisible (button);
        }

        resized();
    }

    for (size_t i = 0; i < voices.size(); ++i)
    {
        voices[i]->setButtonText (song.findTrack (ids[i])->name);
        voices[i]->setToggleState (ids[i] == trackID, juce::dontSendNotification);
    }

    const bool idle = ! session.isRecording();
    const auto* track = getTrack();
    arm.setToggleState (track != nullptr && track->armed, juce::dontSendNotification);
    arm.setEnabled (idle && track != nullptr);
    addTrack.setEnabled (idle);
    retake.setEnabled (track != nullptr);
    refreshLines();
    refreshControls();
    sheet->repaint();
}

void VocalStage::refreshLines()
{
    const auto& song = session.getSong();
    const auto* track = getTrack();
    lines.clear();

    if (track != nullptr)
    {
        double end = song.getLength();

        for (const auto& take : track->takes)
            for (const auto& clip : take.clips)
                end = juce::jmax (end, clip.end);

        if (! song.lyrics.empty())
            end = juce::jmax (end, song.toSeconds (song.lyrics.back().beat + 0.01));

        if (! song.sections.empty())
            end = juce::jmax (end, song.toSeconds (song.sections.back().end) - 0.01);

        std::vector<VocalWords::Voice> sounds;

        for (const auto& clip : track->clips)
            sounds.push_back ({ &clip, findOnsets ? findOnsets (clip.file) : nullptr });

        // Always a few empty ones at the end to go on with
        const int count = juce::jlimit (8, 999, song.getBar (juce::jmax (0.0, song.toBeats (end) - 0.001)).number + 5);

        for (int bar = 0; bar < count; ++bar)
        {
            Line line;
            const double beat = song.getBarStart (bar);
            line.bar = bar;
            line.start = song.toSeconds (beat);
            line.end = song.toSeconds (song.getBarStart (bar + 1));
            line.text = song.getLyric (bar);

            for (const auto& section : song.sections)
                if (section.start >= beat - 0.01 && section.start < song.getBarStart (bar + 1) - 0.01)
                    line.section = section.name;

            std::vector<VocalWords::Voice> here;

            for (const auto& voice : sounds)
                if (voice.clip->end > line.start && voice.clip->start < line.end)
                    here.push_back (voice);

            if (! here.empty())
                line.words = VocalWords::place (line.text, here, line.start, line.end);

            const auto getOverlap = [&] (const Clip& clip) { return juce::jmin (clip.end, line.end) - juce::jmax (clip.start, line.start); };
            const Clip* longest = nullptr;

            for (const auto& clip : track->clips)
                if (! clip.muted && getOverlap (clip) > 0.05 && (longest == nullptr || getOverlap (clip) > getOverlap (*longest)))
                    longest = &clip;

            for (int take = 0; take < (int) track->takes.size(); ++take)
            {
                const auto& clips = track->takes[(size_t) take].clips;

                if (std::any_of (clips.begin(), clips.end(), [&] (const auto& clip) { return getOverlap (clip) > 0.1; }))
                    line.takes.push_back (take);

                // Also when words were moved since: it is still that take.
                if (longest != nullptr && std::any_of (clips.begin(), clips.end(), [&] (const auto& clip)
                    {
                        auto plain = *longest;
                        plain.warp = clip.warp;
                        return clip.hasSameSource (plain) && plain.end > clip.start && plain.start < clip.end;
                    }))
                    line.playing = take;
            }

            lines.push_back (std::move (line));
        }
    }

    sheet->setSize (viewport.getWidth() - viewport.getScrollBarThickness(), (int) lines.size() * lineHeight);
}

const VocalWords::Word* VocalStage::findPicked (const VocalWords::Word** before, const VocalWords::Word** after) const
{
    std::vector<const VocalWords::Word*> all;

    for (const auto& line : lines)
        for (const auto& word : line.words)
            all.push_back (&word);

    for (size_t i = 0; i < all.size(); ++i)
        if (picked.clipID != 0 && picked.matches (*all[i]))
        {
            if (before != nullptr)
                *before = i > 0 ? all[i - 1] : nullptr;

            if (after != nullptr)
                *after = i + 1 < all.size() ? all[i + 1] : nullptr;

            return all[i];
        }

    return nullptr;
}

void VocalStage::editWord (const std::function<void (Clip&, const VocalWords::Word&, const VocalWords::Word*, const VocalWords::Word*)>& change, const juce::String& mergeKey)
{
    const VocalWords::Word* before = nullptr;
    const VocalWords::Word* after = nullptr;
    const auto* word = findPicked (&before, &after);

    if (word == nullptr || session.isRecording())
        return;

    session.edit ([&] (Song& song)
    {
        if (auto* clip = song.findClip (word->clipID))
            change (*clip, *word, before, after);
    }, mergeKey + juce::String (word->clipID) + "/" + juce::String (word->from, 4));
}

void VocalStage::refreshControls()
{
    const auto* word = findPicked();
    const Clip* clip = nullptr;

    if (const auto* track = getTrack(); word != nullptr)
        for (const auto& c : track->clips)
            if (c.id == word->clipID)
                clip = &c;

    wordName.setText (clip == nullptr ? juce::String ("Wort anklicken") : word->text.isEmpty() ? juce::String ("Silbe") : word->text.trimCharactersAtEnd (",.;:!?"), juce::dontSendNotification);
    wordName.setColour (juce::Label::textColourId, clip == nullptr ? Colours::dim : Colours::text);
    shift.setEnabled (clip != nullptr && ! session.isRecording());
    gain.setEnabled (clip != nullptr && ! session.isRecording());
    shift.setValue (clip != nullptr ? VocalWords::getShift (*clip, *word) * 1000.0 : 0.0, juce::dontSendNotification);
    gain.setValue (clip != nullptr ? VocalWords::getGain (*clip, *word) : 0.0f, juce::dontSendNotification);
}

double VocalStage::findSeam (double seconds) const      { return session.findPause (seconds, 0.2, trackID); }

void VocalStage::useTake (const Line& line, int take)
{
    // Changing over in a pause near the bar line cuts no word in two.
    const double from = findSeam (line.start), to = findSeam (line.end);
    session.edit ([&] (Song& song)
    {
        if (auto* track = song.findTrack (trackID); track != nullptr && juce::isPositiveAndBelow (take, (int) track->takes.size()))
            track->useTake ((size_t) take, from, juce::jmax (from + 0.05, to), song.nextID);
    });
}

int VocalStage::findLineAt (double seconds) const
{
    for (int i = 0; i < (int) lines.size(); ++i)
        if (seconds >= lines[(size_t) i].start && seconds < lines[(size_t) i].end)
            return i;

    return -1;
}

void VocalStage::update()
{
    // A recording goes on below the last line.
    if (session.isRecording() && ! lines.empty() && engine.getPositionSeconds() > lines.back().start)
        while (lines.size() < 999 && lines.back().start < engine.getPositionSeconds() + 8.0)
        {
            const auto& song = session.getSong();
            Line line;
            line.bar = lines.back().bar + 1;
            line.start = lines.back().end;
            line.end = song.toSeconds (song.getBarStart (line.bar + 1));
            lines.push_back (line);
            sheet->setSize (sheet->getWidth(), (int) lines.size() * lineHeight);
        }

    const int line = findLineAt (juce::jmax (0.0, engine.getPositionSeconds()));

    if (std::exchange (currentLine, line) != line)
    {
        sheet->repaint();

        // The line that is sung stays in the upper half, so the next ones can be read.
        if (engine.isPlaying() && line >= 0 && ! sheet->editor.isVisible())
            if (const int y = line * lineHeight; y < viewport.getViewPositionY() || y + 2 * lineHeight > viewport.getViewPositionY() + viewport.getHeight())
                viewport.setViewPosition (0, juce::jmax (0, y - lineHeight));
    }
    else if (engine.isPlaying() && line >= 0)
        sheet->repaint (sheet->getLineArea (line));
}

void VocalStage::paint (juce::Graphics& g)
{
    if (trackID == 0)
    {
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (16.0f));
        g.drawText ("Keine Audiospur", viewport.getBounds(), juce::Justification::centred);
    }
}

void VocalStage::resized()
{
    auto area = getLocalBounds().reduced (6, 0);
    auto top = area.removeFromTop (30);
    lyrics.setBounds (top.removeFromRight (104));
    top.removeFromRight (5);
    arm.setBounds (top.removeFromRight (120));
    top.removeFromRight (12);
    const int width = juce::jlimit (30, 120, voices.empty() ? 120 : (top.getWidth() - 100) / (int) voices.size() - 5);

    for (auto& button : voices)
    {
        button->setBounds (top.removeFromLeft (width));
        top.removeFromLeft (5);
    }

    addTrack.setBounds (top.removeFromLeft (juce::jmin (94, top.getWidth())));
    area.removeFromTop (8);

    auto below = area.removeFromBottom (32);
    area.removeFromBottom (6);
    retake.setBounds (below.removeFromRight (130));
    below.removeFromRight (16);
    wordName.setBounds (below.removeFromLeft (150));
    const int sliderWidth = juce::jlimit (120, 330, (below.getWidth() - 140) / 2);
    shiftLabel.setBounds (below.removeFromLeft (56));
    shift.setBounds (below.removeFromLeft (sliderWidth));
    below.removeFromLeft (18);
    gainLabel.setBounds (below.removeFromLeft (50));
    gain.setBounds (below.removeFromLeft (sliderWidth));

    viewport.setBounds (area);
    sheet->setSize (viewport.getWidth() - viewport.getScrollBarThickness(), (int) lines.size() * lineHeight);
}

void VocalStage::setLineHeight (int height)
{
    lineHeight = juce::jlimit (60, 360, height);
    sheet->setSize (sheet->getWidth(), (int) lines.size() * lineHeight);
    sheet->repaint();
}
