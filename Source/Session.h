#pragma once

#include "engine/VocalParts.h"
#include "engine/KeptSong.h"
#include "engine/PlaybackEngine.h"

#include <juce_events/juce_events.h>

/** The open project: the song, its undo history, its file on disk and the recording in progress.
    Message thread only. Sends a change message whenever something visible changed. */
class Session  : public juce::ChangeBroadcaster
{
public:
    /** Audio of projects that were never saved goes into scratchFolder. */
    /** What a new project begins with. */
    enum class Start
    {
        empty,
        beat,       // a track for a finished beat and one for the voice
        vocals      // a dry voice first, then the bars bend to it. Drums, bass and synth wait for that
    };

    Session (PlaybackEngine&, const juce::File& scratchFolder, Start = Start::beat);

    const Song& getSong() const noexcept            { return song; }

    //==============================================================================
    /** Every change goes through here. Changes in a row with the same key (for example one
        fader movement) become a single undo step. An empty key never merges. */
    void edit (const std::function<void (Song&)>&, const juce::String& mergeKey = {});

    /** Ends the current run of merged changes. */
    void finishGesture()                            { lastMergeKey.clear(); }

    /** Linked parts follow a gesture once it is over, not while it goes on. Call regularly when no mouse button is down. */
    void updateLinks();

    /** Called when parts do not follow the others any more, because their length was changed. */
    std::function<void (const juce::String& sectionNames)> onUnlinked;

    bool canUndo() const noexcept                   { return ! past.empty(); }
    bool canRedo() const noexcept                   { return ! future.empty(); }
    void undo();
    void redo();

    /** Switches to one of the mixes of the song, plugins included. */
    void useMix (int index);
    void copyMixTo (int index);

    /** One change, as it is shown in the list. */
    struct HistoryStep
    {
        juce::String text;
        juce::Time time;
    };

    /** The oldest one first, with those that were undone at the end. */
    std::vector<HistoryStep> getHistory() const;

    /** How many of them count at the moment. */
    size_t getHistoryPosition() const noexcept      { return past.size(); }

    /** Undoes or redoes until so many count. */
    void goToHistory (size_t position);

    //==============================================================================
    /** Listens to the beat on a track, gives the song its tempo and puts its first beat on the grid. The sound stays as it is.
        Returns the tempo, 0 if there is none to be found. */
    double takeTempoFrom (juce::int64 trackID);

    /** Puts an audio file on a track (trackID 0: a new one). */
    juce::Result importAudio (const juce::File&, juce::int64 trackID, double startSeconds);

    /** Makes the loudest moment of each clip reach a level, without touching the file. */
    void normalise (const std::set<juce::int64>& clipIDs, float peakDb = -1.0f);

    /** Cuts the pauses out of recordings, everything else keeps its place. ids become the clips that are left. Returns how many
        pauses there were. See VocalParts. The first time with a file takes a moment. */
    int removePauses (std::set<juce::int64>& ids, double shortest, juce::Range<double> within = VocalParts::everywhere);

    /** Sets the level of the breaths in recordings, 0 is as recorded. Returns how many there are, and how many it changed. */
    std::pair<int, int> setBreathLevel (const std::set<juce::int64>& ids, float decibels, juce::Range<double> within = VocalParts::everywhere);

    /** Makes one clip out of several on the same track, for every track that has at least two of them. Audio is written into
        a new file with everything that belongs to the clips. The old files stay. ids become the new clips. */
    juce::Result glue (std::set<juce::int64>& clipIDs);

    /** Puts new files in the place of recordings, in every clip and take, as one step. For the results of EditRenderer.
        False if none of the old files is in use any more. */
    bool replaceRecordings (const std::vector<std::pair<juce::File, juce::File>>& oldAndNew);

    /** Where recordings and everything made from them go. */
    juce::File getAudioFolder() const;

    //==============================================================================
    /** Records on all armed tracks, replacing what is there. With punch on, only between the
        punch points. Otherwise from startSeconds, with a count-in of one bar if wanted.
        If only instrument tracks are armed, the notes played live are recorded instead, on
        preferredTrack if that is one of them. Then the loop keeps running. */
    juce::Result startRecording (double startSeconds, bool countIn, juce::int64 preferredTrack = 0);

    /** Records again from where it went wrong: keeps what there is of the take, goes back to the bar of the slip and further by
        runUpBars, plays that and records from the last pause before it. During the run-up it goes back one more bar each time.
        If nothing is playing, it goes in at the playhead. */
    juce::Result punchAgain (int runUpBars);

    /** The quietest moment on a track (0: the armed ones) nearest to a time, so that no word gets cut. */
    double findPause (double around, double within, juce::int64 trackID = 0) const;

    /** Ends the recording and puts the takes on their tracks. The result carries warnings. */
    juce::Result stopRecording();

    /** A take of a recording that was cut off by a crash, or could be. */
    struct RunningTake
    {
        juce::File file;
        int trackIndex = 0;                 // ids are not the same after loading
        juce::String trackName;
        double fileStart = 0.0;             // on the timeline
        double from = 0.0, to = 0.0;        // the range that was to be recorded
        bool loops = false;
    };

    /** What is being recorded right now. The files are readable up to the last few seconds at any time. */
    std::vector<RunningTake> getRunningTakes() const;

    /** Puts takes like these on their tracks, as one step. Those that are there already or have no sound are left out. Returns how many were. */
    int addTakes (const std::vector<RunningTake>&);

    /** Call regularly: remembers the inputs of the armed tracks, for keepLastInput(). */
    void updateInputHistory();

    /** Turns what came in before into takes on the armed tracks. What was sung while the song played goes to the place where
        it was sung, with one take per pass. Without that, all of it goes to the playhead. */
    juce::Result keepLastInput();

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

    /** Validates channel types, master output, internal routing and hardware input indices. */
    void validateRouting (int availableHardwareInputs = -1);

    void newProject (Start = Start::empty);
    juce::Result open (const juce::File&);

    /** Copies all audio the project uses into a folder next to the file, so the project can
        be moved or uploaded as a whole. Originals stay where they are. */
    juce::Result save (const juce::File&);

    const juce::File& getFile() const noexcept      { return file; }
    bool hasUnsavedChanges() const noexcept         { return dirty; }

    /** For changes inside a plugin, which are not part of the undo history. */
    void markAsChanged();

    /** A copy with everything the plugins are set to right now, to be written somewhere. */
    Song getSongWithPlugins() const;

    /** Writes everything into one file without touching the project or its audio. */
    bool writeBackup (const juce::File&) const;

    /** The same for a copy from getSongWithPlugins(), on any thread. project is the file it belongs to. */
    static bool writeBackup (const Song&, const juce::File& project, const juce::File& backup);

    /** Brings a backup back, as unsaved changes of the project it came from. */
    juce::Result openBackup (const juce::File&);

    //==============================================================================
    /** A state of the project that was put aside, in a folder next to it. Its audio is that of the project. */
    struct Version
    {
        juce::File file;
        juce::String name;
        juce::Time time;
    };

    /** The newest one first. */
    std::vector<Version> getVersions() const;

    /** The project needs a file already. It does not get saved itself. */
    juce::Result keepVersion (const juce::String& name);

    /** Goes back to a version and keeps what is open now as another one. Or opens it without a file, as something new. */
    juce::Result openVersion (const juce::File&, bool asNewProject);

    /** Tracks, sounds, plugins and mixer for new projects, with the samples they need. Clips, notes and automation only if wanted. */
    juce::Result saveTemplate (const juce::File&, bool withContent) const;
    juce::Result newFromTemplate (const juce::File&);

    /** The instrument and the plugins of a track or the master, to be used elsewhere. */
    juce::Result savePreset (const juce::File&, juce::int64 trackID) const;

    /** Puts a preset on a track. 0: on a new one, trackID becomes its id. */
    juce::Result loadPreset (const juce::File&, juce::int64& trackID);

    /** Moves a template or preset to the recycle bin. Samples the open project uses stay. */
    bool removeStored (const juce::File&) const;

    /** What a name looks like as a file. Empty if nothing is left of it. */
    static juce::String toFileName (const juce::String& name);
    static juce::String getVersionExtension()       { return ".m4nustand"; }
    static juce::String getTemplateExtension()      { return ".m4nuvorlage"; }
    static juce::String getPresetExtension()        { return ".m4nuspur"; }

    juce::StringArray getMissingFiles() const;

    /** Looks for them by name in a folder and everything below. Only takes what is long enough. Returns how many it has found, one undo step. */
    int findMissingFiles (const juce::File& folder);

    /** Goes up with every change. */
    juce::uint32 getChangeCount() const noexcept    { return changeCount; }

    static juce::String getExtension()              { return ".m4nu"; }

private:
    void replaceSong (Song, bool resetHistory);
    juce::StringArray thawChanged (const Song& before);
    juce::StringArray followLinks();
    void addPlayedNotes (bool finishHeldNotes);

    /** Takes the wheels out of what was played. until is where the recording stands. Returns what they did, as lines from one time to another. */
    struct WheelTake
    {
        int wheel = 0;
        double until = 0.0;
        std::vector<Curve::Point> points;
    };

    std::vector<WheelTake> takeWheels (bool isOver);
    static void writeWheel (Curve&, const WheelTake&);
    void thawArmedTracks();

    /** A take with everything a clip needs, still without a place. */
    Clip makeTakeClip (const juce::File&, double fileStart, double fileLength) const;

    /** The clips of a recording from one time to another, one for each pass of a loop. */
    std::vector<Clip> makePasses (const juce::File&, double fileStart, double fileLength, double from, double to, bool loops, double rate) const;

    /** For a new take of a track, next to those in others. */
    juce::File makeTakeFile (const Track&, const juce::String& stamp, const std::vector<juce::File>& others) const;

    /** From recordFrom to recordTo. */
    juce::Result recordAudio (double playFrom, double countInEnd);
    static juce::File getAudioFolderFor (const juce::File& projectFile);
    juce::File getVersionFolder() const;
    juce::Result writeVersion (const juce::String& name, juce::File& kept);

    /** Copies what lies elsewhere into the folder and lets the song use the copies. */
    static juce::Result collectAudio (Song&, const juce::File& folder);
    static juce::Result writeWithAudio (Song, const juce::File&);

    PlaybackEngine& engine;
    const juce::File scratchFolder;
    const VocalParts& getVocalParts (const juce::File&);

    mutable juce::AudioFormatManager formats;
    std::map<juce::String, VocalParts> vocalParts;      // by file. Recordings never change
    Song song;

    /** The other side of a change: what was there before for the past, what came of it for the future (the next one last). */
    struct Stored
    {
        KeptSong song;
        HistoryStep step;       // the text of the newest one in the past is still open, since more may be merged into it
    };

    /** Gives the plugins the settings of the mix that is in use now, after keeping those of the last one. Settings are no part
        of the undo history, so this has to follow every way there is from one mix to another. Returns what was changed. */
    std::set<juce::int64> followMix (const Song& before);

    /** Takes the settings for the other mixes out of a song from a file. */
    void takeMixStates();

    std::map<juce::int64, PluginHost::States> mixStates;    // by the id of the mix
    juce::int64 mixInUse = 0;

    void stepBack();
    void stepForward();

    std::vector<Stored> past, future;
    std::unique_ptr<Song> beforeLinks;      // what linked parts were like when they last agreed. Null: they do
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
