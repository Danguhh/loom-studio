#pragma once
#include "../model/Params.h"
#include "Dsp.h"
#include <atomic>

namespace loom
{
class EffectProcessor
{
public:
    virtual ~EffectProcessor() = default;
    virtual void prepare (double sampleRate) = 0;
    virtual void process (float* left, float* right, int numSamples, const float* params, double bpm) = 0;

    virtual int latency() const { return 0; }

    // Musical position of the first sample of the next block, set by the engine for beat-locked effects.
    double tick = 0, ticksPerSample = 0;
    bool rolling = false;
    // Sidechain signal for the next block, or null when the effect listens to its own input.
    const float *keyL = nullptr, *keyR = nullptr;

    std::atomic<float> reduction { 0 }; // dB, for compressor and limiter displays
    static std::unique_ptr<EffectProcessor> create (EffectType);
};

// Shared by the EQ processor and its on-screen curve.
struct EqBands
{
    enum
    {
        hp1,
        hp2,
        ls,
        p1,
        p2,
        p3,
        hs,
        lp1,
        lp2,
        count
    };

    dsp::Biquad b[count];
    void set (const float* p, double sr);

    double magnitude (double hz, double sr) const
    {
        double m = 1;
        for (auto& x : b)
            m *= x.magnitude (hz, sr);
        return m;
    }
};
}
