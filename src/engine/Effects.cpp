#include "Effects.h"
#include <array>

namespace loom
{
using namespace dsp;

void EqBands::set (const float* p, double sr)
{
    auto off = [] (Biquad& q) { q.set (1, 0, 0, 1, 0, 0); };
    if (p[EqP::hp] <= 20.5f)
    {
        off (b[hp1]);
        off (b[hp2]);
    }
    else
    {
        b[hp1].highpass (p[EqP::hp], 0.541, sr);
        b[hp2].highpass (p[EqP::hp], 1.307, sr);
    }
    if (p[EqP::lp] >= 19900.0f)
    {
        off (b[lp1]);
        off (b[lp2]);
    }
    else
    {
        b[lp1].lowpass (p[EqP::lp], 0.541, sr);
        b[lp2].lowpass (p[EqP::lp], 1.307, sr);
    }
    b[ls].shelf (p[EqP::lsF], p[EqP::lsG], sr, false);
    b[hs].shelf (p[EqP::hsF], p[EqP::hsG], sr, true);
    b[p1].peak (p[EqP::p1F], p[EqP::p1Q], p[EqP::p1G], sr);
    b[p2].peak (p[EqP::p2F], p[EqP::p2Q], p[EqP::p2G], sr);
    b[p3].peak (p[EqP::p3F], p[EqP::p3Q], p[EqP::p3G], sr);
}

struct EqFx : EffectProcessor
{
    EqBands bands;
    float smooth[EqP::count] {};
    bool first = true;
    double sr = 44100;

    void prepare (double r) override
    {
        sr = r;
        bands = {};
        first = true;
    }

    void process (float* L, float* R, int n, const float* p, double) override
    {
        bool moved = first;
        for (int i = 0; i < EqP::count; ++i)
        {
            const float d = p[i] - smooth[i];
            if (first || std::abs (d) < 1.0e-3f * std::max (1.0f, std::abs (p[i])))
            {
                moved |= smooth[i] != p[i];
                smooth[i] = p[i];
            }
            else
            {
                smooth[i] += d * 0.12f;
                moved = true;
            }
        }
        first = false;
        if (moved)
            bands.set (smooth, sr);
        for (auto& q : bands.b)
            for (int i = 0; i < n; ++i)
            {
                L[i] = q (0, L[i]);
                R[i] = q (1, R[i]);
            }
    }
};

struct CompFx : EffectProcessor
{
    float sr = 44100, env = 0;

    void prepare (double r) override
    {
        sr = (float) r;
        env = 0;
    }

    void process (float* L, float* R, int n, const float* p, double) override
    {
        const float th = p[CompP::threshold], slope = 1.0f / p[CompP::ratio] - 1.0f, knee = p[CompP::knee], mix = p[CompP::mix],
                    mk = dbToGain (p[CompP::makeup]);
        const float at = std::exp (-1000.0f / (p[CompP::attack] * sr)), re = std::exp (-1000.0f / (p[CompP::release] * sr));
        const float *kl = keyL != nullptr ? keyL : L, *kr = keyR != nullptr ? keyR : R;
        float most = 0;
        for (int i = 0; i < n; ++i)
        {
            const float over = gainToDb (std::max (std::abs (kl[i]), std::abs (kr[i]))) - th;
            float gr = 0;
            if (over > knee * 0.5f)
                gr = slope * over;
            else if (knee > 0 && over > -knee * 0.5f)
            {
                const float x = over + knee * 0.5f;
                gr = slope * x * x / (2 * knee);
            }
            env = gr < env ? gr + (env - gr) * at : gr + (env - gr) * re;
            const float g = (1 - mix) + mix * mk * dbToGain (env);
            L[i] *= g;
            R[i] *= g;
            most = std::min (most, env);
        }
        reduction = -most;
    }
};

struct SatFx : EffectProcessor
{
    Shaper s[2];
    OnePole t[2];
    float sr = 44100, dry1[2] {}, dr = -1, og = -1;

    void prepare (double r) override
    {
        sr = (float) r;
        for (auto& x : t)
            x = {};
        for (auto& x : s)
            x = {};
        dr = og = -1;
    }

    void process (float* L, float* R, int n, const float* p, double) override
    {
        const int mode = juce::roundToInt (p[SatP::mode]);
        const float mix = p[SatP::mix], drv = dbToGain (p[SatP::drive]);
        // The clippers keep unity ceiling; warm mode is compensated for level.
        const float out = dbToGain (p[SatP::output]) * (mode == 0 ? std::pow (drv, -0.55f) : 1.0f);
        if (dr < 0)
        {
            dr = drv;
            og = out;
        }
        const float dStep = (drv - dr) / (float) n, oStep = (out - og) / (float) n;
        const bool tone = p[SatP::tone] < 19500.0f;
        for (auto& x : t)
            x.set (p[SatP::tone], sr);
        float* ch[2] = { L, R };
        for (int i = 0; i < n; ++i)
        {
            dr += dStep;
            og += oStep;
            for (int c = 0; c < 2; ++c)
            {
                const float x = ch[c][i];
                float y = mode == 0 ? s[c].tanh (x * dr) : mode == 1 ? s[c].soft (x * dr) : s[c].hard (x * dr);
                if (tone)
                    y = t[c].low (y);
                const float dry = 0.5f * (x + dry1[c]); // matches the shaper's half-sample delay
                dry1[c] = x;
                ch[c][i] = mix < 0.001f ? x : dry + (y * og - dry) * mix;
            }
        }
    }
};

struct ChorusFx : EffectProcessor
{
    DelayLine d[2];
    float sr = 44100, ph = 0, depth = -1;

    void prepare (double r) override
    {
        sr = (float) r;
        for (auto& x : d)
            x.resize ((int) (sr * 0.05f));
        depth = -1;
    }

    void process (float* L, float* R, int n, const float* p, double) override
    {
        const float mix = p[ChorusP::mix] * 0.7f, target = p[ChorusP::depth] * 0.004f * sr, base = 0.011f * sr;
        if (depth < 0)
            depth = target;
        for (int i = 0; i < n; ++i)
        {
            depth += (target - depth) * 0.0005f;
            ph += p[ChorusP::rate] / sr;
            if (ph >= 1)
                ph -= 1;
            d[0].push (L[i]);
            d[1].push (R[i]);
            const float a = std::sin (twoPi * ph), b = std::sin (twoPi * (ph + 0.25f)), c = std::sin (twoPi * (ph * 1.0f + 0.5f));
            const float wl = d[0].readFrac (base + depth * a) + 0.6f * d[1].readFrac (base * 1.6f + depth * b);
            const float wr = d[1].readFrac (base + depth * c) + 0.6f * d[0].readFrac (base * 1.6f - depth * b);
            L[i] = L[i] * (1 - mix * 0.5f) + wl * mix;
            R[i] = R[i] * (1 - mix * 0.5f) + wr * mix;
        }
    }
};

struct DelayFx : EffectProcessor
{
    DelayLine d[2];
    OnePole lo[2], hi[2];
    float sr = 44100, time = -1;

    void prepare (double r) override
    {
        sr = (float) r;
        for (auto& x : d)
            x.resize ((int) (sr * 8) + 4);
        for (auto& x : lo)
            x = {};
        for (auto& x : hi)
            x = {};
        time = -1;
    }

    void process (float* L, float* R, int n, const float* p, double bpm) override
    {
        static constexpr float beats[8] = { 0.25f, 1.0f / 3, 0.5f, 0.75f, 1, 1.5f, 2, 4 };
        const float target =
            std::min (sr * 8 - 8, (float) (beats[std::clamp (juce::roundToInt (p[DelayP::time]), 0, 7)] * 60.0 / bpm * sr));
        if (time < 0)
            time = target;
        const float fb = p[DelayP::feedback], mix = p[DelayP::mix];
        const bool pp = p[DelayP::pingpong] > 0.5f;
        for (int c = 0; c < 2; ++c)
        {
            lo[c].set (p[DelayP::lowcut], sr);
            hi[c].set (p[DelayP::highcut], sr);
        }
        for (int i = 0; i < n; ++i)
        {
            time += (target - time) * 0.0006f;
            if (std::abs (target - time) < 0.01f)
                time = target;
            const float a = d[0].readFrac (time), b = d[1].readFrac (time);
            float il = L[i], ir = R[i];
            if (pp)
            {
                il = 0.5f * (L[i] + R[i]);
                ir = 0;
            }
            const float fl = pp ? b : a, fr = pp ? a : b;
            d[0].push (hi[0].low (lo[0].high (il + fl * fb)));
            d[1].push (hi[1].low (lo[1].high (ir + fr * (pp ? 1.0f : fb))));
            L[i] = L[i] * (1 - mix) + a * mix;
            R[i] = R[i] * (1 - mix) + b * mix;
        }
    }
};

struct ReverbFx : EffectProcessor
{
    static constexpr int lines = 8;
    DelayLine pre[2], ap[4], d[lines];
    OnePole damp[lines], lc[2];
    float sr = 44100, size = -1, lfo = 0;

    void prepare (double r) override
    {
        sr = (float) r;
        size = -1;
        lfo = 0;
        for (auto& x : pre)
            x.resize ((int) (sr * 0.16f) + 8);
        for (auto& x : ap)
            x.resize ((int) (sr * 0.03f));
        for (auto& x : d)
            x.resize ((int) (sr * 0.16f));
        for (auto& x : damp)
            x = {};
        for (auto& x : lc)
            x = {};
    }

    void process (float* L, float* R, int n, const float* p, double) override
    {
        static constexpr float base[lines] = { 0.0297f, 0.0371f, 0.0411f, 0.0437f, 0.0533f, 0.0617f, 0.0677f, 0.0731f };
        static constexpr float apMs[4] = { 0.00472f, 0.00361f, 0.01273f, 0.00931f };
        const float target = 0.35f + 1.35f * p[ReverbP::size];
        if (size < 0)
            size = target;
        const int preS = 1 + (int) (p[ReverbP::predelay] * 0.001f * sr);
        for (auto& x : damp)
            x.set (p[ReverbP::damping], sr);
        for (auto& x : lc)
            x.set (p[ReverbP::lowcut], sr);
        const float mix = p[ReverbP::mix], width = p[ReverbP::width], dry = std::min (1.0f, 2.0f * (1 - mix)),
                    wet = std::min (1.0f, 2.0f * mix);
        float fb[lines], len[lines];
        for (int k = 0; k < lines; ++k)
        {
            len[k] = base[k] * size * sr;
            fb[k] = std::pow (10.0f, -3.0f * len[k] / (p[ReverbP::decay] * sr));
        }
        for (int i = 0; i < n; ++i)
        {
            size += (target - size) * 0.0002f;
            lfo += 0.7f / sr;
            if (lfo >= 1)
                lfo -= 1;
            pre[0].push (lc[0].high (L[i]));
            pre[1].push (lc[1].high (R[i]));
            float in[2] = { pre[0].read (preS), pre[1].read (preS) };
            for (int a = 0; a < 4; ++a)
            {
                float& x = in[a & 1];
                const float z = ap[a].read ((int) (apMs[a] * sr)), v = x - 0.62f * z;
                ap[a].push (v);
                x = z + 0.62f * v;
            }
            float y[lines], sum = 0;
            const float m = std::sin (twoPi * lfo) * 0.0003f * sr;
            for (int k = 0; k < lines; ++k)
            {
                y[k] = damp[k].low (d[k].readFrac (std::max (2.0f, len[k] + ((k & 1) ? m : -m) + 0.0004f * sr))) * fb[k];
                sum += y[k];
            }
            sum *= 2.0f / lines; // Householder feedback matrix
            for (int k = 0; k < lines; ++k)
                d[k].push (y[k] - sum + in[k & 1] * ((k & 2) ? -0.5f : 0.5f));
            float l = (y[0] - y[2] + y[4] - y[6]) * 0.62f, r = (y[1] - y[3] + y[5] - y[7]) * 0.62f;
            const float mid = 0.5f * (l + r), side = 0.5f * (l - r) * width;
            l = mid + side;
            r = mid - side;
            L[i] = L[i] * dry + l * wet;
            R[i] = R[i] * dry + r * wet;
        }
    }
};

// Sliding-window minimum followed by a box filter of the same length: the gain always
// reaches its target before the peak leaves the delay, so the ceiling is never exceeded.
struct LimiterFx : EffectProcessor
{
    float sr = 44100, rel = 1, gain = -1;
    int look = 64, w = 0;
    double sum = 0;
    std::vector<float> dl, dr, box, qv;
    std::vector<int64_t> qi;
    int qh = 0, qt = 0;
    int64_t t = 0;
    float p1[2] {}, p2[2] {}, p3[2] {};

    int latency() const override { return look; }

    void prepare (double r) override
    {
        sr = (float) r;
        look = std::max (16, (int) (0.0015 * r));
        dl.assign ((size_t) look, 0);
        dr = dl;
        box.assign ((size_t) look, 1.0f);
        qv.assign ((size_t) look + 2, 0);
        qi.assign ((size_t) look + 2, 0);
        w = qh = qt = 0;
        t = 0;
        sum = look;
        rel = 1;
        gain = -1;
        std::fill_n (p1, 2, 0.0f);
        std::fill_n (p2, 2, 0.0f);
        std::fill_n (p3, 2, 0.0f);
    }

    float peak (int c, float x) // sample peak plus an estimate halfway between samples
    {
        const float mid = (-p3[c] + 9.0f * (p2[c] + p1[c]) - x) * 0.0625f, m = std::max (std::abs (x), std::abs (mid));
        p3[c] = p2[c];
        p2[c] = p1[c];
        p1[c] = x;
        return m;
    }

    void process (float* L, float* R, int n, const float* p, double) override
    {
        const float target = dbToGain (p[LimiterP::gain]), ceil = dbToGain (p[LimiterP::ceiling]),
                    rc = 1.0f - std::exp (-1000.0f / (p[LimiterP::release] * sr));
        if (gain < 0)
            gain = target;
        const float gs = (target - gain) / (float) n;
        const int cap = (int) qv.size();
        float least = 1;
        for (int i = 0; i < n; ++i)
        {
            gain += gs;
            const float l = L[i] * gain, r = R[i] * gain, pk = std::max (peak (0, l), peak (1, r)),
                        need = pk > ceil ? ceil / pk : 1.0f;
            while (qh != qt && qv[(size_t) ((qt + cap - 1) % cap)] >= need)
                qt = (qt + cap - 1) % cap;
            qv[(size_t) qt] = need;
            qi[(size_t) qt] = t;
            qt = (qt + 1) % cap;
            while (qi[(size_t) qh] <= t - look)
                qh = (qh + 1) % cap;
            ++t;
            const float mn = qv[(size_t) qh];
            rel = mn < rel ? mn : rel + (mn - rel) * rc;
            sum += rel - box[(size_t) w];
            box[(size_t) w] = rel;
            const float g = std::min (1.0f, (float) (sum / look));
            const float ol = dl[(size_t) w], orr = dr[(size_t) w];
            dl[(size_t) w] = l;
            dr[(size_t) w] = r;
            if (++w == look)
            {
                w = 0;
                double s = 0;
                for (float b : box)
                    s += b;
                sum = s;
            }
            L[i] = std::clamp (ol * g, -ceil, ceil);
            R[i] = std::clamp (orr * g, -ceil, ceil);
            least = std::min (least, g);
        }
        reduction = -gainToDb (least);
    }
};

// Records the current window of beats and plays it back slower, chopped or backwards.
struct BendFx : EffectProcessor
{
    std::vector<float> buf[2][2]; // two windows, stereo
    float sr = 44100, wet = 0;
    int now = 0, w = 0, filled[2] {}, lastSlice = 0;
    double lastWindow = -1;
    bool started = false;
    float held[2] {}, last[2] {}, before[2] {}, input[2] {}, blend = 0;

    void prepare (double r) override
    {
        sr = (float) r;
        for (auto& a : buf)
            for (auto& b : a)
                b.assign ((size_t) (r * 26), 0.0f); // four bars at 40 BPM
        reset();
    }

    void reset()
    {
        now = w = lastSlice = 0;
        filled[0] = filled[1] = 0;
        lastWindow = -1;
        wet = blend = 0;
        for (auto* x : { held, last, before, input })
            x[0] = x[1] = 0;
    }

    float at (int b, int c, double p) const
    {
        const int i = (int) p;
        if (i < 0 || i + 1 >= filled[b])
            return 0;
        const float f = (float) (p - i);
        return buf[b][c][(size_t) i] * (1 - f) + buf[b][c][(size_t) i + 1] * f;
    }

    void process (float* L, float* R, int n, const float* p, double) override
    {
        static constexpr double windows[4] = { 1920, 3840, 7680, 15360 }, slices[5] = { 120, 240, 480, 720, 960 };
        if (! rolling || ticksPerSample <= 0)
        {
            if (lastWindow >= 0)
                reset();
            return;
        }
        const int mode = juce::roundToInt (p[BendP::mode]), cap = (int) buf[0][0].size();
        const double win = windows[std::clamp (juce::roundToInt (p[BendP::length]), 0, 3)],
                     slice = slices[std::clamp (juce::roundToInt (p[BendP::slice]), 0, 4)] / ticksPerSample;
        const float mix = p[BendP::mix], step = 1.0f / (0.004f * sr);
        for (int i = 0; i < n; ++i)
        {
            const double t = tick + i * ticksPerSample, k = std::floor (t / win + 1e-9), inside = std::max (0.0, (t - k * win) / ticksPerSample);
            bool jump = false;
            if (k != lastWindow)
            {
                // Joining mid-window (after a seek) waits for the next one, because nothing has been recorded yet.
                now ^= 1;
                filled[now] = 0;
                w = 0;
                lastWindow = k;
                started = inside < 2;
                before[0] = input[0];
                before[1] = input[1];
                jump = true;
                lastSlice = 0;
            }
            input[0] = L[i];
            input[1] = R[i];
            if (w < cap)
            {
                buf[now][0][(size_t) w] = L[i];
                buf[now][1][(size_t) w] = R[i];
                filled[now] = ++w;
            }
            float a = L[i], b = R[i];
            const double pos = w - 1;
            if (started && mode == 0)
            {
                a = at (now, 0, pos * 0.5);
                b = at (now, 1, pos * 0.5);
                if (pos < 2)
                {
                    a = L[i];
                    b = R[i];
                }
            }
            else if (started && mode == 1)
            {
                const int s = (int) (pos / slice);
                if (s != lastSlice)
                {
                    lastSlice = s;
                    jump = true;
                }
                if (s > 0)
                {
                    a = at (now, 0, pos - s * slice);
                    b = at (now, 1, pos - s * slice);
                }
            }
            else if (mode == 2)
            {
                const int old = now ^ 1;
                a = at (old, 0, filled[old] - 2 - pos);
                b = at (old, 1, filled[old] - 2 - pos);
            }
            if (jump) // cover the splice, measured against what led into the new audio so that its attack stays whole
            {
                blend = 1;
                held[0] = last[0] - (mode == 2 ? a : before[0]);
                held[1] = last[1] - (mode == 2 ? b : before[1]);
            }
            a += held[0] * blend * blend;
            b += held[1] * blend * blend;
            blend = std::max (0.0f, blend - step);
            last[0] = a;
            last[1] = b;
            wet += (mix - wet) * 0.002f;
            L[i] += (a - L[i]) * wet;
            R[i] += (b - R[i]) * wet;
        }
    }
};

struct PumpFx : EffectProcessor
{
    float sr = 44100, gain = 1;

    void prepare (double r) override
    {
        sr = (float) r;
        gain = 1;
    }

    void process (float* L, float* R, int n, const float* p, double) override
    {
        static constexpr double rates[4] = { 480, 960, 1920, 3840 };
        const double len = rates[std::clamp (juce::roundToInt (p[PumpP::rate]), 0, 3)];
        const float depth = p[PumpP::depth], hold = p[PumpP::hold], curve = lerp (0.5f, 3.0f, p[PumpP::shape]),
                    smooth = 1 - std::exp (-1.0f / (0.0015f * sr));
        float low = 1;
        for (int i = 0; i < n; ++i)
        {
            float g = 1;
            if (rolling)
            {
                const double t = (tick + i * ticksPerSample) / len;
                const float x = std::clamp (((float) (t - std::floor (t)) - hold) / std::max (0.05f, 0.85f - hold), 0.0f, 1.0f);
                g = 1 - depth * (1 - std::pow (x, curve));
            }
            gain += (g - gain) * smooth;
            L[i] *= gain;
            R[i] *= gain;
            low = std::min (low, gain);
        }
        reduction = -gainToDb (low);
    }
};

std::unique_ptr<EffectProcessor> EffectProcessor::create (EffectType t)
{
    switch (t)
    {
    case EffectType::compressor:
        return std::make_unique<CompFx>();
    case EffectType::saturator:
        return std::make_unique<SatFx>();
    case EffectType::chorus:
        return std::make_unique<ChorusFx>();
    case EffectType::delay:
        return std::make_unique<DelayFx>();
    case EffectType::reverb:
        return std::make_unique<ReverbFx>();
    case EffectType::limiter:
        return std::make_unique<LimiterFx>();
    case EffectType::bend:
        return std::make_unique<BendFx>();
    case EffectType::pump:
        return std::make_unique<PumpFx>();
    case EffectType::eq:
    case EffectType::count:
    case EffectType::plugin:
        break;
    }
    return std::make_unique<EqFx>();
}
}
