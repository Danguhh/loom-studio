#pragma once
#include "Instruments.h"
#include "Dsp.h"
#include <array>

// Voice allocation shared by every polyphonic and monophonic instrument.
namespace loom
{
using namespace dsp;

std::unique_ptr<Instrument> createExtraInstrument (InstrumentType); // MoreInstruments.cpp, null for the others

struct Context
{
    float sr;
    const float* p;
    const Sample* sample;
    const float* slices = nullptr;
    int numSlices = 0;
};

struct VoiceBase
{
    bool active = false, gated = false, killing = false;
    float note = 60, pitch = 60, target = 60, glideCoef = 1, vel = 1, gainL = 1, gainR = 1, killGain = 1;
    int64_t remaining = -1;
    uint32_t age = 0;

    void begin (const NoteEvent& e, uint32_t a)
    {
        active = gated = true;
        killing = false;
        killGain = 1;
        note = pitch = target = e.pitch;
        glideCoef = 1;
        vel = clamp01 (e.velocity);
        remaining = e.duration;
        age = a;
        gainL = std::cos ((e.pan + 1) * pi * 0.25f) * 1.41421f;
        gainR = std::sin ((e.pan + 1) * pi * 0.25f) * 1.41421f;
    }

    void glideTo (float t, float ms, float sr)
    {
        target = t;
        glideCoef = ms < 0.5f ? 1.0f : 1.0f - std::exp (-3.0f * 1000.0f * 16.0f / (ms * sr));
    }

    void updatePitch()
    {
        pitch += (target - pitch) * glideCoef;
        if (std::abs (target - pitch) < 0.002f)
            pitch = target;
    }

    float loudness() const { return std::pow (vel, 1.5f); }
};

// Shared voice management. V needs start(ctx, legatoFrom), release(), control(ctx),
// render(l, r, n, ctx) and done(). control runs every 16 samples.
template <typename V, int poly>
class VoiceInstrument : public Instrument
{
public:
    void prepare (double r) override
    {
        sr = (float) r;
        for (auto& v : voices)
            v = V();
    }

    bool isActive() const override
    {
        for (auto& v : voices)
            if (v.active)
                return true;
        return false;
    }

    void process (float* L, float* R, int n, const float* p, const Sample* s, const NoteEvent* ev, int ne) override
    {
        std::fill_n (L, n, 0.0f);
        std::fill_n (R, n, 0.0f);
        const Context c { sr, p, s, slices, numSlices };
        int pos = 0;
        for (int e = 0; e <= ne; ++e)
        {
            const int end = e < ne ? std::clamp (ev[e].offset, pos, n) : n;
            for (auto& v : voices)
                if (v.active)
                    renderVoice (v, L, R, pos, end, c);
            pos = end;
            if (e < ne)
                handle (ev[e], c);
        }
        post (L, R, n, c);
    }

protected:
    virtual float glideMs (const float*) const { return 0.0f; }

    virtual void post (float*, float*, int, const Context&) {}

    float sr = 44100;
    const float* slices = nullptr;
    int numSlices = 0;

private:
    void renderVoice (V& v, float* L, float* R, int from, int to, const Context& c)
    {
        const float killStep = 1.0f / (0.004f * sr);
        while (from < to && v.active)
        {
            if (v.gated && v.remaining == 0)
            {
                v.gated = false;
                v.release();
            }
            int n = std::min (16, to - from);
            if (v.gated && v.remaining > 0)
                n = (int) std::min<int64_t> (n, v.remaining);
            float l[16] {}, r[16] {};
            v.updatePitch();
            v.control (c);
            v.render (l, r, n, c);
            for (int i = 0; i < n; ++i)
            {
                if (v.killing)
                    v.killGain = std::max (0.0f, v.killGain - killStep);
                L[from + i] += l[i] * v.gainL * v.killGain;
                R[from + i] += r[i] * v.gainR * v.killGain;
            }
            if (v.remaining > 0)
                v.remaining -= n;
            if (v.done() || (v.killing && v.killGain <= 0))
                v.active = false;
            from += n;
        }
    }

    void handle (const NoteEvent& e, const Context& c)
    {
        switch (e.type)
        {
        case NoteEvent::on:
            noteOn (e, c);
            break;
        case NoteEvent::off:
            for (auto& v : voices)
                if (v.active && v.gated && std::abs (v.note - e.pitch) < 0.01f)
                {
                    v.gated = false;
                    v.remaining = -1;
                    v.release();
                }
            break;
        case NoteEvent::allOff:
            for (auto& v : voices)
                if (v.active && ! v.killing)
                {
                    v.gated = false;
                    v.remaining = -1;
                    v.stopNow();
                }
            break;
        case NoteEvent::choke:
            for (auto& v : voices)
                if (v.active)
                    v.killing = true;
            break;
        case NoteEvent::slide:
        {
            const float ms = e.duration > 0 ? (float) e.duration * 1000.0f / sr : 60.0f;
            for (auto& v : voices)
                if (v.active && ! v.killing)
                {
                    v.glideTo (e.pitch, ms, sr);
                    v.note = e.pitch;
                    if (v.gated && v.remaining >= 0 && e.duration > v.remaining)
                        v.remaining = e.duration;
                }
            break;
        }
        }
    }

    void noteOn (const NoteEvent& e, const Context& c)
    {
        if constexpr (poly == 1)
            for (auto& v : voices)
                if (v.active && v.gated && ! v.killing)
                {
                    const float g = glideMs (c.p);
                    if (g > 0.5f) // legato: glide without retriggering
                    {
                        v.glideTo (e.pitch, g, sr);
                        v.note = e.pitch;
                        v.remaining = e.duration;
                        return;
                    }
                }

        int held = 0;
        V* oldest = nullptr;
        V* freeVoice = nullptr;
        for (auto& v : voices)
        {
            if (! v.active)
            {
                if (freeVoice == nullptr)
                    freeVoice = &v;
                continue;
            }
            if (v.killing)
                continue;
            ++held;
            if (oldest == nullptr || v.age < oldest->age)
                oldest = &v;
        }
        if (held >= poly && oldest != nullptr)
            oldest->killing = true;
        if (freeVoice == nullptr)
        {
            freeVoice = &voices[0];
            for (auto& v : voices)
                if (v.killing && v.killGain < freeVoice->killGain)
                    freeVoice = &v;
        }
        *freeVoice = V();
        freeVoice->begin (e, ++counter);
        freeVoice->start (c);
    }

    std::array<V, (size_t) poly + 6> voices;
    uint32_t counter = 0;
};

struct UnisonBank
{
    float phase[7] {}, inc[7] {}, gl[7] {}, gr[7] {};
    int count = 1;

    void randomise (uint32_t seed)
    {
        Rng r { seed * 2654435761u + 77u };
        for (auto& p : phase)
            p = r.unit();
    }

    void set (float hz, int n, float cents, float spread, float sr)
    {
        count = std::clamp (n, 1, 7);
        const float norm = 1.0f / std::sqrt ((float) count);
        for (int i = 0; i < count; ++i)
        {
            const float x = count == 1 ? 0.0f : 2.0f * (float) i / (float) (count - 1) - 1.0f;
            inc[i] = std::min (0.45f, hz * std::exp2 (x * cents / 1200.0f) / sr);
            const float pan = (i & 1 ? -x : x) * spread;
            gl[i] = std::cos ((pan + 1) * pi * 0.25f) * 1.41421f * norm;
            gr[i] = std::sin ((pan + 1) * pi * 0.25f) * 1.41421f * norm;
        }
    }
};
}
