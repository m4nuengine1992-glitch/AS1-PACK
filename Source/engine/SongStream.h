#pragma once

#include "Mixer.h"
#include "ParallelLoop.h"
#include "Stretcher.h"
#include "Resampler.h"
#include "Sounds.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <set>

/** Opens each audio file once. Belongs to a single thread. */
class SourceCache
{
public:
    SourceCache()   { formats.registerBasicFormats(); }

    struct Source
    {
        std::unique_ptr<juce::AudioFormatReader> reader;
        std::mutex lock;    // tracks that share a file take turns
    };

    /** Null if the file is missing or unreadable. */
    std::shared_ptr<Source> get (const juce::File&);

private:
    juce::AudioFormatManager formats;
    std::map<juce::String, std::weak_ptr<Source>> open;
};

/** A note of the song at its exact place, with repeats and swing worked out. */
struct NoteEvent
{
    juce::int64 start = 0, end = 0; // frames
    int pitch = 0;
    float velocity = 0.0f;
    bool slide = false;             // begins while another one is held

    // The run of slides this one belongs to, first note to here
    juce::int64 runStart = 0;
    int runLowest = 0;

    juce::int64 written = 0;        // where it is in the song, start is where it is heard. The pocket of the track is between them

    bool elsewhere = false;         // drums: goes through another channel, here it only cuts off others of its group

    // One that is heard early, but was to be played from its place on: comes right at the start, just this once.
    bool onlyFirst = false, notFirst = false;
};

/** All notes of a track in playing order. */
std::vector<NoteEvent> collectNotes (const Track&, const BeatMap&, double rate);

/** Plays notes on one of the own instruments, from any place in the song on. Not for the audio thread. */
class NotePlayer
{
public:
    /** late: seconds the notes are heard after their place in the song, the wheels go along. */
    NotePlayer (const PlayableInstrument&, std::vector<NoteEvent>, const WheelCurves& = {}, double late = 0.0);

    /** Frame where the last note has died away. */
    juce::int64 getEnd() const noexcept     { return end; }

    /** Goes to this place. Notes that sound there already are played silently up to it, so the result is the same as having played through. */
    void seek (juce::int64 frame)           { startSeek (frame); while (! continueSeek()) {} }

    /** The same in small portions, because long notes take their time. Nothing else may be called until continueSeek() returns true. */
    void startSeek (juce::int64 frame);
    bool continueSeek();

    /** Goes back to the start of a loop. What still sounds may ring out. */
    void loopTo (juce::int64 frame);

    /** Adds to left/right. from has to follow the last call. */
    void render (juce::int64 from, float* left, float* right, int numFrames);

private:
    struct ActiveVoice
    {
        Voice voice;
        std::vector<std::pair<juce::int64, int>> keys; // held: song frame of the note-off, pitch
    };

    void setNextEvent (juce::int64 frame);
    juce::int64 getEnd (const NoteEvent&) const noexcept;

    const PlayableInstrument& instrument;
    std::vector<NoteEvent> events;
    const WheelCurves wheels;
    const double late;
    const bool usesWheels;
    size_t nextEvent = 0;
    bool looped = false;
    juce::int64 end = 0;
    juce::int64 seekPosition = 0, seekTarget = 0;
    std::vector<ActiveVoice> voices;
};

/** One uninterrupted run through the song, starting at a fixed position.

    The disk thread decodes, resamples and fades every track ahead into its own ring buffer,
    the audio thread hands them to the mixer. Notes for plugin instruments go along as MIDI. A seek or an edit never changes a
    stream: it builds a new one. After an edit, that one shares every track that has stayed the same with the stream before,
    so only what was changed has to be decoded again.

    getPosition() counts output frames and only ever goes up. toSongFrame() turns that into a
    place in the song, which jumps back when a loop is on, and is negative during a count-in.
*/
class SongStream
{
public:
    using Strips = Mixer::Strips;

    /** older: streams that are still there, the newest one last. */
    SongStream (std::shared_ptr<const Song>, const Strips&, SourceCache&, double outputRate,
                juce::int64 startSongFrame, juce::int64 startPosition, juce::int64 streamID, bool continuesPrevious,
                const std::vector<std::unique_ptr<SongStream>>& older = {});
    ~SongStream();

    //==============================================================================
    // Disk thread, which also has to make and delete all streams

    /** Decodes up to one chunk per track. Returns false when there is nothing to do right now. */
    bool fillNextChunk (ParallelLoop&);
    bool isPrimed() const noexcept;

    /** True if every track has audio for the next while. */
    bool hasReserve (double seconds) const noexcept;

    //==============================================================================
    // Audio thread: no locks, no allocation

    /** Moves forward. Whatever was decoded for the skipped time is dropped. */
    void skipTo (juce::int64 frame) noexcept;
    bool canDeliver (int numFrames) const noexcept;

    /** Adds every track to the input of its channel strip, from offset on, with a linear gain ramp.
        Always moves on by numFrames. Returns false if the disk had not delivered in time. */
    bool addTo (int offset, int numFrames, float startGain, float endGain, bool withMidi) noexcept;

    juce::int64 getPosition() const noexcept        { return position.load (std::memory_order_relaxed); }

    //==============================================================================
    // Any thread
    const Strips& getStrips() const noexcept        { return strips; }
    double getRate() const noexcept                 { return rate; }
    const BeatMap& getBeats() const noexcept        { return beats; }
    juce::int64 getID() const noexcept              { return id; }
    juce::int64 toSongFrame (juce::int64 framePosition) const noexcept;
    bool isLooping() const noexcept                 { return looping; }

    /** Frames from here until the loop jumps back. */
    juce::int64 getFramesToLoopEnd (juce::int64 framePosition) const noexcept;

    /** Position where everything has faded out, or a very large number in a loop. */
    juce::int64 getEnd() const noexcept             { return end; }
    bool continuesPrevious() const noexcept         { return continues; }

private:
    static constexpr int chunkSize = 2048;

    struct ClipSource
    {
        std::shared_ptr<SourceCache::Source> source;
        std::shared_ptr<const Resampler> resampler;
        std::shared_ptr<Stretcher> stretcher;   // null if the file plays as it is. Clips cut from the same one share it
        juce::int64 fileStart = 0, start = 0, end = 0, fadeIn = 0, fadeOut = 0;
        float fadeInCurve = 0.0f, fadeOutCurve = 0.0f, gain = 1.0f;
        juce::int64 reversedLength = 0;         // of the file, 0: it runs forwards
        Curve gainCurve {};                     // its times are frames from fileStart on

        /** A stretch of the clip where the file plays as it is, only shifted. In frames from fileStart on. */
        struct Untouched
        {
            juce::int64 start = 0, end = 0, shift = 0;
        };

        std::vector<Untouched> untouched {};    // in order. Only matters with a stretcher
    };

    struct TrackStream;

    /** A track as this stream hears it. */
    struct Reader
    {
        std::shared_ptr<TrackStream> track;
        std::shared_ptr<ChannelStrip> strip;
        float open = -1.0f;     // audio thread: how far it is heard, see ChannelStrip::direct. -1: not known yet
    };

    /** What a thread needs to decode. */
    struct Scratch
    {
        juce::AudioBuffer<float> chunk { 2, chunkSize }, clip { 2, chunkSize }, blend { 2, chunkSize }, source;
    };

    /** Notes for a plugin instrument. */
    struct MidiStream
    {
        std::shared_ptr<ChannelStrip> strip;
        std::vector<NoteEvent> events;
        WheelCurves wheels;
        double late = 0.0;      // seconds
    };

    static constexpr int wheelInterval = 64;    // frames between two positions of a wheel for a plugin

    /** Sees to it that notes heard early are not lost where the playing starts and where the loop does. */
    std::vector<NoteEvent> keepEarlyNotes (std::vector<NoteEvent>) const;

    void addMidi (const MidiStream&, int offset, int numFrames) noexcept;

    /** True if this stream is at the same place in the song as the other one at a position, now and later. */
    bool runsLike (const SongStream&) const;

    /** Takes over what the other stream has of a track, if that is still right. */
    bool shareTrack (size_t index, const SongStream&);
    void addReader (std::shared_ptr<TrackStream>, std::shared_ptr<ChannelStrip>);

    void render (TrackStream&, juce::int64 position, int numFrames, Scratch&) const;
    void renderClips (TrackStream&, juce::int64 songFrame, int offset, int numFrames, Scratch&) const;

    /** Any number of frames from the file, at our rate but not stretched. */
    void decodeForwards (const ClipSource&, juce::int64 fileFrame, float* const* output, int numFrames, Scratch&) const;
    void decode (const ClipSource&, juce::int64 fileFrame, float* const* output, int numFrames, Scratch&) const;

    /** Stretched where it has to be, and the file itself elsewhere. */
    void renderWarped (const ClipSource&, juce::int64 frame, float* const* output, int numFrames, Scratch&) const;

    const std::shared_ptr<const Song> wholeSong;
    const BeatMap& beats;
    const double rate;
    const juce::int64 id;
    const bool continues;
    const Strips strips;
    const juce::int64 startSong, startPosition;
    bool looping = false;
    juce::int64 loopStart = 0, loopEnd = 0;
    juce::int64 end = 0;
    std::atomic<juce::int64> position;                  // written by the audio thread once the stream has been handed over
    std::vector<Reader> tracks;
    std::map<juce::int64, juce::int64> trackEnds;       // song frame where the last sound of each track ends
    std::set<juce::int64> incomplete;                   // tracks with files that could not be read
    std::vector<MidiStream> midiTracks;
    std::vector<Scratch> scratch;                       // one for each thread that decodes

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SongStream)
};
