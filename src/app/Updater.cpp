#include "Updater.h"
#include <juce_cryptography/juce_cryptography.h>
#if JUCE_WINDOWS
#include <windows.h>
#include <wininet.h>
#endif

namespace loom
{
using juce::File;

Updater::Updater (const String& u, const String& v, const File& f) : Thread ("Loom updates"), url (u), current (v), folder (f)
{
    if (! enabled())
        return;
    for (auto& old : folder.findChildFiles (File::findFiles, false, "LoomStudio-*-setup.*")) // left over from the last update
        old.deleteFile();
}

Updater::~Updater()
{
    cancelPendingUpdate();
    stopWorker();
}

void Updater::check()
{
    if (! enabled() || isThreadRunning() || now == State::ready)
        return;
    now = State::checking;
    startThread (Priority::low);
}

void Updater::download()
{
    if (isThreadRunning() || found.version.isEmpty())
        return;
    done = 0;
    now = State::downloading;
    startThread (Priority::low);
}

void Updater::cancel()
{
    if (now != State::downloading)
        return;
    stopWorker();
    cancelPendingUpdate();
    now = State::available;
}

void Updater::run()
{
    nextProblem = {};
    next = now == State::checking ? runCheck() : runDownload();
    if (! threadShouldExit())
        triggerAsyncUpdate();
}

void Updater::handleAsyncUpdate()
{
    stopThread (2000);
    if (now == State::checking)
        found = incoming;
    now = next;
    problem = nextProblem;
    if (auto f = onChange) // a copy, because the callee may replace it
        f();
}

void Updater::stopWorker()
{
    signalThreadShouldExit();
#if JUCE_WINDOWS
    if (auto* h = connection.exchange (nullptr))
        InternetCloseHandle (h);
#endif
    stopThread (20000);
}

#if JUCE_WINDOWS
// Not juce::URL: it sends requests in two steps, and with that Wine never gets an answer over HTTPS.
bool Updater::fetch (const String& address, const std::function<bool (const char*, int)>& sink)
{
    auto* session = InternetOpenW (L"Loom Studio", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (session == nullptr)
        return false;
    connection = session;
    DWORD ms = 8000;
    for (DWORD o : { INTERNET_OPTION_CONNECT_TIMEOUT, INTERNET_OPTION_SEND_TIMEOUT, INTERNET_OPTION_RECEIVE_TIMEOUT })
        InternetSetOptionW (session, o, &ms, sizeof (ms));
    const DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_NO_COOKIES | INTERNET_FLAG_NO_UI
                        | (address.startsWith ("https:") ? INTERNET_FLAG_SECURE : 0);
    bool whole = false;
    if (auto* page = InternetOpenUrlW (session, address.toWideCharPointer(), nullptr, 0, flags, 0))
    {
        DWORD status = 0, size = sizeof (status);
        if (HttpQueryInfoW (page, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, nullptr) && status == 200)
        {
            juce::HeapBlock<char> buf (65536);
            for (DWORD n = 0; ! threadShouldExit() && InternetReadFile (page, buf, 65536, &n);)
            {
                if (n == 0)
                {
                    whole = true;
                    break;
                }
                if (! sink (buf, (int) n))
                    break;
            }
        }
        InternetCloseHandle (page);
    }
    if (connection.exchange (nullptr) != nullptr) // otherwise stopWorker has closed it
        InternetCloseHandle (session);
    return whole;
}
#else
bool Updater::fetch (const String& address, const std::function<bool (const char*, int)>& sink)
{
    int code = 0;
    auto in = juce::URL (address).createInputStream (
        juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress).withConnectionTimeoutMs (8000).withStatusCode (&code));
    if (in == nullptr || code != 200)
        return false;
    juce::HeapBlock<char> buf (65536);
    while (! threadShouldExit())
    {
        const int n = in->read (buf, 65536);
        if (n <= 0)
            return n == 0;
        if (! sink (buf, n))
            break;
    }
    return false;
}
#endif

Updater::State Updater::runCheck()
{
    incoming = {};
    juce::MemoryOutputStream m;
    if (! fetch (url, [&m] (const char* d, int n) { return m.write (d, (size_t) n) && m.getDataSize() < 1 << 20; }))
    {
        nextProblem = "The update page could not be reached. Check the internet connection.";
        return State::failed;
    }
    const auto f = UpdateFeed::parse (m.toUTF8());
    if (! f)
    {
        nextProblem = "The update page could not be read. Try again later.";
        return State::failed;
    }
    incoming = *f;
    return newerVersion (f->version, current) ? State::available : State::upToDate;
}

bool Updater::intact() const
{
    juce::FileInputStream in (setup());
    return in.openedOk() && in.getTotalLength() == found.size && juce::SHA256 (in).toHexString() == found.sha256;
}

Updater::State Updater::runDownload()
{
    folder.createDirectory();
    const auto part = setup().withFileExtension ("part");
    part.deleteFile();
    bool saved = true, whole = false;
    {
        juce::FileOutputStream out (part);
        juce::int64 got = 0;
        saved = out.openedOk();
        if (saved)
            whole = fetch (url.upToLastOccurrenceOf ("/", true, false) + found.file,
                           [&] (const char* d, int n)
                           {
                               saved = out.write (d, (size_t) n);
                               got += n;
                               done = (float) ((double) got / (double) found.size);
                               return saved && got <= found.size;
                           });
        out.flush();
        saved = saved && out.getStatus().wasOk();
    }
    if (threadShouldExit())
    {
        part.deleteFile();
        return State::available;
    }
    if (! saved || ! whole || ! part.moveFileTo (setup()) || ! intact())
    {
        part.deleteFile();
        setup().deleteFile();
        nextProblem = saved ? "The download was incomplete. Try again." : "The update could not be saved. Is the disk full?";
        return State::failed;
    }
    return State::ready;
}

bool Updater::install()
{
    if (now != State::ready || ! intact())
        return false;
#if JUCE_WINDOWS
    // /D has to come last and without quotes. It keeps Loom where it is, also for a copy from a zip.
    const auto here = File::getSpecialLocation (File::currentExecutableFile).getParentDirectory().getFullPathName();
    return juce::Process::openDocument (setup().getFullPathName(), "/S /UPDATE /D=" + here);
#else
    return false;
#endif
}
}
