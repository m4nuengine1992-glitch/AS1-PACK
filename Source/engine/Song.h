#pragma once

#include "BeatMap.h"
#include "Controllers.h"
#include "InstrumentRack.h"
#include "Notes.h"

#include <functional>
#include <set>

/** A line of automation. Times are seconds. Volumes are in dB, plugin values go from 0 to 1. */
struct Curve
{
    struct Point
    {
        double time = 0.0;
        float value = 0.0f;

        bool operator== (const Point&) const = default;
    };

    std::vector<Point> points;      // in order

    bool isEmpty() const noexcept   { return points.empty(); }

    /** Straight lines between the points, flat before the first and after the last. */
    float getValue (double time, float fallback) const noexcept;

    /** Returns the index of the new point. */
    size_t add (Point);

    bool operator== (const Curve&) const = default;
};

/** A piece of an audio file on a track. All times are seconds on the timeline.

    fileStart is where the first sample of the file would sit. Trimming and splitting never
    touch it, so both halves of a cut stay on exactly the same samples. A stretched file counts as
    a longer or shorter one, so only what reads the file has to know.
*/
struct Clip
{
    juce::int64 id = 0;
    juce::File file;
    double fileStart = 0.0, fileLength = 0.0;
    double start = 0.0, end = 0.0;
    double fadeIn = 0.0, fadeOut = 0.0;
    float fadeInCurve = 0.0f, fadeOutCurve = 0.0f;              // see getFadeGain()
    bool autoFadeIn = false, autoFadeOut = false;               // comes from an overlap and goes with it
    double stretch = 1.0;           // seconds on the timeline for each second of the file
    float pitch = 0.0f;             // semitones
    bool followsTempo = false;
    float gain = 0.0f;              // dB, on top of the fades and before the track
    Curve gainCurve;                // dB on top of that. Its times are seconds in the file, so it sticks to the sound
    bool muted = false;
    bool reversed = false;          // the whole file runs backwards
    bool inverted = false;          // polarity

    /** A moment of the file that was moved. Both in seconds of the file, place is where it would be if nothing had been moved. */
    struct WarpPoint
    {
        double file = 0.0, place = 0.0;
        bool isEnd = false;         // of a word. Comes with the others, so the word keeps its length

        bool operator== (const WarpPoint&) const = default;
    };

    std::vector<WarpPoint> warp;    // in order. Between them the sound gives way, the ends of the file always stay
    static constexpr double minWarp = 0.25, maxWarp = 4.0;      // how much a piece may be squeezed or drawn out

    static constexpr float lowestLineGain = -60.0f, highestLineGain = 12.0f;    // for gainCurve. At the bottom it is silent
    static constexpr float minGain = -36.0f, maxGain = 36.0f;
    static constexpr double minStretch = 0.25, maxStretch = 4.0;

    double getLength() const noexcept       { return end - start; }
    double toFileTime (double time) const noexcept          { return fromPlace (toPlace (time)); }
    double toTime (double fileTime) const noexcept
    {
        const double place = getPlace (fileTime) * stretch;
        return reversed ? fileStart + fileLength - place : fileStart + place;
    }

    /** Where a moment of the file would be without stretching, and the other way round. */
    double getPlace (double fileTime) const noexcept;
    double fromPlace (double place) const noexcept;
    double toPlace (double time) const noexcept             { return (reversed ? fileStart + fileLength - time : time - fileStart) / stretch; }

    /** The length of the file as it is, in seconds. */
    double getFileLength() const noexcept                   { return fileLength / stretch; }

    /** Moves one moment of the file, as far as its neighbours let it. Returns the index of its point. */
    size_t setWarpPoint (double fileTime, double place);

    /** What gain and line make of the sound at a time on the timeline, as a factor. */
    float getGainAt (double time) const noexcept;

    /** Makes a piece louder or softer, with steep ends. Returns the number of the first of the two points on top. */
    size_t addGainStep (double fromFileTime, double toFileTime);

    /** Makes all that plays between two times on the timeline louder or softer, on top of what the line does already. */
    void changeGain (double from, double to, float decibels, double slope = 0.005);

    /** Plays the same piece the other way round, in the same place. */
    void reverse() noexcept;

    static constexpr float equalPower = 0.5f;

    /** How loud it is on the way from silence (0) to full level (1). Curve 0 is a straight line, 1 comes up fast, -1 late.
        Two different sounds keep their loudness with equalPower on both sides. */
    static float getFadeGain (float proportion, float curve) noexcept;

    /** Sets a fade that belongs to nobody but this clip. */
    void setFadeIn (double length) noexcept     { fadeIn = length; fadeInCurve = 0.0f; autoFadeIn = false; }
    void setFadeOut (double length) noexcept    { fadeOut = length; fadeOutCurve = 0.0f; autoFadeOut = false; }

    /** Makes everything longer, keeping one moment in place. Never beyond the limits. */
    void stretchBy (double factor, double fixedTime) noexcept;

    /** True if both take their sound from the same recording at the same place. */
    bool hasSameSource (const Clip&) const noexcept;

    /** True if there is nothing to hear where one goes over into the other. */
    bool soundsLike (const Clip&) const noexcept;
    void moveBy (double seconds) noexcept   { fileStart += seconds; start += seconds; end += seconds; }

    /** Keeps the edges inside the file and the fades inside the clip. */
    void constrain() noexcept;

    bool operator== (const Clip&) const = default;
};

/** Puts a clip where move sends its moments, and lets its sound keep up. breaks are the times where the speed of move changes. */
void retime (Clip&, const std::function<double (double)>& move, const std::vector<double>& breaks);

/** A lane of recordings, kept whole whatever happens to the clips that play. They never overlap and lie where they were sung. */
struct Take
{
    juce::String name;
    std::vector<Clip> clips;

    /** The recording this clip plays, if it plays it at the place where it was sung. */
    const Clip* findSource (const Clip&) const noexcept;
    bool isPlayedBy (const std::vector<Clip>&) const noexcept;

    bool operator== (const Take&) const = default;
};

/** A plugin on a track. The running plugin itself lives in the PluginHost. */
struct Insert
{
    struct Parameter
    {
        juce::String key, name;
        Curve curve;

        bool operator== (const Parameter&) const = default;
    };

    juce::int64 id = 0;
    juce::String plugin;            // "m4nu:..." for the ones on board, otherwise a juce::PluginDescription as XML
    juce::String name;
    bool bypass = false;
    juce::MemoryBlock state;        // as last loaded or saved
    juce::int64 sidechain = 0;      // the track it listens to, before that one's fader. 0: none
    std::vector<Parameter> automation;

    /** A knob of a MIDI controller that turns one of its parameters. */
    struct Control
    {
        juce::String key;
        ControlSource source;
        ControlMode mode = ControlMode::absolute;

        bool operator== (const Control&) const = default;
    };

    std::vector<Control> controls;

    bool operator== (const Insert&) const = default;
};

/** A copy of a track's signal for an effect track. */
struct Send
{
    juce::int64 target = 0;
    float level = -12.0f;           // dB
    Curve automation;
    bool preFader = false;          // before volume and pan. Mute and solo count for both

    bool operator== (const Send&) const = default;
};

/** What the wheels of a keyboard do over time. Times are seconds in the song. */
enum Wheel { bendWheel, modulationWheel, pressureWheel, numWheels };

/** Bend goes from -1 to 1, the others from 0 to 1. Without points they are at rest. */
using WheelCurves = std::array<Curve, numWheels>;

/** Says which curve is meant. */
struct CurveID
{
    enum class Kind { none, volume, pan, send, parameter, wheel };      // wheel: target is the Wheel

    Kind kind = Kind::none;
    juce::int64 target = 0;         // the effect track of a send, the insert of a parameter, or a Wheel
    juce::String parameter;

    bool operator== (const CurveID&) const = default;
};

/** A part of the song with a name, like a verse. In beats. */
struct Section
{
    juce::int64 id = 0;
    juce::String name;
    double start = 0.0, end = 0.0;
    int link = 0;                   // parts with the same number share what is on the tracks. 0: stands alone

    bool operator== (const Section&) const = default;
};

/** What is sung from a place on, usually one bar. In beats. */
struct LyricLine
{
    double beat = 0.0;
    juce::String text;

    bool operator== (const LyricLine&) const = default;
};

struct Track
{
    /** Tracks feed the master or a group, groups the master. Effect tracks get their signal from sends.
        Pads: a channel for some of the pads of a drum track, which it feeds. */
    enum class Role { track, group, effect, master, pads };

    /** Explicit functional context of a track in the DAW workflow. */
    enum class Kind { audio, instrument, midi, drum };

    juce::int64 id = 0;
    Role role = Role::track;
    Kind kind = Kind::audio;
    juce::int64 instrumentInstanceId = 0;   // Assigned instance in Song::instrumentRack (0: none/legacy)
    int midiChannel = 0;                    // 0: All/Omni, 1..16: MIDI channel
    juce::String name;
    float volume = 0.0f;    // dB, -60 and below is silent
    float pan = 0.0f;       // -1 left, 0 centre, 1 right
    bool mute = false, solo = false, armed = false;
    int inputLeft = 0, inputRight = -1; // -1: mono input
    int colour = 0;                     // 0: none, then one of Colours::tracks
    int height = 0;                     // of its lane in the song view. 0: as usual for its kind
    bool folded = false;                // groups and drum tracks with pad channels: what is in them is out of sight
    std::vector<Clip> clips;            // audio tracks
    std::vector<Take> takes;            // what the clips can be put together from, oldest first
    Instrument instrument;
    std::vector<NoteClip> noteClips;    // instrument tracks
    WheelCurves wheels;                 // instrument tracks

    static constexpr int numVariants = 4;
    std::array<Variant, numVariants> variants; // A to D, see Song::useVariant()

    static constexpr double maxPocket = 50.0;
    float pocket = 0.0f;                // ms everything is heard late, or early if negative. Clips and notes stay where they are
    std::array<float, 4> drumPocket {}; // on top of that for kicks, snares, hats and the rest

    /** The same in seconds, for one note. */
    double getPocket (int pitch) const;

    int pads = 0;                       // role pads: which ones, one bit for each
    juce::int64 output = 0;             // the group this track feeds, 0: the master. Role pads: the drum track
    std::vector<Insert> inserts;        // with a plugin instrument, the first one is the instrument
    std::vector<Send> sends;
    Curve volumeCurve, panCurve;

    juce::File frozen;                  // the sound up to the fader, plays instead of the clips, notes and plugins
    double frozenLength = 0.0;

    bool isFrozen() const noexcept      { return frozen != juce::File(); }

    /** True if everything that went into the frozen sound is still the same. */
    bool soundsLike (const Track&) const noexcept;
    void thaw()                         { frozen = juce::File(); frozenLength = 0.0; }

    /** True if its clips, notes and sounds are the same, without plugins and mixer. */
    bool isPlayedLike (const Track&) const noexcept;

    /** True if there is something for the wheels to do. */
    bool hasWheels() const noexcept         { return instrument.type == Instrument::Type::sampler || instrument.type == Instrument::Type::synth || instrument.type == Instrument::Type::plugin; }

    bool isBus() const noexcept             { return role != Role::track; }
    bool playsPlugin() const noexcept       { return instrument.type == Instrument::Type::plugin; }
    Insert* findInsert (juce::int64 insertID) noexcept;

    /** To this place in the chain, counted without it. The plugin that is the instrument stays in front. False: nothing changed. */
    bool moveInsert (juce::int64 insertID, int place);
    Send* findSend (juce::int64 target) noexcept;

    /** Null if there is no such curve (yet). */
    const Curve* findCurve (const CurveID&) const noexcept;

    /** Creates the entry if needed. Null if the send or insert is gone. parameterName is for a new entry. */
    Curve* getCurve (const CurveID&, const juce::String& parameterName = {});

    bool isInstrument() const noexcept      { return instrument.type != Instrument::Type::none; }
    bool isEmptyInstrument() const noexcept { return instrument.type == Instrument::Type::empty; }

    /** Effective track context (compatible with legacy projects that did not store Kind). */
    Kind getKind() const noexcept
    {
        if (role != Role::track)
            return Kind::audio;

        if (kind == Kind::midi)
            return Kind::midi;

        if (kind == Kind::drum || instrument.type == Instrument::Type::drums
            || (instrument.type == Instrument::Type::plugin && ! inserts.empty() && inserts.front().plugin == "m4nu:drumpad"))
            return Kind::drum;

        if (kind == Kind::instrument || instrument.type != Instrument::Type::none)
            return Kind::instrument;

        return Kind::audio;
    }

    bool isAudioTrack() const noexcept      { return role == Role::track && getKind() == Kind::audio; }
    bool isMidiTrack() const noexcept       { return role == Role::track && getKind() == Kind::midi; }
    bool isDrumTrack() const noexcept       { return role == Role::track && getKind() == Kind::drum; }
    bool acceptsMidi() const noexcept       { return role == Role::track && getKind() != Kind::audio; }
    bool acceptsAudioClips() const noexcept { return isAudioTrack(); }

    /** Removes everything in a time range, cutting clips that reach into it. */
    void eraseRange (double from, double to, juce::int64& nextID);

    /** Keeps a recording, below everything else that was sung there. Returns its number in takes. */
    size_t addTake (Clip, juce::int64& nextID);

    /** Lets a take play in a time range instead of what was there. */
    void useTake (size_t index, double from, double to, juce::int64& nextID);

    /** Blends clips into each other where one runs into the next. Only looks at pairs with one of these clips,
        and at the fades of earlier overlaps that are gone. */
    void updateCrossfades (const std::set<juce::int64>& ids);

    /** Puts one of several passes through a loop into place, and keeps all of them. What played there before is kept too. */
    void addRecording (const std::vector<Clip>& passes, size_t passToPlay, juce::int64& nextID);

    bool operator== (const Track&) const = default;
};

/** One of several mixes of the same song. Automation, tracks and the order of plugins are the same in all of them. */
struct Mix
{
    struct Channel
    {
        struct SendLevel
        {
            juce::int64 target = 0;
            float level = 0.0f;
            bool preFader = false;

            bool operator== (const SendLevel&) const = default;
        };

        struct InsertState
        {
            juce::int64 insertID = 0;
            bool bypass = false;
            juce::MemoryBlock state;    // only in files. The session keeps them while the project is open

            bool operator== (const InsertState&) const = default;
        };

        juce::int64 trackID = 0;
        float volume = 0.0f, pan = 0.0f;
        bool mute = false;
        std::vector<SendLevel> sends;
        std::vector<InsertState> inserts;

        bool operator== (const Channel&) const = default;
    };

    bool used = false;
    juce::int64 id = 0;                 // new whenever another mix gets copied over it
    std::vector<Channel> channels;      // empty for the one in use

    bool operator== (const Mix&) const = default;
};

/** The whole project as plain data. Copying it is how undo works. */
/** A place in a recording that somebody wants to find again. It belongs to the sound, so it is wherever a clip plays that moment. */
struct Marker
{
    juce::File file;
    double time = 0.0;              // seconds in the file
    juce::String name;

    bool operator== (const Marker&) const = default;
};

struct Song : BeatMap // the tempo and its changes
{
    static constexpr float silentDb = -60.0f;
    static constexpr double shortFade = 0.005;
    static constexpr juce::int64 masterID = -1;

    Song();

    std::vector<Track> tracks;              // groups and effect tracks too
    std::vector<InstrumentInstance> instrumentRack; // central sound-generator instances
    Track master;                           // only its mixer side is used
    int scaleRoot = 0, scale = 0;           // what the piano roll holds notes to, see NoteTools::getScales()
    std::vector<Section> sections;          // in order, without overlaps
    std::vector<LyricLine> lyrics;          // in order, none is empty
    std::vector<Marker> markers;            // in order for each file
    bool punch = false, loop = false;
    bool autoCrossfade = true;              // where audio clips overlap
    double punchIn = 0.0, punchOut = 0.0;   // the marked range, used by punch and loop
    juce::File reference;                   // a finished song to compare the mix with. Never part of an export, stays where it is on the disk
    double referenceStart = 0.0;            // seconds in the file it plays from
    bool referenceMatched = true;           // as loud as the mix
    static constexpr int numMixes = 4;      // A to D
    std::array<Mix, numMixes> mixes;
    int mix = 0;                            // the one in use. Its values are those on the tracks
    juce::int64 nextID = 1;

    /** Switches to another mix. An unused one begins as a copy of what is there. */
    void useMix (int index);

    /** Overwrites another one with what is there. */
    void copyMixTo (int index);
    void clearMix (int index);

    Track& addTrack (const juce::String& name, Track::Role = Track::Role::track);

    /** Also undoes everything that leads to it. */
    void removeTrack (juce::int64 trackID);

    /** With everything on it, right below. A group takes copies of its tracks along. Returns the new one. */
    juce::int64 duplicateTrack (juce::int64 trackID);

    /** Leaves only what a new song can start with: tracks, sounds, plugins, mixer, tempo and the names of the parts. */
    void removeContent();

    /** A song with one track that has nothing but the instrument, the plugins and the mixer settings of this one. */
    Song makePreset (juce::int64 trackID) const;

    /** False if it is an instrument and there is audio on the track. */
    bool canTakePreset (juce::int64 trackID, const Song& preset) const noexcept;

    /** Gives a track the instrument and the plugins of a preset. The fader stays. Effects alone go behind the instrument that is there. */
    void applyPreset (juce::int64 trackID, const Song& preset);

    /** In front of another one (0: to the end) and into a group (0: none). A group takes its tracks along. */
    void moveTrack (juce::int64 trackID, juce::int64 beforeID, juce::int64 groupID);

    /** Where a dragged track would go. */
    struct TrackPlace
    {
        juce::int64 before = 0, group = 0;      // for moveTrack
        juce::int64 above = 0;                  // the track in sight it would come below, 0: none
        bool moves = false;                     // false: everything stays as it is
    };

    /** For a track that is held over the upper or lower half of another one (0: below all of them).
        Next to its old place both halves lead past the other one, so that a short way is enough. */
    TrackPlace getPlaceAt (juce::int64 trackID, juce::int64 overID, bool lowerHalf) const;

    /** One place up (-1) or down (1), among its neighbours in the group or outside. */
    void stepTrack (juce::int64 trackID, int direction);

    /** Puts the tracks of every group right below it. */
    void gatherGroups();

    /** Ready to record, or not any more. Only this track is then, unless there should be several. */
    void toggleArmed (juce::int64 trackID, bool several);

    /** What an insert listens to. */
    struct Sidechain
    {
        juce::int64 insert = 0, source = 0, target = 0; // plugin, track it hears, track it is on
    };

    /** All side chains that can work. One that would go round in a circle is left out. */
    std::vector<Sidechain> getSidechains() const;

    /** True if plugins on the target may listen to the source. */
    bool canListen (juce::int64 target, juce::int64 source) const;

    /** Every track that goes into the sound of this one, before its fader. Not the track itself. */
    std::set<juce::int64> getSources (juce::int64 trackID) const;

    /** True if a track sounds the same in both songs, before its fader. */
    bool playsLike (const Song&, juce::int64 trackID) const;

    /** In a group or on a drum track that is folded up. */
    bool isFolded (const Track&) const noexcept;

    /** In this group, or a pad channel of this drum track or of one in the group. */
    bool liesIn (const Track&, juce::int64 folderID) const noexcept;

    /** The channel a pad of a drum track goes through, null: it has none of its own. */
    const Track* findPadChannel (juce::int64 drumID, int pad) const noexcept;

    /** Lets pads (one bit for each) go through a new channel. Returns its id, 0 if that is no drum track. */
    juce::int64 addPadChannel (juce::int64 drumID, int pads, const juce::String& name);

    /** Moves a pad to another channel of its drum track, 0: back to the track itself. Channels without pads disappear. */
    void routePad (juce::int64 drumID, int pad, juce::int64 channelID);
    void removePadChannels (juce::int64 drumID);

    /** Removes the channels of tracks that are no drums any more. */
    void removeLostChannels();

    /** Pad channels: true if neither its own mute nor a solo on the same drum track silences it. For a drum track:
        the same for the pads without a channel. */
    bool isHeardInKit (const Track&) const noexcept;

    Track* findTrack (juce::int64 trackID) noexcept;     // masterID works too
    const Track* findTrack (juce::int64 trackID) const noexcept;
    Clip* findClip (juce::int64 clipID, Track** owner = nullptr) noexcept;

    /** For a clip and the takes it comes from. 0: everything. */
    void setFollowsTempo (juce::int64 clipID, bool follows);
    bool allClipsFollowTempo() const noexcept;

    /** Cuts a clip in two. Returns the id of the right half, or 0 if the time is outside. */
    juce::int64 splitClip (juce::int64 clipID, double time);
    void removeClip (juce::int64 clipID);   // audio or notes

    //==============================================================================
    // Work on a marked range of an audio track. Every new edge gets a short fade, files are never touched.

    /** Takes the range out and closes the gap. What hangs together with it moves up, what comes after a pause stays in its bar. */
    void closeRange (juce::int64 trackID, double from, double to);

    /** Makes room. Later clips only move if they are in the way. */
    void insertSilence (juce::int64 trackID, double time, double length);

    /** Silences the range but keeps it there. If all of it is silent already, it comes back. */
    void muteRange (juce::int64 trackID, double from, double to);

    /** Leaves only the range of the clips that reach into it. All others stay. */
    void trimToRange (juce::int64 trackID, double from, double to);

    /** A fade that goes over the range. For fading out, nothing of the clip is changed behind it. */
    void fadeRange (juce::int64 trackID, double from, double to, bool fadesIn);
    void changeGain (juce::int64 trackID, double from, double to, float decibels);

    //==============================================================================
    void addMarker (const Marker&);

    /** Where markers are on the timeline: seconds and the index of the marker, in order. */
    std::vector<std::pair<double, size_t>> findMarkers (const Track&) const;

    /** Splits the clips of a track at all markers between two times. Returns how many cuts there were. */
    int splitAtMarkers (juce::int64 trackID, double from, double to);

    /** If all of these are muted they come back, otherwise all go silent. */
    void toggleMute (const std::set<juce::int64>& ids);

    /** Makes one pattern out of several on a track, without repetitions. Returns its id, or 0 if there are less than two. */
    juce::int64 glueNoteClips (juce::int64 trackID, const std::set<juce::int64>& ids);

    /** Lets clips play one of the patterns of their track, from 1. An unused one begins as a copy of what is there. */
    void useVariant (const std::set<juce::int64>& clipIDs, int number);

    /** Everything that plays the second one then sounds like the first. */
    void copyVariant (juce::int64 trackID, int from, int to);

    /** The clips keep their notes, but changes stay with them. */
    void freeVariant (const std::set<juce::int64>& clipIDs);
    void clearVariant (juce::int64 trackID, int number);
    void removeVariant (juce::int64 trackID, int number);

    /** After an edit: a change in one clip goes to all that play the same pattern. */
    void followVariants (const Song& before);

    NoteClip* findNoteClip (juce::int64 clipID, Track** owner = nullptr) noexcept;

    /** Makes a pattern so many beats long. What is in it is repeated to fill it, or the new part stays empty.
        A clip that plays it once grows along, up to the next one. */
    void setPatternLength (juce::int64 clipID, double beats, bool repeat);

    /** Other sound, same notes. A plugin that played them goes, and the one given comes first in the chain.
        The track is renamed if its name was that of the old sound. */
    void replaceInstrument (juce::int64 trackID, Instrument, const juce::String& name, const Insert* plugin = nullptr);

    //==============================================================================
    // Central Instrument Rack management

    /** Registers a new sound-generator instance in the Instrument Rack and returns it. */
    InstrumentInstance& addInstrumentInstance (const juce::String& name, Instrument,
                                               const juce::String& presetName = {},
                                               const juce::String& pluginKey = {});

    InstrumentInstance* findInstrumentInstance (juce::int64 instanceId) noexcept;
    const InstrumentInstance* findInstrumentInstance (juce::int64 instanceId) const noexcept;

    /** Duplicates an existing Instrument Rack instance (new ID, independent state). Returns new ID or 0. */
    juce::int64 duplicateInstrumentInstance (juce::int64 instanceId);

    /** Removes an instance from the Instrument Rack. Assigned tracks become empty while keeping all MIDI clips. */
    void removeInstrumentInstance (juce::int64 instanceId);

    /** Assigns an Instrument Rack instance to a track (Instrument, MIDI, or Drum track).
        Preserves all MIDI clips, variants, and automation on the track. Multiple tracks may share one instance. */
    bool assignInstrumentToTrack (juce::int64 trackID, juce::int64 instanceId);

    /** Unassigns any Instrument Rack instance from a track without touching its MIDI clips. */
    void unassignInstrumentFromTrack (juce::int64 trackID);

    /** Propagates edits made on a track's instrument back into its linked InstrumentInstance and sibling tracks. */
    void syncInstanceFromTrack (juce::int64 trackID);

    /** Ensures every non-empty instrument/drum track has a linked InstrumentInstance in instrumentRack.
        Safe to call on legacy songs; avoids creating duplicates. */
    void syncInstrumentRack();

    /** Returns IDs of all tracks currently assigned to the given Instrument Rack instance. */
    std::vector<juce::int64> getTracksForInstance (juce::int64 instanceId) const;

    /** Applies a compatible preset to an existing Instrument Rack instance and all tracks using it.
        Leaves MIDI clips, variants, wheels, track names, and plugin inserts untouched. */
    bool applyPresetToInstance (juce::int64 instanceId, const Instrument& preset, const juce::String& presetName);

    /** Replaces the sound generator on a track while reusing its exclusively-owned Instrument Rack slot
        (zero orphans). If the old slot is shared with other tracks, creates a new slot for this track. */
    juce::int64 replaceTrackInstrumentInRack (juce::int64 trackID, const juce::String& name, Instrument instrument,
                                              const juce::String& presetName = {}, const Insert* plugin = nullptr);

    /** An audio track without anything on it: an instrument can go there. */
    bool canTakeInstrument (juce::int64 trackID) const;

    /** Puts one on such a track. It is the only one armed then. */
    bool giveInstrument (juce::int64 trackID, Instrument, const juce::String& name);

    /** An empty pattern from one beat to another, made smaller where neighbours are in the way.
        inside is a beat it has to contain. */
    NoteClip& addPattern (Track&, double from, double to, double inside);

    /** Cuts a pattern clip in two at a beat. Returns the id of the right half, or 0. */
    juce::int64 splitNoteClip (juce::int64 clipID, double beat);

    /** Moves note starts onto the grid (in beats). Without ids: all notes. */
    void quantise (NoteClip&, double grid, const std::vector<juce::int64>& noteIDs = {}) const;

    /** Moves the beats. The marked range keeps its bars. So do notes and the audio clips that follow, all others keep their seconds. */
    void setBeats (const BeatMap&);

    /** Makes a clip as long as so many bars from its start on, along with every change of the tempo. */
    void fitToBeats (Clip&, int bars) const;

    /** One tempo for the whole song. */
    void setTempo (double newBpm);

    /** Everything on the timeline between two beats, on all tracks. */
    struct Part
    {
        struct Channel
        {
            std::vector<Clip> clips;
            std::vector<std::vector<Clip>> takes;
            std::vector<NoteClip> noteClips;
            std::vector<Curve> curves;
        };

        double length = 0.0;
        std::vector<Tempo> tempos;
        std::vector<Metre> metres;
        std::vector<Channel> channels;
        std::vector<LyricLine> lyrics {};
    };

    Part copyPart (double fromBeat, double toBeat) const;
    void insertPart (const Part&, double atBeat);           // what comes later moves back
    void insertTime (double atBeat, double beats, std::vector<Tempo> = {}, std::vector<Metre> = {});     // without any: the tempo before it goes on
    void removeTime (double fromBeat, double toBeat);       // what comes later moves up

    /** Clips from any tracks, to be put down elsewhere. Times count from the first one on. */
    struct Clips
    {
        struct Row
        {
            juce::int64 trackID = 0;
            juce::String trackName;
            Instrument instrument;
            int index = 0;                  // of the track they come from
            std::vector<Clip> clips;
            std::vector<NoteClip> noteClips;
        };

        BeatMap beats;                                      // of the song they come from
        double start = 0.0, length = 0.0;                   // seconds, there
        std::vector<Row> rows;                              // from top to bottom, none is empty

        bool isEmpty() const noexcept   { return rows.empty(); }

        /** The end of the last one, or of a number of repeats, counted in beats if notes need it. */
        double getEnd (int repeats = 1) const noexcept;
    };

    Clips copyClips (const std::set<juce::int64>& ids) const;

    /** What plays in a range of a track, to be put down somewhere else. */
    Clips copyClipRange (juce::int64 trackID, double from, double to) const;

    /** Puts it on a track, in place of what is there, or with room made for it. */
    void pasteClipRange (const Clips&, double time, juce::int64 trackID, bool makeRoom);

    /** Puts copies down from a time on, the first row on a track and the others below. Each row looks for a track of its
        kind, a new one if there is none. Without a track everything goes back to where it came from. Returns the new ids. */
    std::set<juce::int64> pasteClips (Clips, double time, juce::int64 trackID = 0);

    /** Call after moving, trimming or adding clips. Does nothing if autoCrossfade is off. */
    void updateCrossfades (const std::set<juce::int64>& ids);

    /** Moves the clips themselves, so that the first one starts at a time. All change the track, or none. */
    void moveClips (const Clips& original, double time, int rowsDown);

    /** What is written in a bar (from 0). */
    juce::String getLyric (int bar) const;

    /** Writes lines into bars, one after the other from this one on. Empty ones clear their bar. */
    void setLyrics (int firstBar, const juce::StringArray& lines);

    /** Moves everything from a bar on by one bar. Backwards, that bar has to be empty. */
    void moveLyrics (int fromBar, bool later);

    Section* findSection (juce::int64 sectionID) noexcept;
    juce::int64 addSection (const juce::String& name, double fromBeat, double toBeat);

    /** Changes or adds a section. Others make room, the music stays where it is. */
    void setSection (const Section&);

    /** These move the music along. */
    juce::int64 copySection (juce::int64 sectionID, double toBeat, bool linked = false);
    void moveSection (juce::int64 sectionID, double toBeat);
    void removeSection (juce::int64 sectionID, bool withContent);

    bool hasLinks() const noexcept;

    /** Brings linked parts in line after a change: where clips, notes or takes on a track differ from before, the others get
        them too. Automation stays with each part. One that got another length stands alone from now on, their names are returned. */
    juce::StringArray followLinks (const Song& before);

    /** Every audio file the song needs, clips and instruments. */
    void forEachFile (const std::function<void (juce::File&)>&);

    double getLength() const noexcept;
    bool hasLoop() const noexcept           { return loop && punchOut - punchIn > 0.05; }

    /** Seconds from one moment to another so many bars later. */
    double getBarsLength (double seconds, int bars) const noexcept;

    /** False if the track is muted, or another one is on solo. Groups and effects stay open for what feeds them. */
    bool isAudible (const Track&) const noexcept;

    /** Calls the function for every track and the master. */
    void forEachChannel (const std::function<void (Track&)>&);
    void forEachChannel (const std::function<void (const Track&)>&) const;

    /** True if both would play the same audio, whatever the mixer says. */
    bool hasSameClips (const Song&) const noexcept;

    /** True if the signal takes the same way through the same plugins with the same automation. */
    bool hasSameRouting (const Song&) const noexcept;

    /** Files are stored relative to the project folder where possible. */
    std::unique_ptr<juce::XmlElement> toXml (const juce::File& projectFolder) const;
    static juce::Result fromXml (const juce::XmlElement&, const juce::File& projectFolder, Song& result);

private:
    Clip place (const Clips&, Clip, double time) const;     // where a picked up clip lies if the first one starts at a time
    void cutAt (double beat);
    void healCuts();
};

/** The instrument as part of a project or on its own. Paths are relative to the folder if the file is inside. */
void writeInstrument (juce::XmlElement& parent, const Instrument&, const juce::File& folder);
Instrument readInstrument (const juce::XmlElement& parent, const juce::File& folder);
