#include "Voice.h"

namespace loom
{
static inline float decayMul (float ms, float sr) // reaches -40 dB after ms
{
    return std::exp (-4600.0f / (std::max (1.0f, ms) * sr));
}

static inline void place (float pan, float& l, float& r) // equal power, unity at centre
{
    l = std::cos ((pan + 1) * pi * 0.25f) * 1.41421f;
    r = std::sin ((pan + 1) * pi * 0.25f) * 1.41421f;
}

//==============================================================================
// One slice of a sample per key.
struct ChopVoice : VoiceBase
{
    static constexpr int baseKey = 60;
    double pos = 0, from = 0, to = 0, inc = 1;
    bool hold = false, ended = false, filterOn = false;
    float semis = 0, panL = 1, panR = 1, edge = 88;
    Adsr env;
    Svf fl, fr;

    void start (const Context& c)
    {
        const int k = juce::roundToInt (note) - baseKey, n = std::max (1, c.numSlices);
        if (c.sample == nullptr || k < 0 || k >= n)
        {
            active = false;
            return;
        }
        const float a = c.numSlices > 0 ? c.slices[k] : 0.0f, b = k + 1 < c.numSlices ? c.slices[k + 1] : 1.0f;
        const int mode = juce::roundToInt (c.p[ChopP::mode]);
        from = a * c.sample->length;
        to = mode == 2 ? c.sample->length : b * c.sample->length;
        if (to - from < 2)
        {
            active = false;
            return;
        }
        hold = mode == 1;
        pos = c.p[ChopP::reverse] > 0.5f ? to - 1 : from;
        env.set (c.p[ChopP::attack], 1000, 1, c.p[ChopP::release], c.sr);
        env.start();
        edge = 0.002f * (float) c.sample->rate;
        place ((k & 1 ? 0.7f : -0.7f) * c.p[ChopP::spread], panL, panR);
    }

    void release()
    {
        if (hold)
            env.stop();
    }

    void stopNow()
    {
        env.stop();
        env.rMul = std::min (env.rMul, 0.998f);
    }

    void control (const Context& c)
    {
        // pitch - note is only non-zero while a slide note bends the slice.
        inc = std::exp2 ((pitch - note + c.p[ChopP::tune] + c.p[ChopP::fine] * 0.01f) / 12.0f) * c.sample->rate / c.sr;
        if (c.p[ChopP::reverse] > 0.5f)
            inc = -inc;
        filterOn = c.p[ChopP::cutoff] < 19500.0f;
        if (filterOn)
        {
            fl.set (c.p[ChopP::cutoff], c.p[ChopP::reso], c.sr);
            fr.set (c.p[ChopP::cutoff], c.p[ChopP::reso], c.sr);
        }
    }

    void render (float* l, float* r, int n, const Context& c)
    {
        const float *dl = c.sample->chan (0), *dr = c.sample->chan (1);
        const int len = c.sample->length;
        const float g = loudness();
        for (int i = 0; i < n; ++i)
        {
            if (pos >= to || pos < from)
            {
                ended = true;
                return;
            }
            float e = env.next() * g;
            const float left = (float) (inc > 0 ? to - pos : pos - from);
            if (left < edge)
                e *= left / edge;
            float a = hermite (dl, len, pos), b = hermite (dr, len, pos);
            if (filterOn)
            {
                a = fl.low (a);
                b = fr.low (b);
            }
            l[i] = a * e * panL;
            r[i] = b * e * panR;
            pos += inc;
        }
    }

    bool done() const { return ended || env.stage == Adsr::idle; }
};

struct Chop : VoiceInstrument<ChopVoice, 16>
{
    const Sample* last = nullptr;

    void setSlices (const float* s, int n) override
    {
        slices = s;
        numSlices = n;
    }

    void process (float* L, float* R, int n, const float* p, const Sample* s, const NoteEvent* ev, int ne) override
    {
        if (s != last)
        {
            last = s;
            prepare (sr);
        }
        VoiceInstrument::process (L, R, n, p, s, ev, ne);
    }
};

//==============================================================================
// Additive piano: stretched partials, two decay rates per partial and a noise hammer.
struct PianoVoice : VoiceBase
{
    static constexpr int maxPartials = 28;
    float re[maxPartials] {}, im[maxPartials] {}, cr[maxPartials] {}, ci[maxPartials] {}, amp[maxPartials] {}, slow[maxPartials] {},
        mFast[maxPartials] {}, mSlow[maxPartials] {}, pl[maxPartials] {}, pr[maxPartials] {};
    int count = 0;
    float rel = 1, relMul = 1, atk = 0, atkInc = 0.02f, knock = 1, knockMul = 1, knockGain = 0, sum = 1, wow = 0, lastTune = 1e9f;
    bool released = false;
    Rng rng;
    Svf body;

    void start (const Context& c)
    {
        const float* p = c.p;
        rng.s = age * 7919u + 13u;
        const float bright = p[PianoP::bright], felt = p[PianoP::felt], hz = pitchToHz (pitch);
        const float B = 0.00018f * std::exp2 ((pitch - 48.0f) / 12.0f); // string stiffness
        const float hard = clamp01 (0.25f + 0.75f * vel) * (1.0f - 0.6f * felt);
        const float roll = lerp (1.9f, 0.62f, bright) * lerp (1.35f, 0.85f, hard) + std::max (0.0f, (pitch - 72.0f) * 0.018f);
        const float ring = 9000.0f * std::exp2 ((48.0f - pitch) / 17.0f) * p[PianoP::decay];
        const float side = std::clamp ((pitch - 60.0f) / 48.0f, -0.8f, 0.8f) * p[PianoP::width];
        float energy = 0;
        for (int k = 0; k < maxPartials; ++k)
        {
            const float h = (float) (k + 1), f = hz * h * std::sqrt ((1 + B * h * h) / (1 + B));
            if (f > std::min (14000.0f, c.sr * 0.45f))
                break;
            const float strike = std::abs (std::sin (pi * h / 8.2f)) + 0.08f; // hammer at about 1/8 of the string
            const float a = std::pow (h, -roll) * strike * (1.0f - felt * clamp01 ((f - 900.0f) / 3500.0f));
            slow[k] = a * 0.28f;
            amp[k] = a * 0.72f;
            const float t = ring / (1.0f + 0.22f * h + f * 0.00022f);
            mFast[k] = decayMul (t * 0.26f, c.sr);
            mSlow[k] = decayMul (t, c.sr);
            place (std::clamp (side + ((k & 1) ? 0.35f : -0.35f) * p[PianoP::width] * clamp01 ((float) k / 6), -1.0f, 1.0f), pl[k],
                   pr[k]);
            const float ph = twoPi * rng.unit() * 0.12f;
            re[k] = std::cos (ph);
            im[k] = std::sin (ph);
            energy += a * a;
            count = k + 1;
        }
        const float norm = 0.30f / std::sqrt (std::max (1e-6f, energy));
        for (int k = 0; k < count; ++k)
        {
            amp[k] *= norm;
            slow[k] *= norm;
        }
        atkInc = 1000.0f / (lerp (0.7f, 7.0f, felt) * c.sr);
        knockGain = p[PianoP::hammer] * 0.16f * (0.4f + 0.6f * vel);
        knockMul = decayMul (lerp (34.0f, 60.0f, felt), c.sr);
        body.set (lerp (900.0f, 340.0f, felt) * std::exp2 ((pitch - 60.0f) / 60.0f), 0.25f, c.sr);
    }

    void release() { released = true; }

    void stopNow() { released = true; }

    void control (const Context& c)
    {
        const float* p = c.p;
        if (released)
            relMul = decayMul (p[PianoP::release], c.sr);
        const float worn = p[PianoP::detune];
        wow += 0.7f * 16.0f / c.sr;
        const float seedCents = (hashUnit (hash ((uint32_t) (note * 10), 7, 3)) - 0.5f) * 14.0f * worn;
        const float tune = pitch + (seedCents + 9.0f * worn * worn * std::sin (twoPi * wow)) * 0.01f;
        if (std::abs (tune - lastTune) < 0.0005f)
            return;
        lastTune = tune;
        const float hz = pitchToHz (tune), B = 0.00018f * std::exp2 ((note - 48.0f) / 12.0f);
        for (int k = 0; k < count; ++k)
        {
            const float h = (float) (k + 1), w = twoPi * std::min (hz * h * std::sqrt ((1 + B * h * h) / (1 + B)), c.sr * 0.48f) / c.sr;
            cr[k] = std::cos (w);
            ci[k] = std::sin (w);
        }
    }

    void render (float* l, float* r, int n, const Context&)
    {
        const float g = loudness() * 1.1f;
        float envl[16];
        for (int i = 0; i < n; ++i)
        {
            atk = std::min (1.0f, atk + atkInc);
            rel *= relMul;
            envl[i] = atk * rel * g;
            const float x = body.band (rng.bipolar()) * knock * knockGain * g * rel;
            knock *= knockMul;
            l[i] = r[i] = x;
        }
        sum = 0;
        float ml[16][4] {}, mr[16][4] {};
        for (int k = 0; k < count; k += 4) // four partials at a time, which the compiler turns into SIMD
        {
            float a[4], b[4], c[4], d[4], f[4], s[4], mf[4], ms[4], gl[4], gr[4];
            for (int j = 0; j < 4; ++j)
            {
                a[j] = re[k + j];
                b[j] = im[k + j];
                c[j] = cr[k + j];
                d[j] = ci[k + j];
                f[j] = amp[k + j];
                s[j] = slow[k + j];
                mf[j] = mFast[k + j];
                ms[j] = mSlow[k + j];
                gl[j] = pl[k + j];
                gr[j] = pr[k + j];
            }
            for (int i = 0; i < n; ++i)
                for (int j = 0; j < 4; ++j)
                {
                    const float t = a[j] * c[j] - b[j] * d[j];
                    b[j] = a[j] * d[j] + b[j] * c[j];
                    a[j] = t;
                    const float x = b[j] * (f[j] + s[j]);
                    f[j] *= mf[j];
                    s[j] *= ms[j];
                    ml[i][j] += x * gl[j];
                    mr[i][j] += x * gr[j];
                }
            for (int j = 0; j < 4; ++j)
            {
                const float fix = 1.5f - 0.5f * (a[j] * a[j] + b[j] * b[j]); // keeps the rotating phasor at unit length
                re[k + j] = a[j] * fix;
                im[k + j] = b[j] * fix;
                amp[k + j] = f[j];
                slow[k + j] = s[j];
                sum += f[j] + s[j];
            }
        }
        for (int i = 0; i < n; ++i)
        {
            l[i] += (ml[i][0] + ml[i][1] + ml[i][2] + ml[i][3]) * envl[i];
            r[i] += (mr[i][0] + mr[i][1] + mr[i][2] + mr[i][3]) * envl[i];
        }
    }

    bool done() const { return sum * rel < 4.0e-5f; }
};

struct Piano : VoiceInstrument<PianoVoice, 24>
{
};

//==============================================================================
struct FmVoice : VoiceBase
{
    float c1 = 0, c2 = 0, m1 = 0, m2 = 0, e1 = 1, e2 = 1, k1 = 1, k2 = 1, i1 = 0, i2 = 0, inc1 = 0, inc2 = 0, r1 = 1, r2 = 1, fb = 0, l1 = 1,
          p1 = 1, l2 = 1, p2 = 1;
    Adsr amp;

    void start (const Context&) { amp.start(); }

    void release() { amp.stop(); }

    void stopNow() { release(); }

    void control (const Context& c)
    {
        const float* p = c.p;
        amp.set (p[FmP::a], p[FmP::d], p[FmP::s], p[FmP::r], c.sr);
        const float key = std::exp2 ((60.0f - pitch) / 30.0f), det = p[FmP::detune] * 0.005f;
        inc1 = pitchToHz (pitch + det) / c.sr;
        inc2 = pitchToHz (pitch - det) / c.sr;
        r1 = p[FmP::ratio1];
        r2 = p[FmP::ratio2];
        k1 = decayMul (p[FmP::decay1] * key, c.sr);
        k2 = decayMul (p[FmP::decay2] * key, c.sr);
        // Limits the modulation so the highest strong sideband stays below the top of the spectrum.
        auto limit = [] (float index, float ratio, float inc) { return std::min (index, std::max (0.0f, 0.42f / (inc * ratio) - 1.0f / ratio)); };
        const float v = 0.35f + 0.65f * vel;
        i1 = limit (p[FmP::index1] * p[FmP::index1] * 9.0f * v, r1, inc1);
        i2 = limit (p[FmP::index2] * p[FmP::index2] * 9.0f * v, r2, inc2);
        place (-0.7f * p[FmP::width], l1, p1);
        place (0.7f * p[FmP::width], l2, p2);
    }

    void render (float* l, float* r, int n, const Context& c)
    {
        const float mix = c.p[FmP::mix], g = loudness() * 0.31f, edge = c.p[FmP::feedback] * 1.1f;
        const float a1 = std::sqrt (1 - mix), a2 = std::sqrt (mix);
        for (int i = 0; i < n; ++i)
        {
            const float x = std::sin (twoPi * c1 + i1 * e1 * std::sin (twoPi * m1)) * a1;
            fb = std::sin (twoPi * c2 + i2 * e2 * std::sin (twoPi * m2) + edge * fb);
            const float y = fb * a2, e = amp.next() * g;
            l[i] = (x * l1 + y * l2) * e;
            r[i] = (x * p1 + y * p2) * e;
            e1 *= k1;
            e2 *= k2;
            auto step = [] (float& ph, float inc)
            {
                ph += inc;
                ph -= std::floor (ph);
            };
            step (c1, inc1);
            step (c2, inc2);
            step (m1, inc1 * r1);
            step (m2, inc2 * r2);
        }
    }

    bool done() const { return amp.stage == Adsr::idle; }
};

struct Fm : VoiceInstrument<FmVoice, 20>
{
};

//==============================================================================
// Plucked string: a tuned delay loop with a damping filter, excited by a shaped noise burst.
struct PluckVoice : VoiceBase
{
    static constexpr int size = 8192;
    float buf[size];
    int w = 0, burst = 0, burstLen = 1, comb = 1;
    float ex[2] {}, damp = 0.5f, dampZ = 0, loopGain = 0.99f, delay = 100, level = 1, relG = 1, relMul = 1, gl = 1, gr = 1, apX = 0,
          apY = 0, heard = 1;
    bool released = false;
    Rng rng;
    DcBlock dc;

    void start (const Context& c)
    {
        std::fill_n (buf, size, 0.0f);
        rng.s = age * 6151u + 11u;
        const float period = c.sr / pitchToHz (pitch);
        burstLen = std::clamp ((int) period, 4, size / 2 - 8);
        burst = burstLen;
        comb = std::max (1, (int) (period * c.p[PluckP::position]));
        place ((hashUnit (hash (age, 5, 9)) * 1.6f - 0.8f) * c.p[PluckP::width], gl, gr);
        // Pre-filtered burst: softer playing and darker settings excite fewer harmonics.
        Svf f;
        f.set (lerp (700.0f, 9000.0f, c.p[PluckP::bright] * (0.35f + 0.65f * vel)), 0.0f, c.sr);
        float mean = 0;
        for (int i = 0; i < burstLen; ++i)
            mean += buf[size / 2 + i] = f.low (rng.bipolar());
        mean /= (float) burstLen;
        float peak = 1e-6f;
        // Comb from the pick position, folded around the period, removes the harmonics with a node there.
        for (int i = 0; i < burstLen; ++i)
        {
            const float a = buf[size / 2 + i] - mean, b = buf[size / 2 + (i + burstLen - comb % burstLen) % burstLen] - mean;
            buf[i] = a - 0.95f * b;
            peak += buf[i] * buf[i];
        }
        const float g = 0.34f / std::sqrt (peak / (float) burstLen);
        for (int i = 0; i < burstLen; ++i)
            buf[i] *= g;
        std::fill_n (buf + size / 2, burstLen, 0.0f);
        w = burstLen;
    }

    void release() { released = true; }

    void stopNow() { released = true; }

    void control (const Context& c)
    {
        const float *p = c.p, hz = pitchToHz (pitch);
        const float cut = std::min (c.sr * 0.45f, lerp (1500.0f, 13000.0f, p[PluckP::bright]) * (1.0f - 0.75f * p[PluckP::mute]) + hz);
        damp = 1.0f - std::exp (-twoPi * cut / c.sr);
        const float ring = p[PluckP::decay] * (1.0f - 0.95f * p[PluckP::mute]) * std::exp2 ((52.0f - pitch) / 24.0f);
        loopGain = std::pow (10.0f, -3.0f / (std::max (0.02f, ring) * hz));
        // Phase delay of the damping filter at the fundamental is taken off the loop length.
        const float om = twoPi * hz / c.sr, z = 1 - damp;
        const float lag = std::atan2 (z * std::sin (om), 1 - z * std::cos (om)) / om;
        delay = std::clamp (c.sr / hz - lag, 2.0f, (float) size - 4);
        if (released)
            relMul = decayMul (p[PluckP::release], c.sr);
    }

    void render (float* l, float* r, int n, const Context&)
    {
        const float g = (0.45f + 0.55f * vel) * loudness() * 0.95f;
        // Allpass interpolation keeps the high end intact while tuning the loop.
        const float whole = std::floor (delay - 0.3f), frac = delay - whole, ap = (1 - frac) / (1 + frac);
        const int d = (int) whole;
        for (int i = 0; i < n; ++i)
        {
            const float x = buf[(w - d + size) & (size - 1)];
            apY = ap * (x - apY) + apX;
            apX = x;
            dampZ += damp * (apY - dampZ);
            buf[w] = dampZ * loopGain;
            w = (w + 1) & (size - 1);
            relG *= relMul;
            const float y = dc (apY) * relG * g;
            heard = std::max (heard * 0.9995f, std::abs (y));
            l[i] = y * gl;
            r[i] = y * gr;
        }
    }

    bool done() const { return heard < 3.0e-5f; }
};

struct Pluck : VoiceInstrument<PluckVoice, 14>
{
    Biquad res[3];
    Shaper sh[2];
    Svf cab[2];
    bool ready = false;

    void prepare (double r) override
    {
        VoiceInstrument::prepare (r);
        for (auto& x : res)
            x = {};
        for (auto& x : cab)
            x = {};
    }

    void post (float* L, float* R, int n, const Context& c) override
    {
        const float body = c.p[PluckP::body], drive = c.p[PluckP::drive];
        res[0].peak (108, 2.2, body * 7, sr); // air and top-plate resonances of the box
        res[1].peak (215, 2.6, body * 6, sr);
        res[2].peak (2900, 0.8, -body * 5, sr);
        for (auto& q : res)
            for (int i = 0; i < n; ++i)
            {
                L[i] = q (0, L[i]);
                R[i] = q (1, R[i]);
            }
        const float amt = clamp01 (drive * 4), gain = 1 + 34 * drive * drive, comp = 0.42f / std::tanh (gain * 0.42f);
        cab[0].set (lerp (12000.0f, 4300.0f, clamp01 (drive * 2)), 0.1f, sr);
        cab[1].set (lerp (12000.0f, 4300.0f, clamp01 (drive * 2)), 0.1f, sr);
        for (int i = 0; i < n; ++i)
        {
            const float a = cab[0].low (sh[0].tanh (L[i] * gain) * comp), b = cab[1].low (sh[1].tanh (R[i] * gain) * comp);
            L[i] = lerp (L[i], a, amt);
            R[i] = lerp (R[i], b, amt);
        }
    }
};

//==============================================================================
struct StringsVoice : VoiceBase
{
    static constexpr int players = 5;
    float ph[players] {}, inc[players] {}, drift[players] {}, rate[players] {}, gl[players] {}, gr[players] {}, oct = 0, octInc = 0, octPh2 = 0,
        octInc2 = 0, vib = 0, age_ = 0;
    Adsr env;
    Svf fl, fr, noise, vl[3], vr[3];
    Rng rng;

    void start (const Context&)
    {
        rng.s = age * 48271u + 29u;
        for (int i = 0; i < players; ++i)
        {
            ph[i] = rng.unit();
            drift[i] = rng.unit();
            rate[i] = 4.7f + 1.3f * rng.unit();
        }
        env.start();
    }

    void release() { env.stop(); }

    void stopNow() { release(); }

    void control (const Context& c)
    {
        const float* p = c.p;
        env.set (p[StringsP::a], 1000, 1, p[StringsP::r], c.sr);
        age_ += 16.0f / c.sr;
        const float swell = clamp01 ((age_ - 0.18f) / 0.5f), depth = p[StringsP::vibrato] * 0.22f * swell, spread = p[StringsP::ensemble];
        for (int i = 0; i < players; ++i)
        {
            drift[i] += rate[i] * 16.0f / c.sr;
            drift[i] -= std::floor (drift[i]);
            const float x = (float) i / (players - 1) * 2 - 1;
            inc[i] = std::min (0.45f, pitchToHz (pitch + x * 0.11f * spread + std::sin (twoPi * drift[i]) * depth) / c.sr);
            place (((i * 2) % players / (float) (players - 1) * 2 - 1) * p[StringsP::width], gl[i], gr[i]);
        }
        octInc = std::min (0.45f, inc[2] * 2);
        octInc2 = std::min (0.45f, inc[3] * 2);
        const float open = env.level, tone = p[StringsP::tone];
        const float fc = lerp (700.0f, 7600.0f, tone * tone) * (0.45f + 0.55f * open) * (0.55f + 0.45f * vel) + pitchToHz (pitch) * 1.2f;
        fl.set (fc, 0.0f, c.sr);
        fr.set (fc, 0.0f, c.sr);
        noise.set (std::clamp (pitchToHz (pitch) * 5.0f, 1500.0f, 7000.0f), 0.3f, c.sr);
        static constexpr float hz[3] = { 720, 1180, 2750 }; // an open "ah"
        for (int k = 0; k < 3; ++k)
        {
            vl[k].set (hz[k], 0.86f, c.sr);
            vr[k].set (hz[k] * 1.03f, 0.86f, c.sr);
        }
    }

    void render (float* l, float* r, int n, const Context& c)
    {
        const float* p = c.p;
        const float g = loudness() * 0.095f, o = p[StringsP::octave] * 1.3f, voice = p[StringsP::formant], air = p[StringsP::air] * 0.5f;
        for (int i = 0; i < n; ++i)
        {
            float x = 0, y = 0;
            for (int k = 0; k < players; ++k)
            {
                const float s = oscillator (0, ph[k], inc[k]);
                x += s * gl[k];
                y += s * gr[k];
                ph[k] += inc[k];
                if (ph[k] >= 1)
                    ph[k] -= 1;
            }
            const float hi = oscillator (0, oct, octInc) * o, hi2 = oscillator (0, octPh2, octInc2) * o;
            oct += octInc;
            if (oct >= 1)
                oct -= 1;
            octPh2 += octInc2;
            if (octPh2 >= 1)
                octPh2 -= 1;
            const float bow = noise.band (rng.bipolar()) * air;
            const float a = fl.low (x + hi + bow), b = fr.low (y + hi2 + bow);
            float va = a * 0.12f, vb = b * 0.12f;
            static constexpr float level[3] = { 1.5f, 1.0f, 0.5f };
            if (voice > 0.001f)
                for (int k = 0; k < 3; ++k)
                {
                    va += vl[k].band (x + bow * 2) * level[k];
                    vb += vr[k].band (y + bow * 2) * level[k];
                }
            const float e = env.next() * g;
            l[i] = lerp (a, va, voice) * e;
            r[i] = lerp (b, vb, voice) * e;
        }
    }

    bool done() const { return env.stage == Adsr::idle; }
};

struct Strings : VoiceInstrument<StringsVoice, 16>
{
};

//==============================================================================
struct BrassVoice : VoiceBase
{
    float ph[3] {}, inc[3] {}, gl[3] {}, gr[3] {}, lip = 1, vib = 0, t = 0, amt[3] { 1, 0, 0 };
    Adsr env, open;
    Svf l1, l2, r1, r2, wah, wah2, breath;
    Rng rng;

    void start (const Context&)
    {
        rng.s = age * 16807u + 5u;
        for (auto& x : ph)
            x = rng.unit();
        env.start();
        open.start();
    }

    void release()
    {
        env.stop();
        open.stop();
    }

    void stopNow() { release(); }

    void control (const Context& c)
    {
        const float* p = c.p;
        const float a = p[BrassP::attack] * (1.25f - 0.5f * vel);
        env.set (a * 0.7f, 260, p[BrassP::sustain], p[BrassP::release], c.sr);
        open.set (a, 320, p[BrassP::sustain] * 0.8f, p[BrassP::release] * 0.7f, c.sr / 16.0f);
        const float o = open.next();
        t += 16.0f / c.sr;
        lip *= std::exp (-16.0f / (0.045f * c.sr));
        vib += 5.3f * 16.0f / c.sr;
        const float v = std::sin (twoPi * vib) * p[BrassP::vibrato] * 0.18f * clamp01 ((t - 0.25f) * 2.5f);
        const float base = pitch - lip * 2.2f * p[BrassP::scoop] + v, sec = p[BrassP::section];
        static constexpr float off[3] = { 0, 0.09f, -0.08f };
        amt[1] = amt[2] = sec * 0.85f;
        for (int k = 0; k < 3; ++k)
        {
            inc[k] = std::min (0.45f, pitchToHz (base + off[k] * (0.4f + 0.6f * sec)) / c.sr);
            place ((k == 0 ? 0.0f : k == 1 ? -0.85f : 0.85f) * p[BrassP::width], gl[k], gr[k]);
        }
        const float hz = pitchToHz (pitch), blare = p[BrassP::blare];
        const float fc = hz * (1.1f + (2.0f + 11.0f * blare) * o * (0.35f + 0.65f * vel)) + 180;
        for (auto* f : { &l1, &l2, &r1, &r2 })
            f->set (fc, 0.12f, c.sr);
        wah.set (1500 + 500 * o, 0.72f, c.sr);
        wah2.set (1500 + 500 * o, 0.72f, c.sr);
        breath.set (2600, 0.2f, c.sr);
    }

    void render (float* l, float* r, int n, const Context& c)
    {
        const float mute = c.p[BrassP::mute], g = loudness() * 0.36f / (1 + 0.7f * c.p[BrassP::section]);
        for (int i = 0; i < n; ++i)
        {
            float x = 0, y = 0;
            for (int k = 0; k < 3; ++k)
            {
                const float s = oscillator (0, ph[k], inc[k]) * amt[k];
                x += s * gl[k];
                y += s * gr[k];
                ph[k] += inc[k];
                if (ph[k] >= 1)
                    ph[k] -= 1;
            }
            const float puff = breath.band (rng.bipolar()) * (0.02f + 0.25f * lip * lip);
            float a = l2.low (l1.low (x + puff)), b = r2.low (r1.low (y + puff));
            if (mute > 0.001f)
            {
                a = lerp (a, wah.band (a) * 1.3f, mute);
                b = lerp (b, wah2.band (b) * 1.3f, mute);
            }
            const float e = env.next() * g;
            l[i] = a * e;
            r[i] = b * e;
        }
    }

    bool done() const { return env.stage == Adsr::idle; }
};

struct Brass : VoiceInstrument<BrassVoice, 10>
{
};

//==============================================================================
static inline float sine (float phase) // phase 0..1, linear table
{
    static const auto table = []
    {
        std::array<float, 2050> t {};
        for (int i = 0; i < 2050; ++i)
            t[(size_t) i] = (float) std::sin (2 * std::numbers::pi * i / 2048);
        return t;
    }();
    const float x = phase * 2048;
    const int i = (int) x;
    return table[(size_t) i] + (table[(size_t) i + 1] - table[(size_t) i]) * (x - (float) i);
}

struct OrganVoice : VoiceBase
{
    static constexpr int bars = 9;
    float ph[bars] {}, inc[bars] {}, perc = 1, percPh = 0, percMul = 1, click = 1, clickMul = 1;
    Adsr env;
    Rng rng;
    Svf cf;

    void start (const Context&)
    {
        rng.s = age * 69621u + 3u;
        for (auto& x : ph)
            x = rng.unit();
        env.start();
    }

    void release()
    {
        env.stop();
        click = 0.5f;
    }

    void stopNow() { release(); }

    void control (const Context& c)
    {
        static constexpr float ratio[bars] = { 0.5f, 1.4983f, 1, 2, 2.9966f, 4, 5.0397f, 5.9932f, 8 }; // tempered tonewheels
        env.set (2.5f, 1000, 1, c.p[OrganP::release], c.sr);
        const float hz = pitchToHz (pitch);
        for (int i = 0; i < bars; ++i)
        {
            float f = hz * ratio[i];
            while (f > 6000.0f) // the top octave folds back like the real wheels
                f *= 0.5f;
            inc[i] = f / c.sr;
        }
        percMul = decayMul (420, c.sr);
        clickMul = decayMul (7, c.sr);
        cf.set (2800, 0.1f, c.sr);
    }

    void render (float* l, float* r, int n, const Context& c)
    {
        const float* p = c.p;
        const float lev[bars] = { p[OrganP::sub],         p[OrganP::third],       p[OrganP::fund],
                                  p[OrganP::octave],      p[OrganP::quint],       p[OrganP::high],
                                  p[OrganP::high] * 0.5f, p[OrganP::high] * 0.4f, p[OrganP::high] * 0.7f };
        const float pc = p[OrganP::perc], ck = p[OrganP::click] * 0.35f;
        const float g = 0.10f * (0.75f + 0.25f * vel);
        for (int i = 0; i < n; ++i)
        {
            float x = 0;
            for (int k = 0; k < bars; ++k)
            {
                x += sine (ph[k]) * lev[k];
                ph[k] += inc[k];
                if (ph[k] >= 1)
                    ph[k] -= 1;
            }
            percPh += inc[4];
            if (percPh >= 1)
                percPh -= 1;
            x += sine (percPh) * perc * pc;
            perc *= percMul;
            const float k = cf.band (rng.bipolar()) * click * ck;
            click *= clickMul;
            l[i] = r[i] = (x * env.next() + k) * g;
        }
    }

    bool done() const { return env.stage == Adsr::idle && click < 0.001f; }
};

struct Organ : VoiceInstrument<OrganVoice, 16>
{
    DelayLine horn, drum;
    OnePole split;
    Shaper sh;
    DcBlock dc;
    float hornPh = 0, drumPh = 0, hornHz = 0.8f, drumHz = 0.7f;
    int quiet = 0;

    void prepare (double r) override
    {
        VoiceInstrument::prepare (r);
        horn.resize ((int) (r * 0.006) + 16);
        drum.resize ((int) (r * 0.006) + 16);
        quiet = 1 << 20;
    }

    bool isActive() const override { return VoiceInstrument::isActive() || quiet < (int) (sr * 0.01f); }

    void post (float* L, float* R, int n, const Context& c) override
    {
        quiet = VoiceInstrument::isActive() ? 0 : quiet + n;
        const bool fast = c.p[OrganP::speed] > 0.5f;
        const float depth = c.p[OrganP::depth], gain = 1 + 9 * c.p[OrganP::drive] * c.p[OrganP::drive], comp = 1 / std::pow (gain, 0.7f);
        split.set (800, sr);
        const float ramp = 1 - std::exp (-(float) n / (0.7f * sr)); // the rotors take time to change speed
        hornHz += ((fast ? 6.7f : 0.8f) - hornHz) * ramp;
        drumHz += ((fast ? 5.7f : 0.7f) - drumHz) * ramp * 0.6f;
        for (int i = 0; i < n; ++i)
        {
            const float x = dc (sh.tanh (L[i] * gain) * comp), lo = split.low (x);
            horn.push (x - lo);
            drum.push (lo);
            hornPh += hornHz / sr;
            hornPh -= std::floor (hornPh);
            drumPh += drumHz / sr;
            drumPh -= std::floor (drumPh);
            const float a = sine (hornPh), b = sine (hornPh < 0.75f ? hornPh + 0.25f : hornPh - 0.75f), d = sine (drumPh);
            const float base = 0.0012f * sr, dev = 0.00045f * sr * depth;
            L[i] = horn.readFrac (base + dev * a) * (1 + 0.4f * depth * b) + drum.readFrac (base + dev * 0.3f * d) * (1 + 0.25f * depth * d);
            R[i] = horn.readFrac (base - dev * a) * (1 - 0.4f * depth * b) + drum.readFrac (base - dev * 0.3f * d) * (1 - 0.25f * depth * d);
        }
    }
};

std::unique_ptr<Instrument> createExtraInstrument (InstrumentType t)
{
    switch (t)
    {
    case InstrumentType::chop:
        return std::make_unique<Chop>();
    case InstrumentType::piano:
        return std::make_unique<Piano>();
    case InstrumentType::fm:
        return std::make_unique<Fm>();
    case InstrumentType::pluck:
        return std::make_unique<Pluck>();
    case InstrumentType::strings:
        return std::make_unique<Strings>();
    case InstrumentType::brass:
        return std::make_unique<Brass>();
    case InstrumentType::organ:
        sine (0); // builds the table here, not on the audio thread
        return std::make_unique<Organ>();
    default:
        return {};
    }
}
}
