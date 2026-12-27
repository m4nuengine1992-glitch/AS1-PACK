#pragma once

#include "Session.h"

#include <future>

/** Writes the open project aside once a minute, and before and after every recording. Notes which takes are not in there yet.
    The files only survive if the program crashes. */
class BackupKeeper final
{
public:
    /** Every running copy of the program gets a file of its own in the folder. */
    BackupKeeper (Session&, const juce::File& folder);
    ~BackupKeeper();

    /** What a crash left behind. Empty if there is nothing. */
    juce::File getLeftOver() const      { return leftOver ? file : juce::File(); }

    /** Recordings that are not in it. Those that were cut off end a few seconds before the crash. */
    std::vector<Session::RunningTake> getLeftOverTakes() const      { return leftOver ? takes : std::vector<Session::RunningTake>(); }

    /** The left over file has been dealt with. */
    void discardLeftOver();
    void keepLeftOverUntilNextWrite()   { leftOver = false; written = true; }

    /** Call right before a recording, so that there is a project its takes can go back to. */
    void prepareForRecording();

    /** Call regularly, but not while something is being dragged. A big project takes a while to write, so that happens on another thread. */
    void update();

private:
    static constexpr juce::uint32 intervalMs = 60000;

    void write();
    bool finishWriting (bool wait);     // false: still at it
    void deleteFiles();
    juce::File getTakesFile() const     { return file.withFileExtension (".takes"); }
    void writeTakes() const;
    void readTakes();

    Session& session;
    std::unique_ptr<juce::InterProcessLock> lock;
    juce::File file;
    bool leftOver = false;
    bool written = false;               // there is a file of ours
    juce::uint32 lastCount, lastTime, countBeingWritten = 0;
    std::future<bool> writing;
    std::vector<Session::RunningTake> takes;    // not in the file yet
    size_t numCovered = 0;                      // the first of them are in the one being written

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BackupKeeper)
};
