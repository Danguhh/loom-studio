// Synthesizes the factory sound library. Every sound is original and generated here,
// so the library carries no third-party sample licences.
#include <juce_audio_formats/juce_audio_formats.h>
#include "../src/engine/Dsp.h"
#include "../src/model/Document.h"
#include "../src/model/Demo.h"
#include <functional>
#include <iostream>

using namespace loom::dsp;
using Buf = std::vector<float>;
static constexpr float sr = 48000;

struct Stereo
{
    Buf l, r;
};

static Rng rng { 12345 };

static Buf make (float seconds, const std::function<float (float t, int i)>& f)
{
    Buf b ((size_t) (seconds * sr));
    for (size_t i = 0; i < b.size(); ++i)
        b[i] = f ((float) i / sr, (int) i);
    return b;
}

static float ex (float t, float ms)
{
    return std::exp (-t * 1000.0f / ms);
}

static Buf noise (float s)
{
    return make (s, [] (float, int) { return rng.bipolar(); });
}

static Buf filt (Buf b, int type, float hz, float q = 0.707f) // 0 lp, 1 hp, 2 bp-ish peak
{
    Biquad f, g;
    if (type == 0)
    {
        f.lowpass (hz, q, sr);
        g.lowpass (hz, 0.707, sr);
    }
    if (type == 1)
    {
        f.highpass (hz, q, sr);
        g.highpass (hz, 0.707, sr);
    }
    if (type == 2)
    {
        f.lowpass (hz * 1.15, q, sr);
        g.highpass (hz / 1.15, q, sr);
    }
    for (auto& x : b)
        x = g (0, f (0, x));
    return b;
}

static void add (Buf& a, const Buf& b, float g = 1, float at = 0)
{
    const size_t o = (size_t) (at * sr);
    if (a.size() < b.size() + o)
        a.resize (b.size() + o, 0.0f);
    for (size_t i = 0; i < b.size(); ++i)
        a[i + o] += b[i] * g;
}

static void env (Buf& b, const std::function<float (float)>& f)
{
    for (size_t i = 0; i < b.size(); ++i)
        b[i] *= f ((float) i / sr);
}

static void drive (Buf& b, float d)
{
    Shaper s;
    for (auto& x : b)
        x = s.tanh (x * d) / std::tanh (std::max (0.6f, d * 0.7f));
}

static void eqPeak (Buf& b, float f, float q, float db)
{
    Biquad p;
    p.peak (f, q, db, sr);
    for (auto& x : b)
        x = p (0, x);
}

static Stereo mono (Buf b)
{
    return { b, b };
}

static void widen (Stereo& s, const Buf& side, float g)
{
    for (size_t i = 0; i < std::min (side.size(), s.l.size()); ++i)
    {
        s.l[i] += side[i] * g;
        s.r[i] -= side[i] * g;
    }
}

// Small dense room used for claps, rims and textures.
static Stereo room (const Buf& in, float ms, float wet, float tone, float tail)
{
    Stereo o { in, in };
    const size_t n = in.size() + (size_t) (tail * sr);
    o.l.resize (n);
    o.r.resize (n);
    Buf l = noise (tail), r = noise (tail);
    for (auto* b : { &l, &r })
    {
        *b = filt (filt (*b, 0, tone), 1, 350);
        env (*b, [=] (float t) { return ex (t, ms) * std::min (1.0f, t * 700.0f); });
    }
    // Sparse velvet-style convolution keeps this quick while staying dense enough.
    for (int c = 0; c < 2; ++c)
    {
        auto& ir = c == 0 ? l : r;
        auto& out = c == 0 ? o.l : o.r;
        for (int k = 0; k < 900; ++k)
        {
            const size_t d = (size_t) (rng.unit() * rng.unit() * (float) (ir.size() - 1));
            const float g = (rng.unit() < 0.5f ? -1.0f : 1.0f) * ex ((float) d / sr, ms) * wet * 0.10f;
            for (size_t i = 0; i < in.size() && i + d < n; ++i)
                out[i + d] += in[i] * g;
        }
    }
    Biquad lp;
    lp.lowpass (tone, 0.6, sr);
    for (auto& x : o.l)
        x = lp (0, x);
    for (auto& x : o.r)
        x = lp (1, x);
    return o;
}

static juce::File root;

static void write (const juce::String& path, Stereo s, float peakDb = -1.0f)
{
    const size_t n = std::max (s.l.size(), s.r.size());
    s.l.resize (n);
    s.r.resize (n);
    size_t end = n;
    while (end > 64 && std::abs (s.l[end - 1]) < 2e-4f && std::abs (s.r[end - 1]) < 2e-4f)
        --end;
    float pk = 1e-9f;
    for (size_t i = 0; i < n; ++i)
        pk = std::max ({ pk, std::abs (s.l[i]), std::abs (s.r[i]) });
    const float g = dbToGain (peakDb) / pk;
    const size_t fade = std::min<size_t> (end, 480);
    juce::AudioBuffer<float> b (2, (int) end);
    for (size_t i = 0; i < end; ++i)
    {
        const float f = g * std::min (1.0f, (float) (end - i) / (float) fade);
        b.setSample (0, (int) i, s.l[i] * f);
        b.setSample (1, (int) i, s.r[i] * f);
    }
    const auto file = root.getChildFile (path + ".wav");
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> os (file.createOutputStream());
    juce::WavAudioFormat wav;
    auto w =
        wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24));
    w->writeFromAudioSampleBuffer (b, 0, (int) end);
}

struct KickSpec
{
    float base, sweep, sweepMs, fastSweep, len, click, clickHz, drv, body;
};

static Stereo kick (KickSpec k)
{
    float ph = 0;
    Buf b = make (k.len * 1.6f,
                  [&] (float t, int)
                  {
                      const float hz = k.base + k.sweep * ex (t, k.sweepMs) + k.fastSweep * ex (t, 4.5f);
                      ph += hz / sr;
                      const float hold = std::min (1.0f, std::exp (-(t - k.len * 0.22f) * 1000.0f / (k.len * 210.0f)));
                      return (std::sin (twoPi * ph) + k.body * std::sin (2 * twoPi * ph + 0.4f) * ex (t, 60)) * hold
                             * std::min (1.0f, t * 3000.0f);
                  });
    drive (b, k.drv);
    Buf c = filt (noise (0.03f), 0, k.clickHz, 0.9f);
    c = filt (c, 1, 900);
    env (c, [] (float t) { return ex (t, 3.2f); });
    add (b, c, k.click);
    Buf tick = make (0.01f, [] (float t, int) { return std::sin (twoPi * 3100 * t) * ex (t, 1.2f); });
    add (b, tick, k.click * 0.35f);
    eqPeak (b, 280, 1.0f, -2.5f);
    drive (b, 1.15f);
    return mono (b);
}

struct SnareSpec
{
    float f1, f2, toneMs, noiseMs, noiseHz, noiseAmt, snap, drv, width;
};

static Stereo snare (SnareSpec k)
{
    float p1 = 0, p2 = 0;
    Buf b = make (0.55f,
                  [&] (float t, int)
                  {
                      const float bend = 1 + 0.55f * ex (t, 7);
                      p1 += k.f1 * bend / sr;
                      p2 += k.f2 * (1 + 0.25f * ex (t, 5)) / sr;
                      return std::sin (twoPi * p1) * ex (t, k.toneMs) + 0.55f * std::sin (twoPi * p2) * ex (t, k.toneMs * 0.6f);
                  });
    auto wires = [&]
    {
        Buf n = filt (noise (0.55f), 1, k.noiseHz, 0.8f);
        n = filt (n, 0, 13500);
        eqPeak (n, 4800, 0.9f, 4);
        env (n, [&] (float t)
             { return (0.65f * ex (t, k.noiseMs) + 0.5f * ex (t, k.noiseMs * 0.22f)) * std::min (1.0f, t * 1800.0f); });
        return n;
    };
    add (b, wires(), k.noiseAmt);
    Buf s = filt (noise (0.02f), 1, 2500);
    env (s, [] (float t) { return ex (t, 2); });
    add (b, s, k.snap);
    drive (b, k.drv);
    Stereo o = mono (b);
    widen (o, wires(), k.width);
    return o;
}

static Buf metal (float len, const std::vector<float>& f, float hp, float ringMs)
{
    Buf b = make (len,
                  [&] (float t, int)
                  {
                      float s = 0;
                      for (size_t i = 0; i < f.size(); ++i)
                          s += std::sin (twoPi * f[i] * t + 2.6f * std::sin (twoPi * f[i] * 1.483f * t + (float) i));
                      return s / (float) f.size();
                  });
    b = filt (b, 1, hp, 0.9f);
    env (b, [=] (float t) { return ex (t, ringMs); });
    return b;
}

static Stereo hat (float len, float ms, float tone, float hp, float metalAmt, float width, float attackMs = 0.2f)
{
    auto layer = [&]
    {
        Buf n = filt (filt (noise (len), 1, hp, 0.9f), 0, 17500);
        eqPeak (n, 9500, 1.2f, 3);
        add (n,
             metal (len, { tone, tone * 1.342f, tone * 1.732f, tone * 2.117f, tone * 2.639f, tone * 3.187f }, hp * 0.9f,
                    ms * 1.2f),
             metalAmt);
        env (n,
             [=] (float t) { return (0.7f * ex (t, ms) + 0.45f * ex (t, ms * 0.18f)) * std::min (1.0f, t * 1000 / attackMs); });
        return n;
    };
    Stereo s = mono (layer());
    widen (s, layer(), width);
    return s;
}

static Stereo clap (float spread, float ms, float hz, float roomMs, float wet)
{
    Buf b (1);
    for (int i = 0; i < 4; ++i)
    {
        Buf n = filt (filt (noise (0.25f), 1, hz * 0.62f, 0.9f), 0, hz * 4.2f);
        eqPeak (n, hz, 1.4f, 6);
        const float d = i == 3 ? ms : 5.5f;
        env (n, [=] (float t) { return ex (t, d) * std::min (1.0f, t * 4000.0f); });
        add (b, n, i == 3 ? 1.0f : 0.72f + 0.1f * (float) i, spread * (float) i * (0.9f + 0.2f * rng.unit()));
    }
    drive (b, 1.5f);
    return room (b, roomMs, wet, 9000, 0.35f);
}

static Buf modal (float len, const std::vector<std::array<float, 3>>& modes, float bend = 0, float bendMs = 10)
{
    Buf out;
    for (auto [f, a, ms] : modes)
    {
        float ph = 0;
        add (out, make (len,
                        [&, f = f, a = a, ms = ms] (float t, int)
                        {
                            ph += f * (1 + bend * ex (t, bendMs)) / sr;
                            return a * std::sin (twoPi * ph) * ex (t, ms) * std::min (1.0f, t * 4000.0f);
                        }));
    }
    return out;
}

static void chordTexture (const juce::String& path, const std::vector<float>& pitches, float cutoff, float seconds)
{
    Stereo s { Buf ((size_t) (seconds * sr)), Buf ((size_t) (seconds * sr)) };
    for (float p : pitches)
        for (int v = 0; v < 6; ++v)
        {
            const float hz = pitchToHz (p + rng.bipolar() * 0.09f), pan = rng.bipolar() * 0.8f, drift = 0.1f + 0.3f * rng.unit(),
                        po = rng.unit();
            float ph = rng.unit();
            Svf f;
            for (size_t i = 0; i < s.l.size(); ++i)
            {
                const float t = (float) i / sr, e = std::min (1.0f, t / 0.6f) * std::min (1.0f, (seconds - t) / 1.2f);
                if (i % 32 == 0)
                    f.set (cutoff * (0.7f + 0.5f * std::sin (twoPi * (drift * t + po))) * (0.4f + 0.6f * e), 0.15f, sr);
                ph += hz * (1 + 0.0012f * std::sin (twoPi * (drift * 3 * t + po))) / sr;
                if (ph >= 1)
                    ph -= 1;
                const float x = f.low (oscillator (0, ph, hz / sr)) * e;
                s.l[i] += x * (1 - pan) * 0.5f;
                s.r[i] += x * (1 + pan) * 0.5f;
            }
        }
    write (path, s, -3);
}

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::cout << "usage: loom_content <content folder>\n";
        return 1;
    }
    root = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
    if (argc > 2 && juce::String (argv[2]) == "--demo")
    {
        loom::SamplePool pool;
        pool.setFactoryDir (root);
        loom::Document d (pool);
        d.reset (loom::createDemoProject());
        const auto r = d.save (root.getSiblingFile ("demo").getChildFile ("Night Thread.loom"));
        std::cout << (r.wasOk() ? "demo written" : r.getErrorMessage()) << "\n";
        return r.wasOk() ? 0 : 1;
    }

    //                      base sweep  ms  fast  len  click  hz   drv  body
    write ("Kicks/Kick Oak", kick ({ 48, 130, 28, 420, 0.38f, 0.40f, 6500, 1.9f, 0.10f }));
    write ("Kicks/Kick Deep", kick ({ 41, 95, 38, 260, 0.62f, 0.22f, 4200, 1.5f, 0.05f }));
    write ("Kicks/Kick Punch", kick ({ 55, 190, 19, 700, 0.27f, 0.60f, 9000, 2.6f, 0.18f }));
    write ("Kicks/Kick Dust", { []
                                {
                                    auto s = kick ({ 52, 110, 24, 300, 0.30f, 0.45f, 3200, 3.2f, 0.25f });
                                    s.l = filt (s.l, 0, 5200);
                                    s.r = s.l;
                                    return s;
                                }() });
    write ("Kicks/Kick Club", kick ({ 50, 210, 24, 900, 0.33f, 0.75f, 11000, 2.2f, 0.12f }));
    write ("Kicks/Kick Soft", kick ({ 46, 70, 34, 120, 0.42f, 0.10f, 2600, 1.2f, 0.04f }));

    //                       f1   f2  tone noise  hp   amt   snap  drv  width
    write ("Snares/Snare Walnut", snare ({ 188, 331, 62, 120, 1500, 0.55f, 0.50f, 1.8f, 0.10f }));
    write ("Snares/Snare Tight", snare ({ 224, 402, 38, 62, 2100, 0.60f, 0.70f, 2.2f, 0.08f }));
    write ("Snares/Snare Trap", snare ({ 205, 368, 48, 150, 2600, 0.80f, 0.90f, 2.4f, 0.14f }));
    write ("Snares/Snare Fat", snare ({ 158, 286, 95, 170, 1100, 0.50f, 0.35f, 2.0f, 0.12f }));
    write ("Snares/Snare Brush", snare ({ 196, 340, 22, 135, 1900, 0.85f, 0.08f, 1.1f, 0.18f }));

    write ("Claps/Clap Room", clap (0.0105f, 62, 1250, 75, 1.0f));
    write ("Claps/Clap Dry", clap (0.0085f, 42, 1450, 22, 0.35f));
    write ("Claps/Clap Wide", clap (0.0130f, 95, 1100, 130, 1.5f));
    write ("Claps/Snap", { []
                           {
                               Buf b = modal (0.12f, { { 2350, 1, 9 }, { 1480, 0.6f, 12 }, { 3900, 0.35f, 5 } });
                               Buf n = filt (noise (0.05f), 1, 2200);
                               env (n, [] (float t) { return ex (t, 6); });
                               add (b, n, 0.7f);
                               return room (b, 45, 0.9f, 10000, 0.3f);
                           }() });

    write ("Hats/Hat Thread", hat (0.12f, 17, 3170, 7200, 0.55f, 0.10f), -3);
    write ("Hats/Hat Crisp", hat (0.10f, 12, 4100, 8800, 0.40f, 0.12f), -3);
    write ("Hats/Hat Dark", hat (0.14f, 21, 2350, 5200, 0.75f, 0.08f), -3);
    write ("Hats/Hat Pedal", hat (0.20f, 34, 2900, 6400, 0.70f, 0.12f, 2.0f), -3);
    write ("Hats/Open Hat Silk", hat (0.80f, 190, 3170, 6900, 0.65f, 0.18f), -4);
    write ("Hats/Open Hat Short", hat (0.45f, 95, 3500, 7600, 0.55f, 0.16f), -4);
    write ("Cymbals/Crash Amber", hat (3.2f, 820, 2050, 3600, 0.9f, 0.34f, 1.0f), -4);
    write ("Cymbals/Ride Glass",
           { []
             {
                 auto s = hat (2.2f, 520, 2700, 5200, 0.8f, 0.16f, 0.4f);
                 add (s.l, modal (1.2f, { { 3420, 0.35f, 240 }, { 5130, 0.25f, 180 } }));
                 add (s.r, modal (1.2f, { { 3420, 0.35f, 240 }, { 5130, 0.25f, 180 } }));
                 return s;
             }() },
           -5);

    write ("Percussion/Rim Birch",
           room (modal (0.14f, { { 1720, 1, 11 }, { 2540, 0.7f, 8 }, { 610, 0.5f, 14 } }), 30, 0.5f, 12000, 0.2f));
    write ("Percussion/Woodblock",
           room (modal (0.2f, { { 1050, 1, 26 }, { 2130, 0.45f, 14 }, { 3280, 0.2f, 8 } }), 35, 0.4f, 11000, 0.2f));
    write ("Percussion/Cowbell",
           mono (filt (modal (0.5f, { { 562, 1, 90 }, { 845, 0.9f, 80 }, { 1686, 0.4f, 50 }, { 2535, 0.35f, 40 } }), 1, 400)));
    write ("Percussion/Tom Low", mono (modal (0.9f, { { 92, 1, 210 }, { 148, 0.35f, 90 }, { 221, 0.18f, 50 } }, 0.55f, 32)));
    write ("Percussion/Tom Mid", mono (modal (0.8f, { { 138, 1, 170 }, { 222, 0.35f, 75 }, { 330, 0.18f, 40 } }, 0.5f, 28)));
    write ("Percussion/Conga",
           room (modal (0.5f, { { 248, 1, 110 }, { 402, 0.45f, 45 }, { 655, 0.25f, 22 } }, 0.12f, 14), 40, 0.4f, 9000, 0.25f));
    write ("Percussion/Shaker",
           { []
             {
                 auto l = []
                 {
                     Buf n = filt (noise (0.16f), 1, 5200);
                     env (n, [] (float t) { return std::pow (std::sin (pi * std::min (1.0f, t / 0.13f)), 1.6f); });
                     return n;
                 };
                 Stereo s = mono (l());
                 widen (s, l(), 0.25f);
                 return s;
             }() },
           -5);
    write ("Percussion/Tambourine",
           { []
             {
                 Stereo s = mono (metal (0.35f, { 5230, 6740, 7980, 9120, 10450 }, 5000, 55));
                 widen (s, metal (0.35f, { 5410, 6590, 8110, 9320, 10210 }, 5000, 60), 0.4f);
                 return s;
             }() },
           -5);

    for (auto [n, p] : std::vector<std::pair<const char*, float>> { { "808 Clean C", 0.0f }, { "808 Grit C", 1.0f } })
    {
        float ph = 0;
        const float d = 1.3f + p * 3.2f;
        Buf b = make (2.6f,
                      [&] (float t, int)
                      {
                          ph += (32.703f * std::exp2 ((14 * ex (t, 18)) / 12)) / sr;
                          return std::sin (twoPi * ph) * ex (t, 700) * std::min (1.0f, t * 1500.0f);
                      });
        drive (b, d);
        write (juce::String ("808s/") + n, mono (filt (b, 0, 1800 + 2500 * p)));
    }

    chordTexture ("Textures/Pad Cm9", { 48, 55, 58, 62, 63 }, 1500, 6);
    chordTexture ("Textures/Pad Ebmaj7", { 51, 58, 62, 67 }, 1700, 6);
    {
        Stereo s = mono (Buf ((size_t) (8 * sr)));
        for (auto* b : { &s.l, &s.r })
        {
            Buf n = filt (filt (noise (8), 0, 5500), 1, 500);
            add (*b, n, 0.05f);
            for (int i = 0; i < 230; ++i)
            {
                const float hz = 1200 + 3800 * rng.unit(), a = std::pow (rng.unit(), 4.0f);
                add (*b, make (0.006f, [=] (float t, int) { return std::sin (twoPi * hz * t) * ex (t, 0.7f); }), a,
                     rng.unit() * 7.9f);
            }
            b->resize ((size_t) (8 * sr));
        }
        write ("Textures/Vinyl Dust", s, -8);
    }
    for (bool up : { true, false })
    {
        auto ch = [&]
        {
            Buf n = noise (up ? 4.0f : 2.5f);
            Svf f;
            const float T = up ? 4.0f : 2.5f;
            for (size_t i = 0; i < n.size(); ++i)
            {
                const float t = (float) i / sr / T, x = up ? t : 1 - t;
                if (i % 32 == 0)
                    f.set (300 * std::exp2 (x * 5.2f), 0.45f, sr);
                n[i] = f.band (n[i]) * std::pow (x, up ? 1.8f : 2.4f);
            }
            return n;
        };
        write (up ? "Textures/Riser" : "Textures/Downlifter", { ch(), ch() }, -4);
    }
    int count = 0;
    for (auto& f : root.findChildFiles (juce::File::findFiles, true, "*.wav"))
    {
        ++count;
        juce::ignoreUnused (f);
    }
    std::cout << count << " factory sounds\n";
}
