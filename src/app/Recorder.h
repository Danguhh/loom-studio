#pragma once
#include <juce_audio_formats/juce_audio_formats.h>

namespace loom
{
// Streams the chosen input to a WAV file while the song plays. Blocks are pushed on the audio thread and written on another.
class Recorder
{
public:
    ~Recorder() { finish(); }

    bool start (const juce::File& f, double sampleRate, int channels)
    {
        finish();
        f.getParentDirectory().createDirectory();
        std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
        if (os == nullptr)
            return false;
        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sampleRate).withNumChannels (channels).withBitsPerSample (24));
        if (w == nullptr)
            return false;
        thread.startThread (juce::Thread::Priority::high);
        file = f;
        rate = sampleRate;
        firstClock = -1;
        written = 0;
        lost = false;
        auto t = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (w.release(), thread, 1 << 17);
        const juce::SpinLock::ScopedLockType sl (lock);
        writer = std::move (t);
        return true;
    }

    // Audio thread. clock is the engine clock at the first sample of the block.
    void push (const float* l, const float* r, int n, juce::int64 clock)
    {
        const juce::SpinLock::ScopedTryLockType sl (lock);
        if (! sl.isLocked() || writer == nullptr)
            return;
        if (firstClock < 0)
            firstClock = clock;
        const float* both[] = { l, r };
        if (writer->write (both, n))
            written += n;
        else
            lost = true;
    }

    void finish()
    {
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> old;
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            old = std::move (writer);
        }
        old.reset(); // flushes to disk
    }

    juce::File file;
    double rate = 48000;
    std::atomic<juce::int64> firstClock { -1 }, written { 0 };
    std::atomic<bool> lost { false }; // the disk could not keep up

private:
    juce::TimeSliceThread thread { "Loom recording" };
    juce::SpinLock lock;
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
};
}
