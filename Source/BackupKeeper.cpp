#include "BackupKeeper.h"

BackupKeeper::BackupKeeper (Session& s, const juce::File& folder)
    : session (s), lastCount (s.getChangeCount()), lastTime (juce::Time::getMillisecondCounter())
{
    // Whoever holds the lock is still running. A file without one belonged to a crashed program.
    for (int i = 1; i <= 16 && ! leftOver; ++i)
    {
        auto candidate = std::make_unique<juce::InterProcessLock> ("M4NU DAW Sicherung " + juce::String (i));

        if (! candidate->enter (0))
            continue;

        const auto its = folder.getChildFile ("Sicherung " + juce::String (i) + Session::getExtension());
        leftOver = its.existsAsFile();

        if (lock == nullptr || leftOver)
        {
            lock = std::move (candidate);
            file = its;
        }
    }
}

BackupKeeper::~BackupKeeper()
{
    if (writing.valid())
        writing.wait();

    if (! leftOver && file != juce::File())
        file.deleteFile();
}

void BackupKeeper::discardLeftOver()
{
    if (std::exchange (leftOver, false))
        file.deleteFile();
}

void BackupKeeper::update()
{
    if (leftOver || file == juce::File() || session.isRecording())
        return;

    if (writing.valid())
    {
        if (writing.wait_for (std::chrono::seconds (0)) != std::future_status::ready)
            return;

        if (writing.get())
        {
            lastCount = countBeingWritten;
            written = true;
        }
    }

    if (! session.hasUnsavedChanges())
    {
        lastCount = session.getChangeCount();

        if (std::exchange (written, false))
            file.deleteFile();

        return;
    }

    const auto now = juce::Time::getMillisecondCounter();

    if (session.getChangeCount() == lastCount || now - lastTime < intervalMs)
        return;

    lastTime = now;

    countBeingWritten = session.getChangeCount();
    writing = std::async (std::launch::async, [song = session.getSongWithPlugins(), project = session.getFile(), target = file] { return Session::writeBackup (song, project, target); });
}
