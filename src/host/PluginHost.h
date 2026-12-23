#pragma once
#include "PluginUnit.h"
#include <set>

namespace loom
{
// Finds VST3 plugins, remembers them, and owns every running one. Lives on the message thread unless noted.
class PluginHost : public PluginProvider, private juce::Thread
{
public:
    explicit PluginHost (const juce::File& dataDir);
    ~PluginHost() override;

    // --- what is installed ---
    juce::Array<juce::PluginDescription> plugins (bool instruments) const;
    static PluginSlot slotFor (const juce::PluginDescription&);
    juce::StringArray folders() const; // default places first, then the user's own
    juce::StringArray extraFolders;
    juce::StringArray failed() const; // files that crashed, hung or held no plugin when scanned

    // Each file is opened by a separate copy of the program, so a plugin that crashes cannot take the beat with it.
    void scan (bool everything);
    void stopScan();

    bool scanning() const { return isThreadRunning(); }

    std::atomic<int> scanned { 0 }, scanTotal { 0 };
    std::function<void()> onScanned; // message thread
    static int scanChild (const juce::String& file, const juce::String& output);

    // --- what is running ---
    std::shared_ptr<PluginUnit> unitFor (uint32_t epoch, int id, const PluginSlot&, double rate, bool offline) override; // any thread
    PluginUnit* live (const Project&, int id) const;
    void keepOnly (const Project&);  // lets go of plugins the project no longer has, remembering their state for undo
    void writeStates (Project&);     // stores what every running plugin is set to
    void forgetStates();
    bool anyTouched();               // since the last call
    bool latencyMoved();
    std::function<void (int id)> onClosing; // before a unit goes away, so its window can close

    juce::String blockedAtStart; // plugin that was loading when the last session ended without closing
    void unblock();
    const juce::StringArray& blockedFiles() const { return blocked; }
    juce::String lastError;

private:
    using Key = std::pair<uint32_t, int>;
    void run() override;
    std::unique_ptr<juce::AudioPluginInstance> create (const PluginSlot&, double rate);
    void saveList();

    juce::File data;
    juce::VST3PluginFormat format;
    juce::KnownPluginList list;
    bool rescan = false;
    mutable juce::CriticalSection failLock;
    juce::StringArray failures;
    std::map<Key, std::shared_ptr<PluginUnit>> units;
    std::map<Key, juce::String> states;
    std::set<Key> broken; // not tried again until something changes
    juce::StringArray blocked;
    std::shared_ptr<std::atomic<bool>> alive { std::make_shared<std::atomic<bool>> (true) };
};
}
