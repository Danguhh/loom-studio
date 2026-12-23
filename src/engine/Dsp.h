#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <numbers>
#include <vector>

// Small allocation-free DSP building blocks shared by instruments and effects.
namespace loom::dsp
{
constexpr float pi = std::numbers::pi_v<float>;
constexpr float twoPi = 2.0f * pi;

inline float dbToGain (float db)
{
    return db <= -99.0f ? 0.0f : std::pow (10.0f, db * 0.05f);
}

inline float gainToDb (float g)
{
    return g > 1.0e-6f ? 20.0f * std::log10 (g) : -120.0f;
}

inline float pitchToHz (float p)
{
    return 440.0f * std::exp2 ((p - 69.0f) / 12.0f);
}

inline float lerp (float a, float b, float t)
{
    return a + (b - a) * t;
}

inline float clamp01 (float x)
{
    return std::clamp (x, 0.0f, 1.0f);
}

struct Rng
{
    uint32_t s = 0x9e3779b9u;

    uint32_t next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }

    float bipolar() { return (float) (int32_t) next() * (1.0f / 2147483648.0f); }

    float unit() { return (float) (next() >> 8) * (1.0f / 16777216.0f); }
};

inline uint32_t hash (uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t h = a * 0x85ebca6bu ^ (b + 0x9e3779b9u) * 0xc2b2ae35u ^ (c + 0x7f4a7c15u) * 0x27d4eb2fu;
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    h *= 0x297a2d39u;
    h ^= h >> 15;
    return h;
}

inline float hashUnit (uint32_t h)
{
    return (float) (h >> 8) * (1.0f / 16777216.0f);
}

// Topology-preserving state-variable filter.
struct Svf
{
    float g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0, s1 = 0, s2 = 0;

    void set (float hz, float reso, float sr)
    {
        g = std::tan (pi * std::clamp (hz, 16.0f, sr * 0.47f) / sr);
        k = 1.41f - 1.36f * clamp01 (reso);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    void reset() { s1 = s2 = 0; }

    float low (float x)
    {
        step (x);
        return v2;
    }

    float high (float x)
    {
        step (x);
        return x - k * v1 - v2;
    }

    float band (float x)
    {
        step (x);
        return v1 * k;
    }

private:
    float v1 = 0, v2 = 0;

    void step (float x)
    {
        const float v3 = x - s2;
        v1 = a1 * s1 + a2 * v3;
        v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.0f * v1 - s1;
        s2 = 2.0f * v2 - s2;
    }
};

struct OnePole
{
    float a = 1, z = 0;

    void set (float hz, float sr) { a = 1.0f - std::exp (-twoPi * std::min (hz, sr * 0.49f) / sr); }

    float low (float x) { return z += a * (x - z); }

    float high (float x) { return x - low (x); }
};

struct DcBlock
{
    float x1 = 0, y1 = 0;

    float operator() (float x)
    {
        y1 = x - x1 + 0.9992f * y1;
        x1 = x;
        return y1;
    }
};

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1[2] {}, z2[2] {};

    float operator() (int ch, float in)
    {
        const double x = in, y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return (float) y;
    }

    void set (double B0, double B1, double B2, double A0, double A1, double A2)
    {
        b0 = B0 / A0;
        b1 = B1 / A0;
        b2 = B2 / A0;
        a1 = A1 / A0;
        a2 = A2 / A0;
    }

    static double w (double f, double sr) { return 2.0 * std::numbers::pi * std::min (f, sr * 0.49) / sr; }

    void peak (double f, double q, double db, double sr)
    {
        const double A = std::pow (10.0, db / 40.0), c = std::cos (w (f, sr)), al = std::sin (w (f, sr)) / (2 * q);
        set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }

    void shelf (double f, double db, double sr, bool high)
    {
        const double A = std::pow (10.0, db / 40.0), c = std::cos (w (f, sr)), s = std::sin (w (f, sr));
        const double be = 2 * std::sqrt (A) * s / 2 * std::sqrt (2.0), d = high ? -1.0 : 1.0;
        set (A * ((A + 1) - d * (A - 1) * c + be), d * 2 * A * ((A - 1) - d * (A + 1) * c), A * ((A + 1) - d * (A - 1) * c - be),
             (A + 1) + d * (A - 1) * c + be, d * -2 * ((A - 1) + d * (A + 1) * c), (A + 1) + d * (A - 1) * c - be);
    }

    void lowpass (double f, double q, double sr)
    {
        const double c = std::cos (w (f, sr)), al = std::sin (w (f, sr)) / (2 * q);
        set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }

    void highpass (double f, double q, double sr)
    {
        const double c = std::cos (w (f, sr)), al = std::sin (w (f, sr)) / (2 * q);
        set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }

    double magnitude (double f, double sr) const
    {
        const double om = 2.0 * std::numbers::pi * f / sr, c1 = std::cos (om), s1 = std::sin (om), c2 = std::cos (2 * om),
                     s2 = std::sin (2 * om);
        const double nr = b0 + b1 * c1 + b2 * c2, ni = b1 * s1 + b2 * s2, dr = 1 + a1 * c1 + a2 * c2, di = a1 * s1 + a2 * s2;
        return std::sqrt ((nr * nr + ni * ni) / (dr * dr + di * di));
    }
};

// Linear attack, exponential decay and release. Times reach about -40 dB.
struct Adsr
{
    enum Stage
    {
        idle,
        attack,
        decay,
        release
    };

    Stage stage = idle;
    float level = 0, aInc = 1, dMul = 0, sus = 1, rMul = 0;

    void set (float aMs, float dMs, float s, float rMs, float sr)
    {
        aInc = aMs <= 0.05f ? 1.0f : 1000.0f / (aMs * sr);
        dMul = std::exp (-4600.0f / (std::max (1.0f, dMs) * sr));
        rMul = std::exp (-4600.0f / (std::max (1.0f, rMs) * sr));
        sus = s;
    }

    void start() { stage = attack; }

    void stop()
    {
        if (stage != idle)
            stage = release;
    }

    float next()
    {
        switch (stage)
        {
        case attack:
            level += aInc;
            if (level >= 1.0f)
            {
                level = 1.0f;
                stage = decay;
            }
            break;
        case decay:
            level = sus + (level - sus) * dMul;
            if (sus <= 0.0f && level < 1.0e-4f)
            {
                level = 0;
                stage = idle;
            }
            break;
        case release:
            level *= rMul;
            if (level < 1.0e-4f)
            {
                level = 0;
                stage = idle;
            }
            break;
        case idle:
            break;
        }
        return level;
    }
};

inline float polyBlep (float t, float dt)
{
    if (t < dt)
    {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt)
    {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

// wave: 0 saw, 1 square, 2 triangle, 3 sine
inline float oscillator (int wave, float phase, float dt)
{
    switch (wave)
    {
    case 0:
        return 2.0f * phase - 1.0f - polyBlep (phase, dt);
    case 1:
    {
        float p2 = phase + 0.5f;
        if (p2 >= 1.0f)
            p2 -= 1.0f;
        return 0.8f * ((phase < 0.5f ? 1.0f : -1.0f) + polyBlep (phase, dt) - polyBlep (p2, dt));
    }
    case 2:
        return 1.0f - 4.0f * std::abs (phase - 0.5f);
    default:
        return std::sin (twoPi * phase);
    }
}

// Waveshapers with first-order antiderivative anti-aliasing.
struct Shaper
{
    double x1 = 0;

    static double lncosh (double x)
    {
        x = std::abs (x);
        return x + std::log1p (std::exp (-2.0 * x)) - 0.6931471805599453;
    }

    static double hardF (double x)
    {
        const double a = std::abs (x);
        return a <= 1.0 ? 0.5 * x * x : a - 0.5;
    }

    static double softF (double x) // integral of the cubic soft clipper
    {
        const double a = std::abs (x);
        return a <= 1.5 ? 0.5 * x * x - x * x * x * x / 27.0 : a - 0.5625;
    }

    float tanh (double x)
    {
        return run (x, [] (double v) { return std::tanh (v); }, lncosh);
    }

    float hard (double x)
    {
        return run (x, [] (double v) { return std::clamp (v, -1.0, 1.0); }, hardF);
    }

    float soft (double x)
    {
        return run (x, [] (double v) { return std::abs (v) <= 1.5 ? v - 4.0 * v * v * v / 27.0 : (v > 0 ? 1.0 : -1.0); }, softF);
    }

private:
    template <typename F, typename G>
    float run (double x, F f, G g)
    {
        const double d = x - x1;
        const double y = std::abs (d) < 1.0e-4 ? f (0.5 * (x + x1)) : (g (x) - g (x1)) / d;
        x1 = x;
        return (float) y;
    }
};

inline float hermite (const float* d, int length, double pos)
{
    const int i = (int) pos;
    if (i < 0 || i >= length)
        return 0.0f;
    const float f = (float) (pos - i);
    const float xm = i > 0 ? d[i - 1] : d[0], x0 = d[i], x1 = d[i + 1], x2 = d[i + 2]; // buffers carry guard samples
    const float c = (x1 - xm) * 0.5f, v = x0 - x1, w = c + v, a = w + v + (x2 - x0) * 0.5f, b = w + a;
    return (((a * f - b) * f + c) * f + x0);
}

struct DelayLine
{
    std::vector<float> buf;
    int pos = 0;

    void resize (int n)
    {
        buf.assign ((size_t) std::max (4, n), 0.0f);
        pos = 0;
    }

    void push (float x)
    {
        buf[(size_t) pos] = x;
        if (++pos >= (int) buf.size())
            pos = 0;
    }

    float read (int delay) const
    {
        int i = pos - delay;
        if (i < 0)
            i += (int) buf.size();
        return buf[(size_t) i];
    } // delay >= 1

    float readFrac (float d) const
    {
        const int i = (int) d;
        const float f = d - (float) i;
        return read (i) * (1 - f) + read (i + 1) * f;
    }
};
}
