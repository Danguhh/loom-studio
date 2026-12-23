#include "Instruments.h"
#include "Voice.h"
#include <juce_dsp/juce_dsp.h>

namespace loom
{
using namespace dsp;

//==============================================================================
struct SamplerVoice : VoiceBase
{
    double pos = 0, from = 0, to = 0, inc = 1;
    bool loop = false, gate = false, ended = false, filterOn = false;
    Adsr env;
    Svf fl, fr;
    float edge = 88;

    void start (const Context& c)
    {
        if (c.sample == nullptr)
        {
            active = false;
            return;
        }
        const float* p = c.p;
        const double a = std::min (p[SamplerP::start], p[SamplerP::end]), b = std::max (p[SamplerP::start], p[SamplerP::end]);
        from = a * c.sample->length;
        to = b * c.sample->length;
        const bool rev = p[SamplerP::reverse] > 0.5f;
        if (to - from < 2)
        {
            active = false;
            return;
        }
        pos = rev ? to - 1 : from;
        gate = p[SamplerP::mode] > 0.5f;
        loop = p[SamplerP::loop] > 0.5f && gate;
        env.set (p[SamplerP::attack], p[SamplerP::decay], p[SamplerP::sustain], p[SamplerP::release], c.sr);
        if (p[SamplerP::decay] >= 9999.0f)
            env.sus = 1.0f;
        env.start();
        edge = 0.002f * (float) c.sample->rate;
    }

    void release()
    {
        if (gate)
            env.stop();
    }

    void stopNow()
    {
        env.stop();
        env.rMul = std::min (env.rMul, 0.998f);
    }

    void control (const Context& c)
    {
        const float* p = c.p;
        inc = std::exp2 ((pitch - 60.0f + p[SamplerP::tune] + p[SamplerP::fine] * 0.01f) / 12.0f) * c.sample->rate / c.sr;
        if (p[SamplerP::reverse] > 0.5f)
            inc = -inc;
        filterOn = p[SamplerP::cutoff] < 19500.0f;
        if (filterOn)
        {
            fl.set (p[SamplerP::cutoff], p[SamplerP::reso], c.sr);
            fr.set (p[SamplerP::cutoff], p[SamplerP::reso], c.sr);
        }
    }

    void render (float* l, float* r, int n, const Context& c)
    {
        const float *dl = c.sample->chan (0), *dr = c.sample->chan (1);
        const int len = c.sample->length;
        const bool trimmed = to < len - 1 || inc < 0;
        const float g = loudness();
        for (int i = 0; i < n; ++i)
        {
            if (pos >= to || pos < from)
            {
                if (! loop)
                {
                    ended = true;
                    return;
                }
                const double span = to - from;
                pos = from + std::fmod (std::fmod (pos - from, span) + span, span);
            }
            float e = env.next() * g;
            if (! loop && trimmed)
            {
                const float left = (float) (inc > 0 ? to - pos : pos - from);
                if (left < edge)
                    e *= left / edge;
            }
            float a = hermite (dl, len, pos), b = hermite (dr, len, pos);
            if (filterOn)
            {
                a = fl.low (a);
                b = fr.low (b);
            }
            l[i] = a * e;
            r[i] = b * e;
            pos += inc;
        }
    }

    bool done() const { return ended || env.stage == Adsr::idle; }
};

struct Sampler : VoiceInstrument<SamplerVoice, 24>
{
    const Sample* last = nullptr;

    void process (float* L, float* R, int n, const float* p, const Sample* s, const NoteEvent* ev, int ne) override
    {
        // A replaced sample ends the voices that were reading the old one.
        if (s != last)
        {
            last = s;
            prepare (sr);
        }
        if (s == nullptr)
        {
            std::fill_n (L, n, 0.0f);
            std::fill_n (R, n, 0.0f);
            return;
        }
        VoiceInstrument::process (L, R, n, p, s, ev, ne);
    }
};

//==============================================================================
struct Voice808 : VoiceBase
{
    float phase = 0, amp = 1, punch = 1, clickEnv = 1, atk = 0, relMul = 1, dMul = 1, pMul = 1, cMul = 1, inc = 0;
    bool rel = false;
    Rng rng;
    Shaper shaper;
    OnePole lp, lp2;
    Svf clickF;
    DcBlock dc;

    void start (const Context& c) { clickF.set (2400, 0.1f, c.sr); }

    void release() { rel = true; }

    void stopNow() { rel = true; }

    void control (const Context& c)
    {
        const float* p = c.p;
        dMul = std::exp (-4600.0f / (p[Bass808P::decay] * c.sr));
        relMul = rel ? std::exp (-4600.0f / (p[Bass808P::release] * c.sr)) : 1.0f;
        pMul = std::exp (-3000.0f / (p[Bass808P::pitchTime] * c.sr));
        cMul = std::exp (-1.0f / (0.0035f * c.sr));
        inc = pitchToHz (pitch + punch * p[Bass808P::pitchAmt]) / c.sr;
        lp.set (p[Bass808P::tone], c.sr);
        lp2.set (p[Bass808P::tone] * 1.6f, c.sr);
    }

    void render (float* l, float* r, int n, const Context& c)
    {
        const float* p = c.p;
        const float h = p[Bass808P::harmonics], drive = 1.0f + 9.0f * p[Bass808P::drive] * p[Bass808P::drive];
        const float comp = 0.62f / std::tanh (drive * 0.9f), click = p[Bass808P::click] * 0.6f, g = loudness();
        for (int i = 0; i < n; ++i)
        {
            phase += inc;
            if (phase >= 1)
                phase -= 1;
            const float s = std::sin (twoPi * phase), tri = 1.0f - 4.0f * std::abs (phase - 0.5f);
            float x = s + h * (0.45f * std::sin (2 * twoPi * phase) * amp + 0.3f * (std::cos (twoPi * phase) * -1.0f - tri));
            atk = std::min (1.0f, atk + 0.012f);
            x = shaper.tanh (x * amp * atk * drive) * comp;
            x = lp2.low (lp.low (x));
            x += clickF.band (rng.bipolar()) * clickEnv * click;
            amp *= dMul * relMul;
            punch *= pMul;
            clickEnv *= cMul;
            l[i] = r[i] = dc (x) * g;
        }
    }

    bool done() const { return amp < 2.0e-4f; }
};

struct Bass808 : VoiceInstrument<Voice808, 1>
{
    float glideMs (const float* p) const override { return p[Bass808P::glide]; }
};

//==============================================================================
struct EPianoVoice : VoiceBase
{
    float ph = 0, ph2 = 0, inc = 0, amp = 1, fast = 1, bell = 1, rel = 1, atk = 0, dMul = 1, rMul = 1, bMul = 1, fMul = 1,
          bellRatio = 14, idxBell = 0;
    bool released = false;

    void start (const Context&) {}

    void release() { released = true; }

    void stopNow() { released = true; }

    void control (const Context& c)
    {
        const float *p = c.p, hz = pitchToHz (pitch);
        inc = hz / c.sr;
        const float key = std::exp2 ((60.0f - pitch) / 26.0f); // low notes ring longer
        dMul = std::exp (-4600.0f / (p[EPianoP::decay] * key * c.sr));
        fMul = std::exp (-4600.0f / (520.0f * key * c.sr));
        bMul = std::exp (-4600.0f / (380.0f * key * c.sr));
        rMul = released ? std::exp (-4600.0f / (p[EPianoP::release] * c.sr)) : 1.0f;
        bellRatio = hz * 14.0f < 15000.0f ? 14.0f : hz * 7.0f < 15000.0f ? 7.0f : 3.0f;
        idxBell = p[EPianoP::bell] * (0.25f + 0.75f * vel);
    }

    void render (float* l, float* r, int n, const Context& c)
    {
        const float* p = c.p;
        const float bark = p[EPianoP::bark] * vel * vel * 2.6f, body = p[EPianoP::body], g = loudness() * 0.34f;
        const float hi = clamp01 (1.0f - (pitch - 84.0f) / 24.0f);
        for (int i = 0; i < n; ++i)
        {
            ph += inc;
            if (ph >= 1)
                ph -= 1;
            ph2 += inc * bellRatio;
            ph2 -= std::floor (ph2);
            const float w = twoPi * ph;
            // Tine through an off-centre pickup: phase modulation adds even harmonics with force.
            const float tine = std::sin (w + bark * hi * fast * (std::sin (w) + 0.35f * std::cos (2 * w)));
            const float reed = std::sin (w + 0.5f * body * std::sin (2 * w) * (0.4f + 0.6f * fast)) * body * 0.5f;
            const float ting = std::sin (w + idxBell * 0.9f * bell * std::sin (twoPi * ph2)) * 0.45f
                               + std::sin (twoPi * ph2) * idxBell * bell * bell * 0.10f;
            atk = std::min (1.0f, atk + 0.006f);
            const float e = amp * rel * atk * (0.62f + 0.38f * fast) * g;
            l[i] = r[i] = (tine * 0.72f + reed + ting) * e;
            amp *= dMul;
            fast *= fMul;
            bell *= bMul;
            rel *= rMul;
        }
    }

    bool done() const { return amp * rel < 1.5e-4f; }
};

struct EPiano : VoiceInstrument<EPianoVoice, 24>
{
    float lfo = 0;
    Svf fl, fr;

    void post (float* L, float* R, int n, const Context& c) override
    {
        const float* p = c.p;
        fl.set (p[EPianoP::warmth], 0.0f, sr);
        fr.set (p[EPianoP::warmth], 0.0f, sr);
        const float d = p[EPianoP::tremDepth] * 0.8f, w = p[EPianoP::width];
        for (int i = 0; i < n; ++i)
        {
            lfo += p[EPianoP::tremRate] / sr;
            if (lfo >= 1)
                lfo -= 1;
            const float s = std::sin (twoPi * lfo), s2 = lerp (s, -s, w);
            L[i] = fl.low (L[i]) * (1.0f - d * 0.5f * (1.0f + s));
            R[i] = fr.low (R[i]) * (1.0f - d * 0.5f * (1.0f + s2));
        }
    }
};

//==============================================================================
struct AnalogVoice : VoiceBase
{
    UnisonBank a, b;
    float subPh = 0, subInc = 0;
    int w1 = 0, w2 = 0;
    Adsr amp, fenv;
    Svf fl, fr;
    Rng rng;
    float lfo = 0, volMod = 1;

    void start (const Context& c)
    {
        a.randomise (age * 2 + 1);
        b.randomise (age * 2 + 2);
        rng.s = age * 7919u + 3u;
        if (c.p[AnalogP::unison] < 1.5f)
            a.phase[0] = 0;
        amp.start();
        fenv.start();
    }

    void release()
    {
        amp.stop();
        fenv.stop();
    }

    void stopNow() { release(); }

    void control (const Context& c)
    {
        const float* p = c.p;
        amp.set (p[AnalogP::a], p[AnalogP::d], p[AnalogP::s], p[AnalogP::r], c.sr);
        fenv.set (p[AnalogP::fA], p[AnalogP::fD], p[AnalogP::fS], p[AnalogP::fR], c.sr / 16.0f);
        lfo += p[AnalogP::lfoRate] * 16.0f / c.sr;
        lfo -= std::floor (lfo);
        const float m = std::sin (twoPi * lfo) * p[AnalogP::lfoAmt];
        const int dest = juce::roundToInt (p[AnalogP::lfoDest]), uni = juce::roundToInt (p[AnalogP::unison]);
        const float pt = pitch + (dest == 0 ? m * 2.0f : 0.0f), det = p[AnalogP::detune];
        volMod = dest == 2 ? 1.0f - 0.5f * (p[AnalogP::lfoAmt] + m) : 1.0f;
        a.set (pitchToHz (pt - (uni == 1 ? det * 0.005f : 0)), uni, det, p[AnalogP::spread], c.sr);
        b.set (pitchToHz (pt + p[AnalogP::semi2] + (uni == 1 ? det * 0.005f : 0.03f)), uni, det, p[AnalogP::spread], c.sr);
        subInc = pitchToHz (pt - 12) / c.sr;
        w1 = juce::roundToInt (p[AnalogP::wave1]);
        w2 = juce::roundToInt (p[AnalogP::wave2]);
        const float fc = p[AnalogP::cutoff]
                         * std::exp2 ((fenv.next() * p[AnalogP::envAmt] * (0.4f + 0.6f * vel)
                                       + (pitch - 60) * p[AnalogP::keytrack] + (dest == 1 ? m * 36.0f : 0.0f))
                                      / 12.0f);
        fl.set (fc, p[AnalogP::reso], c.sr);
        fr.set (fc, p[AnalogP::reso], c.sr);
    }

    void render (float* l, float* r, int n, const Context& c)
    {
        const float* p = c.p;
        const float m2 = p[AnalogP::mix], m1 = 1 - m2, sub = p[AnalogP::sub], noise = p[AnalogP::noise] * 0.5f,
                    g = loudness() * 0.3f;
        for (int i = 0; i < n; ++i)
        {
            float x = 0, y = 0;
            for (int u = 0; u < a.count; ++u)
            {
                const float s1 = oscillator (w1, a.phase[u], a.inc[u]) * m1, s2 = oscillator (w2, b.phase[u], b.inc[u]) * m2;
                x += (s1 + s2) * a.gl[u];
                y += (s1 + s2) * a.gr[u];
                a.phase[u] += a.inc[u];
                if (a.phase[u] >= 1)
                    a.phase[u] -= 1;
                b.phase[u] += b.inc[u];
                if (b.phase[u] >= 1)
                    b.phase[u] -= 1;
            }
            subPh += subInc;
            if (subPh >= 1)
                subPh -= 1;
            const float mono = std::sin (twoPi * subPh) * sub + rng.bipolar() * noise;
            const float e = amp.next() * g * volMod;
            l[i] = fl.low (x + mono) * e;
            r[i] = fr.low (y + mono) * e;
        }
    }

    bool done() const { return amp.stage == Adsr::idle; }
};

struct Analog : VoiceInstrument<AnalogVoice, 16>
{
};

//==============================================================================
struct Tables
{
    static constexpr int size = 2048, frames = 16, mips = 10, numTables = 5;
    std::vector<float> data;

    Tables() : data ((size_t) (numTables * frames * mips * (size + 1)))
    {
        juce::dsp::FFT fft (11);
        std::vector<float> buf ((size_t) size * 2), amps (1025);
        for (int t = 0; t < numTables; ++t)
            for (int f = 0; f < frames; ++f)
            {
                const float pos = (float) f / (frames - 1);
                float energy = 0;
                for (int h = 1; h <= 1024; ++h)
                {
                    amps[(size_t) h] = amplitude (t, pos, h);
                    energy += amps[(size_t) h] * amps[(size_t) h];
                }
                const float norm = energy > 0 ? 0.62f / std::sqrt (energy * 0.5f) : 0;
                for (int m = 0; m < mips; ++m)
                {
                    std::fill (buf.begin(), buf.end(), 0.0f);
                    const int maxH = 1023 >> m;
                    for (int h = 1; h <= maxH; ++h)
                        buf[(size_t) h * 2 + 1] = -amps[(size_t) h] * norm * size * 0.5f; // sine phase
                    fft.performRealOnlyInverseTransform (buf.data());
                    float* d = frame (t, f, m);
                    for (int i = 0; i < size; ++i)
                        d[i] = buf[(size_t) i];
                    d[size] = d[0];
                }
            }
    }

    float* frame (int t, int f, int m) { return data.data() + (size_t) ((t * frames + f) * mips + m) * (size + 1); }

    static float amplitude (int t, float pos, int h)
    {
        const float fh = (float) h, saw = 1.0f / fh, sq = h & 1 ? 1.0f / fh : 0.0f,
                    tri = h & 1 ? ((h / 2) & 1 ? -1.0f : 1.0f) / (fh * fh) : 0.0f, sine = h == 1 ? 1.0f : 0.0f;
        switch (t)
        {
        case 0:
        {
            const float x = pos * 3;
            return x < 1 ? lerp (sine, tri, x) : x < 2 ? lerp (tri, saw, x - 1) : lerp (saw, sq * 1.3f, x - 2);
        }
        case 1:
        {
            static constexpr float v[5][3] = {
                { 730, 1090, 2440 }, { 530, 1840, 2480 }, { 390, 1990, 2550 }, { 570, 840, 2410 }, { 440, 1020, 2240 }
            };
            const float x = pos * 3.999f;
            const int i = (int) x;
            const float hz = fh * 130.8f;
            float a = 0.05f;
            for (int k = 0; k < 3; ++k)
            {
                const float c = lerp (v[i][k], v[i + 1][k], x - (float) i), d = (hz - c) / (70.0f + 0.08f * c);
                a += std::exp (-d * d * 0.5f) * (k == 0 ? 1.0f : k == 1 ? 0.7f : 0.35f);
            }
            return a * std::pow (saw, 0.45f);
        }
        case 2:
            return std::sin (pi * fh * lerp (0.5f, 0.04f, pos)) / fh;
        case 3:
        {
            const float c = lerp (1.0f, 18.0f, pos * pos), d = (fh - c) / (1.2f + 0.35f * c);
            return h > 64 ? 0 : std::exp (-d * d) + (h == 1 ? 0.5f : 0.0f);
        }
        default:
        {
            static constexpr int partial[8] = { 1, 3, 7, 11, 17, 23, 31, 43 };
            for (int k = 0; k < 8; ++k)
                if (partial[k] == h)
                {
                    const float d = (float) k - pos * 7.0f;
                    return std::exp (-d * d * 0.18f) + (k == 0 ? 0.6f : 0.0f);
                }
            return 0;
        }
        }
    }
};

static Tables& tables()
{
    static Tables t;
    return t;
}

void wavetablePreview (int t, float pos, float* out, int n)
{
    const float x = clamp01 (pos) * (Tables::frames - 1);
    const int f = std::min ((int) x, Tables::frames - 2);
    const float *a = tables().frame (t, f, 2), *b = tables().frame (t, f + 1, 2);
    for (int i = 0; i < n; ++i)
    {
        const int s = i * Tables::size / n;
        out[i] = lerp (a[s], b[s], x - (float) f);
    }
}

struct WaveVoice : VoiceBase
{
    UnisonBank u;
    Adsr amp, menv;
    Svf fl, fr;
    float lfo = 0, subPh = 0, subInc = 0, ft = 0;
    const float *t0 = nullptr, *t1 = nullptr;

    void start (const Context&)
    {
        u.randomise (age);
        lfo = Rng { age * 31337u + 5u }.unit();
        amp.start();
        menv.start();
    }

    void release()
    {
        amp.stop();
        menv.stop();
    }

    void stopNow() { release(); }

    void control (const Context& c)
    {
        const float* p = c.p;
        amp.set (p[WaveP::a], p[WaveP::d], p[WaveP::s], p[WaveP::r], c.sr);
        menv.set (p[WaveP::fA], p[WaveP::fD], p[WaveP::fS], p[WaveP::fR], c.sr / 16.0f);
        const float me = menv.next(), hz = pitchToHz (pitch);
        lfo += p[WaveP::lfoRate] * 16.0f / c.sr;
        lfo -= std::floor (lfo);
        u.set (hz, juce::roundToInt (p[WaveP::unison]), p[WaveP::detune], p[WaveP::spread], c.sr);
        subInc = hz * 0.5f / c.sr;
        const float pos = clamp01 (p[WaveP::position] + me * p[WaveP::posEnv] + std::sin (twoPi * lfo) * p[WaveP::posLfo] * 0.5f)
                          * (Tables::frames - 1);
        const int f = std::min ((int) pos, Tables::frames - 2), table = juce::roundToInt (p[WaveP::table]);
        ft = pos - (float) f;
        int mip = 0;
        while (mip < Tables::mips - 1 && (float) (1023 >> mip) * hz * 1.02f > c.sr * 0.5f)
            ++mip;
        t0 = tables().frame (table, f, mip);
        t1 = tables().frame (table, f + 1, mip);
        const float fc = p[WaveP::cutoff] * std::exp2 ((me * p[WaveP::envAmt] + (pitch - 60) * 0.3f) / 12.0f);
        fl.set (fc, p[WaveP::reso], c.sr);
        fr.set (fc, p[WaveP::reso], c.sr);
    }

    void render (float* l, float* r, int n, const Context& c)
    {
        const float sub = c.p[WaveP::sub], g = loudness() * 0.3f;
        for (int i = 0; i < n; ++i)
        {
            float x = 0, y = 0;
            for (int k = 0; k < u.count; ++k)
            {
                const float q = u.phase[k] * Tables::size;
                const int j = (int) q;
                const float f = q - (float) j;
                const float s = lerp (lerp (t0[j], t0[j + 1], f), lerp (t1[j], t1[j + 1], f), ft);
                x += s * u.gl[k];
                y += s * u.gr[k];
                u.phase[k] += u.inc[k];
                if (u.phase[k] >= 1)
                    u.phase[k] -= 1;
            }
            subPh += subInc;
            if (subPh >= 1)
                subPh -= 1;
            const float m = std::sin (twoPi * subPh) * sub, e = amp.next() * g;
            l[i] = fl.low (x + m) * e;
            r[i] = fr.low (y + m) * e;
        }
    }

    bool done() const { return amp.stage == Adsr::idle; }
};

struct Wavetable : VoiceInstrument<WaveVoice, 16>
{
};

//==============================================================================
struct BassVoice : VoiceBase
{
    float ph = 0, inc = 0, subPh = 0, env = 1, envMul = 1;
    Adsr amp;
    Svf f1, f2;
    Shaper sh;
    DcBlock dc;

    void start (const Context&) { amp.start(); }

    void release() { amp.stop(); }

    void stopNow() { release(); }

    void control (const Context& c)
    {
        const float* p = c.p;
        amp.set (p[BassP::a], p[BassP::d], p[BassP::s], p[BassP::r], c.sr);
        inc = pitchToHz (pitch) / c.sr;
        const float fc =
            p[BassP::cutoff] * std::exp2 ((env * p[BassP::envAmt] * (0.4f + 0.6f * vel) + (pitch - 36) * 0.4f) / 12.0f);
        env *= std::exp (-4600.0f * 16.0f / (p[BassP::envDecay] * c.sr));
        f1.set (fc, p[BassP::reso], c.sr);
        f2.set (fc * 1.3f, 0.0f, c.sr);
    }

    void render (float* l, float* r, int n, const Context& c)
    {
        const float* p = c.p;
        const float shape = p[BassP::shape], sub = p[BassP::sub], drive = 1 + 7 * p[BassP::drive] * p[BassP::drive],
                    comp = 0.5f / std::tanh (drive * 0.8f), g = loudness();
        for (int i = 0; i < n; ++i)
        {
            const float o = lerp (oscillator (0, ph, inc), oscillator (1, ph, inc), shape) * 0.7f;
            const float s = std::sin (twoPi * ph) * sub * 0.9f;
            ph += inc;
            if (ph >= 1)
                ph -= 1;
            const float x = f2.low (f1.low (o)) + s;
            l[i] = r[i] = dc (sh.tanh (x * drive) * comp) * amp.next() * g;
        }
    }

    bool done() const { return amp.stage == Adsr::idle; }
};

struct Bass : VoiceInstrument<BassVoice, 1>
{
    float glideMs (const float* p) const override { return p[BassP::glide]; }
};

std::unique_ptr<Instrument> Instrument::create (InstrumentType t)
{
    if (auto extra = createExtraInstrument (t))
        return extra;
    switch (t)
    {
    case InstrumentType::bass808:
        return std::make_unique<Bass808>();
    case InstrumentType::epiano:
        return std::make_unique<EPiano>();
    case InstrumentType::analog:
        return std::make_unique<Analog>();
    case InstrumentType::wavetable:
        tables();
        return std::make_unique<Wavetable>();
    case InstrumentType::bass:
        return std::make_unique<Bass>();
    default:
        break;
    }
    return std::make_unique<Sampler>();
}
}
