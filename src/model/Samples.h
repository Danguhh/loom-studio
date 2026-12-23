#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <functional>
#include <map>
#include <memory>

namespace loom
{
struct Sample
{
    juce::String ref, name;
    juce::AudioBuffer<float> audio; // 1 or 2 channels, 4 guard samples at the end
    int length = 0;
    double rate = 44100.0;

    struct Peak
    {
        float lo, hi;
    };

    std::vector<Peak> peaks[2]; // one entry per peakBlock frames
    static constexpr int peakBlock = 64;

    double seconds() const { return length / rate; }

    const float* chan (int c) const { return audio.getReadPointer (juce::jmin (c, audio.getNumChannels() - 1)); }

    Peak range (int channel, double from, double to) const;
    void buildPeaks();
};

using SamplePtr = std::shared_ptr<const Sample>;

// Thread-safe cache (never used by the audio thread) of decoded audio. References are "factory:<path>" or absolute paths.
class SamplePool
{
public:
    SamplePool();
    SamplePtr get (const juce::String& ref);
    juce::File resolve (const juce::String& ref) const;
    juce::String refFor (const juce::File&) const;

    juce::File factoryDir() const { return factory; }

    void setFactoryDir (const juce::File& f) { factory = f; }

    bool isAudioFile (const juce::File&) const;

    juce::AudioFormatManager& formats() { return manager; }

    // Time-stretched and pitch-shifted copy. With wait off, a copy that is not ready is made in the background: the
    // newest finished copy of the same sample (or null) is returned, and onReady is called on the message thread later.
    SamplePtr stretched (const juce::String& ref, double ratio, float semitones, bool wait = true);
    std::function<void()> onReady;
    ~SamplePool();

    void trim(); // drops samples nobody else uses
private:
    juce::AudioFormatManager manager;
    juce::File factory;
    std::map<juce::String, SamplePtr> cache;
    juce::CriticalSection lock;

    struct Stretch
    {
        juce::String ref;
        SamplePtr sample; // null while it is being made
        uint32_t used = 0;
    };

    std::map<juce::String, Stretch> stretches;
    uint32_t clock = 0;
    std::shared_ptr<std::atomic<bool>> alive { std::make_shared<std::atomic<bool>> (true) };
    juce::ThreadPool workers { juce::ThreadPoolOptions {}.withNumberOfThreads (2).withThreadName ("Stretch") };
};
}
