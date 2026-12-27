// Asks a small web server of its own for the newest version: good answers, bad ones, slow ones and none at all.

#include "UpdateCheck.h"

#include <iostream>

namespace
{
int failures = 0;

void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl;
    failures += ok ? 0 : 1;
}

/** Gives every request the same answer. An empty one: takes the request and stays silent. */
struct Server final : private juce::Thread
{
    explicit Server (juce::String a) : Thread ("Server"), answer (std::move (a))
    {
        listener.createListener (0, "127.0.0.1");
        startThread();
    }

    ~Server() override
    {
        signalThreadShouldExit();
        listener.close();
        stopThread (5000);
    }

    juce::URL getURL() const    { return juce::URL ("http://127.0.0.1:" + juce::String (listener.getBoundPort()) + "/version.txt"); }

    static juce::String page (const juce::String& status, const juce::String& body)
    {
        return "HTTP/1.1 " + status + "\r\nContent-Type: text/plain\r\nContent-Length: " + juce::String (body.getNumBytesAsUTF8()) + "\r\nConnection: close\r\n\r\n" + body;
    }

    std::atomic<int> requests { 0 };

private:
    void run() override
    {
        while (! threadShouldExit())
        {
            std::unique_ptr<juce::StreamingSocket> client (listener.waitForNextConnection());

            if (client == nullptr)
                continue;

            ++requests;
            juce::String request;

            while (! request.contains ("\r\n\r\n") && client->waitUntilReady (true, 2000) == 1)
            {
                char data[1024];
                const int size = client->read (data, sizeof (data), false);

                if (size <= 0)
                    break;

                request << juce::String::fromUTF8 (data, size);
            }

            if (answer.isEmpty())
                while (! threadShouldExit())
                    wait (20);
            else
                client->write (answer.toRawUTF8(), (int) answer.getNumBytesAsUTF8());
        }
    }

    const juce::String answer;
    juce::StreamingSocket listener;
};

juce::String ask (const juce::URL& url, bool& finished)
{
    UpdateCheck update;
    update.start (url, 1000);

    for (int i = 0; i < 1500 && ! update.isFinished(); ++i)
        juce::Thread::sleep (10);

    finished = update.isFinished();
    return update.getAnswer();
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;

    check (UpdateCheck::isNewer ("0.74.0", "0.73.0") && UpdateCheck::isNewer ("0.100.0", "0.99.9") && UpdateCheck::isNewer ("1.0.0", "0.74.3"), "a higher number is newer");
    check (! UpdateCheck::isNewer ("0.73.0", "0.73.0") && ! UpdateCheck::isNewer ("0.72.9", "0.73.0") && ! UpdateCheck::isNewer ("", "0.73.0"), "the same, an older one and none are not");
    check (UpdateCheck::readVersion (" 0.74.0\r\n") == "0.74.0", "the file may end with a new line");
    check (UpdateCheck::readVersion ("<html>1.2.3").isEmpty() && UpdateCheck::readVersion ("0.74").isEmpty() && UpdateCheck::readVersion ("0..1").isEmpty()
           && UpdateCheck::readVersion ("0.74.0 beta").isEmpty() && UpdateCheck::readVersion ("0.99999999999.0").isEmpty(), "anything else is no version");
    check (UpdateCheck::isNeeded(), "not from the Store, so it asks");

    bool finished = false;

    {
        Server server (Server::page ("200 OK", "0.75.0\n"));
        check (ask (server.getURL(), finished) == "0.75.0" && finished, "reads the version from the server");

        UpdateCheck twice;
        twice.start (server.getURL(), 1000);
        twice.start (server.getURL(), 1000);

        for (int i = 0; i < 1500 && ! twice.isFinished(); ++i)
            juce::Thread::sleep (10);

        juce::Thread::sleep (200);
        check (server.requests == 2, "asks only once");
    }

    {
        Server server (Server::page ("404 Not Found", "0.75.0"));
        check (ask (server.getURL(), finished).isEmpty() && finished, "ignores an error page");
    }

    {
        Server server (Server::page ("200 OK", "<!doctype html><title>WLAN Login</title>" + juce::String::repeatedString ("x", 100000)));
        check (ask (server.getURL(), finished).isEmpty() && finished, "ignores a login page");
    }

    check (ask (juce::URL ("http://127.0.0.1:1/version.txt"), finished).isEmpty() && finished, "no connection, no answer");

    {
        Server server ("");
        const auto before = juce::Time::getMillisecondCounterHiRes();
        {
            UpdateCheck update;
            update.start (server.getURL(), 1000);
            check (update.getAnswer().isEmpty(), "no answer yet");
        }
        check (juce::Time::getMillisecondCounterHiRes() - before < 300.0, "neither starting nor quitting waits for a silent server");
        check (ask (server.getURL(), finished).isEmpty() && finished, "gives up on a silent server");
    }

    std::cout << (failures == 0 ? "All good" : juce::String (failures) + " failed") << std::endl;
    return failures == 0 ? 0 : 1;
}
