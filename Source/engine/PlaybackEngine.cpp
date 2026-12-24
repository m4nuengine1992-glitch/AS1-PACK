#include "PlaybackEngine.h"

PlaybackEngine::PlaybackEngine()  : juce::Thread ("M4NU disk")
{
    formats.registerBasicFormats();
    streams.reserve (8);
    startThread (Priority::high);
}

PlaybackEngine::~PlaybackEngine()
{
    // The audio callback must already be detached here.
    stopThread (5000);
}

//==============================================================================
juce::Result PlaybackEngine::load (const juce::File& file)
{
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr)
        return juce::Result::fail (juce::String::fromUTF8 ("Diese Datei kann ich nicht lesen: ") + file.getFileName());

    if (reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0 || reader->numChannels == 0)
        return juce::Result::fail (juce::String::fromUTF8 ("In dieser Datei ist kein Ton: ") + file.getFileName());

    stop();
    currentFile = file;
    lengthSeconds = (double) reader->lengthInSamples / reader->sampleRate;
    requestStream (0.0, true);
    return juce::Result::ok();
}

void PlaybackEngine::play()
{
    if (! isLoaded())
        return;

    // At the very end, play starts over.
    if (getPositionSeconds() >= getLengthSeconds() - 1.0e-3)
        seek (0.0);

    playing = true;
}

void PlaybackEngine::stop()
{
    playing = false;
}

void PlaybackEngine::seek (double seconds)
{
    if (isLoaded())
        requestStream (juce::jlimit (0.0, getLengthSeconds(), seconds), false);
}

double PlaybackEngine::getPositionSeconds() const noexcept
{
    return juce::jmin (getLengthSeconds(), isReady() ? audioSeconds.load() : targetSeconds.load());
}

void PlaybackEngine::prepare (double newRate)
{
    if (juce::exactlyEqual (newRate, sampleRate.load()))
        return;

    const auto position = getPositionSeconds();
    sampleRate = newRate;

    // Streams are rendered for one rate, so the old one is useless now.
    if (isLoaded())
        requestStream (position, true);
}

void PlaybackEngine::requestStream (double seconds, bool isNewFile)
{
    {
        const std::lock_guard lock (requestLock);
        const auto id = requestedID.load() + 1;
        request = { currentFile, sampleRate.load(), seconds, id };
        targetSeconds = seconds;

        if (isNewFile)
            firstIDOfFile = id;

        requestedID = id;
    }

    notify();
}

//==============================================================================
bool PlaybackEngine::collectRetired()
{
    if (auto* old = retired.exchange (nullptr))
    {
        std::erase_if (streams, [old] (const auto& s) { return s.get() == old; });
        return true;
    }

    return false;
}

void PlaybackEngine::run()
{
    PlaybackStream* priming = nullptr;
    juce::int64 lastID = 0;

    while (! threadShouldExit())
    {
        bool busy = collectRetired();

        Request next;
        {
            const std::lock_guard lock (requestLock);
            next = request;
        }

        if (next.id != lastID)
        {
            lastID = next.id;

            // A newer request replaces one that is still being primed.
            if (priming != nullptr)
                std::erase_if (streams, [priming] (const auto& s) { return s.get() == priming; });

            priming = nullptr;

            if (std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (next.file) })
            {
                streams.push_back (std::make_unique<PlaybackStream> (std::move (reader), next.rate, next.seconds, next.id));
                priming = streams.back().get();
            }

            busy = true;
        }

        for (auto& stream : streams)
            busy = stream->fillNextChunk() || busy;

        if (priming != nullptr && priming->isPrimed())
        {
            // If the audio thread never picked up the previous one, it is ours again.
            if (auto* unused = pending.exchange (std::exchange (priming, nullptr)))
                std::erase_if (streams, [unused] (const auto& s) { return s.get() == unused; });

            busy = true;
        }

        if (! busy)
            wait (5);
    }
}

//==============================================================================
void PlaybackEngine::adoptPending (bool ratesMatch) noexcept
{
    // Only swap when both slots for the old stream are free, so nothing can get lost.
    if (outgoing != nullptr || retired.load() != nullptr)
        return;

    auto* next = pending.exchange (nullptr);

    if (next == nullptr)
        return;

    if (active != nullptr && ratesMatch && activeLevel > 0.0f)
    {
        outgoing = active;
        outgoingLevel = activeLevel;
    }
    else if (active != nullptr)
    {
        retired = active;
    }

    active = next;
    activeLevel = 0.0f;
    audioSeconds = next->getPositionSeconds();
    adoptedID = next->getID();
}

int PlaybackEngine::render (PlaybackStream& stream, float& level, float target,
                            float* left, float* right, int numFrames) noexcept
{
    int done = 0;

    if (! juce::exactlyEqual (level, target))
    {
        const int needed = juce::jmax (1, juce::roundToInt (std::abs (target - level) * (float) fadeFrames));
        const int frames = juce::jmin (needed, numFrames);
        const float end = frames == needed ? target : level + (target - level) * (float) frames / (float) needed;

        done = stream.addTo (left, right, frames, level, end);
        level = end;

        if (done < frames)
            return done;
    }

    if (level > 0.0f && done < numFrames)
        done += stream.addTo (left + done, right + done, numFrames - done, level, level);

    return done;
}

void PlaybackEngine::process (float* left, float* right, int numFrames) noexcept
{
    const juce::ScopedNoDenormals noDenormals;

    juce::FloatVectorOperations::clear (left, numFrames);
    juce::FloatVectorOperations::clear (right, numFrames);

    if (numFrames <= 0)
        return;

    const auto rateMatches = [this] { return active != nullptr && juce::exactlyEqual (active->getRate(), sampleRate.load()); };

    adoptPending (rateMatches());

    if (outgoing != nullptr)
    {
        const int done = render (*outgoing, outgoingLevel, 0.0f, left, right, numFrames);

        if (outgoingLevel <= 0.0f || done == 0)
            retired = std::exchange (outgoing, nullptr);
    }

    const bool audible = rateMatches();
    const bool usable = audible && active->getID() >= firstIDOfFile.load();

    if (! audible)
        activeLevel = 0.0f;

    if (usable && playing.load())
    {
        // Coming in mid-file needs a short fade, but the first hit of a beat must stay untouched.
        if (activeLevel <= 0.0f && active->getPosition() == 0 && outgoing == nullptr)
            activeLevel = 1.0f;

        const int done = render (*active, activeLevel, 1.0f, left, right, numFrames);

        if (active->hasFinished())
        {
            activeLevel = 0.0f;

            // With a seek on its way, playback carries on in the next stream.
            if (active->getID() == requestedID.load())
                playing = false;
        }
        else if (done < numFrames)
        {
            ++underruns;
        }
    }
    else if (activeLevel > 0.0f)
    {
        render (*active, activeLevel, 0.0f, left, right, numFrames);
    }

    if (usable)
        audioSeconds = active->getPositionSeconds();

    const float currentGain = gain.load();
    float* outputs[] { left, right };

    for (size_t channel = 0; channel < 2; ++channel)
    {
        if (! juce::exactlyEqual (currentGain, 1.0f))
            juce::FloatVectorOperations::multiply (outputs[channel], currentGain, numFrames);

        const auto range = juce::FloatVectorOperations::findMinAndMax (outputs[channel], numFrames);
        const float level = juce::jmax (-range.getStart(), range.getEnd());

        if (level > peaks[channel].load())
            peaks[channel] = level;
    }
}
