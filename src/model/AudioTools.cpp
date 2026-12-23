#include "AudioTools.h"
#include <juce_dsp/juce_dsp.h>
#include <complex>
#include <numbers>

namespace loom::audio
{
using Cpx = std::complex<float>;

SamplePtr stretch (const Sample& in, double ratio, float semis)
{
    // Pitch comes from the playback rate, so the audio is stretched by the extra amount that this takes away.
    const double shift = std::exp2 (semis / 12.0);
    ratio = juce::jlimit (0.1, 10.0, ratio * shift);
    auto out = std::make_shared<Sample>();
    out->ref = in.ref;
    out->name = in.name;
    out->rate = in.rate * shift;
    const int chans = in.audio.getNumChannels();
    out->length = juce::jmax (1, (int) std::llround (in.length * ratio));
    out->audio.setSize (chans, out->length + 4);
    out->audio.clear();
    if (std::abs (ratio - 1) < 1e-6)
    {
        for (int c = 0; c < chans; ++c)
            out->audio.copyFrom (c, 0, in.audio, c, 0, juce::jmin (in.length, out->length));
        out->buildPeaks();
        return out;
    }

    const int order = in.rate > 60000 ? 13 : 12, N = 1 << order, hop = N / 4, bins = N / 2 + 1;
    juce::dsp::FFT fft (order);
    std::vector<float> win ((size_t) N), norm ((size_t) out->length + (size_t) N * 2, 0.0f);
    for (int i = 0; i < N; ++i)
        win[(size_t) i] = 0.5f - 0.5f * (float) std::cos (2 * std::numbers::pi * i / N);
    std::vector<std::vector<float>> acc ((size_t) chans, std::vector<float> (norm.size(), 0.0f));
    std::vector<Cpx> t ((size_t) N), spec ((size_t) N), prev ((size_t) N);
    std::vector<std::vector<Cpx>> ch ((size_t) chans, std::vector<Cpx> ((size_t) N));
    std::vector<Cpx> now ((size_t) bins), before ((size_t) bins), rot ((size_t) bins, Cpx (1, 0)), lastOut ((size_t) bins, Cpx (1, 0));
    std::vector<float> mag ((size_t) bins);

    auto load = [&] (int c, double centre, std::vector<Cpx>& dst)
    {
        const int start = (int) std::llround (centre) - N / 2;
        const float* d = in.audio.getReadPointer (c);
        for (int i = 0; i < N; ++i)
        {
            const int k = start + i;
            t[(size_t) i] = { k >= 0 && k < in.length ? d[k] * win[(size_t) i] : 0.0f, 0.0f };
        }
        fft.perform (t.data(), dst.data(), false);
    };

    std::vector<int> attacks = transients (in, 0.55f);
    size_t nextAttack = 0;
    bool first = true;
    std::vector<int> peaks;
    for (int64_t k = 0; k * hop < out->length + N / 2; ++k)
    {
        const double to = (double) k * hop;
        const double from = to / ratio;
        // Reset phases on the frame that contains an attack, so drums stay sharp.
        bool reset = first;
        while (nextAttack < attacks.size() && attacks[nextAttack] <= from + hop / ratio * 0.5)
        {
            reset = true;
            ++nextAttack;
        }
        first = false;
        for (int c = 0; c < chans; ++c)
            load (c, from, ch[(size_t) c]);
        for (int b = 0; b < bins; ++b)
        {
            now[(size_t) b] = ch[0][(size_t) b];
            if (chans > 1)
            {
                // Sum the channels in phase per bin: a plain mono sum would cancel wide material.
                const Cpx r = ch[1][(size_t) b];
                const float dot = (now[(size_t) b] * std::conj (r)).real();
                now[(size_t) b] += dot < 0 ? -r : r;
            }
            mag[(size_t) b] = std::norm (now[(size_t) b]);
        }
        if (reset)
            std::fill (rot.begin(), rot.end(), Cpx (1, 0));
        else
        {
            // Phase advance measured directly between two input frames one output hop apart.
            load (0, from - hop, prev);
            for (int b = 0; b < bins; ++b)
                before[(size_t) b] = prev[(size_t) b];
            if (chans > 1)
            {
                load (1, from - hop, prev);
                for (int b = 0; b < bins; ++b)
                {
                    const Cpx l = ch[0][(size_t) b], r = ch[1][(size_t) b];
                    before[(size_t) b] += (l * std::conj (r)).real() < 0 ? -prev[(size_t) b] : prev[(size_t) b];
                }
            }
            peaks.clear();
            for (int b = 2; b < bins - 2; ++b)
            {
                const float m = mag[(size_t) b];
                if (m > mag[(size_t) b - 1] && m >= mag[(size_t) b + 1] && m > mag[(size_t) b - 2] && m >= mag[(size_t) b + 2])
                    peaks.push_back (b);
            }
            if (peaks.empty())
                std::fill (rot.begin(), rot.end(), Cpx (1, 0));
            for (size_t i = 0; i < peaks.size(); ++i)
            {
                // Output phase at the peak = last output phase + advance; its rotation is applied to the whole lobe.
                const size_t p = (size_t) peaks[i];
                const Cpx y = lastOut[p] * now[p] * std::conj (before[p]);
                Cpx z = y * std::conj (now[p]);
                const float a = std::abs (z);
                z = a > 1e-20f ? z / a : Cpx (1, 0);
                const int lo = i == 0 ? 0 : (peaks[i - 1] + peaks[i]) / 2 + 1, hi = i + 1 < peaks.size() ? (peaks[i] + peaks[i + 1]) / 2 : bins - 1;
                for (int b = lo; b <= hi; ++b)
                    rot[(size_t) b] = z;
            }
        }
        for (int b = 0; b < bins; ++b)
        {
            const Cpx y = now[(size_t) b] * rot[(size_t) b];
            const float a = std::abs (y);
            lastOut[(size_t) b] = a > 1e-20f ? y / a : Cpx (1, 0);
        }
        const int64_t at = k * hop; // output index of this frame inside acc, which is shifted by N/2
        for (int c = 0; c < chans; ++c)
        {
            auto& s = ch[(size_t) c];
            for (int b = 0; b < bins; ++b)
                s[(size_t) b] *= rot[(size_t) b];
            s[0] = s[0].real();
            s[(size_t) N / 2] = s[(size_t) N / 2].real();
            for (int b = 1; b < N / 2; ++b)
                s[(size_t) (N - b)] = std::conj (s[(size_t) b]);
            fft.perform (s.data(), spec.data(), true);
            for (int i = 0; i < N; ++i)
                if (at + i < (int64_t) norm.size())
                    acc[(size_t) c][(size_t) (at + i)] += spec[(size_t) i].real() * win[(size_t) i];
        }
        for (int i = 0; i < N; ++i)
            if (at + i < (int64_t) norm.size())
                norm[(size_t) (at + i)] += win[(size_t) i] * win[(size_t) i];
    }
    for (int c = 0; c < chans; ++c)
    {
        auto* d = out->audio.getWritePointer (c);
        for (int i = 0; i < out->length; ++i)
            d[i] = acc[(size_t) c][(size_t) (i + N / 2)] / juce::jmax (0.05f, norm[(size_t) (i + N / 2)]);
    }
    out->buildPeaks();
    return out;
}

//==============================================================================
struct Flux
{
    std::vector<float> v;
    int hop = 256;
};

// Positive spectral change per frame, on a compressed magnitude scale.
static Flux flux (const Sample& s)
{
    Flux f;
    f.hop = s.rate > 60000 ? 512 : 256;
    const int order = 10, N = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> buf ((size_t) N * 2), last ((size_t) N / 2, 0.0f);
    const float *l = s.chan (0), *r = s.chan (1);
    for (int at = 0; at < s.length; at += f.hop)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < N; ++i)
            if (const int k = at - N / 2 + i; k >= 0 && k < s.length)
                buf[(size_t) i] = 0.5f * (l[k] + r[k]) * (0.5f - 0.5f * (float) std::cos (2 * std::numbers::pi * i / N));
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        float sum = 0;
        for (int b = 1; b < N / 2; ++b)
        {
            const float m = std::log1p (buf[(size_t) b] * 2.0f);
            sum += juce::jmax (0.0f, m - last[(size_t) b]);
            last[(size_t) b] = m;
        }
        f.v.push_back (sum);
    }
    return f;
}

std::vector<int> transients (const Sample& s, float sens)
{
    std::vector<int> out;
    if (s.length < 512)
        return out;
    const auto f = flux (s);
    const int n = (int) f.v.size(), span = (int) (0.10 * s.rate / f.hop), gap = (int) (0.05 * s.rate / f.hop);
    const float top = *std::max_element (f.v.begin(), f.v.end());
    if (top <= 1e-4f)
        return out;
    int last = -1000000;
    for (int i = 0; i < n; ++i)
    {
        const float x = f.v[(size_t) i];
        float mean = 0;
        int c = 0;
        bool peak = true;
        for (int k = juce::jmax (0, i - span); k <= juce::jmin (n - 1, i + span / 2); ++k)
        {
            mean += f.v[(size_t) k];
            ++c;
            if (std::abs (k - i) <= 3 && (k < i ? f.v[(size_t) k] >= x : k > i && f.v[(size_t) k] > x))
                peak = false;
        }
        mean /= (float) c;
        if (! peak || x < mean * juce::jmap (sens, 2.6f, 1.25f) + top * juce::jmap (sens, 0.30f, 0.035f) || i - last < gap)
            continue;
        last = i;
        // Refine to the sample where the level first climbs inside the analysis frame.
        const int from = juce::jmax (0, i * f.hop - 700), to = juce::jmin (s.length, i * f.hop + 512);
        float pk = 0;
        for (int k = from; k < to; ++k)
            pk = juce::jmax (pk, std::abs (s.chan (0)[k]), std::abs (s.chan (1)[k]));
        float floorLevel = 0;
        for (int k = from; k < juce::jmin (to, from + 100); ++k)
            floorLevel = juce::jmax (floorLevel, std::abs (s.chan (0)[k]), std::abs (s.chan (1)[k]));
        const float th = floorLevel + (pk - floorLevel) * 0.2f;
        int hit = juce::jmax (0, i * f.hop - 256);
        for (int k = from; k < to; ++k)
            if (std::abs (s.chan (0)[k]) > th || std::abs (s.chan (1)[k]) > th)
            {
                hit = k;
                break;
            }
        hit = juce::jmax (0, hit - (int) (0.0012 * s.rate)); // keep the very start of the attack
        if (out.empty() || hit > out.back() + 64)
            out.push_back (hit);
    }
    return out;
}

Tempo detectTempo (const Sample& s)
{
    Tempo t;
    const double sec = s.seconds();
    if (sec < 0.8 || sec > 900)
        return t;
    auto f = flux (s);
    const double fps = s.rate / f.hop;
    if (f.v.size() > (size_t) (60 * fps)) // a minute is plenty
        f.v.resize ((size_t) (60 * fps));
    const int n = (int) f.v.size();
    float mean = 0;
    for (float x : f.v)
        mean += x / (float) n;
    // Subtract the slow trend so that sustained music does not hide the pulse.
    double energy = 0;
    for (auto& x : f.v)
    {
        x = juce::jmax (0.0f, x - mean);
        energy += (double) x * x;
    }
    if (energy <= 1e-9)
        return t;
    auto ac = [&] (double lag)
    {
        const int a = (int) lag;
        const double fr = lag - a;
        double r = 0;
        for (int i = 0; i + a + 1 < n; ++i)
            r += f.v[(size_t) i] * (f.v[(size_t) (i + a)] * (1 - fr) + f.v[(size_t) (i + a + 1)] * fr);
        return n - a > 10 ? r / energy * n / (n - a) : 0.0;
    };
    double best = 0, bestScore = 0;
    for (double bpm = 60; bpm < 180; bpm *= 1.004)
    {
        const double lag = 60 / bpm * fps;
        double score = ac (lag) + 0.5 * ac (lag * 2) + 0.35 * ac (lag * 0.5) + 0.35 * ac (lag * 4);
        const double lean = std::log2 (bpm / 105.0);
        score *= std::exp (-0.45 * lean * lean);
        if (score > bestScore)
        {
            bestScore = score;
            best = bpm;
        }
    }
    if (bestScore < 0.25)
        return t;
    t.bpm = best;
    t.beats = sec * best / 60;
    // A loop is cut to whole bars. If a whole number of beats explains the length, trust the length: it is exact.
    double closest = 0, err = 0.035;
    for (int beats : { 2, 4, 8, 12, 16, 24, 32, 48, 64, 128 })
    {
        const double b = beats * 60 / sec, e = std::abs (b / best - 1);
        if (b > 55 && b < 190 && e < err)
        {
            err = e;
            closest = beats;
        }
    }
    if (closest > 0)
    {
        t.beats = closest;
        t.bpm = closest * 60 / sec;
        t.loop = true;
    }
    return t;
}

Key detectKey (const Sample& s)
{
    Key key;
    if (s.seconds() < 0.25)
        return key;
    const int order = s.rate > 60000 ? 14 : 13, N = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> buf ((size_t) N * 2);
    double chroma[12] {};
    const int limit = (int) juce::jmin ((double) s.length, s.rate * 90), step = juce::jmax (N / 2, limit / 160);
    const float *l = s.chan (0), *r = s.chan (1);
    double tonal = 0, total = 0;
    for (int at = 0; at == 0 || at + N / 2 < limit; at += step)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < N && at + i < s.length; ++i)
            buf[(size_t) i] = 0.5f * (l[at + i] + r[at + i]) * (0.5f - 0.5f * (float) std::cos (2 * std::numbers::pi * i / N));
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        const int lo = (int) (65 * N / s.rate), hi = (int) (2100 * N / s.rate);
        double frame[12] {}, sum = 1e-9;
        for (int b = juce::jmax (2, lo); b < hi; ++b)
        {
            const float m = buf[(size_t) b];
            total += m;
            if (m <= buf[(size_t) b - 1] || m < buf[(size_t) b + 1])
                continue;
            const double a = buf[(size_t) b - 1], c = buf[(size_t) b + 1], d = (a - c) / (2 * (a - 2 * m + c) + 1e-12);
            const double pitch = 69 + 12 * std::log2 ((b + d) * s.rate / N / 440.0), off = std::abs (pitch - std::round (pitch));
            const double w = std::sqrt ((double) m) * (1 - off);
            frame[((int) std::lround (pitch) % 12 + 12) % 12] += w * m;
            tonal += m;
            sum += w * m;
        }
        for (int k = 0; k < 12; ++k)
            chroma[k] += frame[k] / std::sqrt (sum);
    }
    static constexpr double maj[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 },
                            mnr[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    auto corr = [&] (const double* prof, int root)
    {
        double mx = 0, my = 0;
        for (int i = 0; i < 12; ++i)
        {
            mx += chroma[i] / 12;
            my += prof[i] / 12;
        }
        double a = 0, b = 0, c = 0;
        for (int i = 0; i < 12; ++i)
        {
            const double x = chroma[(i + root) % 12] - mx, y = prof[i] - my;
            a += x * y;
            b += x * x;
            c += y * y;
        }
        return b > 0 ? a / std::sqrt (b * c) : 0;
    };
    double best = -1, second = -1;
    for (int root = 0; root < 12; ++root)
        for (int m = 0; m < 2; ++m)
        {
            const double c = corr (m ? mnr : maj, root);
            if (c > best)
            {
                second = best;
                best = c;
                key.root = root;
                key.minor = m == 1;
            }
            else
                second = juce::jmax (second, c);
        }
    key.confidence = (float) best;
    if (best < 0.55 || total <= 0 || tonal / total < 0.05)
        key.root = -1;
    return key;
}

std::vector<float> sliceAtTransients (const Sample& s, float sens)
{
    std::vector<float> v { 0.0f };
    for (int t : transients (s, sens))
        if (const float x = (float) t / (float) s.length; t > (int) (0.03 * s.rate) && v.size() < 64)
            v.push_back (x);
    return v;
}

std::vector<float> sliceEvenly (int n)
{
    std::vector<float> v;
    for (int i = 0; i < juce::jlimit (1, 64, n); ++i)
        v.push_back ((float) i / (float) n);
    return v;
}
}
