#pragma once
#include "Engine.h"

namespace loom
{
struct RenderSettings
{
    enum class Range
    {
        song,
        loop,
        pattern
    };
    enum class Tail
    {
        ring,
        cut,
        wrap
    }; // wrap folds the tail onto the start for seamless loops
    enum class Format
    {
        wav,
        flac,
        mp3 // 320 kbit/s
    };
    Range range = Range::song;
    Format format = Format::wav;
    Tail tail = Tail::ring;
    int patternId = 0;
    double sampleRate = 48000;
    int bits = 24; // 16, 24 or 32 (float)
    bool dither = true, normalise = false, stems = false;
};

struct RenderResult
{
    juce::Result status = juce::Result::ok();
    juce::Array<juce::File> files;
    juce::StringArray missingPlugins; // these were silent or passed the sound through
    double seconds = 0;
    float peakDb = -100, lufs = -100, truePeakDb = -100;
};

const char* extensionFor (RenderSettings::Format); // "wav"

// Offline rendering on a private engine. Safe to run on a background thread.
// progress is called with 0..1 and returns false to cancel.
RenderResult renderToFile (const Project&, SamplePool&, const juce::File& target, const RenderSettings&,
                          const std::function<bool (double)>& progress = {});
bool renderToBuffer (const Project&, SamplePool&, const RenderSettings&, juce::AudioBuffer<float>& out,
                     const std::function<bool (double)>& progress = {}, std::map<int, juce::AudioBuffer<float>>* stems = nullptr,
                     juce::StringArray* missingPlugins = nullptr);
}
