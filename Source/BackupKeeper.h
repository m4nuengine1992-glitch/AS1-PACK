#pragma once

#include "Session.h"

#include <future>

/** Writes the open project aside once a minute. The file only survives if the program crashes. */
class BackupKeeper final
{
public:
    /** Every running copy of the program gets a file of its own in the folder. */
    BackupKeeper (Session&, const juce::File& folder);
    ~BackupKeeper();

    /** What a crash left behind. Empty if there is nothing. */
    juce::File getLeftOver() const      { return leftOver ? file : juce::File(); }

    /** The left over file has been dealt with. */
    void discardLeftOver();
    void keepLeftOverUntilNextWrite()   { leftOver = false; written = true; }

    /** Call regularly, but not while something is being dragged. A big project takes a while to write, so that happens on another thread. */
    void update();

private:
    static constexpr juce::uint32 intervalMs = 60000;

    Session& session;
    std::unique_ptr<juce::InterProcessLock> lock;
    juce::File file;
    bool leftOver = false;
    bool written = false;               // there is a file of ours
    juce::uint32 lastCount, lastTime, countBeingWritten = 0;
    std::future<bool> writing;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BackupKeeper)
};
