#include "PlaybackEngine.h"

#include <cmath>

PlaybackEngine::PlaybackEngine()  : juce::Thread ("M4NU disk")
{
    prepare (sampleRate.load());
    requestJump (0.0, true);
    startThread (Priority::high);
}

PlaybackEngine::~PlaybackEngine()
{
    // The audio callback must already be detached here.
    stopThread (5000);
}

//==============================================================================
SongStream::Strips PlaybackEngine::getStripsFor (const Song& s)
{
    SongStream::Strips strips;

    for (const auto& track : s.tracks)
    {
        auto& strip = stripsByTrack[track.id];

        if (strip == nullptr)
            strip = std::make_shared<ChannelStrip>();

        strips.push_back (strip);
    }

    return strips;
}

void PlaybackEngine::updateStrips (const Song& s, const SongStream::Strips& strips, bool monitor)
{
    for (size_t i = 0; i < s.tracks.size(); ++i)
    {
        const auto& track = s.tracks[i];
        const auto gains = s.getTrackGains (track);
        strips[i]->left = gains.first;
        strips[i]->right = gains.second;
        strips[i]->inputRight = track.armed ? track.inputRight : -1;
        strips[i]->inputLeft = track.armed ? track.inputLeft : -1;
        strips[i]->monitor = monitor && track.armed;
    }
}

void PlaybackEngine::setSong (const Song& newSong)
{
    const bool sameClips = song.hasSameClips (newSong);
    song = newSong;
    std::erase_if (stripsByTrack, [this] (const auto& entry) { return song.findTrack (entry.first) == nullptr; });

    updateStrips (song, getStripsFor (song), monitoring);
    gain = juce::Decibels::decibelsToGain (song.masterVolume, Song::silentDb);
    bpm = song.bpm;
    beatsPerBar = song.beatsPerBar;

    if (! sameClips)
        requestUpdate();

    updateLiveSound();
}

//==============================================================================
void PlaybackEngine::setLiveTrack (juce::int64 trackID)
{
    liveTrack = trackID;
    updateLiveSound();
}

void PlaybackEngine::updateLiveSound()
{
    const auto* track = song.findTrack (liveTrack);
    auto* current = live.load();

    if (track == nullptr || ! track->isInstrument())
    {
        live = nullptr;
    }
    else if (current == nullptr || current->trackID != liveTrack || current->source != track->instrument
              || ! juce::exactlyEqual (current->instrument->rate, sampleRate.load()))
    {
        auto next = std::make_unique<LiveSound>();
        next->trackID = liveTrack;
        next->source = track->instrument;
        next->instrument = std::make_shared<const PlayableInstrument> (track->instrument, sampleRate.load());
        next->strip = getStripsFor (song)[(size_t) (track - song.tracks.data())];
        liveSounds.push_back (std::move (next));
        live = liveSounds.back().get();
    }

    collectLiveSounds();
}

void PlaybackEngine::collectLiveSounds()
{
    std::erase_if (liveSounds, [this] (const auto& sound)
    {
        // Not busy means the audio thread has let go of the old pointer, unless a voice still counts.
        return sound.get() != live.load() && ! audioBusy.load() && sound->voices.load() == 0;
    });
}

void PlaybackEngine::handleMidi (const juce::MidiMessage& message)
{
    const std::lock_guard lock (liveLock);
    const double now = juce::Time::getMillisecondCounterHiRes();

    const auto send = [&] (int pitch, float velocity)
    {
        const auto scope = liveFifo.write (1);

        if (scope.blockSize1 + scope.blockSize2 > 0)
            liveEvents[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = { now, pitch, velocity };
    };

    if (message.isNoteOn())
    {
        heldByPedal[(size_t) message.getNoteNumber()] = false;
        send (message.getNoteNumber(), message.getFloatVelocity());
    }
    else if (message.isNoteOff())
    {
        if (pedalDown)
            heldByPedal[(size_t) message.getNoteNumber()] = true;
        else
            send (message.getNoteNumber(), 0.0f);
    }
    else if (message.isSustainPedalOn())
    {
        pedalDown = true;
    }
    else if (message.isSustainPedalOff())
    {
        pedalDown = false;

        for (size_t i = 0; i < heldByPedal.size(); ++i)
            if (std::exchange (heldByPedal[i], false))
                send ((int) i, 0.0f);
    }
    else if (message.isAllNotesOff() || message.isAllSoundOff())
    {
        heldByPedal.fill (false);
        send (-1, 0.0f);
    }
}

std::vector<PlaybackEngine::PlayedNote> PlaybackEngine::readPlayedNotes()
{
    std::vector<PlayedNote> result;
    const auto scope = playedFifo.read (playedFifo.getNumReady());
    scope.forEach ([&] (int index) { result.push_back (playedNotes[(size_t) index]); });
    return result;
}

void PlaybackEngine::startNoteRecording (double startSeconds, double newCountInEnd)
{
    playing = false;
    readPlayedNotes();
    countInEnd = newCountInEnd;
    runPastEnd = true;
    capturingNotes = true;
    requestJump (startSeconds, true);
    playing = true;
}

//==============================================================================

void PlaybackEngine::setMonitoring (bool shouldMonitor)
{
    monitoring = shouldMonitor;
    updateStrips (song, getStripsFor (song), monitoring);
}

void PlaybackEngine::play()
{
    // At the very end, play starts over.
    if (const auto end = getLengthSeconds(); end > 0.0 && (stoppedAtEnd.load() || std::abs (getPositionSeconds() - end) < 1.0e-3))
        seek (0.0);

    playing = true;
}

void PlaybackEngine::stop()
{
    playing = false;
    runPastEnd = false;
    capturingNotes = false;
    countInEnd = -1.0e9;
}

void PlaybackEngine::seek (double seconds)
{
    if (! isRecording())
        requestJump (seconds, false);
}

double PlaybackEngine::getPositionSeconds() const noexcept
{
    if (lastRequestWasJump && ! isReady())
        return targetSeconds.load();

    return (double) audioFrame.load() / sampleRate.load();
}

void PlaybackEngine::prepare (double newRate, int roundTripLatencyFrames, int outputLatencyFrames)
{
    outputLatency = outputLatencyFrames;
    latencyFrames = roundTripLatencyFrames;

    const auto makeClick = [newRate] (std::vector<float>& samples, double frequency, double level)
    {
        samples.resize ((size_t) (newRate * 0.03));

        for (size_t i = 0; i < samples.size(); ++i)
        {
            const double t = (double) i / newRate;
            samples[i] = (float) (level * std::exp (-t * 150.0) * std::sin (juce::MathConstants<double>::twoPi * frequency * t));
        }
    };

    makeClick (click, 1000.0, 0.4);
    makeClick (accent, 1600.0, 0.6);

    if (juce::exactlyEqual (newRate, sampleRate.load()))
        return;

    const auto position = getPositionSeconds();
    sampleRate = newRate;

    // Streams are rendered for one rate, so the old one is useless now.
    requestJump (position, true);
    updateLiveSound();
}

//==============================================================================
void PlaybackEngine::requestJump (double seconds, bool blockOlderStreams)
{
    postRequest (seconds, true, blockOlderStreams);
}

void PlaybackEngine::requestUpdate()
{
    // A jump that has not landed yet must not get lost.
    if (lastRequestWasJump && ! isReady())
        postRequest (targetSeconds.load(), true, false);
    else
        postRequest (0.0, false, false);
}

void PlaybackEngine::postRequest (double seconds, bool isJump, bool blockOlderStreams)
{
    auto strips = getStripsFor (song);

    {
        const std::lock_guard lock (requestLock);
        const auto id = requestedID.load() + 1;
        request = { song, std::move (strips), sampleRate.load(), seconds, id, isJump };
        lastRequestWasJump = isJump;

        if (isJump)
        {
            targetSeconds = seconds;
            stoppedAtEnd = false;
        }

        if (blockOlderStreams)
            firstPlayableID = id;

        requestedID = id;
    }

    notify();
}

//==============================================================================
juce::Result PlaybackEngine::startRecording (const Song& songWhileRecording, const std::vector<Recording::Input>& inputs,
                                             double startSeconds, double newCountInEnd)
{
    jassert (! isRecording());
    playing = false;

    const int latency = latencyFrames + juce::roundToInt (extraLatency * sampleRate.load());
    auto next = std::make_unique<Recording> (inputs, sampleRate.load(), latency, requestedID.load() + 1);

    if (next->failed())
        return juce::Result::fail ("Die Aufnahmedatei konnte nicht angelegt werden: " + inputs.front().file.getFullPathName());

    song = songWhileRecording;
    updateStrips (song, getStripsFor (song), monitoring);
    countInEnd = newCountInEnd;
    requestJump (startSeconds, true); // nothing older may play, or the take would start in the wrong place

    currentRecording = std::move (next);
    {
        const std::lock_guard lock (recordingLock);
        recordingToDrain = currentRecording.get();
    }
    recording = currentRecording.get();
    playing = true;
    return juce::Result::ok();
}

std::vector<RecordedTake> PlaybackEngine::stopRecording()
{
    playing = false;
    countInEnd = -1.0e9;

    if (currentRecording == nullptr)
        return {};

    recording = nullptr;

    while (audioBusy.load())
        juce::Thread::yield();

    {
        const std::lock_guard lock (recordingLock);
        recordingToDrain = nullptr;
    }

    auto takes = currentRecording->finish();
    currentRecording.reset();
    return takes;
}

float PlaybackEngine::readTrackPeak (juce::int64 trackID, int channel) noexcept
{
    const auto it = stripsByTrack.find (trackID);
    return it != stripsByTrack.end() ? it->second->peaks[(size_t) channel].exchange (0.0f) : 0.0f;
}

float PlaybackEngine::readInputPeak (juce::int64 trackID) noexcept
{
    const auto it = stripsByTrack.find (trackID);
    return it != stripsByTrack.end() ? it->second->inputPeak.exchange (0.0f) : 0.0f;
}

//==============================================================================
void PlaybackEngine::drop (SongStream* stream)
{
    std::erase_if (streams, [stream] (const auto& s) { return s.get() == stream; });
}

bool PlaybackEngine::collectRetired()
{
    bool any = false;

    for (auto& slot : retired)
    {
        if (auto* old = slot.exchange (nullptr))
        {
            drop (old);
            any = true;
        }
    }

    return any;
}

void PlaybackEngine::run()
{
    SongStream* priming = nullptr;
    juce::int64 lastID = 0;

    while (! threadShouldExit())
    {
        bool busy = collectRetired();

        {
            const std::lock_guard lock (recordingLock);
            busy = (recordingToDrain != nullptr && recordingToDrain->drain()) || busy;
        }

        if (requestedID.load() != lastID)
        {
            Request next;
            {
                const std::lock_guard lock (requestLock);
                next = request;
            }

            lastID = next.id;

            // A newer request replaces one that is still being primed.
            if (priming != nullptr)
                drop (std::exchange (priming, nullptr));

            // An edit carries on from where the song is right now. It starts slightly in the
            // past by the time it is ready, and the audio thread skips to the exact frame.
            juce::int64 position = 0, songFrame = 0;

            if (next.isJump)
            {
                position = songFrame = (juce::int64) std::llround (next.seconds * next.rate);
            }
            else
            {
                // A pair from the same stream: read again if the audio thread changed streams in between.
                juce::int64 playingID = 0;

                do
                {
                    playingID = adoptedID.load();
                    position = audioPosition.load();
                }
                while (playingID != adoptedID.load());

                for (const auto& stream : streams)
                    if (stream->getID() == playingID)
                        songFrame = stream->toSongFrame (position);
            }

            streams.push_back (std::make_unique<SongStream> (next.song, next.strips, sources, next.rate, songFrame, position, next.id, ! next.isJump));
            priming = streams.back().get();
            busy = true;
        }

        for (auto& stream : streams)
            busy = stream->fillNextChunk() || busy;

        if (priming != nullptr && priming->isPrimed())
        {
            // If the audio thread never picked up the previous one, it is ours again.
            if (auto* unused = pending.exchange (std::exchange (priming, nullptr)))
                drop (unused);

            busy = true;
        }

        if (! busy)
            wait (5);
    }
}

//==============================================================================
void PlaybackEngine::retire (SongStream* stream) noexcept
{
    for (auto& slot : retired)
    {
        SongStream* expected = nullptr;

        if (slot.compare_exchange_strong (expected, stream))
            return;
    }

    jassertfalse; // adoptPending() makes sure there is always room
}

bool PlaybackEngine::allRetiredCollected() const noexcept
{
    for (auto& slot : retired)
        if (slot.load() != nullptr)
            return false;

    return true;
}

bool PlaybackEngine::activeRateMatches() const noexcept
{
    return active != nullptr && juce::exactlyEqual (active->getRate(), sampleRate.load());
}

void PlaybackEngine::adoptPending (int numFrames) noexcept
{
    // At most three streams can be retired per round (incoming, active, outgoing), so with
    // all slots empty at the start none can get lost.
    if (allRetiredCollected())
    {
        if (auto* next = pending.exchange (nullptr))
        {
            if (incoming != nullptr)
                retire (incoming);

            incoming = next;
        }
    }

    if (incoming == nullptr || outgoing != nullptr)
        return;

    const bool ratesMatch = activeRateMatches();

    if (incoming->continuesPrevious() && ratesMatch)
    {
        incoming->skipTo (active->getPosition());

        // Better the old version for a few more blocks than a hole.
        if (activeLevel > 0.0f && ! incoming->canDeliver (numFrames))
            return;
    }

    if (active != nullptr && ratesMatch && activeLevel > 0.0f)
    {
        outgoing = active;
        outgoingLevel = activeLevel;
    }
    else if (active != nullptr)
    {
        retire (active);
    }

    active = std::exchange (incoming, nullptr);
    activeLevel = 0.0f;
    audioPosition = active->getPosition();
    audioFrame = active->toSongFrame (active->getPosition());
    adoptedID = active->getID();
}

bool PlaybackEngine::render (SongStream& stream, float& level, float target,
                             float* left, float* right, int numFrames) noexcept
{
    int done = 0;
    bool complete = true;

    if (! juce::exactlyEqual (level, target))
    {
        const int needed = juce::jmax (1, juce::roundToInt (std::abs (target - level) * (float) fadeFrames));
        done = juce::jmin (needed, numFrames);
        const float end = done == needed ? target : level + (target - level) * (float) done / (float) needed;
        complete = stream.addTo (left, right, done, level, end);
        level = end;
    }

    if (level > 0.0f && done < numFrames)
        complete = stream.addTo (left + done, right + done, numFrames - done, level, level) && complete;

    return complete;
}

void PlaybackEngine::addClicks (juce::int64 position, float* left, float* right, int numFrames) noexcept
{
    const double rate = sampleRate.load(), beat = 60.0 / bpm.load() * rate;
    const auto countInEndFrame = (juce::int64) std::llround (countInEnd.load() * rate);
    const bool always = metronome.load();
    const int bar = beatsPerBar.load();

    if (! always && position >= countInEndFrame)
        return;

    for (auto k = (juce::int64) std::floor ((double) (position - (juce::int64) click.size()) / beat);; ++k)
    {
        const auto start = (juce::int64) std::llround ((double) k * beat);

        if (start >= position + numFrames)
            break;

        if (! always && start >= countInEndFrame)
            continue;

        const auto& sound = ((k % bar) + bar) % bar == 0 ? accent : click;
        const auto from = juce::jmax (start, position), to = juce::jmin (start + (juce::int64) sound.size(), position + numFrames);

        for (auto frame = from; frame < to; ++frame)
        {
            left[frame - position] += sound[(size_t) (frame - start)];
            right[frame - position] += sound[(size_t) (frame - start)];
        }
    }
}

void PlaybackEngine::playLiveNotes (bool captureNotes, float* left, float* right, int numFrames) noexcept
{
    auto* sound = live.load();
    const auto scope = liveFifo.read (liveFifo.getNumReady());
    const double now = juce::Time::getMillisecondCounterHiRes(), rate = sampleRate.load();

    scope.forEach ([&] (int index)
    {
        const auto& event = liveEvents[(size_t) index];

        if (captureNotes && event.pitch >= 0)
        {
            // What the player heard when hitting the key left here one output latency earlier.
            const auto late = juce::jlimit (0.0, 200.0, now - event.time) * 0.001 * rate + outputLatency.load();
            const auto position = active->getPosition() - (juce::int64) late;
            const auto written = playedFifo.write (1);

            if (written.blockSize1 + written.blockSize2 > 0)
                playedNotes[(size_t) (written.blockSize1 > 0 ? written.startIndex1 : written.startIndex2)]
                    = { position, active->toSongFrame (position), event.pitch, event.velocity };
        }

        if (event.velocity <= 0.0f)
        {
            for (auto& v : liveVoices)
                if (v.voice.isActive() && (event.pitch < 0 || v.voice.getPitch() == event.pitch))
                    v.voice.release();

            return;
        }

        if (sound == nullptr)
            return;

        if (const int group = sound->instrument->getGroup (event.pitch); group != 0)
            for (auto& v : liveVoices)
                if (v.sound == sound && v.voice.getGroup() == group)
                    v.voice.choke();

        for (auto& v : liveVoices)
        {
            if (v.voice.isActive())
                continue;

            v.voice.start (*sound->instrument, event.pitch, event.velocity);

            if (v.voice.isActive())
            {
                v.sound = sound;
                ++sound->voices;
            }

            break;
        }
    });

    for (int done = 0; done < numFrames;)
    {
        const int count = juce::jmin (liveBlock, numFrames - done);

        for (auto& v : liveVoices)
        {
            if (v.sound == nullptr)
                continue;

            float* scratch[] { liveScratch[0].data(), liveScratch[1].data() };
            juce::FloatVectorOperations::clear (scratch[0], count);
            juce::FloatVectorOperations::clear (scratch[1], count);
            v.voice.render (scratch[0], scratch[1], count);

            const float gains[] { v.sound->strip->left.load(), v.sound->strip->right.load() };
            float* outputs[] { left + done, right + done };

            for (size_t side = 0; side < 2; ++side)
            {
                juce::FloatVectorOperations::addWithMultiply (outputs[side], scratch[side], gains[side], count);
                const auto range = juce::FloatVectorOperations::findMinAndMax (scratch[side], count);
                ChannelStrip::raise (v.sound->strip->peaks[side], juce::jmax (-range.getStart(), range.getEnd()) * gains[side]);
            }

            if (! v.voice.isActive())
                --std::exchange (v.sound, nullptr)->voices;
        }

        done += count;
    }
}

void PlaybackEngine::handleInputs (const float* const* inputs, int numInputs, int offset,
                                   float* left, float* right, int numFrames) noexcept
{
    if (active == nullptr)
        return;

    for (const auto& strip : active->getStrips())
    {
        const auto channel = [&] (int index) -> const float*
        {
            return index >= 0 && index < numInputs && inputs[index] != nullptr ? inputs[index] + offset : nullptr;
        };

        const float* inLeft = channel (strip->inputLeft.load());
        const float* inRight = channel (strip->inputRight.load());

        if (inLeft == nullptr)
            continue;

        if (inRight == nullptr)
            inRight = inLeft;

        for (const float* in : { inLeft, inRight })
        {
            const auto range = juce::FloatVectorOperations::findMinAndMax (in, numFrames);
            ChannelStrip::raise (strip->inputPeak, juce::jmax (-range.getStart(), range.getEnd()));
        }

        if (strip->monitor.load())
        {
            juce::FloatVectorOperations::addWithMultiply (left, inLeft, strip->left.load(), numFrames);
            juce::FloatVectorOperations::addWithMultiply (right, inRight, strip->right.load(), numFrames);
        }
    }
}

void PlaybackEngine::process (const float* const* inputs, int numInputs, int inputOffset,
                              float* left, float* right, int numFrames) noexcept
{
    const juce::ScopedNoDenormals noDenormals;

    juce::FloatVectorOperations::clear (left, numFrames);
    juce::FloatVectorOperations::clear (right, numFrames);

    if (numFrames <= 0)
        return;

    audioBusy = true;
    adoptPending (numFrames);

    if (outgoing != nullptr)
    {
        render (*outgoing, outgoingLevel, 0.0f, left, right, numFrames);

        if (outgoingLevel <= 0.0f)
            retire (std::exchange (outgoing, nullptr));
    }

    const bool audible = activeRateMatches();
    const bool usable = audible && active->getID() >= firstPlayableID.load();

    if (! audible)
        activeLevel = 0.0f;

    auto* currentTake = recording.load();

    if (usable && playing.load())
    {
        const auto position = active->getPosition();
        const auto end = active->getEnd();
        const bool reachesEnd = currentTake == nullptr && ! runPastEnd.load() && end > 0 && position < end && position + numFrames >= end;
        const int frames = reachesEnd ? (int) (end - position) : numFrames;

        // Coming in mid-song needs a short fade, but the first hit of a beat must stay untouched.
        if (activeLevel <= 0.0f && active->toSongFrame (position) <= 0 && outgoing == nullptr)
            activeLevel = 1.0f;

        if (currentTake != nullptr && active->getID() >= currentTake->getFirstStreamID())
            currentTake->capture (inputs, numInputs, inputOffset, numFrames, position);

        if (! render (*active, activeLevel, 1.0f, left, right, frames))
            ++underruns;

        for (int done = 0; done < frames;)
        {
            const int count = (int) juce::jmin ((juce::int64) (frames - done), active->getFramesToLoopEnd (position + done));
            addClicks (active->toSongFrame (position + done), left + done, right + done, count);
            done += count;
        }

        if (reachesEnd)
        {
            activeLevel = 0.0f;

            // With a jump on its way, playback carries on in the next stream.
            if (active->getID() == requestedID.load())
            {
                stoppedAtEnd = true;
                playing = false;
            }
        }
    }
    else if (activeLevel > 0.0f)
    {
        render (*active, activeLevel, 0.0f, left, right, numFrames);
    }

    if (usable)
    {
        audioPosition = active->getPosition();
        audioFrame = active->toSongFrame (active->getPosition());
    }

    playLiveNotes (usable && playing.load() && capturingNotes.load(), left, right, numFrames);
    handleInputs (inputs, numInputs, inputOffset, left, right, numFrames);

    const float target = gain.load();
    float* outputs[] { left, right };

    for (size_t channel = 0; channel < 2; ++channel)
    {
        if (! juce::exactlyEqual (masterGain, target))
        {
            for (int i = 0; i < numFrames; ++i)
                outputs[channel][i] *= masterGain + (target - masterGain) * (float) (i + 1) / (float) numFrames;
        }
        else if (! juce::exactlyEqual (target, 1.0f))
        {
            juce::FloatVectorOperations::multiply (outputs[channel], target, numFrames);
        }

        const auto range = juce::FloatVectorOperations::findMinAndMax (outputs[channel], numFrames);
        ChannelStrip::raise (peaks[channel], juce::jmax (-range.getStart(), range.getEnd()));
    }

    masterGain = target;
    audioBusy = false;
}
