#include "Session.h"
#include "engine/AudioAnalysis.h"
#include "engine/Exporter.h"
#include "engine/SongChanges.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace
{
constexpr double openEnd = 1.0e6; // seconds
constexpr size_t maxUndoSteps = 500;

juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }

/** The last complete pass plays, usually it is the one after which the singer was content. */
size_t findBestPass (const std::vector<Clip>& passes)
{
    size_t best = 0;

    for (size_t i = 1; i < passes.size(); ++i)
        if (passes[i].getLength() > passes[best].getLength() - 0.05)
            best = i;

    return best;
}
}

Session::Session (PlaybackEngine& e, const juce::File& scratch, Start start)  : engine (e), scratchFolder (scratch)
{
    formats.registerBasicFormats();
    newProject (start);
}

//==============================================================================
void Session::edit (const std::function<void (Song&)>& change, const juce::String& mergeKey)
{
    if (engine.isRecording() && mergeKey.isEmpty())
        return; // the take in progress relies on the arrangement staying as it is

    auto before = song;
    change (song);
    song.removeLostChannels();
    juce::StringArray thawed, freed;

    if (! engine.isRecording())
    {
        song.followVariants (before);

        if (song.hasLinks() && beforeLinks == nullptr)
            beforeLinks = std::make_unique<Song> (before);

        if (mergeKey.isEmpty())
            freed = followLinks();

        thawed = thawChanged (before);

        // What was frozen with other settings does not sound right any more.
        if (const auto changed = followMix (before); ! changed.empty())
            for (auto& track : song.tracks)
                if (const auto sources = song.getSources (track.id); track.isFrozen() && (changed.count (track.id) > 0
                     || std::any_of (sources.begin(), sources.end(), [&] (juce::int64 id) { return changed.count (id) > 0; })))
                {
                    track.thaw();
                    thawed.add (track.name);
                }
    }

    // While recording only the mixer may move. Keep the engine's own version of the clips.
    if (engine.isRecording())
    {
        for (auto& track : song.tracks)
            if (const auto* old = before.findTrack (track.id))
            {
                track.clips = old->clips;
                track.takes = old->takes;
                track.noteClips = old->noteClips;
            }

        auto playing = song;

        for (auto& track : playing.tracks)
            if (track.armed)
                track.eraseRange (recordFrom, recordTo, playing.nextID);

        playing.loop = recordsLoop;
        engine.setSong (playing);
    }
    else
    {
        engine.setSong (song);
    }

    if (mergeKey.isEmpty() || mergeKey != lastMergeKey)
    {
        if (! past.empty() && past.back().step.text.isEmpty())
            past.back().step.text = describeChange (past.back().song.get(), before);

        past.push_back ({ KeptSong (std::move (before), past.empty() ? nullptr : &past.back().song), { {}, juce::Time::getCurrentTime() } });

        if (past.size() > maxUndoSteps)
            past.erase (past.begin());
    }

    lastMergeKey = mergeKey;
    future.clear();
    dirty = true;
    ++changeCount;
    sendChangeMessage();

    if (! thawed.isEmpty() && onThawed)
        onThawed (thawed.joinIntoString (", "));

    if (! freed.isEmpty() && onUnlinked)
        onUnlinked (freed.joinIntoString (", "));
}

/** What a frozen track plays is only true as long as nothing in it changes. */
juce::StringArray Session::thawChanged (const Song& before)
{
    juce::StringArray thawed;

    for (auto& track : song.tracks)
        if (const auto* old = track.isFrozen() ? before.findTrack (track.id) : nullptr; old != nullptr && old->frozen == track.frozen)
            if (! song.playsLike (before, track.id))
            {
                track.thaw();
                thawed.add (track.name);
            }

    return thawed;
}

juce::StringArray Session::followLinks()
{
    const auto before = std::move (beforeLinks);
    return before != nullptr ? song.followLinks (*before) : juce::StringArray();
}

void Session::updateLinks()
{
    if (beforeLinks == nullptr || isRecording())
        return;

    // Belongs to the last step of the history.
    const auto before = song;
    const auto freed = followLinks();

    if (song.sections == before.sections && song.lyrics == before.lyrics && song.hasSameClips (before)
         && std::equal (song.tracks.begin(), song.tracks.end(), before.tracks.begin(), before.tracks.end(), [] (const auto& a, const auto& b) { return a.noteClips == b.noteClips && a.takes == b.takes; }))
        return;

    const auto thawed = thawChanged (before);
    engine.setSong (song);
    ++changeCount;
    sendChangeMessage();

    if (! thawed.isEmpty() && onThawed)
        onThawed (thawed.joinIntoString (", "));

    if (! freed.isEmpty() && onUnlinked)
        onUnlinked (freed.joinIntoString (", "));
}

void Session::markAsChanged()
{
    ++changeCount;

    if (! std::exchange (dirty, true))
        sendChangeMessage();
}

void Session::undo()
{
    if (past.empty() || isRecording())
        return;

    goToHistory (past.size() - 1);
}

void Session::redo()
{
    if (future.empty() || isRecording())
        return;

    goToHistory (past.size() + 1);
}

void Session::useMix (int index)
{
    if (isRecording() || index == song.mix)
        return;

    finishGesture();
    edit ([index] (Song& s) { s.useMix (index); });
}

void Session::copyMixTo (int index)
{
    if (isRecording() || index == song.mix)
        return;

    finishGesture();
    edit ([index] (Song& s) { s.copyMixTo (index); });
    mixStates[song.mixes[(size_t) index].id] = engine.getPlugins().getStates (song);
}

std::set<juce::int64> Session::followMix (const Song& before)
{
    std::set<juce::int64> changed;
    const auto id = song.mixes[(size_t) song.mix].id;

    if (id == mixInUse)
        return changed;

    auto& plugins = engine.getPlugins();
    const auto& last = mixStates[mixInUse] = plugins.getStates (before);
    mixInUse = id;

    if (const auto wanted = mixStates.find (id); wanted != mixStates.end())
    {
        plugins.setStates (wanted->second);
        song.forEachChannel ([&] (Track& track)
        {
            for (auto& insert : track.inserts)
                if (const auto state = wanted->second.find (insert.id); state != wanted->second.end())
                {
                    if (const auto old = last.find (insert.id); old != last.end() && old->second != state->second)
                        changed.insert (track.id);

                    insert.state = state->second;
                }
        });
    }

    return changed;
}

void Session::takeMixStates()
{
    for (auto& mix : song.mixes)
        for (auto& channel : mix.channels)
            for (auto& insert : channel.inserts)
                if (! insert.state.isEmpty())
                {
                    mixStates[mix.id][insert.insertID] = insert.state;
                    insert.state.reset();
                }
}

void Session::stepBack()
{
    auto last = std::move (past.back());
    past.pop_back();

    auto before = last.song.get();

    if (last.step.text.isEmpty())
        last.step.text = describeChange (before, song);

    last.song = KeptSong (std::exchange (song, std::move (before)), &last.song);
    future.push_back (std::move (last));
}

void Session::stepForward()
{
    auto next = std::move (future.back());
    future.pop_back();
    auto after = next.song.get();
    next.song = KeptSong (std::exchange (song, std::move (after)), &next.song);
    past.push_back (std::move (next));
}

void Session::goToHistory (size_t position)
{
    position = juce::jmin (position, past.size() + future.size());

    if (position == past.size() || isRecording())
        return;

    auto before = song;

    while (past.size() > position)
        stepBack();

    while (past.size() < position)
        stepForward();

    auto next = std::exchange (song, std::move (before));
    replaceSong (std::move (next), false);
}

std::vector<Session::HistoryStep> Session::getHistory() const
{
    std::vector<HistoryStep> steps;

    for (const auto& entry : past)
        steps.push_back (entry.step);

    if (! steps.empty() && steps.back().text.isEmpty())
        steps.back().text = describeChange (past.back().song.get(), song);

    for (auto entry = future.rbegin(); entry != future.rend(); ++entry)
        steps.push_back (entry->step);

    return steps;
}

void Session::replaceSong (Song next, bool resetHistory)
{
    std::swap (song, next);
    beforeLinks.reset();
    lastMergeKey.clear();
    dirty = ! resetHistory;
    ++changeCount;

    if (resetHistory)
    {
        past.clear();
        future.clear();

        // Ids start over in every project. No plugin of the old one may be taken for one of the new.
        engine.setSong (Song());
        engine.getPlugins().forget();
        mixStates.clear();
        takeMixStates();
        mixInUse = song.mixes[(size_t) song.mix].id;
    }
    else
    {
        followMix (next);
    }

    engine.setSong (song);
    sendChangeMessage();
}

//==============================================================================
juce::File Session::getAudioFolder() const
{
    return file == juce::File() ? scratchFolder : getAudioFolderFor (file);
}

double Session::takeTempoFrom (juce::int64 trackID)
{
    const auto* track = song.findTrack (trackID);

    if (track == nullptr || track->clips.empty() || isRecording())
        return 0.0;

    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (track->clips.front().file));
    const auto pulse = reader != nullptr ? AudioAnalysis::findPulse (*reader) : AudioAnalysis::Pulse();

    if (pulse.bpm <= 0.0)
        return 0.0;

    edit ([&] (Song& s)
    {
        auto& clips = s.findTrack (trackID)->clips;
        const auto kept = clips;
        s.setTempo (pulse.bpm);
        clips = kept;
        const double beat = 60.0 / pulse.bpm, at = clips.front().fileStart + pulse.firstBeat, distance = std::round (at / beat) * beat - at;

        for (auto& clip : clips)
        {
            clip.moveBy (distance);
            clip.start = juce::jmax (0.0, clip.start);
        }
    });
    return pulse.bpm;
}

juce::Result Session::importAudio (const juce::File& source, juce::int64 trackID, double startSeconds)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source));

    if (reader == nullptr)
        return juce::Result::fail ("Datei konnte nicht gelesen werden: " + source.getFileName());

    if (reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0 || reader->numChannels == 0)
        return juce::Result::fail (utf8 ("Datei enthält keine Audiodaten: ") + source.getFileName());

    auto audio = source;

    // MP3 and the like cannot be entered at an exact sample, so they become a WAV first.
    if (! source.hasFileExtension ("wav;aif;aiff;flac"))
    {
        const auto folder = getAudioFolder();

        if (const auto created = folder.createDirectory(); created.failed())
            return created;

        audio = folder.getNonexistentChildFile (source.getFileNameWithoutExtension(), ".wav", true);
        std::unique_ptr<juce::OutputStream> stream = audio.createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> writer;

        if (stream != nullptr)
            writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                                         .withSampleRate (reader->sampleRate)
                                                                         .withNumChannels (juce::jmin (2, (int) reader->numChannels))
                                                                         .withBitsPerSample (32)
                                                                         .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));

        const bool written = writer != nullptr && writer->writeFromAudioReader (*reader, 0, reader->lengthInSamples);
        writer.reset();

        if (! written)
        {
            audio.deleteFile();
            return juce::Result::fail ("Konvertierung in WAV fehlgeschlagen: " + source.getFileName());
        }

        reader.reset (formats.createReaderFor (audio));

        if (reader == nullptr)
            return juce::Result::fail ("Konvertierung in WAV fehlgeschlagen: " + source.getFileName());
    }

    const double length = (double) reader->lengthInSamples / reader->sampleRate;

    edit ([&] (Song& s)
    {
        auto* track = s.findTrack (trackID);

        if (track == nullptr || track->isInstrument() || track->isBus())
            track = &s.addTrack (source.getFileNameWithoutExtension());

        Clip clip;
        clip.id = s.nextID++;
        clip.file = audio;
        clip.fileStart = clip.start = juce::jmax (0.0, startSeconds);
        clip.fileLength = length;
        clip.end = clip.start + length;
        track->clips.push_back (clip);
    });

    return juce::Result::ok();
}

const VocalParts& Session::getVocalParts (const juce::File& audio)
{
    const auto path = audio.getFullPathName();

    if (const auto found = vocalParts.find (path); found != vocalParts.end())
        return found->second;

    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (audio));
    return vocalParts[path] = reader != nullptr ? VocalParts::find (*reader) : VocalParts();
}

int Session::removePauses (std::set<juce::int64>& ids, double shortest, juce::Range<double> within)
{
    auto next = song;
    int count = 0;

    for (const auto id : std::set<juce::int64> (ids))
        if (const auto* clip = song.findClip (id))
        {
            const auto firstNew = next.nextID;
            count += getVocalParts (clip->file).removePauses (next, id, shortest, within);

            if (next.findClip (id) == nullptr)
                ids.erase (id);

            for (auto made = firstNew; made < next.nextID; ++made)
                ids.insert (made);
        }

    if (count > 0)
        edit ([&] (Song& s) { s = std::move (next); });

    return count;
}

std::pair<int, int> Session::setBreathLevel (const std::set<juce::int64>& ids, float decibels, juce::Range<double> within)
{
    auto next = song;
    int all = 0, changed = 0;

    for (const auto id : ids)
        if (const auto* clip = song.findClip (id))
        {
            const auto& parts = getVocalParts (clip->file);
            all += parts.countBreaths (*clip, within);
            changed += parts.setBreathLevel (next, id, decibels, within);
        }

    if (changed > 0)
        edit ([&] (Song& s) { s = std::move (next); });

    return { all, changed };
}

void Session::normalise (const std::set<juce::int64>& clipIDs, float peakDb)
{
    std::map<juce::int64, float> gains;

    for (const auto& track : song.tracks)
        for (const auto& clip : track.clips)
        {
            if (clipIDs.count (clip.id) == 0)
                continue;

            const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (clip.file));

            if (reader == nullptr)
                continue;

            const auto range = std::minmax ({ clip.toFileTime (clip.start), clip.toFileTime (clip.end) });
            const auto first = (juce::int64) std::floor (range.first * reader->sampleRate), last = (juce::int64) std::ceil (range.second * reader->sampleRate);
            juce::AudioBuffer<float> block (2, clip.gainCurve.isEmpty() ? 65536 : 64);
            float peak = 0.0f;

            for (auto frame = first; frame < last; frame += block.getNumSamples())
            {
                const int count = (int) juce::jmin (last - frame, (juce::int64) block.getNumSamples());
                reader->read (&block, 0, count, frame, true, true);
                const float line = clip.gainCurve.getValue ((double) frame / reader->sampleRate, 0.0f);
                peak = juce::jmax (peak, block.getMagnitude (0, count) * (line <= Clip::lowestLineGain ? 0.0f : juce::Decibels::decibelsToGain (line, -200.0f)));
            }

            if (peak > 1.0e-5f) // silence stays silence
                gains[clip.id] = juce::jlimit (Clip::minGain, Clip::maxGain, peakDb - juce::Decibels::gainToDecibels (peak, -120.0f));
        }

    if (gains.empty())
        return;

    finishGesture();
    edit ([&] (Song& s)
    {
        for (const auto& [id, gain] : gains)
            if (auto* clip = s.findClip (id))
                clip->gain = gain;
    });
}

juce::Result Session::glue (std::set<juce::int64>& clipIDs)
{
    struct Made { juce::int64 trackID; std::set<juce::int64> old; Clip clip; };
    std::vector<Made> made;
    std::vector<juce::int64> noteTracks;

    for (const auto& track : song.tracks)
    {
        if (std::count_if (track.noteClips.begin(), track.noteClips.end(), [&] (const auto& c) { return clipIDs.count (c.id) > 0; }) > 1)
            noteTracks.push_back (track.id);

        Made whole { track.id, {}, {} };
        Song alone;
        static_cast<BeatMap&> (alone) = song;
        alone.tracks.clear();
        auto& only = alone.addTrack (track.name);
        double start = 1.0e12, end = 0.0, rate = 0.0;

        for (const auto& clip : track.clips)
        {
            if (clipIDs.count (clip.id) == 0)
                continue;

            const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (clip.file));

            if (reader == nullptr)
                return juce::Result::fail ("Datei fehlt: " + clip.file.getFileName());

            only.clips.push_back (clip);
            whole.old.insert (clip.id);
            start = juce::jmin (start, clip.start);
            end = juce::jmax (end, clip.end);
            rate = juce::jmax (rate, reader->sampleRate);
            whole.clip.followsTempo = clip.followsTempo;
        }

        if (only.clips.size() < 2)
            continue;

        for (auto& clip : only.clips)
            clip.moveBy (-start);

        const auto target = getAudioFolder();

        if (const auto created = target.createDirectory(); created.failed())
            return created;

        whole.clip.file = target.getNonexistentChildFile (juce::File::createLegalFileName (track.name) + " konsolidiert", ".wav", true);
        PluginHost none;
        none.prepare (rate, true);

        if (const auto report = exportSong (alone, whole.clip.file, { rate, 32 }, none, [] (double) { return true; }); report.result.failed())
            return report.result;

        whole.clip.fileStart = whole.clip.start = start;
        whole.clip.fileLength = end - start;
        whole.clip.end = end;
        made.push_back (std::move (whole));
    }

    if (made.empty() && noteTracks.empty())
        return juce::Result::fail ("Zum Konsolidieren sind mindestens zwei Clips auf einer Spur erforderlich.");

    finishGesture();
    edit ([&] (Song& s)
    {
        std::set<juce::int64> result;

        for (auto& whole : made)
        {
            for (const auto id : whole.old)
            {
                if (const auto* old = s.findClip (id); old != nullptr && ! old->muted)
                    for (const auto& marker : std::vector<Marker> (s.markers))
                        if (const double time = old->toTime (marker.time); marker.file == old->file && time >= old->start && time < old->end)
                            s.addMarker ({ whole.clip.file, time - whole.clip.start, marker.name });

                s.removeClip (id);
            }

            whole.clip.id = s.nextID++;
            result.insert (whole.clip.id);
            s.findTrack (whole.trackID)->clips.push_back (whole.clip);
        }

        for (const auto id : noteTracks)
            result.insert (s.glueNoteClips (id, clipIDs));

        s.updateCrossfades ({});
        clipIDs = std::move (result);
    });
    return juce::Result::ok();
}

bool Session::replaceRecordings (const std::vector<std::pair<juce::File, juce::File>>& oldAndNew)
{
    const auto replace = [&] (Song& s)
    {
        bool any = false;
        const auto visit = [&] (juce::File& used)
        {
            const auto found = std::find_if (oldAndNew.begin(), oldAndNew.end(), [&] (const auto& pair) { return pair.first == used; });

            if (found != oldAndNew.end())
                used = found->second;

            return found != oldAndNew.end();
        };

        for (auto& track : s.tracks)
        {
            for (auto& clip : track.clips)
                any = visit (clip.file) || any;

            for (auto& take : track.takes)
                for (auto& clip : take.clips)
                    any = visit (clip.file) || any;
        }

        for (auto& marker : s.markers)
            visit (marker.file);

        return any;
    };

    if (auto copy = song; ! replace (copy))
        return false;

    finishGesture();
    edit ([&] (Song& s) { replace (s); });
    return true;
}

//==============================================================================
void Session::thawArmedTracks()
{
    // What is about to be recorded has to be heard through the real plugins.
    std::set<juce::int64> frozen;

    for (const auto& track : song.tracks)
        if (track.armed && track.isFrozen())
            frozen.insert (track.id);

    if (! frozen.empty())
        thaw (frozen);
}

juce::Result Session::startRecording (double startSeconds, bool countIn, juce::int64 preferredTrack)
{
    updateLinks();
    thawArmedTracks();
    const Track* liveTarget = nullptr;

    for (const auto& track : song.tracks)
        if (track.armed && track.isInstrument() && (liveTarget == nullptr || track.id == preferredTrack))
            liveTarget = &track;

    const bool withAudio = std::any_of (song.tracks.begin(), song.tracks.end(), [] (const auto& t) { return t.armed && ! t.isInstrument(); });

    if (liveTarget != nullptr && ! withAudio)
    {
        startSeconds = juce::jmax (0.0, startSeconds);

        if (song.hasLoop() && (startSeconds < song.punchIn || startSeconds >= song.punchOut))
            startSeconds = song.punchIn;

        recordFrom = startSeconds;
        recordTo = openEnd;
        noteTrack = liveTarget->id;
        played.clear();
        lastPosition = -openEnd;
        engine.setLiveTrack (noteTrack);
        engine.startNoteRecording (countIn ? startSeconds + song.getBarsLength (startSeconds, -1) : startSeconds, countIn ? startSeconds : -openEnd);
        finishGesture();
        sendChangeMessage();
        return juce::Result::ok();
    }

    const bool punching = song.punch && song.punchOut > song.punchIn;
    startSeconds = juce::jmax (0.0, startSeconds);
    double playFrom = startSeconds, countInEnd = -openEnd;
    recordFrom = startSeconds;
    recordTo = openEnd;
    recordsLoop = song.hasLoop() && ! punching;

    if (recordsLoop)
    {
        recordFrom = song.punchIn;
        recordTo = song.punchOut;
        playFrom = countIn ? recordFrom + song.getBarsLength (recordFrom, -1) : recordFrom;
        countInEnd = countIn ? recordFrom : -openEnd;
    }
    else if (punching)
    {
        recordFrom = song.punchIn;
        recordTo = song.punchOut;

        // Always some run-up to get into it.
        if (startSeconds >= song.punchIn)
        {
            playFrom = song.punchIn + song.getBarsLength (song.punchIn, -1);
            countInEnd = song.punchIn;
        }
    }
    else if (countIn)
    {
        playFrom = startSeconds + song.getBarsLength (startSeconds, -1);
        countInEnd = startSeconds;
    }

    return recordAudio (playFrom, countInEnd);
}

juce::Result Session::punchAgain (int runUpBars)
{
    if (noteTrack != 0 || std::none_of (song.tracks.begin(), song.tracks.end(), [] (const auto& t) { return t.armed && ! t.isInstrument(); }))
        return juce::Result::fail (utf8 ("Retake erfordert eine aufnahmebereite Audiospur. Spur über R aktivieren."));

    const double position = juce::jmax (0.0, engine.getPositionSeconds());
    const auto getBarStart = [this] (double time) { return song.toSeconds (song.getBar (song.toBeats (juce::jmax (0.0, time))).start); };
    const bool listening = engine.isPlaying();
    juce::String warnings;
    double from = position;

    if (engine.isRecording())
    {
        const double start = recordFrom;

        if (const auto result = stopRecording(); result.failed())
            warnings = result.getErrorMessage();

        if (recordsLoop)
        {
            // Every pass is another try anyway.
            const auto result = startRecording (start, true);
            return result.failed() || warnings.isEmpty() ? result : juce::Result::fail (warnings);
        }

        if (position <= start)
            from = start > 0.0 ? findPause (getBarStart (start - 60.0 / song.bpm), 0.25) : 0.0;
        else
            from = juce::jmax (start, findPause (getBarStart (position - 60.0 / song.bpm), 0.25)); // it takes a moment to notice and to hit the key
    }
    else
    {
        engine.stop();
        recordTo = openEnd;

        if (song.punch && song.punchOut > song.punchIn)
        {
            from = song.punchIn;
            recordTo = song.punchOut;
        }
        else
            from = findPause (listening ? getBarStart (position - 60.0 / song.bpm) : position, 0.25);
    }

    thawArmedTracks();
    recordsLoop = false;
    recordFrom = from;
    const double playFrom = from + song.getBarsLength (from, -juce::jmax (1, runUpBars));

    // Before the song there is nothing to hear but the clicks.
    const auto result = recordAudio (playFrom, playFrom < 0.0 ? juce::jmin (from, 60.0 / song.bpm * 0.01) : -openEnd);
    return result.failed() || warnings.isEmpty() ? result : juce::Result::fail (warnings);
}

double Session::findPause (double around, double within, juce::int64 trackID) const
{
    constexpr double window = 0.06, step = 0.01;
    const int steps = (int) std::floor (within / step);
    std::vector<float> levels ((size_t) (2 * steps + 1), 0.0f);

    for (const auto& track : song.tracks)
    {
        if ((trackID != 0 ? track.id != trackID : ! track.armed) || track.isInstrument())
            continue;

        for (const auto& clip : track.clips)
        {
            if (clip.muted || clip.end <= around - within - window || clip.start >= around + within + window)
                continue;

            const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (clip.file));

            if (reader == nullptr || reader->sampleRate <= 0.0)
                continue;

            for (int i = -steps; i <= steps; ++i)
            {
                const double time = around + i * step;
                const double begin = juce::jmax (clip.start, time - window * 0.5), end = juce::jmin (clip.end, time + window * 0.5);

                if (end <= begin)
                    continue;

                const double a = clip.toFileTime (begin), b = clip.toFileTime (end);
                const auto first = (juce::int64) (juce::jmax (0.0, juce::jmin (a, b)) * reader->sampleRate);
                const int count = (int) juce::jlimit ((juce::int64) 0, (juce::int64) 48000, (juce::int64) (std::abs (b - a) * reader->sampleRate));

                if (count == 0)
                    continue;

                juce::AudioBuffer<float> sound (juce::jmin (2, (int) reader->numChannels), count);
                reader->read (&sound, 0, count, first, true, true);

                for (int channel = 0; channel < sound.getNumChannels(); ++channel)
                    levels[(size_t) (i + steps)] = juce::jmax (levels[(size_t) (i + steps)], sound.getRMSLevel (channel, 0, count) * clip.getGainAt (time));
            }
        }
    }

    const auto [quietest, loudest] = std::minmax_element (levels.begin(), levels.end());
    const float quiet = juce::jmax (*quietest * 1.5f, *loudest * 0.05f);
    int best = -1;

    for (int i = 0; i < (int) levels.size(); ++i)
        if (levels[(size_t) i] <= quiet && (best < 0 || std::abs (i - steps) < std::abs (best - steps)))
            best = i;

    return juce::jmax (0.0, best < 0 ? around : around + (best - steps) * step);
}

juce::File Session::makeTakeFile (const Track& track, const juce::String& stamp, const std::vector<juce::File>& others) const
{
    const auto name = juce::File::createLegalFileName (track.name).trim();
    const auto target = getAudioFolder().getNonexistentChildFile ((name.isEmpty() ? "Spur" : name) + " " + stamp, ".wav", true);

    // Two tracks of the same name would otherwise get the same file.
    return std::find (others.begin(), others.end(), target) == others.end() ? target
        : target.getSiblingFile (target.getFileNameWithoutExtension() + " " + juce::String ((int) others.size() + 1) + ".wav");
}

Clip Session::makeTakeClip (const juce::File& recorded, double fileStart, double fileLength) const
{
    Clip clip;
    clip.file = recorded;
    clip.fileStart = clip.start = fileStart;
    clip.fileLength = fileLength;
    clip.end = fileStart + fileLength;
    clip.fadeIn = clip.fadeOut = Song::shortFade;
    clip.followsTempo = song.allClipsFollowTempo();
    return clip;
}

std::vector<Clip> Session::makePasses (const juce::File& recorded, double fileStart, double fileLength, double from, double to, bool loops, double rate) const
{
    auto clip = makeTakeClip (recorded, fileStart, fileLength);
    clip.start = juce::jmax (from, fileStart);
    clip.end = juce::jmin (to, fileStart + fileLength);
    std::vector<Clip> passes;

    // In a loop, the file runs straight on. Every pass is the same file, moved back to the start of the loop.
    const double loopLength = (double) (std::llround (to * rate) - std::llround (from * rate)) / rate;

    do
    {
        if (clip.end - clip.start > (passes.empty() ? 0.01 : juce::jmin (0.5, loopLength * 0.5))) // the last one is often just the way to the stop button
            passes.push_back (clip);

        clip.fileStart -= loopLength;
        clip.start = juce::jmax (from, clip.fileStart);
        clip.end = juce::jmin (to, clip.fileStart + fileLength);
    }
    while (loops && clip.end > clip.start);

    return passes;
}

std::vector<Session::RunningTake> Session::getRunningTakes() const
{
    std::vector<RunningTake> result;

    for (const auto& take : engine.getRunningTakes())
        for (size_t i = 0; i < song.tracks.size(); ++i)
            if (song.tracks[i].id == take.trackID)
                result.push_back ({ take.file, (int) i, song.tracks[i].name, take.fileStart, recordFrom, recordTo, recordsLoop });

    return result;
}

int Session::addTakes (const std::vector<RunningTake>& found)
{
    std::vector<std::pair<const RunningTake*, std::vector<Clip>>> usable;

    for (const auto& take : found)
    {
        const auto isIts = [&] (const Clip& clip) { return clip.file == take.file; };

        if (std::any_of (song.tracks.begin(), song.tracks.end(), [&] (const Track& t)
            {
                return std::any_of (t.clips.begin(), t.clips.end(), isIts)
                    || std::any_of (t.takes.begin(), t.takes.end(), [&] (const auto& lane) { return std::any_of (lane.clips.begin(), lane.clips.end(), isIts); });
            }))
            continue;

        const std::unique_ptr<juce::AudioFormatReader> reader (take.file.existsAsFile() ? formats.createReaderFor (take.file) : nullptr);

        if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
            continue;

        if (auto passes = makePasses (take.file, take.fileStart, (double) reader->lengthInSamples / reader->sampleRate, take.from, take.to, take.loops && take.to > take.from + 0.05, reader->sampleRate); ! passes.empty())
            usable.emplace_back (&take, std::move (passes));
    }

    if (usable.empty())
        return 0;

    edit ([&] (Song& s)
    {
        for (const auto& [take, passes] : usable)
        {
            const auto fits = [name = take->trackName] (const Track& t) { return t.name == name && ! t.isInstrument() && ! t.isBus(); };
            Track* track = juce::isPositiveAndBelow (take->trackIndex, (int) s.tracks.size()) && fits (s.tracks[(size_t) take->trackIndex]) ? &s.tracks[(size_t) take->trackIndex] : nullptr;

            if (track == nullptr)
                if (const auto same = std::find_if (s.tracks.begin(), s.tracks.end(), fits); same != s.tracks.end())
                    track = &*same;

            if (track == nullptr)
                track = &s.addTrack (take->trackName);

            track->addRecording (passes, findBestPass (passes), s.nextID);
        }
    });
    return (int) usable.size();
}

juce::Result Session::recordAudio (double playFrom, double countInEnd)
{
    std::vector<Recording::Input> inputs;
    std::vector<juce::File> files;
    auto playing = song;
    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");

    for (auto& track : playing.tracks)
    {
        if (! track.armed || track.isInstrument() || track.inputLeft < 0)
            continue;

        files.push_back (makeTakeFile (track, stamp, files));
        inputs.push_back ({ track.id, track.inputLeft, track.inputRight, files.back() });
        track.eraseRange (recordFrom, recordTo, playing.nextID);
    }

    if (inputs.empty())
        return juce::Result::fail (utf8 ("Keine Spur aufnahmebereit. Spur über R aktivieren."));

    // Better now than in the middle of a take. -1 would mean that the system does not tell.
    if (const auto space = getAudioFolder().getBytesFreeOnVolume(); space > 0 && space < 100 * 1024 * 1024)
        return juce::Result::fail (utf8 ("Nicht genügend freier Speicherplatz für eine Aufnahme: ") + getAudioFolder().getFullPathName());

    playing.loop = recordsLoop;
    const auto result = engine.startRecording (playing, inputs, playFrom, countInEnd);
    sendChangeMessage();
    return result;
}

void Session::updateRecording()
{
    if (noteTrack == 0)
        return;

    const auto fresh = engine.readPlayedNotes();
    played.insert (played.end(), fresh.begin(), fresh.end());
    const double position = engine.getPositionSeconds();

    if (std::exchange (lastPosition, position) > position + 0.01)
        addPlayedNotes (false);
}

std::vector<Session::WheelTake> Session::takeWheels (bool isOver)
{
    std::vector<PlaybackEngine::PlayedNote> moves, later;
    std::copy_if (played.begin(), played.end(), std::back_inserter (moves), [] (const auto& p) { return p.wheel >= 0; });
    std::erase_if (played, [] (const auto& p) { return p.wheel >= 0; });

    if (const auto* track = song.findTrack (noteTrack); track == nullptr || ! track->hasWheels())
        return {};

    const double rate = engine.getSampleRate(), from = song.hasLoop() ? song.punchIn : recordFrom;
    const auto toTime = [rate] (const auto& p) { return (double) p.songFrame / rate; };
    const auto getPass = [] (const auto& p) { return p.position - p.songFrame; }; // stays the same up to the next jump back
    std::vector<WheelTake> takes;

    // What was moved since the jump belongs to the pass that has just begun.
    if (! isOver && ! moves.empty())
    {
        const auto newest = getPass (moves.back());
        const auto start = std::find_if (moves.begin(), moves.end(), [&] (const auto& p) { return getPass (p) == newest; });

        if (std::all_of (start, moves.end(), [&] (const auto& p) { return toTime (p) <= lastPosition + 0.001; }))
        {
            later.assign (start, moves.end());
            moves.erase (start, moves.end());
        }
    }

    for (int wheel = 0; wheel < numWheels; ++wheel)
    {
        std::optional<juce::int64> pass;
        const PlaybackEngine::PlayedNote* last = nullptr;

        for (const auto& move : moves)
        {
            if (move.wheel != wheel)
                continue;

            if (! pass || *pass != getPass (move))
            {
                pass = getPass (move);
                takes.push_back ({ wheel, song.hasLoop() ? song.punchOut : lastPosition, {} });
            }

            auto& points = takes.back().points;

            // Where it stood when the recording began
            const double time = juce::jmax (from, toTime (move));

            if (! points.empty() && points.back().time >= time)
                points.back().value = move.velocity;
            else
                points.push_back ({ time, move.velocity });

            last = &move;
        }

        if (last == nullptr)
            continue;

        if (isOver)
        {
            takes.back().until = juce::jmax (lastPosition, takes.back().points.back().time);
        }
        else if (last->velocity != 0.0f)
        {
            // Still held, so the next pass begins with it.
            auto held = *last;
            held.songFrame = (juce::int64) std::llround (from * rate);
            held.position = later.empty() ? held.songFrame + getPass (*last) + (juce::int64) std::llround ((song.punchOut - song.punchIn) * rate) : getPass (later.front()) + held.songFrame;
            later.insert (later.begin(), held);
        }
    }

    played.insert (played.end(), later.begin(), later.end());
    return takes;
}

void Session::writeWheel (Curve& curve, const WheelTake& take)
{
    const double from = take.points.front().time, until = juce::jmax (from, take.until);
    const float before = curve.getValue (from, 0.0f), after = curve.getValue (until, 0.0f);
    std::erase_if (curve.points, [&] (const auto& p) { return p.time >= from && p.time <= until; });
    std::vector<Curve::Point> line { { from, before }, take.points.front() };

    for (size_t i = 1; i < take.points.size(); ++i)
    {
        const auto& point = take.points[i];

        if (point.time > until)
            break;

        // It stands still until it moves again.
        if (point.time - take.points[i - 1].time > 0.05)
            line.push_back ({ point.time, take.points[i - 1].value });
        else if (i + 1 < take.points.size() && point.time - line.back().time < 0.005 && take.points[i + 1].time - point.time <= 0.05)
            continue;

        line.push_back (point);
    }

    line.push_back ({ until, line.back().value });
    line.push_back ({ until, after });

    for (const auto& point : line)
        curve.add (point);
}

void Session::addPlayedNotes (bool finishHeldNotes)
{
    const auto wheelTakes = takeWheels (finishHeldNotes);
    const double rate = engine.getSampleRate();
    const auto toBeat = [&] (juce::int64 frame) { return song.toBeats ((double) frame / rate); };
    const double startBeat = song.toBeats (recordFrom);
    std::vector<Note> notes;        // start is still a place in the song here
    std::vector<PlaybackEngine::PlayedNote> held;

    for (size_t i = 0; i < played.size(); ++i)
    {
        if (played[i].velocity <= 0.0f || played[i].wheel >= 0)
            continue;

        const auto off = std::find_if (played.begin() + (std::ptrdiff_t) i + 1, played.end(), [&] (const auto& p) { return p.pitch == played[i].pitch; });

        if (off == played.end() && ! finishHeldNotes)
        {
            held.push_back (played[i]);
            continue;
        }

        Note note;
        note.pitch = played[i].pitch;
        note.velocity = played[i].velocity;
        note.start = toBeat (played[i].songFrame);
        note.length = off == played.end() ? 0.25 : juce::jmax (0.05, toBeat (played[i].songFrame + off->position - played[i].position) - note.start);

        // Hitting the first beat a little early is normal, playing through the count-in is not.
        if (toBeat (played[i].position) >= startBeat - 0.125)
        {
            note.start = juce::jmax (note.start, song.hasLoop() ? song.toBeats (song.punchIn) : startBeat);
            notes.push_back (note);
        }
    }

    for (const auto& p : played)
        if (p.wheel >= 0)
            held.push_back (p);

    played = std::move (held);

    if (notes.empty() && wheelTakes.empty())
        return;

    edit ([&] (Song& s)
    {
        auto* track = s.findTrack (noteTrack);

        if (track == nullptr)
            return;

        for (const auto& take : wheelTakes)
            writeWheel (track->wheels[(size_t) take.wheel], take);

        for (auto note : notes)
        {
            if (recordGrid > 0.0)
                note.start = std::round (note.start / recordGrid) * recordGrid;

            auto clip = std::find_if (track->noteClips.begin(), track->noteClips.end(),
                                      [&] (const auto& c) { return note.start >= c.start - 1.0e-6 && note.start < c.end - 1.0e-6; });

            // In a loop, the last hit of a pass can be the first beat of the next one.
            if (clip == track->noteClips.end() && s.hasLoop() && note.start >= s.toBeats (s.punchOut) - 1.0e-6)
            {
                note.start -= s.toBeats (s.punchOut) - s.toBeats (s.punchIn);
                clip = std::find_if (track->noteClips.begin(), track->noteClips.end(),
                                     [&] (const auto& c) { return note.start >= c.start - 1.0e-6 && note.start < c.end - 1.0e-6; });
            }

            if (clip == track->noteClips.end())
            {
                const auto bar = s.getBar (note.start);
                const bool inLoop = s.hasLoop() && note.start >= s.toBeats (s.punchIn) - 1.0e-6;
                s.addPattern (*track, inLoop ? s.toBeats (s.punchIn) : bar.start, inLoop ? s.toBeats (s.punchOut) : bar.start + bar.length, note.start);
                clip = track->noteClips.end() - 1;
            }

            const double offset = note.start - clip->contentStart;
            note.start = offset - std::floor (offset / clip->patternLength + 1.0e-9) * clip->patternLength;
            note.start = juce::jmax (0.0, note.start);
            note.id = s.nextID++;
            std::erase_if (clip->notes, [&] (const auto& n) { return n.pitch == note.pitch && std::abs (n.start - note.start) < 0.02; });
            clip->notes.push_back (note);
        }
    }, "noteRecording");
}

juce::Result Session::stopRecording()
{
    if (noteTrack != 0)
    {
        updateRecording();
        engine.stop();
        addPlayedNotes (true);
        noteTrack = 0;
        finishGesture();
        sendChangeMessage();
        return juce::Result::ok();
    }

    const auto takes = engine.stopRecording();
    juce::String warnings;
    std::vector<std::pair<juce::int64, std::vector<Clip>>> recorded;

    for (const auto& take : takes)
    {
        if (take.writeFailed)
            warnings << utf8 ("Aufnahme unvollständig gespeichert, möglicherweise fehlt Speicherplatz: ") << take.file.getFullPathName() << "\n";
        else if (take.lostFrames > 0)
            warnings << utf8 ("Datenträger zu langsam, fehlende Daten in der Aufnahme: ")
                     << juce::roundToInt (1000.0 * (double) take.lostFrames / engine.getSampleRate()) << " ms: " << take.file.getFileName() << "\n";

        auto passes = makePasses (take.file, take.fileStart, take.length, recordFrom, recordTo, recordsLoop, engine.getSampleRate());

        if (! passes.empty())
            recorded.emplace_back (take.trackID, std::move (passes));
    }

    if (recorded.empty())
    {
        engine.setSong (song); // brings back what was muted for the recording
        sendChangeMessage();
    }
    else
    {
        edit ([&] (Song& s)
        {
            for (const auto& [trackID, passes] : recorded)
            {
                if (auto* track = s.findTrack (trackID))
                    track->addRecording (passes, findBestPass (passes), s.nextID);
            }
        });
    }

    return warnings.isEmpty() ? juce::Result::ok() : juce::Result::fail (warnings.trim());
}

//==============================================================================
void Session::updateInputHistory()
{
    std::vector<int> channels;

    if (! engine.isRecording())
        for (const auto& track : song.tracks)
            if (track.armed && ! track.isInstrument())
                for (const int channel : { track.inputLeft, track.inputRight })
                    if (channel >= 0)
                        channels.push_back (channel);

    std::sort (channels.begin(), channels.end());
    channels.erase (std::unique (channels.begin(), channels.end()), channels.end());
    engine.keepInputs (channels);
}

juce::Result Session::keepLastInput()
{
    constexpr double shortest = 1.0;

    if (isRecording())
        return juce::Result::fail (utf8 ("Während der Aufnahme nicht möglich."));

    if (std::none_of (song.tracks.begin(), song.tracks.end(), [] (const auto& t) { return t.armed && ! t.isInstrument(); }))
        return juce::Result::fail (utf8 ("Keine Spur aufnahmebereit. Spur über R aktivieren."));

    updateInputHistory();

    if (engine.getKeptInputSeconds() < shortest)
        return juce::Result::fail (utf8 ("Noch kein Eingangssignal im Puffer."));

    const double playhead = juce::jmax (0.0, engine.getPositionSeconds());
    auto kept = engine.takeKeptInputs();
    const double rate = kept->getRate(), length = kept->getSeconds();
    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
    std::vector<std::pair<juce::int64, juce::File>> targets;
    std::vector<juce::File> files;

    for (const auto& track : song.tracks)
    {
        if (! track.armed || track.isInstrument())
            continue;

        files.push_back (makeTakeFile (track, stamp, files));
        targets.emplace_back (track.id, files.back());

        if (! kept->write (files.back(), track.inputLeft, track.inputRight))
        {
            for (const auto& unfinished : files)
                unfinished.deleteFile();

            engine.exchangeKeptInputs (std::move (kept)); // so that it can be tried again
            return juce::Result::fail (utf8 ("Speichern fehlgeschlagen: ") + files.back().getFullPathName());
        }
    }

    // The file is the same for all passes, it only lies at another place each time.
    std::vector<Clip> passes;
    size_t best = 0;

    for (const auto& run : kept->getRuns())
    {
        const double start = (double) run.songFrame / rate, end = (double) (run.songFrame + run.length) / rate;

        if (! run.plays || end - juce::jmax (0.0, start) < shortest)
            continue;

        auto clip = makeTakeClip ({}, (double) (run.songFrame - run.start) / rate, length);
        clip.start = juce::jmax (0.0, start);
        clip.end = end;
        passes.push_back (clip);

        // The last one counts, unless it only just began.
        if (clip.getLength() > passes[best].getLength() * 0.5)
            best = passes.size() - 1;
    }

    if (passes.empty())
        passes.push_back (makeTakeClip ({}, playhead, length));

    thawArmedTracks();
    edit ([&] (Song& s)
    {
        for (const auto& [trackID, target] : targets)
        {
            for (auto& clip : passes)
                clip.file = target;

            if (auto* track = s.findTrack (trackID))
                track->addRecording (passes, best, s.nextID);
        }
    });
    return juce::Result::ok();
}

//==============================================================================
juce::int64 Session::duplicateTrack (juce::int64 trackID)
{
    auto now = song;
    engine.getPlugins().storeStates (now);
    juce::int64 made = 0;
    edit ([&] (Song& s)
    {
        if (now.findTrack (trackID) != nullptr)
            for (const auto& t : now.tracks)
                if (t.id == trackID || now.liesIn (t, trackID))
                    if (auto* target = s.findTrack (t.id))
                        target->inserts = t.inserts;

        made = s.duplicateTrack (trackID);
    });
    return made;
}

juce::Result Session::makeFreezeFile (const Track& track, juce::File& target) const
{
    const auto folder = getAudioFolder();
    target = folder.getNonexistentChildFile (juce::File::createLegalFileName (track.name) + " eingefroren", ".wav", true);
    return folder.createDirectory();
}

juce::Result Session::freeze (const std::map<juce::int64, juce::File>& files)
{
    if (isRecording())
        return juce::Result::fail (utf8 ("Während der Aufnahme nicht verfügbar."));

    std::map<juce::int64, double> lengths;

    for (const auto& [id, sound] : files)
    {
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (sound));

        if (reader == nullptr || reader->lengthInSamples <= 0)
            return juce::Result::fail ("Datei fehlt: " + sound.getFileName());

        lengths[id] = (double) reader->lengthInSamples / reader->sampleRate;
    }

    auto now = song;
    engine.getPlugins().storeStates (now);
    finishGesture();
    edit ([&] (Song& s)
    {
        for (const auto& [id, sound] : files)
            if (auto* track = s.findTrack (id))
            {
                track->inserts = now.findTrack (id)->inserts; // the plugins are about to go
                track->frozen = sound;
                track->frozenLength = lengths[id];
            }
    });
    return juce::Result::ok();
}

void Session::thaw (const std::set<juce::int64>& trackIDs)
{
    edit ([&] (Song& s)
    {
        for (const auto id : trackIDs)
            if (auto* track = s.findTrack (id))
                track->thaw();
    });
}

void Session::validateRouting (int availableHardwareInputs)
{
    auto checked = song;
    checked.validateRouting (availableHardwareInputs);

    if (checked != song)
    {
        song = std::move (checked);
        engine.setSong (song);
        sendChangeMessage();
    }
}

void Session::newProject (Start start)
{
    Song empty;

    if (start == Start::beat)
        empty.addTrack ("Beat");

    if (start != Start::empty)
        empty.addTrack ("Vocals").armed = true;

    empty.scale = 1; // minor

    if (start == Start::vocals)
    {
        empty.bpm = 90.0;
        empty.addTrack ("Drums").instrument = Instrument::makeDrums (3);

        for (const auto& [name, preset] : { std::pair { "808", "808 Glide" }, std::pair { "Synth", "Dark Keys" } })
        {
            auto& instrument = empty.addTrack (name).instrument;
            instrument.type = Instrument::Type::synth;

            for (const auto& [title, patch] : SynthPatch::getPresets())
                if (juce::String::fromUTF8 (title) == juce::String::fromUTF8 (preset))
                    instrument.synth = patch;
        }
    }

    empty.validateRouting();
    file = juce::File();
    replaceSong (std::move (empty), true);
    engine.seek (0.0);
}

juce::Result Session::open (const juce::File& projectFile)
{
    const auto xml = juce::parseXML (projectFile);

    if (xml == nullptr)
        return juce::Result::fail ("Projekt konnte nicht gelesen werden: " + projectFile.getFileName());

    Song loaded;

    if (const auto result = Song::fromXml (*xml, projectFile.getParentDirectory(), loaded); result.failed())
        return result;

    file = projectFile;
    replaceSong (std::move (loaded), true);
    engine.seek (0.0);
    return juce::Result::ok();
}

juce::Result Session::save (const juce::File& projectFile)
{
    auto next = getSongWithPlugins();

    if (const auto result = collectAudio (next, getAudioFolderFor (projectFile)); result.failed())
        return result;

    if (! next.toXml (projectFile.getParentDirectory())->writeTo (projectFile)) // replaces the old file in one step
        return juce::Result::fail ("Speichern fehlgeschlagen: " + projectFile.getFullPathName());

    file = projectFile;
    song = std::move (next);
    takeMixStates();
    dirty = false;
    engine.setSong (song);
    sendChangeMessage();
    return juce::Result::ok();
}

bool Session::writeBackup (const juce::File& backup) const
{
    return writeBackup (getSongWithPlugins(), file, backup);
}

bool Session::writeBackup (const Song& song, const juce::File& project, const juce::File& backup)
{
    const auto xml = song.toXml ({}); // full paths, so it can lie anywhere
    xml->setAttribute ("backupOf", project.getFullPathName());
    return backup.getParentDirectory().createDirectory().wasOk() && xml->writeTo (backup);
}

juce::Result Session::openBackup (const juce::File& backup)
{
    const auto xml = juce::parseXML (backup);

    if (xml == nullptr)
        return juce::Result::fail (utf8 ("Sicherung konnte nicht gelesen werden: ") + backup.getFullPathName());

    Song loaded;

    if (const auto result = Song::fromXml (*xml, backup.getParentDirectory(), loaded); result.failed())
        return result;

    const auto original = xml->getStringAttribute ("backupOf");
    file = original.isEmpty() ? juce::File() : juce::File (original);
    replaceSong (std::move (loaded), true);
    engine.seek (0.0);
    markAsChanged();
    return juce::Result::ok();
}

int Session::findMissingFiles (const juce::File& folder)
{
    // How long each of them has to be at least
    std::map<juce::String, double> wanted;

    for (const auto& path : getMissingFiles())
        wanted[path] = 0.0;

    if (wanted.empty() || isRecording())
        return 0;

    const auto need = [&] (const std::vector<Clip>& clips)
    {
        for (const auto& clip : clips)
            if (const auto entry = wanted.find (clip.file.getFullPathName()); entry != wanted.end())
                entry->second = juce::jmax (entry->second, clip.fileLength);
    };

    for (const auto& track : song.tracks)
    {
        need (track.clips);

        for (const auto& take : track.takes)
            need (take.clips);
    }

    std::map<juce::String, std::vector<juce::File>> found; // by name

    for (const auto& [path, length] : wanted)
        found[juce::File (path).getFileName().toLowerCase()];

    for (const auto& entry : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles | juce::File::ignoreHiddenFiles))
        if (const auto name = found.find (entry.getFile().getFileName().toLowerCase()); name != found.end())
            name->second.push_back (entry.getFile());

    std::map<juce::String, juce::File> replacements;

    for (const auto& [path, length] : wanted)
    {
        const juce::File lost (path);
        int best = -1;

        for (const auto& candidate : found[lost.getFileName().toLowerCase()])
        {
            const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (candidate));

            if (reader == nullptr || (double) reader->lengthInSamples / reader->sampleRate < length - 0.01)
                continue;

            // Of several the one whose folders have the same names
            int same = 0;

            for (auto a = lost.getParentDirectory(), b = candidate.getParentDirectory(); a.getFileName().equalsIgnoreCase (b.getFileName()) && a != a.getParentDirectory(); a = a.getParentDirectory(), b = b.getParentDirectory())
                ++same;

            if (same > best)
            {
                best = same;
                replacements[path] = candidate;
            }
        }
    }

    if (! replacements.empty())
        edit ([&] (Song& s)
        {
            s.forEachFile ([&] (juce::File& used)
            {
                if (const auto entry = replacements.find (used.getFullPathName()); entry != replacements.end())
                    used = entry->second;
            });
        });

    return (int) replacements.size();
}

juce::StringArray Session::getMissingFiles() const
{
    juce::StringArray missing;

    auto copy = song;
    copy.forEachFile ([&] (juce::File& used)
    {
        if (! used.existsAsFile())
            missing.addIfNotAlreadyThere (used.getFullPathName());
    });

    return missing;
}
