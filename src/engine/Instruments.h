#pragma once
#include "../model/Params.h"
#include "../model/Samples.h"

namespace loom
{
constexpr int chunkSize = 64; // internal processing block

struct NoteEvent
{
    enum Type
    {
        on,
        off,
        slide,
        choke,
        allOff
    };

    int offset = 0;
    Type type = on;
    float pitch = 60, velocity = 0.8f, pan = 0;
    int64_t duration = -1; // samples, -1 = until note off
};

class Instrument
{
public:
    virtual ~Instrument() = default;
    virtual void prepare (double sampleRate) = 0;
    // Overwrites left/right. params stays valid for the call only. Never allocates.
    virtual void process (float* left, float* right, int numSamples, const float* params, const Sample* sample,
                          const NoteEvent* events, int numEvents) = 0;
    virtual bool isActive() const = 0;

    virtual void setSlices (const float*, int) {} // audio thread, before process; positions 0..1, sorted, first is 0

    static std::unique_ptr<Instrument> create (InstrumentType);
};

// One bandlimited wavetable frame for display, 0..1 position.
void wavetablePreview (int table, float position, float* out, int numPoints);
}
