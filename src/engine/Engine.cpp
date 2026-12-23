#include "Engine.h"
#include <array>
#include <map>

namespace loom
{
using namespace dsp;

//==============================================================================
void LoudnessMeter::prepare (double r)
{
    sr = r;
    hop = (int) (r * 0.1);
    // ITU-R BS.1770 pre-filter, re-derived for any sample rate.
    const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
    double K = std::tan (std::numbers::pi * f0 / r);
    const double Vh = std::pow (10.0, G / 20), Vb = std::pow (Vh, 0.4996667741545416);
    double a0 = 1 + K / Q + K * K;
    pre = {};
    pre.set (Vh + Vb * K / Q + K * K, 2 * (K * K - Vh), Vh - Vb * K / Q + K * K, a0, 2 * (K * K - 1), 1 - K / Q + K * K);
    const double f1 = 38.13547087602444, Q1 = 0.5003270373238773;
    K = std::tan (std::numbers::pi * f1 / r);
    a0 = 1 + K / Q1 + K * K;
    rlb = {};
    rlb.set (a0, -2 * a0, a0, a0, 2 * (K * K - 1), 1 - K / Q1 + K * K);
    histogram.assign (801, 0);
    acc = ll = rr = lr = 0;
    count = blocks = 0;
    tp = 0;
    std::fill_n (ring, 30, 0.0);
    std::fill_n (histL, 12, 0.0f);
    std::fill_n (histR, 12, 0.0f);
    momentary = shortTerm = integrated = truePeakDb = -100.0f;
}

static float interSamplePeak (float* h, float x)
{
    // Windowed-sinc interpolation at 1/4, 1/2 and 3/4 between samples.
    static const auto taps = []
    {
        std::array<std::array<float, 12>, 3> t {};
        for (int k = 0; k < 3; ++k)
            for (int i = 0; i < 12; ++i)
            {
                const double d = (i - 5.5) + (0.5 - (k + 1) * 0.25), px = std::numbers::pi * d;
                t[(size_t) k][(size_t) i] = (float) ((std::abs (d) < 1e-9 ? 1.0 : std::sin (px) / px)
                                                     * (0.5 + 0.5 * std::cos (std::numbers::pi * d / 6.5)));
            }
        return t;
    }();
    for (int i = 0; i < 11; ++i)
        h[i] = h[i + 1];
    h[11] = x;
    float m = std::abs (x);
    for (auto& t : taps)
    {
        float s = 0;
        for (int i = 0; i < 12; ++i)
            s += h[i] * t[(size_t) i];
        m = std::max (m, std::abs (s));
    }
    return m;
}

void LoudnessMeter::process (const float* l, const float* r, int n)
{
    if (resetFlag.exchange (false))
    {
        std::fill (histogram.begin(), histogram.end(), 0u);
        tp = 0;
        blocks = 0;
        integrated = truePeakDb = -100.0f;
    }
    for (int i = 0; i < n; ++i)
    {
        const double a = rlb (0, pre (0, l[i])), b = rlb (1, pre (1, r[i]));
        acc += a * a + b * b;
        ll += l[i] * l[i];
        rr += r[i] * r[i];
        lr += l[i] * r[i];
        tp = std::max (tp, std::max (interSamplePeak (histL, l[i]), interSamplePeak (histR, r[i])));
        if (++count < hop)
            continue;

        for (int k = 29; k > 0; --k)
            ring[k] = ring[k - 1];
        ring[0] = acc / hop;
        ++blocks;
        auto lufs = [] (double p) { return p > 1e-12 ? (float) (-0.691 + 10 * std::log10 (p)) : -100.0f; };
        auto mean = [&] (int m)
        {
            double s = 0;
            for (int k = 0; k < m; ++k)
                s += ring[k];
            return s / m;
        };
        const float m4 = lufs (mean (4));
        momentary = m4;
        shortTerm = lufs (mean (30));
        truePeakDb = gainToDb (tp);
        correlation = ll > 1e-9 && rr > 1e-9 ? (float) (lr / std::sqrt (ll * rr)) : 0.0f;
        acc = ll = rr = lr = 0;
        count = 0;

        if (blocks >= 4 && m4 > -70.0f)
        {
            ++histogram[(size_t) std::clamp ((int) std::lround ((m4 + 70) * 10), 0, 800)];
            auto gated = [&] (float gate)
            {
                double s = 0, c = 0;
                for (int k = std::max (0, (int) std::ceil ((gate + 70) * 10)); k <= 800; ++k)
                    if (const auto h = histogram[(size_t) k])
                    {
                        s += h * std::pow (10.0, (k * 0.1 - 70 + 0.691) / 10);
                        c += h;
                    }
                return c > 0 ? lufs (s / c) : -100.0f;
            };
            integrated = gated (gated (-70.0f) - 10.0f);
        }
    }
}

//==============================================================================
struct PathDelay;

struct Engine::ChannelNode
{
    std::shared_ptr<PathDelay> delay;

    InstrumentType type {};
    std::unique_ptr<Instrument> inst;
    float l[chunkSize] {}, r[chunkSize] {}, gl = -1, gr = -1;
    static constexpr int maxEvents = 128;
    NoteEvent events[maxEvents];
    int numEvents = 0;
    String pluginId;
    uint32_t epoch = 0;
    std::shared_ptr<PluginUnit> unit;
    bool sounded = false; // this chunk
};

// Fixed delay that lines up signal paths of different latency.
struct PathDelay
{
    std::vector<float> l, r;
    size_t mask = 0, w = 0;

    explicit PathDelay (int longest)
    {
        const size_t n = (size_t) juce::nextPowerOfTwo (longest + chunkSize);
        l.assign (n, 0.0f);
        r.assign (n, 0.0f);
        mask = n - 1;
    }

    void process (float* x, float* y, int n, int d)
    {
        for (int i = 0; i < n; ++i, ++w)
        {
            l[w & mask] = x[i];
            r[w & mask] = y[i];
            x[i] = l[(w - (size_t) d) & mask];
            y[i] = r[(w - (size_t) d) & mask];
        }
    }
};

using DelayPtr = std::shared_ptr<PathDelay>;

// Keeps the line already in use when it is long enough, so an edit elsewhere never interrupts the sound.
static DelayPtr fitDelay (DelayPtr& keep, int samples)
{
    if (samples <= 0)
        return {};
    if (keep == nullptr || (int) keep->l.size() < samples + chunkSize)
        keep = std::make_shared<PathDelay> (samples);
    return keep;
}

// Audio-side state of a mixer track.
struct Engine::TrackNode
{
    float l[chunkSize] {}, r[chunkSize] {}, gl = -1, gr = -1;
    float keyL[chunkSize] {}, keyR[chunkSize] {}; // before the fader, for sidechains
    TrackMeter meter;
    DelayPtr clipDelay;
    std::map<int, DelayPtr> outDelay; // by destination track
};

struct Engine::EffectNode
{
    EffectType type {};
    std::unique_ptr<EffectProcessor> fx; // null for plugins
    String pluginId;
    uint32_t epoch = 0;
    std::shared_ptr<PluginUnit> unit;

    int latency() const { return unit != nullptr ? unit->latency() : fx != nullptr ? fx->latency() : 0; }
};

struct RtNote
{
    double start, length;
    float pitch, velocity, pan, probability;
    uint32_t id;
    bool slide;
};

struct RtPart
{
    int channel;
    double length;
    float jitter, humanVel;
    std::vector<RtNote> notes;
};

struct RtPattern
{
    int id;
    double length;
    std::vector<RtPart> parts;
};

struct RtClip
{
    bool audio;
    double start, length, offset;
    int pattern;
    uint32_t id;
    SamplePtr sample;
    float gain;
    double fadeIn, fadeOut;
    int track;
};

struct Engine::State
{
    struct Ch
    {
        int id;
        std::shared_ptr<ChannelNode> node;
        std::vector<float> params, slices;
        SamplePtr sample;
        int track;
        float gain, pan, gl, gr;
        bool audible;
        int choke;
        DelayPtr delay;
        int delaySamples;
    };

    struct Fx
    {
        std::shared_ptr<EffectNode> node;
        std::vector<float> params;
        bool on;
        int key; // index of the track that drives the sidechain, or -1
    };

    struct Route
    {
        int to;
        float level;
        DelayPtr delay;
        int delaySamples;
    };

    struct Tr
    {
        int id;
        std::shared_ptr<TrackNode> node;
        std::vector<Fx> effects;
        float gainDb, pan, gl, gr;
        bool audible, keyed, clips;
        std::vector<Route> routes; // output first, then sends
        int latency, level;
        DelayPtr clipDelay;
        int clipDelaySamples;
    };

    struct Automation
    {
        ParamRef::Kind kind;
        int a, b, c; // channel or track, effect, parameter
        const ParamDef* def;
        PluginUnit* unit;
        std::vector<AutoPoint> points;
        float base, last;
    };

    std::vector<Automation> automation;
    std::vector<int> levels; // end index of each group of tracks that may run side by side

    double bpm = 120, tps = 1, beatTicks = ppq, barTicks = ppq * 4;
    std::vector<Ch> channels;
    std::vector<Tr> tracks; // in processing order; master is last
    std::vector<RtPattern> patterns;
    std::vector<RtClip> clips;
    double songEnd = 0, loopStart = 0, loopEnd = 0;
    int sigNum = 4, sigDen = 4;
};

struct Engine::Command
{
    enum Type
    {
        play,
        stop,
        finish,
        seek,
        on,
        off,
        preview,
        panic
    } type = play;

    int channelId = 0, pitch = 0;
    float velocity = 0;
    double value = 0;
    int64_t duration = -1;
    const Sample* sample = nullptr;
};

Engine::Engine() : commands (new Command[commandSize]), records (new Recorded[recordSize]) {}

Engine::~Engine()
{
    collectGarbage();
    delete pending.exchange (nullptr);
    delete active;
}

void Engine::prepare (double r)
{
    sr = r;
    channelNodes.clear();
    trackNodes.clear();
    effectNodes.clear();
    delete pending.exchange (nullptr);
    delete active;
    active = nullptr;
    collectGarbage();
    previewNow = previewOld = nullptr;
    playing = false;
    clickEnv = 0;
    fadeFrom = -1;
    loudness.prepare (r);
}

void Engine::collectGarbage()
{
    const auto scope = retireFifo.read (retireFifo.getNumReady());
    scope.forEach (
        [&] (int i)
        {
            delete retired[i];
            retired[i] = nullptr;
        });
}

void Engine::publish (State* s)
{
    delete pending.exchange (s, std::memory_order_acq_rel);
    collectGarbage();
}

static void balance (float gain, float pan, float& l, float& r)
{
    l = gain * std::min (1.0f, 1.0f - pan);
    r = gain * std::min (1.0f, 1.0f + pan);
}

static double swung (double t, float swing)
{
    // Warps each 1/8 note so the off-beat 16th lands late; 100 % is a hard shuffle.
    const double cell = stepTicks * 2, half = stepTicks, s = swing * 100.0, base = std::floor (t / cell) * cell, x = t - base;
    return base + (x < half ? x * (half + s) / half : half + s + (x - half) * (half - s) / half);
}

void Engine::setProject (const Project& p, SamplePool& pool, bool waitForStretch)
{
    missingPlugins.clear();
    auto s = std::make_unique<State>();
    s->bpm = p.bpm;
    s->tps = p.bpm * ppq / (60.0 * sr);
    s->beatTicks = ppq * 4.0 / p.sigDen;
    s->barTicks = p.barTicks();
    s->loopStart = p.loopStart;
    s->loopEnd = p.loopEnd;
    s->songEnd = p.songEnd();
    s->sigNum = p.sigNum;
    s->sigDen = p.sigDen;

    // Mixer tracks in dependency order: a track runs after everything that feeds it.
    std::vector<const MixTrack*> order;
    {
        std::vector<int> mark (p.tracks.size(), 0);
        auto indexOf = [&] (int id)
        {
            for (size_t i = 0; i < p.tracks.size(); ++i)
                if (p.tracks[i].id == id)
                    return (int) i;
            return 0;
        };
        std::function<void (int)> visit = [&] (int i)
        {
            if (mark[(size_t) i])
                return;
            mark[(size_t) i] = 1;
            if (i != 0)
            {
                auto& t = p.tracks[(size_t) i];
                visit (t.output == 0 ? 0 : indexOf (t.output));
                for (auto& x : t.sends)
                    visit (indexOf (x.busId));
                for (size_t k = 0; k < p.tracks.size(); ++k)
                    for (auto& fx : p.tracks[k].effects)
                        if (fx.sidechain == t.id)
                            visit ((int) k);
            }
            order.push_back (&p.tracks[(size_t) i]);
        };
        for (int i = 0; i < (int) p.tracks.size(); ++i)
            visit (i);
        std::reverse (order.begin(), order.end());
    }
    // Depth in the graph. Tracks of the same depth never feed each other, so they can run in parallel.
    std::map<int, int> depth;
    for (auto* t : order)
    {
        const int next = depth[t->id] + 1;
        if (t == &p.tracks[0])
            continue;
        auto below = [&] (int id) { depth[id] = std::max (depth[id], next); };
        below (t->output != 0 && p.track (t->output) != nullptr ? t->output : p.tracks[0].id);
        for (auto& x : t->sends)
            below (x.busId);
        for (auto* o : order)
            for (auto& fx : o->effects)
                if (fx.sidechain == t->id)
                    below (o->id);
    }
    std::stable_sort (order.begin(), order.end(), [&] (auto* a, auto* b) { return depth[a->id] < depth[b->id]; });
    std::map<int, int> where;
    for (size_t i = 0; i < order.size(); ++i)
        where[order[i]->id] = (int) i;
    const int masterIndex = (int) order.size() - 1;
    if (masterIndex < 0)
        return;

    // Solo keeps every track that feeds, or is fed by, a soloed track.
    bool anySolo = false;
    for (auto& t : p.tracks)
        anySolo |= t.solo;
    std::map<int, bool> audible;
    if (anySolo)
    {
        for (auto* t : order) // sources first: propagate downstream
        {
            if (t->solo)
                audible[t->id] = true;
            if (audible[t->id])
            {
                if (t->output)
                    audible[t->output] = true;
                for (auto& x : t->sends)
                    audible[x.busId] = true;
            }
        }
        std::map<int, bool> feeds;
        for (auto it = order.rbegin(); it != order.rend(); ++it) // a soloed bus keeps its inputs
        {
            auto* t = *it;
            if (t->solo && t->kind == MixTrack::bus)
                feeds[t->id] = true;
            bool f = t->output != 0 && feeds[t->output];
            for (auto& x : t->sends)
                f |= feeds[x.busId];
            if (f)
            {
                feeds[t->id] = true;
                audible[t->id] = true;
            }
        }
    }

    std::map<int, std::shared_ptr<TrackNode>> tn;
    std::map<int, std::shared_ptr<EffectNode>> en;
    std::map<int, std::shared_ptr<ChannelNode>> cn;
    for (auto* t : order)
    {
        State::Tr r;
        r.id = t->id;
        r.node = trackNodes.count (t->id) ? trackNodes[t->id] : std::make_shared<TrackNode>();
        tn[t->id] = r.node;
        const bool master = t == &p.tracks[0];
        const bool on = ! t->mute && (! anySolo || master || audible[t->id]);
        r.gainDb = t->gainDb;
        r.pan = t->pan;
        r.audible = on;
        r.keyed = r.clips = false;
        r.latency = r.clipDelaySamples = 0;
        r.level = depth[t->id];
        balance (on ? dbToGain (t->gainDb) : 0.0f, t->pan, r.gl, r.gr);
        if (! master)
        {
            r.routes.push_back ({ t->output != 0 && where.count (t->output) ? where[t->output] : masterIndex, 1.0f, {}, 0 });
            for (auto& x : t->sends)
                if (where.count (x.busId) && x.level > 0)
                    r.routes.push_back ({ where[x.busId], x.level * x.level, {}, 0 });
        }
        for (auto& e : t->effects)
        {
            auto node = effectNodes.count (e.id) && effectNodes[e.id]->type == e.type && effectNodes[e.id]->pluginId == e.plugin.id
                                && (e.type != EffectType::plugin || effectNodes[e.id]->epoch == p.epoch)
                            ? effectNodes[e.id]
                            : nullptr;
            if (node == nullptr)
            {
                node = std::make_shared<EffectNode>();
                node->type = e.type;
                node->pluginId = e.plugin.id;
                node->epoch = p.epoch;
                if (e.type != EffectType::plugin)
                {
                    node->fx = EffectProcessor::create (e.type);
                    node->fx->prepare (sr);
                }
            }
            if (e.type == EffectType::plugin && node->unit == nullptr && PluginProvider::current != nullptr)
                node->unit = PluginProvider::current->unitFor (p.epoch, e.id, e.plugin, sr, offline);
            if (e.type == EffectType::plugin && node->unit == nullptr)
                missingPlugins.addIfNotAlreadyThere (e.plugin.name);
            en[e.id] = node;
            const int key = e.sidechain != 0 && e.sidechain != t->id && where.count (e.sidechain) ? where[e.sidechain] : -1;
            r.effects.push_back ({ node, e.params, e.on, key < (int) s->tracks.size() ? key : -1 });
            if (r.effects.back().key >= 0)
                s->tracks[(size_t) key].keyed = true;
        }
        s->tracks.push_back (std::move (r));
    }

    bool chSolo = false;
    for (auto& c : p.channels)
        chSolo |= c.solo;
    std::map<int, int> chIndex;
    for (auto& c : p.channels)
    {
        State::Ch r;
        r.id = c.id;
        r.node = channelNodes.count (c.id) && channelNodes[c.id]->type == c.type && channelNodes[c.id]->pluginId == c.plugin.id
                         && (c.type != InstrumentType::plugin || channelNodes[c.id]->epoch == p.epoch)
                     ? channelNodes[c.id]
                     : nullptr;
        if (r.node == nullptr)
        {
            r.node = std::make_shared<ChannelNode>();
            r.node->type = c.type;
            r.node->pluginId = c.plugin.id;
            r.node->epoch = p.epoch;
            if (c.type != InstrumentType::plugin)
            {
                r.node->inst = Instrument::create (c.type);
                r.node->inst->prepare (sr);
            }
        }
        if (c.type == InstrumentType::plugin && r.node->unit == nullptr && PluginProvider::current != nullptr)
            r.node->unit = PluginProvider::current->unitFor (p.epoch, c.id, c.plugin, sr, offline);
        if (c.type == InstrumentType::plugin && r.node->unit == nullptr)
            missingPlugins.addIfNotAlreadyThere (c.plugin.name);
        cn[c.id] = r.node;
        r.params = c.params;
        r.choke = c.choke;
        if (usesSample (c.type))
            r.sample = pool.get (c.sample);
        r.slices = c.slices;
        r.track = where.count (c.trackId) ? where[c.trackId] : masterIndex;
        r.gain = c.gain;
        r.pan = c.pan;
        r.audible = ! c.mute && (! chSolo || c.solo);
        r.delaySamples = 0;
        balance (r.audible ? c.gain : 0.0f, c.pan, r.gl, r.gr);
        chIndex[c.id] = (int) s->channels.size();
        s->channels.push_back (std::move (r));
    }
    channelNodes = std::move (cn);
    trackNodes = std::move (tn);
    effectNodes = std::move (en);

    std::map<int, int> patIndex;
    for (auto& cow : p.patterns)
    {
        auto& pt = *cow;
        RtPattern rp { pt.id, (double) pt.length, {} };
        for (auto& part : pt.parts)
        {
            if (! chIndex.count (part.channelId) || part.notes.empty())
                continue;
            auto& c = *p.channel (part.channelId);
            RtPart q { chIndex[part.channelId],
                       (double) pt.partLength (part.channelId),
                       c.humanTime * 0.022f * (float) (p.bpm / 60.0 * ppq),
                       c.humanVel,
                       {} };
            for (auto& n : part.notes)
            {
                if (n.start >= q.length)
                    continue;
                int hit = 0;
                forEachHit (n,
                            [&] (double st, double len, float vel)
                            {
                                q.notes.push_back ({ st < 0 ? st : swung (st, pt.swing), len, (float) n.pitch, vel, n.pan,
                                                     n.probability, (uint32_t) (n.id * 8 + hit++), n.slide });
                            });
            }
            std::sort (q.notes.begin(), q.notes.end(), [] (auto& a, auto& b) { return a.start < b.start; });
            rp.parts.push_back (std::move (q));
        }
        patIndex[pt.id] = (int) s->patterns.size();
        s->patterns.push_back (std::move (rp));
    }

    for (auto& c : p.clips)
    {
        const auto* lane = p.lane (c.laneId);
        if (c.mute || lane == nullptr || lane->mute)
            continue;
        RtClip r { c.isAudio(), (double) c.start,    (double) c.length, (double) c.offset,  0,          (uint32_t) c.id,
                   {},          dbToGain (c.gainDb), (double) c.fadeIn, (double) c.fadeOut, masterIndex };
        if (r.audio)
        {
            r.sample = c.isStretched (p.bpm) ? pool.stretched (c.sample, c.stretchFor (p.bpm), c.pitch, waitForStretch)
                                             : pool.get (c.sample);
            if (r.sample == nullptr)
                continue;
            if (where.count (lane->trackId))
                r.track = where[lane->trackId];
        }
        else
        {
            if (! patIndex.count (c.patternId))
                continue;
            r.pattern = patIndex[c.patternId];
        }
        if (r.audio)
            s->tracks[(size_t) r.track].clips = true;
        s->clips.push_back (std::move (r));
    }

    // Everything that reaches a track arrives as late as its slowest input.
    std::vector<int> arrive (s->tracks.size(), 0);
    auto lag = [] (const State::Ch& c) { return c.node->unit != nullptr ? c.node->unit->latency() : 0; };
    for (auto& c : s->channels)
        arrive[(size_t) c.track] = std::max (arrive[(size_t) c.track], lag (c));
    for (size_t i = 0; i < s->tracks.size(); ++i)
    {
        auto& t = s->tracks[i];
        t.latency = arrive[i];
        for (auto& f : t.effects)
            if (f.on)
                t.latency += f.node->latency();
        for (auto& r : t.routes)
            arrive[(size_t) r.to] = std::max (arrive[(size_t) r.to], t.latency);
        if (i == 0 || t.level != s->tracks[i - 1].level)
            s->levels.push_back ((int) i);
    }
    s->levels.erase (s->levels.begin());
    s->levels.push_back ((int) s->tracks.size());
    for (auto& c : s->channels)
    {
        c.delaySamples = arrive[(size_t) c.track] - lag (c);
        c.delay = fitDelay (c.node->delay, c.delaySamples);
    }
    for (size_t i = 0; i < s->tracks.size(); ++i)
    {
        auto& t = s->tracks[i];
        t.clipDelaySamples = arrive[i];
        t.clipDelay = fitDelay (t.node->clipDelay, arrive[i]);
        for (auto& r : t.routes)
        {
            r.delaySamples = arrive[(size_t) r.to] - t.latency;
            r.delay = fitDelay (t.node->outDelay[s->tracks[(size_t) r.to].id], r.delaySamples);
        }
    }

    for (auto& l : p.lanes)
    {
        if (! l.isAutomation() || l.mute || l.points.empty() || ! p.exists (l.target))
            continue;
        State::Automation a { l.target.kind, 0, 0, l.target.index, &p.paramDef (l.target), nullptr, l.points, p.value (l.target), -1.0f };
        switch (l.target.kind)
        {
        case ParamRef::trackGain:
        case ParamRef::trackPan:
            a.a = where[l.target.owner];
            break;
        case ParamRef::effectParam:
        {
            a.a = where[p.trackOfEffect (l.target.owner)];
            const auto& fx = p.track (s->tracks[(size_t) a.a].id)->effects;
            while (fx[(size_t) a.b].id != l.target.owner)
                ++a.b;
            a.unit = s->tracks[(size_t) a.a].effects[(size_t) a.b].node->unit.get();
            if (fx[(size_t) a.b].type == EffectType::plugin && a.unit == nullptr)
                continue;
            break;
        }
        default:
            a.a = chIndex[l.target.owner];
            a.unit = l.target.kind == ParamRef::channelParam ? s->channels[(size_t) a.a].node->unit.get() : nullptr;
            if (l.target.kind == ParamRef::channelParam && a.unit == nullptr
                && p.channel (l.target.owner)->type == InstrumentType::plugin)
                continue;
            break;
        }
        s->automation.push_back (std::move (a));
    }
    publish (s.release());
}

//==============================================================================
void Engine::push (const Command& c)
{
    const juce::SpinLock::ScopedLockType sl (commandLock); // producers only
    const auto w = commandFifo.write (1);
    w.forEach ([&] (int i) { commands[i] = c; });
}

void Engine::play()
{
    push ({ .type = Command::play });
}

void Engine::stop()
{
    push ({ .type = Command::stop });
}

void Engine::finish()
{
    push ({ .type = Command::finish });
}

void Engine::seek (double t)
{
    push ({ .type = Command::seek, .value = std::max (0.0, t) });
}

void Engine::panic()
{
    push ({ .type = Command::panic });
}

void Engine::setMode (Mode m)
{
    if (currentMode.exchange (m) != m)
        seek (0);
}

void Engine::setPattern (int id)
{
    currentPattern = id;
}

void Engine::watchSpectrum (int t)
{
    spectrumTrack = t;
}

void Engine::noteOn (int ch, int pitch, float v, int64_t d)
{
    push ({ .type = Command::on, .channelId = ch, .pitch = pitch, .velocity = v, .duration = d });
}

void Engine::noteOff (int ch, int pitch)
{
    push ({ .type = Command::off, .channelId = ch, .pitch = pitch });
}

void Engine::preview (SamplePtr s, float gain)
{
    previewSlot = (previewSlot + 1) % 8;
    previewHold[previewSlot] = s;
    push ({ .type = Command::preview, .velocity = gain, .sample = s.get() });
}

std::vector<Engine::Recorded> Engine::takeRecorded()
{
    std::vector<Recorded> out;
    const auto r = recordFifo.read (recordFifo.getNumReady());
    r.forEach ([&] (int i) { out.push_back (records[i]); });
    return out;
}

TrackMeter* Engine::meter (int id)
{
    auto it = trackNodes.find (id);
    return it == trackNodes.end() ? nullptr : &it->second->meter;
}

float Engine::reduction (int id) const
{
    auto it = effectNodes.find (id);
    return it == effectNodes.end() || it->second->fx == nullptr ? 0.0f : it->second->fx->reduction.load();
}

int Engine::masterLatency() const
{
    auto* s = pending.load() ? pending.load() : active;
    return s != nullptr && ! s->tracks.empty() ? s->tracks.back().latency : 0;
}

int Engine::latency (int id) const
{
    if (auto* s = pending.load() ? pending.load() : active)
        for (auto& t : s->tracks)
            if (t.id == id)
                return t.latency;
    return 0;
}

void Engine::setThreads (int n)
{
    workers = n > 0 ? std::make_unique<Workers> (n) : nullptr;
}

//==============================================================================
void Engine::addEvent (ChannelNode& c, const NoteEvent& e)
{
    if (c.numEvents >= ChannelNode::maxEvents)
        return;
    int i = c.numEvents++;
    while (i > 0 && c.events[i - 1].offset > e.offset)
    {
        c.events[i] = c.events[i - 1];
        --i;
    }
    c.events[i] = e;
}

void Engine::allNotesOff (State& s, NoteEvent::Type t)
{
    for (auto& c : s.channels)
        addEvent (*c.node, { 0, t });
}

void Engine::runCommand (const Command& c)
{
    auto& s = *active;
    // Notes played while stopped are timed by the sample clock, so Capture can still place them.
    const double now = playing ? pos : (double) sampleClock * s.tps;
    auto finishRecording = [&] (Held& h, double end)
    {
        if (h.rolling != (bool) playing)
            end = h.start + stepTicks;
        const auto w = recordFifo.write (1);
        w.forEach ([&] (int i) { records[i] = { h.channelId, h.pitch, h.velocity, h.start, end, h.armed, h.rolling }; });
        h.on = false;
    };
    switch (c.type)
    {
    case Command::play:
        loopCount = 0;
        for (auto& h : held)
            if (h.on)
                finishRecording (h, now);
        startedAt = sampleClock.load();
        playing = true;
        break;
    case Command::stop:
        if (playing)
        {
            fadeFrom = pos;
            allNotesOff (s, NoteEvent::allOff);
        }
        for (auto& h : held)
            if (h.on)
                finishRecording (h, pos);
        playing = false;
        break;
    case Command::finish:
        playing = false;
        break;
    case Command::seek:
        if (playing)
        {
            fadeFrom = pos;
            allNotesOff (s, NoteEvent::allOff);
        }
        pos = c.value;
        shownPos = pos;
        break;
    case Command::panic:
        allNotesOff (s, NoteEvent::choke);
        previewNow = nullptr;
        break;
    case Command::on:
    case Command::off:
        for (size_t i = 0; i < s.channels.size(); ++i)
        {
            auto& ch = s.channels[i];
            if (ch.id != c.channelId)
                continue;
            if (c.type == Command::on)
            {
                if (ch.choke > 0)
                    for (auto& o : s.channels)
                        if (o.choke == ch.choke)
                            addEvent (*o.node, { 0, NoteEvent::choke });
                addEvent (*ch.node, { 0, NoteEvent::on, (float) c.pitch, c.velocity, 0, c.duration });
                ++channelHits[i & 255];
                if (c.duration < 0)
                    for (auto& h : held)
                        if (! h.on)
                        {
                            h = { true, c.channelId, c.pitch, c.velocity, now, playing && recording, playing };
                            break;
                        }
            }
            else
            {
                addEvent (*ch.node, { 0, NoteEvent::off, (float) c.pitch });
                for (auto& h : held)
                    if (h.on && h.channelId == c.channelId && h.pitch == c.pitch)
                        finishRecording (h, now);
            }
        }
        break;
    case Command::preview:
        previewOld = previewNow;
        previewOldPos = previewPos;
        previewOldGain = previewGain;
        previewFade = 1;
        previewNow = c.sample;
        previewPos = 0;
        previewGain = c.velocity;
        break;
    }
}

void Engine::schedulePattern (State& s, int pi, double a, double b, double offsetTicks, double clipEnd, double minLocal,
                              uint32_t salt)
{
    // a..b is the window in pattern-local ticks, offsetTicks is where a sits in this chunk.
    auto& pat = s.patterns[(size_t) pi];
    for (auto& part : pat.parts)
    {
        if (part.notes.empty())
            continue;
        const double early = std::min (0.0, part.notes.front().start), jit = part.jitter;
        const auto k0 = (int64_t) std::max (0.0, std::floor ((a - jit - ppq) / part.length)),
                   k1 = (int64_t) std::floor ((b - early) / part.length);
        for (int64_t k = k0; k <= k1; ++k)
        {
            const double base = (double) k * part.length;
            auto it = a <= minLocal ? part.notes.begin()
                                    : std::lower_bound (part.notes.begin(), part.notes.end(), a - jit - base,
                                                        [] (auto& n, double t) { return n.start < t; });
            for (; it != part.notes.end() && base + it->start < b; ++it)
            {
                const uint32_t h = hash (it->id, (uint32_t) k, salt);
                double t = base + it->start + (jit > 0 ? hashUnit (h) * jit : 0.0);
                // A nudge that points before the start of the pattern plays right at the start.
                if (t < minLocal && base + it->start + ppq >= minLocal && it->start < 0 && base <= minLocal)
                    t = minLocal;
                if (t < a || t >= b || t >= clipEnd)
                    continue;
                if (it->probability < 1.0f && hashUnit (hash (h, 0x51u, salt)) >= it->probability)
                    continue;
                const float vel =
                    clamp01 (it->velocity * (1.0f + part.humanVel * 0.5f * (hashUnit (hash (h, 0x77u, salt)) * 2 - 1)));
                const double len = std::min (it->length, clipEnd - t);
                auto& ch = s.channels[(size_t) part.channel];
                const int off = std::clamp ((int) ((t - a + offsetTicks) / s.tps), 0, chunkSize - 1);
                if (ch.choke > 0 && ! it->slide)
                    for (auto& o : s.channels)
                        if (o.choke == ch.choke)
                            addEvent (*o.node, { off, NoteEvent::choke });
                addEvent (*ch.node, { off, it->slide ? NoteEvent::slide : NoteEvent::on, it->pitch, vel, it->pan,
                                      std::max<int64_t> (1, (int64_t) (len / s.tps)) });
                ++channelHits[(size_t) part.channel & 255];
            }
        }
    }
}

static void renderAudioClip (const RtClip& c, float* L, float* R, double from, int start, int n, double tps, double sr,
                             bool fadeOut)
{
    // Position is derived from song time every chunk, so clips never drift.
    const Sample& smp = *c.sample;
    const double ticksPerSec = tps * sr, inc = smp.rate / sr, edge = 0.002 * ticksPerSec;
    double p = (from - c.start + c.offset) / ticksPerSec * smp.rate;
    const float *dl = smp.chan (0), *dr = smp.chan (1);
    const double sampleEnd = smp.length;
    for (int i = 0; i < n; ++i, p += inc)
    {
        const double t = from + i * tps - c.start, left = c.length - t;
        if (t < -1.0e-3 || left <= 0 || p < -1.0e-3 || p >= sampleEnd)
            continue;
        double g = c.gain;
        if (c.fadeIn > 0 && t < c.fadeIn)
            g *= std::sin (std::max (0.0, t) / c.fadeIn * 1.5707963);
        else if (c.offset > 0 && t < edge)
            g *= std::max (0.0, t) / edge;
        if (c.fadeOut > 0 && left < c.fadeOut)
            g *= std::sin (left / c.fadeOut * 1.5707963);
        else if (left < edge)
            g *= left / edge;
        if (fadeOut)
            g *= 1.0 - (double) (i + 1) / n;
        L[start + i] += hermite (dl, smp.length, std::max (0.0, p)) * (float) g;
        R[start + i] += hermite (dr, smp.length, std::max (0.0, p)) * (float) g;
    }
}

void Engine::sequence (State& s, int n)
{
    if (fadeFrom >= 0)
    {
        if (currentMode == Mode::song)
            for (auto& c : s.clips)
                if (c.audio)
                    renderAudioClip (c, s.tracks[(size_t) c.track].node->l, s.tracks[(size_t) c.track].node->r, fadeFrom, 0, n,
                                     s.tps, sr, true);
        fadeFrom = -1;
    }
    if (! playing)
        return;

    const bool song = currentMode == Mode::song;
    double done = 0; // ticks already covered in this chunk
    const double total = n * s.tps;
    for (int guard = 0; guard < 8 && done < total - 1e-9; ++guard)
    {
        double end = pos + (total - done);
        bool wrap = false, halt = false;
        if (song)
        {
            const bool region = s.loopEnd > s.loopStart;
            const double last = openEnd ? 1.0e15 : s.songEnd;
            const double stopAt = looping && region && pos < s.loopEnd ? s.loopEnd : last;
            if (last <= 0)
            {
                playing = false;
                allNotesOff (s, NoteEvent::allOff);
                return;
            }
            if (end >= stopAt)
            {
                end = std::max (pos, stopAt);
                if (looping)
                    wrap = true;
                else
                    halt = true;
            }
            for (auto& c : s.clips)
            {
                const double a = std::max (pos, c.start), b = std::min (end, c.start + c.length);
                if (a >= b)
                    continue;
                if (c.audio)
                {
                    const int i0 = (int) std::ceil ((done + a - pos) / s.tps - 1e-6),
                              i1 = std::min (n, (int) std::ceil ((done + b - pos) / s.tps - 1e-6));
                    auto& t = *s.tracks[(size_t) c.track].node;
                    if (i1 > i0)
                        renderAudioClip (c, t.l, t.r, pos + i0 * s.tps - done, i0, i1 - i0, s.tps, sr, false);
                }
                else
                    schedulePattern (s, c.pattern, a - c.start + c.offset, b - c.start + c.offset, done + a - pos,
                                     c.offset + c.length, c.offset, c.id + loopCount * 7919u);
            }
        }
        else
        {
            for (size_t i = 0; i < s.patterns.size(); ++i)
                if (s.patterns[i].id == currentPattern)
                    schedulePattern (s, (int) i, pos, end, done, 1.0e15, 0, 1);
        }

        if (metronome)
            for (double beat = std::ceil (pos / s.beatTicks - 1e-9) * s.beatTicks; beat < end; beat += s.beatTicks)
            {
                clickEnv = 1;
                clickPhase = 0;
                clickHz = std::fmod (beat + 0.5, s.barTicks) < 1.0 ? 1760.0f : 1175.0f;
            }

        done += end - pos;
        pos = end;
        if (wrap)
        {
            pos = s.loopEnd > s.loopStart && end <= s.loopEnd + 1e-6 && end >= s.loopEnd - 1e-6 ? s.loopStart : 0.0;
            ++loopCount;
        }
        if (halt)
        {
            playing = false;
            pos = 0;
            break;
        }
    }
    shownPos = pos;
}

void Engine::runJobs (int count, void (*fn) (void*, int), void* data)
{
    if (parallel && count > 1)
        workers->run (count, fn, data);
    else
        for (int i = 0; i < count; ++i)
            fn (data, i);
}

// Moves every automated control to where its line is now. Outside song playback the controls keep their own setting.
void Engine::automate (State& s)
{
    const bool song = currentMode == Mode::song;
    // A fader takes one block to glide to its new value, so aim one block ahead. A jump written on the beat is then
    // complete when the note on that beat starts.
    double ahead = pos + (playing ? 2 * chunkSize * s.tps : 0.0);
    if (looping && s.loopEnd > s.loopStart && pos < s.loopEnd && ahead >= s.loopEnd)
        ahead += s.loopStart - s.loopEnd;
    for (auto& a : s.automation)
    {
        if (! song && a.unit != nullptr)
            continue; // a plugin keeps its last position
        const float at = song ? automationAt (a.points, ahead) : -2.0f;
        if (at == a.last)
            continue;
        a.last = at;
        if (a.unit != nullptr)
        {
            a.unit->setParameter (a.c, at);
            continue;
        }
        const float v = ! song ? a.base : a.kind == ParamRef::trackGain ? positionToDb (at) : a.def->fromNorm (at);
        switch (a.kind)
        {
        case ParamRef::trackGain:
        case ParamRef::trackPan:
        {
            auto& t = s.tracks[(size_t) a.a];
            (a.kind == ParamRef::trackGain ? t.gainDb : t.pan) = v;
            balance (t.audible ? dbToGain (t.gainDb) : 0.0f, t.pan, t.gl, t.gr);
            break;
        }
        case ParamRef::channelGain:
        case ParamRef::channelPan:
        {
            auto& c = s.channels[(size_t) a.a];
            (a.kind == ParamRef::channelGain ? c.gain : c.pan) = v;
            balance (c.audible ? c.gain : 0.0f, c.pan, c.gl, c.gr);
            break;
        }
        case ParamRef::channelParam:
            s.channels[(size_t) a.a].params[(size_t) a.c] = v;
            break;
        case ParamRef::effectParam:
            s.tracks[(size_t) a.a].effects[(size_t) a.b].params[(size_t) a.c] = v;
            break;
        case ParamRef::none:
            break;
        }
    }
}

// Effects, fader and meter of one track. Runs on any engine thread and touches nothing but this track.
void Engine::runTrack (State& s, int index, int n)
{
    auto& t = s.tracks[(size_t) index];
    auto& d = *t.node;
    for (auto& f : t.effects)
    {
        auto* key = f.key >= 0 ? s.tracks[(size_t) f.key].node.get() : nullptr;
        if (f.node->unit != nullptr)
        {
            if (f.on)
                f.node->unit->process (d.l, d.r, n, nullptr, 0, key != nullptr ? key->keyL : nullptr, key != nullptr ? key->keyR : nullptr,
                                       { s.bpm, block.tick, s.tps, block.rolling, s.sigNum, s.sigDen });
            continue;
        }
        if (f.node->fx == nullptr)
            continue; // a missing plugin lets the sound through
        if (f.on)
        {
            auto& x = *f.node->fx;
            x.tick = block.tick;
            x.ticksPerSample = s.tps;
            x.rolling = block.rolling;
            x.keyL = key != nullptr ? key->keyL : nullptr;
            x.keyR = key != nullptr ? key->keyR : nullptr;
            x.process (d.l, d.r, n, f.params.data(), s.bpm);
        }
        else
            f.node->fx->reduction = 0;
    }
    if (t.id == spectrumTrack)
    {
        int w = spectrumWrite.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            spectrumBuffer[w] = 0.5f * (d.l[i] + d.r[i]);
            w = (w + 1) % spectrumSize;
        }
        spectrumWrite.store (w, std::memory_order_release);
    }
    if (t.keyed)
    {
        std::copy_n (d.l, n, d.keyL);
        std::copy_n (d.r, n, d.keyR);
    }
    if (d.gl < 0)
    {
        d.gl = t.gl;
        d.gr = t.gr;
    }
    const float sl = (t.gl - d.gl) / (float) n, sr2 = (t.gr - d.gr) / (float) n;
    float pl = 0, pr = 0, sum = 0;
    for (int i = 0; i < n; ++i)
    {
        d.gl += sl;
        d.gr += sr2;
        d.l[i] *= d.gl;
        d.r[i] *= d.gr;
        pl = std::max (pl, std::abs (d.l[i]));
        pr = std::max (pr, std::abs (d.r[i]));
        sum += d.l[i] * d.l[i] + d.r[i] * d.r[i];
    }
    d.gl = t.gl;
    d.gr = t.gr;
    if (! std::isfinite (sum)) // contain a misbehaving effect instead of poisoning the mix
    {
        std::fill_n (d.l, n, 0.0f);
        std::fill_n (d.r, n, 0.0f);
        pl = pr = sum = 0;
    }
    if (pl > d.meter.peakL)
        d.meter.peakL = pl;
    if (pr > d.meter.peakR)
        d.meter.peakR = pr;
    d.meter.rms = d.meter.rms * 0.98f + 0.02f * sum / (float) (2 * n);
}

void Engine::processChunk (float* outL, float* outR, int n, const float* inL, const float* inR)
{
    // If the retire queue is full (message thread stalled) the swap simply waits.
    if (retireFifo.getFreeSpace() > 0)
        if (auto* fresh = pending.exchange (nullptr, std::memory_order_acq_rel))
        {
            if (active != nullptr)
                retireFifo.write (1).forEach ([&] (int i) { retired[i] = active; });
            active = fresh;
        }
    if (active == nullptr)
    {
        std::fill_n (outL, n, 0.0f);
        std::fill_n (outR, n, 0.0f);
        return;
    }
    auto& s = *active;

    for (auto& c : s.channels)
        c.node->numEvents = 0;
    for (auto& t : s.tracks)
    {
        std::fill_n (t.node->l, n, 0.0f);
        std::fill_n (t.node->r, n, 0.0f);
    }
    {
        const auto r = commandFifo.read (commandFifo.getNumReady());
        r.forEach ([&] (int i) { runCommand (commands[i]); });
    }
    block = { &s, this, n, pos, playing };
    automate (s);
    sequence (s, n);

    // Channels write to their own buffers, so they can run side by side. Mixing them stays in a fixed order.
    runJobs ((int) s.channels.size(),
             [] (void* p, int i)
             {
                 auto& b = *static_cast<Block*> (p);
                 auto& c = b.s->channels[(size_t) i];
                 auto& d = *c.node;
                 d.sounded = d.unit != nullptr || (d.inst != nullptr && (d.numEvents > 0 || d.inst->isActive()));
                 if (! d.sounded)
                     return;
                 if (d.unit != nullptr)
                 {
                     d.unit->process (d.l, d.r, b.n, d.events, d.numEvents, nullptr, nullptr,
                                      { b.s->bpm, b.tick, b.s->tps, b.rolling, b.s->sigNum, b.s->sigDen });
                     return;
                 }
                 d.inst->setSlices (c.slices.data(), (int) c.slices.size());
                 d.inst->process (d.l, d.r, b.n, c.params.data(), c.sample.get(), d.events, d.numEvents);
             },
             &block);

    const int monitor = monitorTrack;
    for (auto& t : s.tracks)
    {
        if (inL != nullptr && t.id == monitor)
            for (int i = 0; i < n; ++i)
            {
                t.node->l[i] += inL[i];
                t.node->r[i] += inR[i];
            }
        if (t.clipDelay != nullptr && (t.clips || t.id == monitor))
            t.clipDelay->process (t.node->l, t.node->r, n, t.clipDelaySamples);
    }
    for (auto& c : s.channels)
    {
        auto& d = *c.node;
        if (! d.sounded && c.delay == nullptr)
        {
            d.gl = c.gl;
            d.gr = c.gr;
            continue;
        }
        if (! d.sounded)
        {
            std::fill_n (d.l, n, 0.0f);
            std::fill_n (d.r, n, 0.0f);
        }
        if (d.gl < 0)
        {
            d.gl = c.gl;
            d.gr = c.gr;
        }
        const float sl = (c.gl - d.gl) / (float) n, sr2 = (c.gr - d.gr) / (float) n;
        auto& t = *s.tracks[(size_t) c.track].node;
        for (int i = 0; i < n; ++i)
        {
            d.gl += sl;
            d.gr += sr2;
            d.l[i] *= d.gl;
            d.r[i] *= d.gr;
        }
        if (c.delay != nullptr)
            c.delay->process (d.l, d.r, n, c.delaySamples);
        if (d.unit != nullptr) // a broken plugin must not poison the mix
        {
            float sum = 0;
            for (int i = 0; i < n; ++i)
                sum += d.l[i] * d.l[i] + d.r[i] * d.r[i];
            if (! std::isfinite (sum))
                continue;
        }
        for (int i = 0; i < n; ++i)
        {
            t.l[i] += d.l[i];
            t.r[i] += d.r[i];
        }
        d.gl = c.gl;
        d.gr = c.gr;
    }

    int from = 0;
    for (const int to : s.levels)
    {
        struct Group
        {
            Block* b;
            int from;
        } group { &block, from };

        runJobs (to - from,
                 [] (void* p, int i)
                 {
                     auto& q = *static_cast<Group*> (p);
                     q.b->e->runTrack (*q.b->s, q.from + i, q.b->n);
                 },
                 &group);
        for (int k = from; k < to; ++k)
        {
            auto& t = s.tracks[(size_t) k];
            auto& d = *t.node;
            if (trackTap)
                trackTap (t.id, d.l, d.r, n);
            for (auto& r : t.routes)
            {
                auto& o = *s.tracks[(size_t) r.to].node;
                float tl[chunkSize], tr[chunkSize];
                const float *l = d.l, *q = d.r;
                if (r.delay != nullptr)
                {
                    std::copy_n (d.l, n, tl);
                    std::copy_n (d.r, n, tr);
                    r.delay->process (tl, tr, n, r.delaySamples);
                    l = tl;
                    q = tr;
                }
                for (int i = 0; i < n; ++i)
                {
                    o.l[i] += l[i] * r.level;
                    o.r[i] += q[i] * r.level;
                }
            }
        }
        from = to;
    }
    sampleClock += n;

    auto& m = *s.tracks.back().node;
    loudness.process (m.l, m.r, n);
    for (int i = 0; i < n; ++i)
    {
        float l = m.l[i], r = m.r[i];
        if (previewOld != nullptr)
        {
            previewFade -= 1.0f / (0.005f * (float) sr);
            if (previewFade <= 0 || previewOldPos >= previewOld->length)
                previewOld = nullptr;
            else
            {
                l += hermite (previewOld->chan (0), previewOld->length, previewOldPos) * previewOldGain * previewFade;
                r += hermite (previewOld->chan (1), previewOld->length, previewOldPos) * previewOldGain * previewFade;
                previewOldPos += previewOld->rate / sr;
            }
        }
        if (previewNow != nullptr)
        {
            if (previewPos >= previewNow->length)
                previewNow = nullptr;
            else
            {
                l += hermite (previewNow->chan (0), previewNow->length, previewPos) * previewGain;
                r += hermite (previewNow->chan (1), previewNow->length, previewPos) * previewGain;
                previewPos += previewNow->rate / sr;
            }
        }
        if (clickEnv > 0.001f)
        {
            const float c = std::sin (twoPi * clickPhase) * clickEnv * 0.35f;
            clickPhase += clickHz / (float) sr;
            if (clickPhase >= 1)
                clickPhase -= 1;
            clickEnv *= 1.0f - 90.0f / (float) sr;
            l += c;
            r += c;
        }
        outL[i] = l;
        outR[i] = r;
    }
}

void Engine::process (float* l, float* r, int n, const float* inL, const float* inR)
{
    const juce::ScopedNoDenormals noDenormals;
    const auto t0 = juce::Time::getHighResolutionTicks();
    // Waking the other cores costs more than it saves on a light project.
    parallel = workers != nullptr && (offline || load > (parallel ? 0.05f : 0.2f));
    if (parallel)
        workers->wake();
    for (int i = 0; i < n; i += chunkSize)
        processChunk (l + i, r + i, std::min (chunkSize, n - i), inL != nullptr ? inL + i : nullptr, inR != nullptr ? inR + i : nullptr);
    if (parallel)
        workers->rest();
    const double used = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0), budget = n / sr;
    load = load * 0.95f + 0.05f * (float) (used / budget);
    if (used > budget)
        ++overruns;
}
}
