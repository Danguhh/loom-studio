#pragma once
#include "Samples.h"

// Offline analysis and processing of whole samples. Everything runs locally.
namespace loom::audio
{
// Changes length by ratio (2 = twice as long) and pitch in semitones, independently.
// Phase-locked vocoder with transient resets; both channels share one phase rotation, so the stereo image is kept.
SamplePtr stretch (const Sample&, double ratio, float semitones);

// Attack positions in samples, strongest changes first filtered by sensitivity (0..1), then sorted.
std::vector<int> transients (const Sample&, float sensitivity = 0.5f);

struct Tempo
{
    double bpm = 0;       // 0 = no steady pulse found
    double beats = 0;     // length of the sample in beats at that tempo
    bool loop = false;    // the length is a whole number of bars, so it is very likely a loop
};

Tempo detectTempo (const Sample&);

struct Key
{
    int root = -1; // -1 = not tonal enough to say
    bool minor = false;
    float confidence = 0;
};

Key detectKey (const Sample&);

// Slice starts as 0..1 positions; the first is always 0. At most 64.
std::vector<float> sliceAtTransients (const Sample&, float sensitivity);
std::vector<float> sliceEvenly (int count);
}
