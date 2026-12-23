#pragma once
#include <juce_events/juce_events.h>
#include "../model/Release.h"

namespace loom
{
// Asks the update page for a newer version, downloads its setup file, checks it and hands over to it.
// Nothing about the user or their music is sent: it only reads two files.
class Updater : private juce::Thread, private juce::AsyncUpdater
{
public:
    enum class State
    {
        idle,
        checking,
        upToDate,
        available,
        downloading,
        ready,
        failed
    };

    Updater (const String& feedUrl, const String& currentVersion, const juce::File& folder);
    ~Updater() override;

    bool enabled() const { return url.isNotEmpty(); }

    void check();
    void download();
    void cancel(); // stops a download
    bool install(); // starts the setup file; the caller then quits

    State state() const { return now; }

    float progress() const { return done; }

    const UpdateFeed& feed() const { return found; } // valid from "available" on
    String error() const { return problem; }

    std::function<void()> onChange; // message thread

private:
    void run() override;
    void handleAsyncUpdate() override;
    State runCheck();
    State runDownload();
    bool intact() const;
    // Reads an address and hands over what arrives until the sink says stop. True once all of it has come.
    bool fetch (const String& address, const std::function<bool (const char*, int)>& sink);
    void stopWorker();
    juce::File setup() const { return folder.getChildFile (found.file); }

    const String url, current;
    const juce::File folder;
    // The worker writes found, next and nextProblem before it posts the update; the message thread reads them after.
    State now = State::idle, next = State::idle;
    std::atomic<float> done { 0 };
    std::atomic<void*> connection { nullptr }; // closed from outside to interrupt a slow read
    UpdateFeed found, incoming;
    String problem, nextProblem;
};
}
