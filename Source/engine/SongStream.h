#pragma once

#include "Resampler.h"
#include "Song.h"
#include "Sounds.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <map>
#include <memory>

/** The live mixer settings of one track. The message thread writes them, the audio thread reads. */
struct ChannelStrip
{
    std::atomic<float> left { 1.0f }, right { 1.0f };
    std::atomic<int> inputLeft { -1 }, inputRight { -1 };   // -1: not armed / mono
    std::atomic<bool> monitor { false };
    std::array<std::atomic<float>, 2> peaks {};
    std::atomic<float> inputPeak { 0.0f };

    static void raise (std::atomic<float>& peak, float level) noexcept
    {
        if (level > peak.load (std::memory_order_relaxed))
            peak.store (level, std::memory_order_relaxed);
    }
};

/** Opens each audio file once. Belongs to a single thread. */
class SourceCache
{
public:
    SourceCache()   { formats.registerBasicFormats(); }

    /** Null if the file is missing or unreadable. */
    std::shared_ptr<juce::AudioFormatReader> get (const juce::File&);

private:
    juce::AudioFormatManager formats;
    std::map<juce::String, std::weak_ptr<juce::AudioFormatReader>> readers;
};

/** A note of the song at its exact place, with repeats and swing worked out. */
struct NoteEvent
{
    juce::int64 start = 0, end = 0; // frames
    int pitch = 0;
    float velocity = 0.0f;
};

/** All notes of a track in playing order. */
std::vector<NoteEvent> collectNotes (const Track&, double bpm, double rate);

/** One uninterrupted run through the song, starting at a fixed position.

    The disk thread decodes, resamples and fades every track ahead into its own ring buffer,
    the audio thread applies the mixer and adds them up. A seek or an edit never changes a
    stream: it builds a new one.

    getPosition() counts output frames and only ever goes up. toSongFrame() turns that into a
    place in the song, which jumps back when a loop is on, and is negative during a count-in.
*/
class SongStream
{
public:
    using Strips = std::vector<std::shared_ptr<ChannelStrip>>; // one per track, in song order

    SongStream (const Song&, const Strips&, SourceCache&, double outputRate,
                juce::int64 startSongFrame, juce::int64 startPosition, juce::int64 streamID, bool continuesPrevious);
    ~SongStream();

    //==============================================================================
    // Disk thread

    /** Decodes up to one chunk per track. Returns false when there is nothing to do right now. */
    bool fillNextChunk();
    bool isPrimed() const noexcept;

    //==============================================================================
    // Audio thread: no locks, no allocation

    /** Moves forward. Whatever was decoded for the skipped time is dropped. */
    void skipTo (juce::int64 frame) noexcept;
    bool canDeliver (int numFrames) const noexcept;

    /** Adds the mix to left/right with a linear gain ramp and always moves on by numFrames.
        Returns false if the disk had not delivered in time. */
    bool addTo (float* left, float* right, int numFrames, float startGain, float endGain) noexcept;

    juce::int64 getPosition() const noexcept        { return position; }

    //==============================================================================
    // Any thread
    const Strips& getStrips() const noexcept        { return strips; }
    double getRate() const noexcept                 { return rate; }
    juce::int64 getID() const noexcept              { return id; }
    juce::int64 toSongFrame (juce::int64 framePosition) const noexcept;
    bool isLooping() const noexcept                 { return looping; }

    /** Frames from here until the loop jumps back. */
    juce::int64 getFramesToLoopEnd (juce::int64 framePosition) const noexcept;

    /** Position where everything has faded out, or a very large number in a loop. */
    juce::int64 getEnd() const noexcept             { return end; }
    bool continuesPrevious() const noexcept         { return continues; }

private:
    static constexpr int chunkSize = 2048, gainRampFrames = 512;

    struct ClipSource
    {
        std::shared_ptr<juce::AudioFormatReader> reader;
        std::shared_ptr<const Resampler> resampler;
        juce::int64 fileStart = 0, start = 0, end = 0, fadeIn = 0, fadeOut = 0;
    };

    struct TrackStream;

    void render (TrackStream&, juce::int64 position, int numFrames);
    void renderClips (TrackStream&, juce::int64 songFrame, int offset, int numFrames);
    void renderNotes (TrackStream&, juce::int64 songFrame, int offset, int numFrames);
    void decode (const ClipSource&, juce::int64 fileFrame, int numFrames);

    const double rate;
    const juce::int64 id;
    const bool continues;
    const Strips strips;
    const juce::int64 startSong, startPosition;
    bool looping = false;
    juce::int64 loopStart = 0, loopEnd = 0;
    juce::int64 end = 0;
    juce::int64 position;   // audio thread once the stream has been handed over
    std::vector<std::unique_ptr<TrackStream>> tracks;
    juce::AudioBuffer<float> chunk, clipChunk, source;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SongStream)
};
