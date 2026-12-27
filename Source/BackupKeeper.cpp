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

    if (leftOver)
        readTakes();
    else if (file != juce::File())
        getTakesFile().deleteFile();
}

BackupKeeper::~BackupKeeper()
{
    if (writing.valid())
        writing.wait();

    if (! leftOver && file != juce::File())
        deleteFiles();
}

void BackupKeeper::deleteFiles()
{
    file.deleteFile();
    getTakesFile().deleteFile();
}

void BackupKeeper::discardLeftOver()
{
    if (std::exchange (leftOver, false))
    {
        deleteFiles();
        takes.clear();
    }
}

void BackupKeeper::writeTakes() const
{
    if (takes.empty())
    {
        getTakesFile().deleteFile();
        return;
    }

    juce::XmlElement xml ("TAKES");

    for (const auto& take : takes)
    {
        auto* entry = xml.createNewChildElement ("TAKE");
        entry->setAttribute ("file", take.file.getFullPathName());
        entry->setAttribute ("track", take.trackIndex);
        entry->setAttribute ("name", take.trackName);
        entry->setAttribute ("fileStart", take.fileStart);
        entry->setAttribute ("from", take.from);
        entry->setAttribute ("to", take.to);
        entry->setAttribute ("loops", take.loops);
    }

    xml.writeTo (getTakesFile());
}

void BackupKeeper::readTakes()
{
    if (const auto xml = juce::parseXMLIfTagMatches (getTakesFile(), "TAKES"))
        for (const auto* entry : xml->getChildWithTagNameIterator ("TAKE"))
            if (const auto path = entry->getStringAttribute ("file"); juce::File::isAbsolutePath (path))
                takes.push_back ({ juce::File (path), entry->getIntAttribute ("track"), entry->getStringAttribute ("name"),
                                   entry->getDoubleAttribute ("fileStart"), entry->getDoubleAttribute ("from"), entry->getDoubleAttribute ("to"), entry->getBoolAttribute ("loops") });
}

bool BackupKeeper::finishWriting (bool wait)
{
    if (! writing.valid())
        return true;

    if (! wait && writing.wait_for (std::chrono::seconds (0)) != std::future_status::ready)
        return false;

    if (writing.get())
    {
        lastCount = countBeingWritten;
        written = true;

        if (numCovered > 0)
        {
            takes.erase (takes.begin(), takes.begin() + (std::ptrdiff_t) std::exchange (numCovered, 0));
            writeTakes();
        }
    }

    return true;
}

void BackupKeeper::write()
{
    lastTime = juce::Time::getMillisecondCounter();
    countBeingWritten = session.getChangeCount();
    numCovered = takes.size();
    writing = std::async (std::launch::async, [song = session.getSongWithPlugins(), project = session.getFile(), target = file] { return Session::writeBackup (song, project, target); });
}

void BackupKeeper::prepareForRecording()
{
    if (leftOver || file == juce::File() || session.isRecording())
        return;

    finishWriting (true);

    if (! written || session.getChangeCount() != lastCount)
        write();
}

void BackupKeeper::update()
{
    if (leftOver || file == juce::File())
        return;

    if (session.isRecording())
    {
        const auto isNew = [this] (const auto& take) { return std::none_of (takes.begin(), takes.end(), [&] (const auto& known) { return known.file == take.file; }); };
        const auto running = session.getRunningTakes();

        if (std::any_of (running.begin(), running.end(), isNew))
        {
            std::copy_if (running.begin(), running.end(), std::back_inserter (takes), isNew);
            writeTakes();
        }

        return;
    }

    if (! finishWriting (false))
        return;

    if (! session.hasUnsavedChanges())
    {
        lastCount = session.getChangeCount();
        takes.clear();

        if (std::exchange (written, false))
            deleteFiles();

        return;
    }

    if (session.getChangeCount() == lastCount)
    {
        // It is all in there. What is left of the takes was too short to become clips.
        if (! takes.empty())
        {
            takes.clear();
            writeTakes();
        }

        return;
    }

    // A take cannot be repeated, so it does not wait for its turn.
    if (takes.size() > numCovered || juce::Time::getMillisecondCounter() - lastTime >= intervalMs)
        write();
}
