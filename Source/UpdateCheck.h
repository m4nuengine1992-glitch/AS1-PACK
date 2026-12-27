#pragma once

#include <juce_events/juce_events.h>

#ifndef AS1_WEBSITE
 #define AS1_WEBSITE "https://m4nu-engine-six.vercel.app/"
#endif

/** Looks on the website whether there is a newer version. Everything slow happens on a thread of its own that nobody
    waits for, not even when quitting. Without a connection there is simply no answer. Sends nothing but the request. */
class UpdateCheck
{
public:
    /** False when installed from the Microsoft Store, which keeps the program up to date itself. */
    static bool isNeeded();

    static juce::URL getVersionFile()       { return juce::URL (AS1_WEBSITE "as1-pac-version.txt"); }
    static juce::URL getDownloadPage()      { return juce::URL (AS1_WEBSITE "as1-pac.html#download"); }

    /** Asks once, later calls do nothing. */
    void start (const juce::URL& versionFile = getVersionFile(), int timeoutMs = 5000);

    /** The version on the website, or empty as long as there is no valid answer. */
    juce::String getAnswer() const;
    bool isFinished() const                 { return answer != nullptr && answer->finished; }

    /** The number in the file, or empty if it is anything else, such as the login page of a hotel. */
    static juce::String readVersion (const juce::String& content);
    static bool isNewer (const juce::String& version, const juce::String& than);

private:
    /** Shared with the thread, so it can outlive this object. */
    struct Answer
    {
        juce::String version;               // only read once finished is set
        std::atomic<bool> finished { false };
    };

    std::shared_ptr<Answer> answer;
};
