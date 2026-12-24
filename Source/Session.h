#pragma once

#include "engine/PlaybackEngine.h"

#include <juce_events/juce_events.h>

/** The open project: the song, its undo history, its file on disk and the recording in progress.
    Message thread only. Sends a change message whenever something visible changed. */
class Session  : public juce::ChangeBroadcaster
{
public:
    /** Audio of projects that were never saved goes into scratchFolder. */
    Session (PlaybackEngine&, const juce::File& scratchFolder);

    const Song& getSong() const noexcept            { return song; }

    //==============================================================================
    /** Every change goes through here. Changes in a row with the same key (for example one
        fader movement) become a single undo step. An empty key never merges. */
    void edit (const std::function<void (Song&)>&, const juce::String& mergeKey = {});

    /** Ends the current run of merged changes. */
    void finishGesture()                            { lastMergeKey.clear(); }

    bool canUndo() const noexcept                   { return ! past.empty(); }
    bool canRedo() const noexcept                   { return ! future.empty(); }
    void undo();
    void redo();

    //==============================================================================
    /** Puts an audio file on a track (trackID 0: a new one). */
    juce::Result importAudio (const juce::File&, juce::int64 trackID, double startSeconds);

    /** Makes the loudest moment of each clip reach a level, without touching the file. */
    void normalise (const std::set<juce::int64>& clipIDs, float peakDb = -1.0f);

    /** Makes one clip out of several on the same track, for every track that has at least two of them. Audio is written into
        a new file with everything that belongs to the clips. The old files stay. ids become the new clips. */
    juce::Result glue (std::set<juce::int64>& clipIDs);

    /** Changes a recording. The result is a new file that takes the old one's place in every clip and take, the old one stays.
        change returns false if there was nothing to do. It must not change the length. */
    juce::Result repair (const juce::File&, const std::function<bool (juce::AudioBuffer<float>&, double rate)>& change);

    //==============================================================================
    /** Records on all armed tracks, replacing what is there. With punch on, only between the
        punch points. Otherwise from startSeconds, with a count-in of one bar if wanted.
        If only instrument tracks are armed, the notes played live are recorded instead, on
        preferredTrack if that is one of them. Then the loop keeps running. */
    juce::Result startRecording (double startSeconds, bool countIn, juce::int64 preferredTrack = 0);

    /** Ends the recording and puts the takes on their tracks. The result carries warnings. */
    juce::Result stopRecording();

    /** Audio or notes. */
    bool isRecording() const noexcept               { return engine.isRecording() || noteTrack != 0; }

    /** True if this track is getting something right now. */
    bool isRecordingTo (const Track& track) const noexcept
    {
        return noteTrack != 0 ? track.id == noteTrack : engine.isRecording() && track.armed && ! track.isInstrument();
    }

    /** Call regularly: with a loop, played notes join the pattern at the end of each pass. */
    void updateRecording();

    /** Grid in beats for played notes, 0: as played. */
    void setRecordGrid (double beats) noexcept      { recordGrid = beats; }
    double getRecordStart() const noexcept          { return recordFrom; }
    double getRecordEnd() const noexcept            { return recordTo; }

    //==============================================================================
    /** What a new project begins with. */
    enum class Start
    {
        beat,
        vocals      // a dry voice first, then the bars bend to it. Drums, bass and synth wait for that
    };

    /** With its plugins as they are right now. Returns the new track. */
    juce::int64 duplicateTrack (juce::int64 trackID);

    /** Lets files made by exportTrack() play instead of the tracks. Their plugins are unloaded until something about the
        track changes or it is thawed. */
    juce::Result freeze (const std::map<juce::int64, juce::File>&);
    void thaw (const std::set<juce::int64>& trackIDs);

    /** Where the sound of a track may be written. */
    juce::Result makeFreezeFile (const Track&, juce::File&) const;

    /** Called when a change to a frozen track has thawed it. */
    std::function<void (const juce::String& trackName)> onThawed;

    void newProject (Start = Start::beat);
    juce::Result open (const juce::File&);

    /** Copies all audio the project uses into a folder next to the file, so the project can
        be moved or uploaded as a whole. Originals stay where they are. */
    juce::Result save (const juce::File&);

    const juce::File& getFile() const noexcept      { return file; }
    bool hasUnsavedChanges() const noexcept         { return dirty; }

    /** For changes inside a plugin, which are not part of the undo history. */
    void markAsChanged();

    /** Writes everything into one file without touching the project or its audio. */
    bool writeBackup (const juce::File&) const;

    /** Brings a backup back, as unsaved changes of the project it came from. */
    juce::Result openBackup (const juce::File&);

    juce::StringArray getMissingFiles() const;

    /** Goes up with every change. */
    juce::uint32 getChangeCount() const noexcept    { return changeCount; }

    static juce::String getExtension()              { return ".m4nu"; }

private:
    void replaceSong (Song, bool resetHistory);
    void addPlayedNotes (bool finishHeldNotes);
    juce::File getAudioFolder() const;
    juce::File getAudioFolderFor (const juce::File& projectFile) const;

    PlaybackEngine& engine;
    const juce::File scratchFolder;
    juce::AudioFormatManager formats;
    Song song;
    std::vector<Song> past, future;
    juce::String lastMergeKey;
    juce::File file;
    bool dirty = false;
    double recordFrom = 0.0, recordTo = 0.0;
    bool recordsLoop = false;               // every pass becomes a take

    juce::uint32 changeCount = 0;

    // Recording notes
    juce::int64 noteTrack = 0;
    double recordGrid = 0.25, lastPosition = 0.0;
    std::vector<PlaybackEngine::PlayedNote> played;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Session)
};
