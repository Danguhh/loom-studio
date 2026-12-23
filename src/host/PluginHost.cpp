#include "PluginHost.h"

namespace loom
{
using juce::File;

PluginHost::PluginHost (const File& dir) : Thread ("Plugin scan"), data (dir)
{
    if (auto xml = juce::parseXML (data.getChildFile ("plugins.xml")))
        list.recreateFromXml (*xml);
    failures.addLines (data.getChildFile ("plugins-failed.txt").loadFileAsString());
    failures.removeEmptyStrings();
    blocked.addLines (data.getChildFile ("plugins-blocked.txt").loadFileAsString());
    blocked.removeEmptyStrings();
    // This file only exists while a plugin is loading. Finding it now means that plugin took the program down.
    if (const auto f = data.getChildFile ("plugin-loading.txt"); f.existsAsFile())
    {
        const auto file = f.loadFileAsString().trim();
        blocked.addIfNotAlreadyThere (file);
        data.getChildFile ("plugins-blocked.txt").replaceWithText (blocked.joinIntoString ("\n"));
        blockedAtStart = File::createFileWithoutCheckingPath (file).getFileNameWithoutExtension();
        f.deleteFile();
    }
    if (current == nullptr)
        current = this;
}

PluginHost::~PluginHost()
{
    *alive = false;
    stopScan();
    if (current == this)
        current = nullptr;
}

juce::Array<juce::PluginDescription> PluginHost::plugins (bool instruments) const
{
    auto v = list.getTypes();
    v.removeIf ([=] (auto& d) { return d.isInstrument != instruments; });
    std::sort (v.begin(), v.end(), [] (auto& a, auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    return v;
}

PluginSlot PluginHost::slotFor (const juce::PluginDescription& d)
{
    return { d.createXml()->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()), d.name, {} };
}

juce::StringArray PluginHost::folders() const
{
    juce::StringArray v;
    const auto standard = const_cast<juce::VST3PluginFormat&> (format).getDefaultLocationsToSearch();
    for (int i = 0; i < standard.getNumPaths(); ++i)
        v.addIfNotAlreadyThere (standard[i].getFullPathName());
    v.addArray (extraFolders);
    v.removeDuplicates (true);
    return v;
}

juce::StringArray PluginHost::failed() const
{
    const juce::ScopedLock sl (failLock);
    return failures;
}

//==============================================================================
void PluginHost::scan (bool everything)
{
    if (scanning())
        return;
    rescan = everything;
    scanned = scanTotal = 0;
    broken.clear();
    startThread (Priority::low);
}

void PluginHost::stopScan()
{
    stopThread (15000);
}

void PluginHost::run()
{
    juce::FileSearchPath path;
    for (auto& f : folders())
        path.add (File (f));
    const auto files = format.searchPathsForPlugins (path, true, false);
    for (auto& t : list.getTypes()) // forget what has been uninstalled
        if (! files.contains (t.fileOrIdentifier))
            list.removeType (t);
    if (rescan)
    {
        list.clear();
        const juce::ScopedLock sl (failLock);
        failures.clear();
    }
    juce::StringArray todo;
    for (auto& f : files)
        if (! failed().contains (f) && ! list.isListingUpToDate (f, format))
            todo.add (f);
    scanTotal = todo.size();

    const auto exe = File::getSpecialLocation (File::currentExecutableFile).getFullPathName();
    std::atomic<int> next { 0 };
    auto work = [&]
    {
        for (int i; (i = next++) < todo.size() && ! threadShouldExit();)
        {
            const auto& file = todo[i];
            const juce::TemporaryFile out (".xml");
            juce::ChildProcess child;
            bool ok = child.start (juce::StringArray { exe, "--scan-plugin", file, out.getFile().getFullPathName() }, 0);
            for (int waited = 0; ok && child.isRunning(); waited += 50)
            {
                if (waited > 60000 || threadShouldExit())
                {
                    child.kill();
                    ok = false;
                }
                juce::Thread::sleep (50);
            }
            int found = 0;
            if (ok)
                if (auto xml = juce::parseXML (out.getFile()))
                    for (auto* e : xml->getChildIterator())
                        if (juce::PluginDescription d; d.loadFromXml (*e))
                        {
                            list.addType (d);
                            ++found;
                        }
            if (found == 0 && ! threadShouldExit())
            {
                const juce::ScopedLock sl (failLock);
                failures.addIfNotAlreadyThere (file);
            }
            ++scanned;
        }
    };
    std::vector<std::thread> helpers;
    for (int i = 0; i < juce::jlimit (0, 3, juce::SystemStats::getNumCpus() / 2 - 1); ++i)
        helpers.emplace_back (work);
    work();
    for (auto& h : helpers)
        h.join();
    saveList();
    juce::MessageManager::callAsync ([this, ok = alive]
                                     {
                                         if (*ok && onScanned)
                                             onScanned();
                                     });
}

void PluginHost::saveList()
{
    if (auto xml = list.createXml())
        xml->writeTo (data.getChildFile ("plugins.xml"));
    data.getChildFile ("plugins-failed.txt").replaceWithText (failed().joinIntoString ("\n"));
}

int PluginHost::scanChild (const juce::String& file, const juce::String& output)
{
    juce::VST3PluginFormat f;
    juce::OwnedArray<juce::PluginDescription> found;
    f.findAllTypesForFile (found, file);
    juce::XmlElement xml ("PLUGINS");
    for (auto* d : found)
        xml.addChildElement (d->createXml().release());
    return xml.writeTo (File (output)) ? 0 : 1;
}

//==============================================================================
std::unique_ptr<juce::AudioPluginInstance> PluginHost::create (const PluginSlot& s, double rate)
{
    juce::PluginDescription d;
    if (auto xml = juce::parseXML (s.id); xml == nullptr || ! d.loadFromXml (*xml))
        return {};
    if (! format.fileMightContainThisPluginType (d.fileOrIdentifier) || ! format.doesPluginStillExist (d))
    {
        // The beat may come from another computer, or the plugin may have moved. The same plugin elsewhere will do.
        bool found = false;
        for (auto& t : list.getTypes())
            if (t.uniqueId == d.uniqueId && t.name == d.name)
            {
                d = t;
                found = true;
            }
        if (! found)
        {
            lastError = s.name + " is not installed.";
            return {};
        }
    }
    if (blocked.contains (d.fileOrIdentifier))
    {
        lastError = s.name + " is switched off because it crashed while loading.";
        return {};
    }
    const auto mark = data.getChildFile ("plugin-loading.txt");
    mark.replaceWithText (d.fileOrIdentifier);
    juce::String error;
    auto p = format.createInstanceFromDescription (d, rate, chunkSize, error);
    mark.deleteFile();
    if (p == nullptr)
        lastError = s.name + " could not be loaded. " + error;
    return p;
}

std::shared_ptr<PluginUnit> PluginHost::unitFor (uint32_t epoch, int id, const PluginSlot& slot, double rate, bool offline)
{
    if (! juce::MessageManager::getInstance()->isThisTheMessageThread())
    {
        // Rendering runs on its own thread, but plugins may only be created on this one.
        struct Request
        {
            juce::WaitableEvent done;
            std::shared_ptr<PluginUnit> unit;
        };

        auto r = std::make_shared<Request>();
        juce::MessageManager::callAsync ([this, ok = alive, r, epoch, id, slot, rate, offline]
                                         {
                                             if (*ok)
                                                 r->unit = unitFor (epoch, id, slot, rate, offline);
                                             r->done.signal();
                                         });
        r->done.wait (60000);
        return r->unit;
    }
    const Key key { epoch, id };
    if (! offline)
    {
        if (auto it = units.find (key); it != units.end())
        {
            it->second->prepare (rate);
            return it->second;
        }
        if (broken.count (key))
            return {};
    }
    auto p = create (slot, rate);
    if (p == nullptr)
    {
        if (! offline)
            broken.insert (key);
        return {};
    }
    auto u = PluginUnit::wrap (std::move (p), offline);
    const auto it = states.find (key);
    u->setState (it != states.end() && ! offline ? it->second : slot.state);
    u->prepare (rate);
    if (! offline)
        units[key] = u;
    return u;
}

PluginUnit* PluginHost::live (const Project& p, int id) const
{
    auto it = units.find ({ p.epoch, id });
    return it != units.end() ? it->second.get() : nullptr;
}

void PluginHost::keepOnly (const Project& p)
{
    std::set<Key> used;
    const_cast<Project&> (p).eachPlugin ([&] (int id, PluginSlot&) { used.insert ({ p.epoch, id }); });
    for (auto it = units.begin(); it != units.end();)
        if (used.count (it->first))
            ++it;
        else
        {
            if (onClosing)
                onClosing (it->first.second);
            states[it->first] = it->second->state();
            it = units.erase (it);
        }
}

void PluginHost::writeStates (Project& p)
{
    p.eachPlugin (
        [&] (int id, PluginSlot& s)
        {
            if (auto* u = live (p, id))
                s.state = u->state();
        });
}

void PluginHost::forgetStates()
{
    states.clear();
    broken.clear();
}

bool PluginHost::anyTouched()
{
    bool any = false;
    for (auto& [k, u] : units)
        any |= u->touched.exchange (false);
    return any;
}

bool PluginHost::latencyMoved()
{
    bool any = false;
    for (auto& [k, u] : units)
        any |= u->latencyChanged.exchange (false);
    return any;
}

void PluginHost::unblock()
{
    blocked.clear();
    broken.clear();
    data.getChildFile ("plugins-blocked.txt").deleteFile();
}
}
