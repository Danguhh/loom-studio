#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

#if defined(__x86_64__) || defined(_M_X64)
    #include <immintrin.h>
#endif

namespace loom
{
// Helper threads for the audio callback. They spin only between wake() and rest(), and sleep the rest of the time.
// The calling thread takes jobs as well, so work always finishes even when no helper gets a core.
class Workers
{
public:
    using Fn = void (*) (void*, int);

    explicit Workers (int count)
    {
        for (int i = 0; i < count; ++i)
        {
            threads.push_back (std::make_unique<Helper> (*this));
            if (! threads.back()->startRealtimeThread (juce::Thread::RealtimeOptions {}))
                threads.back()->startThread (juce::Thread::Priority::highest);
        }
    }

    ~Workers()
    {
        for (auto& t : threads)
            t->signalThreadShouldExit();
        for (auto& t : threads)
        {
            t->wakeUp.signal();
            t->stopThread (2000);
        }
    }

    void wake()
    {
        awake = true;
        for (auto& t : threads)
            t->wakeUp.signal();
    }

    void rest() { awake = false; }

    void run (int count, Fn fn, void* data)
    {
        // Closing the batch first means a helper that arrives now finds nothing to do. The new total is stored last,
        // so whoever sees it also sees the job and the reset counter.
        total = 0;
        while (busy.load() != 0) // someone is still leaving the previous batch
            pause();
        job = fn;
        context = data;
        done = 0;
        next = 0;
        total = count;
        take();
        while (done.load() < count)
            pause();
    }

private:
    static void pause()
    {
#if defined(__x86_64__) || defined(_M_X64)
        _mm_pause();
#endif
    }

    void take()
    {
        for (;;)
        {
            const int i = next.fetch_add (1);
            if (i >= total.load())
                return;
            job (context, i);
            ++done;
        }
    }

    struct Helper : juce::Thread
    {
        explicit Helper (Workers& w) : Thread ("Loom audio"), owner (w) {}

        void run() override
        {
            const juce::ScopedNoDenormals noDenormals;
            while (! threadShouldExit())
            {
                wakeUp.wait (-1);
                while (owner.awake.load() && ! threadShouldExit())
                {
                    if (owner.next.load() < owner.total.load())
                    {
                        ++owner.busy;
                        if (owner.next.load() < owner.total.load())
                            owner.take();
                        --owner.busy;
                    }
                    for (int i = 0; i < 8; ++i)
                        pause();
                }
            }
        }

        Workers& owner;
        juce::WaitableEvent wakeUp;
    };

    std::vector<std::unique_ptr<Helper>> threads;
    std::atomic<bool> awake { false };
    std::atomic<int> next { 0 }, total { 0 }, done { 0 }, busy { 0 };
    Fn job = nullptr;
    void* context = nullptr;
};
}
