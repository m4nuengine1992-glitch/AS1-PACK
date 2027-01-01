#include "PlaybackEngine.h"

#include <cmath>

PlaybackEngine::PlaybackEngine (PluginHost::Factory factory)  : juce::Thread ("M4NU disk"), plugins (std::move (factory))
{
    for (auto& frames : mixFrames)
        frames.resize ((size_t) mixFifo.getTotalSize());

    mixer.updateStrips (song, monitoring);
    rebuildMixer();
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
void PlaybackEngine::rebuildMixer()
{
    mixer.rebuild (song, plugins, sampleRate.load());

    // Not busy means the audio thread has let go of the old graph and the plugins only it knew.
    while (audioBusy.load())
        juce::Thread::yield();

    mixer.releaseOldGraph();
    plugins.releaseUnused();
}

void PlaybackEngine::updatePlugins()
{
    if (plugins.updateLatencies())
        rebuildMixer();
}

void PlaybackEngine::retryPlugins()
{
    plugins.retryFailed (song);
    rebuildMixer();
}

void PlaybackEngine::setSong (const Song& newSong)
{
    const bool sameClips = song.hasSameClips (newSong), sameRouting = song.hasSameRouting (newSong);
    song = newSong;
    mixer.updateStrips (song, monitoring);

    if (plugins.update (song) || ! sameRouting)
        rebuildMixer();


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
    std::array<std::shared_ptr<ChannelStrip>, Instrument::numPads> padStrips;

    if (track != nullptr && track->instrument.type == Instrument::Type::drums && ! track->isFrozen())
        for (int pad = 0; pad < Instrument::numPads; ++pad)
            if (const auto* channel = song.findPadChannel (liveTrack, pad))
                padStrips[(size_t) pad] = mixer.getStrips (song)[(size_t) (channel - song.tracks.data())];

    if (track == nullptr || ! track->isInstrument())
    {
        live = nullptr;
    }
    else if (current == nullptr || current->trackID != liveTrack || current->source != track->instrument || current->padStrips != padStrips
              || ! juce::exactlyEqual (current->instrument->rate, sampleRate.load()) || ! juce::exactlyEqual (current->bpm, song.bpm))
    {
        auto next = std::make_unique<LiveSound>();
        next->trackID = liveTrack;
        next->source = track->instrument;
        next->bpm = song.bpm;
        next->instrument = std::make_shared<const PlayableInstrument> (track->instrument, sampleRate.load(), song.bpm);
        next->strip = mixer.getStrips (song)[(size_t) (track - song.tracks.data())];
        next->padStrips = std::move (padStrips);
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
    std::erase_if (previews, [this] (const auto& p) { return p.get() != previewWanted.load() && ! audioBusy.load() && p.get() != previewPlaying.load(); });
    std::erase_if (references, [this] (const auto& r) { return r.get() != reference.load() && ! audioBusy.load(); });
}

//==============================================================================
void PlaybackEngine::setReference (Sample sample)
{
    if (sample == nullptr || sample->getNumChannels() < 2 || sample->getNumSamples() == 0)
    {
        reference = nullptr;
        referenceWanted = false;
    }
    else
    {
        references.push_back (std::make_unique<Sample> (std::move (sample)));
        reference = references.back().get();
    }

    collectLiveSounds();
}

int PlaybackEngine::readMix (juce::AudioBuffer<float>& target)
{
    const auto scope = mixFifo.read (mixFifo.getNumReady());
    const int count = scope.blockSize1 + scope.blockSize2;
    target.setSize (2, juce::jmax (target.getNumSamples(), count), false, false, true);

    for (int channel = 0; channel < 2; ++channel)
    {
        const auto* source = mixFrames[(size_t) channel].data();
        target.copyFrom (channel, 0, source + scope.startIndex1, scope.blockSize1);

        if (scope.blockSize2 > 0)
            target.copyFrom (channel, scope.blockSize1, source + scope.startIndex2, scope.blockSize2);
    }

    return count;
}

void PlaybackEngine::keepMix (const float* left, const float* right, int numFrames) noexcept
{
    // Nobody may be reading. Then the rest is dropped.
    const auto scope = mixFifo.write (juce::jmin (numFrames, mixFifo.getFreeSpace()));
    const float* from[] { left, right };

    for (size_t channel = 0; channel < 2; ++channel)
    {
        std::copy_n (from[channel], scope.blockSize1, mixFrames[channel].data() + scope.startIndex1);
        std::copy_n (from[channel] + scope.blockSize1, scope.blockSize2, mixFrames[channel].data() + scope.startIndex2);
    }
}

void PlaybackEngine::blendReference (bool shouldPlay, float* left, float* right, int numFrames) noexcept
{
    const auto* wanted = reference.load();

    if (std::exchange (referencePlaying, wanted) != wanted)
        referenceLevel = 0.0f;

    const float target = shouldPlay && wanted != nullptr && referenceWanted.load() ? 1.0f : 0.0f;

    if (wanted == nullptr || (target <= 0.0f && referenceLevel <= 0.0f))
    {
        referenceAt = -1;
        return;
    }

    const auto& audio = **wanted;
    const int length = audio.getNumSamples();
    const int start = juce::jlimit (0, length - 1, (int) juce::jmin ((double) length, referenceStart.load() * sampleRate.load()));

    if (referenceLevel <= 0.0f)
        referencePosition = start;

    const float gain = referenceGain.load(), step = 1.0f / (float) fadeFrames;
    const float* in[] { audio.getReadPointer (0), audio.getReadPointer (1) };

    for (int i = 0; i < numFrames; ++i)
    {
        referenceLevel = target > referenceLevel ? juce::jmin (target, referenceLevel + step) : juce::jmax (target, referenceLevel - step);

        if (referencePosition >= length)
            referencePosition = start;

        left[i] += (in[0][referencePosition] * gain - left[i]) * referenceLevel;
        right[i] += (in[1][referencePosition] * gain - right[i]) * referenceLevel;
        ++referencePosition;
    }

    referenceAt = referenceLevel > 0.0f ? referencePosition : -1;
}

void PlaybackEngine::playPreview (Sample sample, float volumeDb)
{
    if (sample == nullptr || sample->getNumChannels() < 2)
    {
        previewWanted = nullptr;
    }
    else
    {
        auto next = std::make_unique<Preview>();
        next->sample = std::move (sample);
        next->gain = juce::Decibels::decibelsToGain (volumeDb);
        previews.push_back (std::move (next));
        previewWanted = previews.back().get();
    }

    collectLiveSounds();
}

void PlaybackEngine::addPreview (float* left, float* right, int numFrames) noexcept
{
    for (int done = 0; done < numFrames;)
    {
        auto* wanted = previewWanted.load();
        auto* current = previewPlaying.load();

        if (current == nullptr)
        {
            if (wanted == nullptr || wanted->position >= wanted->sample->getNumSamples())
                return;

            previewPlaying = current = wanted;
        }

        // The old one fades out before the next one starts.
        const bool fading = current != wanted;
        const int remaining = current->sample->getNumSamples() - current->position;
        const int count = juce::jmin (numFrames - done, remaining, fading ? juce::jmax (1, (int) std::ceil (current->level * fadeFrames)) : remaining);
        const float* in[] { current->sample->getReadPointer (0, current->position), current->sample->getReadPointer (1, current->position) };

        for (int i = 0; i < count; ++i)
        {
            const float gain = current->gain * current->level;
            left[done + i] += in[0][i] * gain;
            right[done + i] += in[1][i] * gain;

            if (fading)
                current->level = juce::jmax (0.0f, current->level - 1.0f / (float) fadeFrames);
        }

        current->position += count;
        done += count;

        if (current->position >= current->sample->getNumSamples() || (fading && current->level <= 0.0f))
        {
            current->position = current->sample->getNumSamples();
            previewPlaying = nullptr;
        }
    }
}

void PlaybackEngine::handleMidi (const juce::MidiMessage& message)
{
    const std::lock_guard lock (liveLock);
    const double now = juce::Time::getMillisecondCounterHiRes();

    const auto post = [&] (const LiveEvent& event)
    {
        const auto scope = liveFifo.write (1);

        if (scope.blockSize1 + scope.blockSize2 > 0)
            liveEvents[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = event;
    };
    const auto send = [&] (int pitch, float velocity)   { post ({ now, pitch, velocity }); };
    const auto moveWheel = [&] (int wheel, float value) { post ({ now, -1, value, wheel }); };
    const auto passOn = [&]
    {
        LiveEvent event { now, -1 };
        event.otherSize = juce::jmin ((int) event.other.size(), message.getRawDataSize());
        std::copy_n (message.getRawData(), event.otherSize, event.other.begin());
        post (event);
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
    else if (message.isPitchWheel())
    {
        const int position = message.getPitchWheelValue() - 8192;
        moveWheel (bendWheel, (float) position / (position < 0 ? 8192.0f : 8191.0f));
    }
    else if (message.isControllerOfType (1))
    {
        moveWheel (modulationWheel, (float) message.getControllerValue() / 127.0f);
    }
    else if (message.isChannelPressure())
    {
        moveWheel (pressureWheel, (float) message.getChannelPressureValue() / 127.0f);
    }
    else if (message.isResetAllControllers())
    {
        for (int wheel = 0; wheel < numWheels; ++wheel)
            moveWheel (wheel, 0.0f);

        passOn();
    }
    else if (message.isController() || message.isAftertouch() || message.isProgramChange())
    {
        passOn();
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
    playing.store (false, std::memory_order_release);
    dropRange();
    readPlayedNotes();
    countInEnd.store (newCountInEnd, std::memory_order_release);
    runPastEnd.store (true, std::memory_order_release);
    capturingNotes.store (true, std::memory_order_release);
    requestJump (startSeconds, true);
    playing.store (true, std::memory_order_release);
}

//==============================================================================

void PlaybackEngine::setMonitoring (bool shouldMonitor)
{
    monitoring = shouldMonitor;
    mixer.updateStrips (song, monitoring);
}

void PlaybackEngine::play()
{
    forgetRange();

    // At the very end, play starts over.
    if (const auto end = getLengthSeconds(); end > 0.0 && (stoppedAtEnd.load() || std::abs (getPositionSeconds() - end) < 1.0e-3))
        seek (0.0);

    playing.store (true, std::memory_order_release);
}

void PlaybackEngine::stop()
{
    playing.store (false, std::memory_order_release);
    forgetRange();
    runPastEnd.store (false, std::memory_order_release);
    capturingNotes.store (false, std::memory_order_release);
    countInEnd.store (-1.0e9, std::memory_order_release);
}

void PlaybackEngine::seek (double seconds)
{
    if (isRecording())
        return;

    dropRange();
    requestJump (seconds, false);
}

void PlaybackEngine::playRange (double from, double to, bool around, double runUp)
{
    if (isRecording() || to <= from)
        return;

    playing.store (false, std::memory_order_release);
    rangeEnd.store (noRangeEnd, std::memory_order_release);
    playedRange = Range { from, to, around && to - from > 0.06 };
    requestJump (juce::jmax (0.0, from - runUp), false);

    if (! playedRange->around)
    {
        rangeID.store (requestedID.load (std::memory_order_relaxed), std::memory_order_release);
        rangeEnd.store ((juce::int64) std::llround (to * sampleRate.load()), std::memory_order_release);
    }

    playing.store (true, std::memory_order_release);
}

void PlaybackEngine::dropRange() noexcept
{
    playedRange.reset();
    rangeEnd = noRangeEnd;
}

void PlaybackEngine::forgetRange()
{
    if (! playedRange)
        return;

    dropRange();
    requestUpdate();
}

int PlaybackEngine::getFramesToRangeEnd() const noexcept
{
    const auto end = rangeEnd.load();

    if (end == noRangeEnd || ! playing.load() || active == nullptr || active->getID() < rangeID.load())
        return std::numeric_limits<int>::max();

    return (int) juce::jlimit ((juce::int64) 0, (juce::int64) std::numeric_limits<int>::max(), end - active->toSongFrame (active->getPosition()));
}

double PlaybackEngine::getPositionSeconds() const noexcept
{
    if (lastRequestWasJump && ! isReady())
        return targetSeconds.load();

    return (double) audioFrame.load() / sampleRate.load();
}

double PlaybackEngine::getHeardSeconds() const noexcept
{
    return isPlaying() ? heardOffset.load() + juce::Time::getMillisecondCounterHiRes() * 0.001 : getPositionSeconds();
}

void PlaybackEngine::prepare (double newRate, int roundTripLatencyFrames, int outputLatencyFrames)
{
    outputLatency = outputLatencyFrames;
    latencyFrames = roundTripLatencyFrames;
    roundTrip = latencyFrames + juce::roundToInt (extraLatency * newRate);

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
    plugins.prepare (newRate);
    rebuildMixer();

    // Streams are rendered for one rate, so the old one is useless now.
    dropRange();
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
    auto strips = mixer.getStrips (song);

    {
        const std::lock_guard lock (requestLock);
        const auto id = requestedID.load() + 1;
        auto played = std::make_shared<Song> (song);

        if (playedRange)
        {
            played->loop = playedRange->around;
            played->punchIn = playedRange->from;
            played->punchOut = playedRange->to;
        }

        request = { std::move (played), std::move (strips), sampleRate.load(), seconds, id, isJump };
        lastRequestWasJump = isJump;

        if (isJump)
        {
            targetSeconds.store (seconds, std::memory_order_release);
            stoppedAtEnd.store (false, std::memory_order_release);
        }

        if (blockOlderStreams)
            firstPlayableID.store (id, std::memory_order_release);

        requestedID.store (id, std::memory_order_release);
    }

    notify();
}

//==============================================================================
void PlaybackEngine::setExtraLatency (double seconds) noexcept
{
    extraLatency = seconds;
    roundTrip = latencyFrames + juce::roundToInt (extraLatency * sampleRate.load());
}

void PlaybackEngine::keepInputs (const std::vector<int>& channels)
{
    if (channels.empty() ? keptInputs == nullptr : keptInputs != nullptr && keptInputs->covers (channels, sampleRate.load()))
        return;

    exchangeKeptInputs (channels.empty() ? nullptr : std::make_unique<InputHistory> (channels, sampleRate.load()));
}

std::unique_ptr<InputHistory> PlaybackEngine::exchangeKeptInputs (std::unique_ptr<InputHistory> next)
{
    history = next.get();

    while (audioBusy.load())
        juce::Thread::yield();

    return std::exchange (keptInputs, std::move (next));
}

juce::Result PlaybackEngine::startRecording (const Song& songWhileRecording, const std::vector<Recording::Input>& inputs,
                                             double startSeconds, double newCountInEnd)
{
    jassert (! isRecording());
    playing.store (false, std::memory_order_release);
    dropRange();

    // The singer hears the song later by what the plugins need.
    const int latency = roundTrip.load() + mixer.getLatency();
    auto next = std::make_unique<Recording> (inputs, sampleRate.load(), latency, requestedID.load() + 1);

    if (next->failed())
        return juce::Result::fail ("Die Aufnahmedatei konnte nicht angelegt werden: " + inputs.front().file.getFullPathName());

    song = songWhileRecording;
    mixer.updateStrips (song, monitoring);
    countInEnd.store (newCountInEnd, std::memory_order_release);
    requestJump (startSeconds, true); // nothing older may play, or the take would start in the wrong place

    keepInputs ({}); // it is all in the take
    currentRecording = std::move (next);
    {
        const std::lock_guard lock (recordingLock);
        recordingToDrain = currentRecording.get();
    }
    recording = currentRecording.get();
    playing.store (true, std::memory_order_release);
    return juce::Result::ok();
}

std::vector<RecordedTake> PlaybackEngine::stopRecording()
{
    playing.store (false, std::memory_order_release);
    countInEnd.store (-1.0e9, std::memory_order_release);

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

void PlaybackEngine::collectTrackPeaks()
{
    trackPeaks.clear();
    std::as_const (song).forEachChannel ([this] (const Track& track)
    {
        if (const auto strip = mixer.findStrip (track.id))
            trackPeaks[track.id] = { strip->peaks[0].exchange (0.0f), strip->peaks[1].exchange (0.0f) };
    });
}

float PlaybackEngine::getTrackPeak (juce::int64 trackID, int channel) const noexcept
{
    const auto peak = trackPeaks.find (trackID);
    return peak != trackPeaks.end() ? peak->second[(size_t) channel] : 0.0f;
}

float PlaybackEngine::readInputPeak (juce::int64 trackID) noexcept
{
    const auto strip = mixer.findStrip (trackID);
    return strip != nullptr ? strip->inputPeak.exchange (0.0f) : 0.0f;
}

std::pair<float, float> PlaybackEngine::getShownLevels (juce::int64 trackID) const noexcept
{
    const auto strip = mixer.findStrip (trackID);
    return strip != nullptr ? std::pair (strip->shownVolume.load(), strip->shownPan.load()) : std::pair (0.0f, 0.0f);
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

            streams.push_back (std::make_unique<SongStream> (next.song, next.strips, sources, next.rate, songFrame, position, next.id, ! next.isJump, streams));

            // It replaces one that is still being primed, but may have taken over some of its tracks.
            if (priming != nullptr)
                drop (priming);

            priming = streams.back().get();
            busy = true;
        }

        // What is heard right now comes first. An edit can wait a little.
        bool urgent = false;

        for (auto& stream : streams)
            if (playing.load() && stream->getID() == adoptedID.load() && ! stream->hasReserve (0.7))
                urgent = stream->fillNextChunk (decoders) || urgent;

        if (urgent)
            continue;

        for (auto& stream : streams)
            busy = stream->fillNextChunk (decoders) || busy;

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
        if (activeLevel > 0.0f && ! incoming->canDeliver (numFrames + (int) (incoming->getRate() * 0.05)))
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

    // Notes that are held go on through an edit, but not through a jump.
    if (! incoming->continuesPrevious() || ! ratesMatch)
        mixer.releaseNotes();

    active = std::exchange (incoming, nullptr);
    activeLevel = 0.0f;
    audioPosition.store (active->getPosition(), std::memory_order_release);
    audioFrame.store (active->toSongFrame (active->getPosition()), std::memory_order_release);
    adoptedID.store (active->getID(), std::memory_order_release);
}

bool PlaybackEngine::render (SongStream& stream, float& level, float target, int numFrames) noexcept
{
    int done = 0;
    bool complete = true;
    const bool withMidi = target > 0.0f;

    if (! juce::exactlyEqual (level, target))
    {
        const int needed = juce::jmax (1, juce::roundToInt (std::abs (target - level) * (float) fadeFrames));
        done = juce::jmin (needed, numFrames);
        const float end = done == needed ? target : level + (target - level) * (float) done / (float) needed;
        complete = stream.addTo (0, done, level, end, withMidi);
        level = end;
    }

    if (level > 0.0f && done < numFrames)
        complete = stream.addTo (done, numFrames - done, level, level, withMidi) && complete;

    return complete;
}

void PlaybackEngine::addClicks (juce::int64 position, float* left, float* right, int numFrames) noexcept
{
    const double rate = sampleRate.load();
    const auto& beats = active->getBeats();
    const auto countInEndFrame = (juce::int64) std::llround (countInEnd.load() * rate);
    const bool always = metronome.load();

    if (! always && position >= countInEndFrame)
        return;

    for (auto k = (juce::int64) std::floor (beats.toBeats ((double) (position - (juce::int64) click.size()) / rate));; ++k)
    {
        const auto start = (juce::int64) std::llround (beats.toSeconds ((double) k) * rate);

        if (start >= position + numFrames)
            break;

        if (! always && start >= countInEndFrame)
            continue;

        const auto& sound = std::abs (beats.getBar ((double) k).start - (double) k) < 1.0e-3 ? accent : click;
        const auto from = juce::jmax (start, position), to = juce::jmin (start + (juce::int64) sound.size(), position + numFrames);

        for (auto frame = from; frame < to; ++frame)
        {
            left[frame - position] += sound[(size_t) (frame - start)];
            right[frame - position] += sound[(size_t) (frame - start)];
        }
    }
}

void PlaybackEngine::playLiveNotes (bool captureNotes, int numFrames) noexcept
{
    auto* sound = live.load();
    const auto scope = liveFifo.read (liveFifo.getNumReady());
    const double now = juce::Time::getMillisecondCounterHiRes(), rate = sampleRate.load();

    scope.forEach ([&] (int index)
    {
        const auto& event = liveEvents[(size_t) index];

        if (captureNotes && (event.pitch >= 0 || event.wheel >= 0))
        {
            // What the player heard when hitting the key left here one output latency earlier.
            const auto late = juce::jlimit (0.0, 200.0, now - event.time) * 0.001 * rate + outputLatency.load() + mixer.getLatency();
            const auto position = active->getPosition() - (juce::int64) late;
            const auto written = playedFifo.write (1);

            if (written.blockSize1 + written.blockSize2 > 0)
                playedNotes[(size_t) (written.blockSize1 > 0 ? written.startIndex1 : written.startIndex2)]
                    = { position, active->toSongFrame (position), event.pitch, event.velocity, event.wheel };
        }

        if (event.wheel >= 0 || event.otherSize > 0)
        {
            if (event.wheel >= 0)
                liveWheels[(size_t) event.wheel] = event.velocity;

            if (sound == nullptr || sound->instrument->type != Instrument::Type::plugin)
                return;

            if (event.wheel >= 0)
                sound->strip->setWheel (event.wheel, event.velocity, 0, false);
            else
                sound->strip->midi.addEvent (event.other.data(), event.otherSize, 0);

            return;
        }

        if (sound != nullptr && sound->instrument->type == Instrument::Type::plugin)
        {
            if (event.pitch < 0)
                sound->strip->midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
            else if (event.velocity > 0.0f)
                sound->strip->midi.addEvent (juce::MidiMessage::noteOn (1, event.pitch, event.velocity), 0);
            else
                sound->strip->midi.addEvent (juce::MidiMessage::noteOff (1, event.pitch), 0);
        }

        if (event.velocity <= 0.0f)
        {
            for (auto& v : liveVoices)
            {
                if (! v.voice.isActive())
                    continue;

                if (event.pitch < 0)
                    v.voice.release();
                else
                    v.voice.letGo (event.pitch);
            }

            return;
        }

        if (sound == nullptr || sound->instrument->type == Instrument::Type::plugin)
            return;

        if (sound->instrument->glides())
        {
            for (auto& v : liveVoices)
            {
                if (v.sound == sound && v.voice.canSlideTo (event.pitch))
                {
                    v.voice.slideTo (event.pitch);
                    return;
                }
            }
        }

        if (const int group = sound->instrument->getGroup (event.pitch); group != 0)
            for (auto& v : liveVoices)
                if (v.sound == sound && v.voice.getGroup() == group)
                    v.voice.choke();

        const int pad = event.pitch - Instrument::firstPadNote;
        auto* strip = juce::isPositiveAndBelow (pad, Instrument::numPads) && sound->padStrips[(size_t) pad] != nullptr ? sound->padStrips[(size_t) pad].get() : sound->strip.get();

        if (! strip->direct.load (std::memory_order_relaxed)) // another pad is on solo
            return;

        // Per-instrument polyphony voice stealing (zero allocation)
        const int maxPerInst = juce::jlimit (1, (int) maxLiveVoices, sound->instrument->maxVoices);
        int soundLive = 0;
        LiveVoice* instReleased = nullptr;
        LiveVoice* instActive = nullptr;
        for (auto& v : liveVoices)
        {
            if (v.sound != sound || ! v.voice.isActive() || v.voice.isChoking())
                continue;
            ++soundLive;
            if (v.voice.isReleased())
            {
                if (instReleased == nullptr || v.voice.getAge() > instReleased->voice.getAge())
                    instReleased = &v;
            }
            else if (instActive == nullptr || v.voice.getAge() > instActive->voice.getAge())
            {
                instActive = &v;
            }
        }
        if (soundLive >= maxPerInst)
        {
            if (auto* victim = instReleased != nullptr ? instReleased : instActive)
                victim->voice.choke();
        }

        LiveVoice* slot = nullptr;
        for (auto& v : liveVoices)
        {
            if (! v.voice.isActive())
            {
                slot = &v;
                break;
            }
        }

        // Global voice pool stealing when all 48 slots are busy
        if (slot == nullptr)
        {
            LiveVoice* bestChoking = nullptr;
            LiveVoice* bestReleased = nullptr;
            LiveVoice* bestActive = nullptr;
            for (auto& v : liveVoices)
            {
                if (v.voice.isChoking())
                {
                    if (bestChoking == nullptr || v.voice.getAge() > bestChoking->voice.getAge())
                        bestChoking = &v;
                }
                else if (v.voice.isReleased())
                {
                    if (bestReleased == nullptr || v.voice.getAge() > bestReleased->voice.getAge())
                        bestReleased = &v;
                }
                else if (bestActive == nullptr || v.voice.getAge() > bestActive->voice.getAge())
                {
                    bestActive = &v;
                }
            }
            slot = bestChoking != nullptr ? bestChoking : (bestReleased != nullptr ? bestReleased : bestActive);
            if (slot != nullptr && slot->sound != nullptr)
                --std::exchange (slot->sound, nullptr)->voices;
        }

        if (slot != nullptr)
        {
            slot->voice.start (*sound->instrument, event.pitch, event.velocity);

            if (slot->voice.isActive())
            {
                slot->sound = sound;
                slot->strip = strip;
                ++sound->voices;
            }
        }
    });

    for (auto& v : liveVoices)
    {
        if (v.sound == nullptr)
            continue;

        v.voice.setWheels (liveWheels[bendWheel], juce::jmax (liveWheels[modulationWheel], liveWheels[pressureWheel]));
        v.voice.render (v.strip->input[0].data(), v.strip->input[1].data(), numFrames);

        if (! v.voice.isActive())
            --std::exchange (v.sound, nullptr)->voices;
    }
}

void PlaybackEngine::process (const float* const* inputs, int numInputs, int inputOffset,
                              float* left, float* right, int numFrames) noexcept
{
    const juce::ScopedNoDenormals noDenormals;
    audioBusy.store (true, std::memory_order_release);

    // Plugins get blocks of a size they were prepared for.
    for (int done = 0; done < numFrames;)
    {
        // A marked range ends on its very last sample, so a block may have to end there too.
        const int framesLeft = getFramesToRangeEnd(), count = juce::jmin (ChannelStrip::blockSize, numFrames - done, framesLeft > 0 ? framesLeft : numFrames);

        if (framesLeft <= 0)
            playing.store (false, std::memory_order_release);

        processBlock (inputs, numInputs, inputOffset + done, left + done, right + done, count);
        done += count;
    }

    audioBusy.store (false, std::memory_order_release);
}

void PlaybackEngine::processBlock (const float* const* inputs, int numInputs, int inputOffset,
                                   float* left, float* right, int numFrames) noexcept
{
    adoptPending (numFrames);

    if (outgoing != nullptr)
    {
        render (*outgoing, outgoingLevel, 0.0f, numFrames);

        if (outgoingLevel <= 0.0f)
            retire (std::exchange (outgoing, nullptr));
    }

    const bool audible = activeRateMatches();
    const bool usable = audible && active->getID() >= firstPlayableID.load();

    if (! audible)
        activeLevel = 0.0f;

    auto* currentTake = recording.load();
    const bool playsNow = usable && playing.load();
    const auto blockStart = usable ? active->getPosition() : 0;
    int clickFrames = 0;

    if (auto* kept = history.load())
    {
        // What arrives now was sung to what left one round trip ago, and that may be before the start of the loop.
        const int late = roundTrip.load() + mixer.getLatency();

        for (int done = 0; done < numFrames;)
        {
            const auto position = blockStart + done - late;
            const int count = playsNow ? (int) juce::jmin ((juce::int64) (numFrames - done), active->getFramesToLoopEnd (position)) : numFrames;
            kept->add (inputs, numInputs, inputOffset + done, count, playsNow, playsNow ? active->toSongFrame (position) : 0);
            done += count;
        }
    }

    if (! playsNow && wasPlaying)
        mixer.releaseNotes();

    wasPlaying = playsNow;

    if (playsNow)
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

        if (! render (*active, activeLevel, 1.0f, frames))
            ++underruns;

        clickFrames = frames;

        if (reachesEnd)
        {
            activeLevel = 0.0f;

            // With a jump on its way, playback carries on in the next stream.
            if (active->getID() == requestedID.load())
            {
                stoppedAtEnd.store (true, std::memory_order_release);
                playing.store (false, std::memory_order_release);
            }
        }
    }
    else if (activeLevel > 0.0f)
    {
        render (*active, activeLevel, 0.0f, numFrames);
    }

    if (usable)
    {
        audioPosition.store (active->getPosition(), std::memory_order_release);
        audioFrame.store (active->toSongFrame (active->getPosition()), std::memory_order_release);
    }

    playLiveNotes (usable && playing.load (std::memory_order_acquire) && capturingNotes.load (std::memory_order_relaxed), numFrames);
    mixer.addInputs (inputs, numInputs, inputOffset, numFrames);

    plugins.playHead.beats = active != nullptr ? &active->getBeats() : nullptr; // right after the start there is nothing yet

    if (usable)
        heardOffset = (double) (active->toSongFrame (blockStart) - outputLatency.load() - mixer.getLatency()) / sampleRate.load() - juce::Time::getMillisecondCounterHiRes() * 0.001;
    plugins.playHead.info.setIsPlaying (playsNow);
    mixer.process (left, right, numFrames, plugins.playHead, [&] (int framesOlder)
    {
        return usable ? active->toSongFrame (blockStart - framesOlder) : 0;
    });

    if (playsNow)
        keepMix (left, right, numFrames);

    // The clicks have to wait for the plugins like everything else.
    const int late = mixer.getLatency();

    for (int done = 0; done < clickFrames;)
    {
        const auto position = blockStart + done - late;
        const int count = (int) juce::jmin ((juce::int64) (clickFrames - done), active->getFramesToLoopEnd (position));
        addClicks (active->toSongFrame (position), left + done, right + done, count);
        done += count;
    }

    blendReference (playsNow && currentTake == nullptr, left, right, numFrames);
    addPreview (left, right, numFrames);
    float* outputs[] { left, right };

    for (size_t channel = 0; channel < 2; ++channel)
    {
        const auto range = juce::FloatVectorOperations::findMinAndMax (outputs[channel], numFrames);
        ChannelStrip::raise (peaks[channel], juce::jmax (-range.getStart(), range.getEnd()));
    }
}
