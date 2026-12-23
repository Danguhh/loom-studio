#include "Project.h"
#include <atomic>

namespace loom
{
using juce::DynamicObject;
using juce::var;

template <typename V, typename Id>
static auto* findById (V& v, Id id)
{
    for (auto& x : v)
        if (x.id == id)
            return &x;
    return (decltype (&v[0])) nullptr;
}

const Part* Pattern::part (int cid) const
{
    for (auto& p : parts)
        if (p.channelId == cid)
            return &p;
    return nullptr;
}

Part& Pattern::partFor (int cid)
{
    for (auto& p : parts)
        if (p.channelId == cid)
            return p;
    parts.push_back ({ cid, 0, {} });
    return parts.back();
}

int Pattern::partLength (int cid) const
{
    auto* p = part (cid);
    return p != nullptr && p->length > 0 ? p->length : length;
}

const Pattern* Project::pattern (int id) const
{
    for (auto& p : patterns)
        if (p->id == id)
            return &*p;
    return nullptr;
}

Pattern* Project::pattern (int id)
{
    for (auto& p : patterns)
        if (p->id == id)
            return &p.write();
    return nullptr;
}

const Channel* Project::channel (int id) const
{
    return findById (channels, id);
}

Channel* Project::channel (int id)
{
    return findById (channels, id);
}

const MixTrack* Project::track (int id) const
{
    return findById (tracks, id);
}

MixTrack* Project::track (int id)
{
    return findById (tracks, id);
}

const Lane* Project::lane (int id) const
{
    return findById (lanes, id);
}

Lane* Project::lane (int id)
{
    return findById (lanes, id);
}

const Clip* Project::clip (int id) const
{
    return findById (clips, id);
}

Clip* Project::clip (int id)
{
    return findById (clips, id);
}

uint32_t Project::nextEpoch()
{
    static std::atomic<uint32_t> n { 0 };
    return ++n;
}

const Effect* Project::effect (int id) const
{
    for (auto& t : tracks)
        if (auto* e = findById (t.effects, id))
            return e;
    return nullptr;
}

int Project::trackOfEffect (int id) const
{
    for (auto& t : tracks)
        if (findById (t.effects, id) != nullptr)
            return t.id;
    return 0;
}

const Lane* Project::automation (const ParamRef& r) const
{
    for (auto& l : lanes)
        if (l.target == r)
            return &l;
    return nullptr;
}

bool Project::exists (const ParamRef& r) const
{
    switch (r.kind)
    {
    case ParamRef::trackGain:
    case ParamRef::trackPan:
        return track (r.owner) != nullptr;
    case ParamRef::channelGain:
    case ParamRef::channelPan:
        return channel (r.owner) != nullptr;
    case ParamRef::channelParam:
        if (auto* c = channel (r.owner))
            return r.index >= 0 && (c->type == InstrumentType::plugin || r.index < (int) c->params.size());
        return false;
    case ParamRef::effectParam:
        if (auto* e = effect (r.owner))
            return r.index >= 0 && (e->type == EffectType::plugin || r.index < (int) e->params.size());
        return false;
    case ParamRef::none:
        break;
    }
    return false;
}

const ParamDef& Project::paramDef (const ParamRef& r) const
{
    static const ParamDef pan { "pan", "Pan", "", -1, 1, 0, 0, Unit::percent },
        gain { "gain", "Volume", "", 0, 1, 0.8f, 0, Unit::percent }, plain { "", "", "", 0, 1, 0, 0, Unit::percent },
        fader { "fader", "Volume", "", -100, 6, 0, 0, Unit::db };
    if (exists (r))
        switch (r.kind)
        {
        case ParamRef::trackGain:
            return fader;
        case ParamRef::channelGain:
            return gain;
        case ParamRef::trackPan:
        case ParamRef::channelPan:
            return pan;
        case ParamRef::channelParam:
            if (auto* c = channel (r.owner); c->type != InstrumentType::plugin)
                return def (c->type).params[(size_t) r.index];
            break;
        case ParamRef::effectParam:
            if (auto* e = effect (r.owner); e->type != EffectType::plugin)
                return def (e->type).params[(size_t) r.index];
            break;
        case ParamRef::none:
            break;
        }
    return plain;
}

float Project::value (const ParamRef& r) const
{
    if (exists (r))
        switch (r.kind)
        {
        case ParamRef::trackGain:
            return track (r.owner)->gainDb;
        case ParamRef::trackPan:
            return track (r.owner)->pan;
        case ParamRef::channelGain:
            return channel (r.owner)->gain;
        case ParamRef::channelPan:
            return channel (r.owner)->pan;
        case ParamRef::channelParam:
            if (auto* c = channel (r.owner); r.index < (int) c->params.size())
                return c->params[(size_t) r.index];
            break;
        case ParamRef::effectParam:
            if (auto* e = effect (r.owner); r.index < (int) e->params.size())
                return e->params[(size_t) r.index];
            break;
        case ParamRef::none:
            break;
        }
    return 0;
}

float Project::fromNorm (const ParamRef& r, float n) const
{
    return r.kind == ParamRef::trackGain ? positionToDb (n) : paramDef (r).fromNorm (n);
}

float Project::toNorm (const ParamRef& r, float v) const
{
    return r.kind == ParamRef::trackGain ? dbToPosition (v) : paramDef (r).toNorm (v);
}

String Project::describe (const ParamRef& r) const
{
    if (! exists (r))
        return "Automation";
    String owner;
    switch (r.kind)
    {
    case ParamRef::trackGain:
    case ParamRef::trackPan:
        owner = track (r.owner)->name;
        break;
    case ParamRef::effectParam:
    {
        auto* e = effect (r.owner);
        owner = track (trackOfEffect (r.owner))->name + " " + (e->type == EffectType::plugin ? e->plugin.name : String (def (e->type).name));
        if (e->type == EffectType::eq)
            owner << " " << def (e->type).params[(size_t) r.index].section;
        break;
    }
    default:
        owner = channel (r.owner)->name;
        break;
    }
    return owner + " " + paramDef (r).name;
}

void Project::dropDeadAutomation()
{
    std::erase_if (lanes, [this] (auto& l) { return l.isAutomation() && ! exists (l.target); });
}

void Project::eachPlugin (const std::function<void (int, PluginSlot&)>& fn)
{
    for (auto& c : channels)
        if (c.type == InstrumentType::plugin)
            fn (c.id, c.plugin);
    for (auto& t : tracks)
        for (auto& e : t.effects)
            if (e.type == EffectType::plugin)
                fn (e.id, e.plugin);
}

float automationAt (const std::vector<AutoPoint>& v, double tick)
{
    if (v.empty())
        return 0;
    auto it = std::upper_bound (v.begin(), v.end(), tick, [] (double t, auto& p) { return t < p.tick; });
    if (it == v.begin())
        return it->value;
    auto& a = *(it - 1);
    if (it == v.end())
        return a.value;
    double x = (tick - a.tick) / (it->tick - a.tick);
    if (a.curve != 0)
        x = a.curve > 0 ? std::pow (x, 1.0 + a.curve * 5.0) : 1.0 - std::pow (1.0 - x, 1.0 - a.curve * 5.0);
    return a.value + (it->value - a.value) * (float) x;
}

Effect* Project::effect (int id)
{
    for (auto& t : tracks)
        if (auto* e = findById (t.effects, id))
            return e;
    return nullptr;
}

int Project::songEnd() const
{
    int e = 0;
    for (auto& c : clips)
        e = juce::jmax (e, c.end());
    return e;
}

int Project::addPattern (const String& n, int len)
{
    Pattern p;
    p.id = newId();
    p.name = n;
    p.length = len;
    p.colour = (int) patterns.size();
    patterns.emplace_back (std::move (p));
    return patterns.back()->id;
}

int Project::addMixTrack (const String& n, MixTrack::Kind k, int colour)
{
    MixTrack t;
    t.id = newId();
    t.name = n;
    t.kind = k;
    t.colour = colour;
    tracks.push_back (std::move (t));
    return tracks.back().id;
}

int Project::addChannel (const String& n, InstrumentType type, int preset, const String& sample)
{
    Channel c;
    c.id = newId();
    c.name = n;
    c.type = type;
    c.colour = (int) channels.size();
    c.params = def (type).presetValues (preset);
    c.sample = sample;
    c.trackId = addMixTrack (n, MixTrack::track, c.colour);
    channels.push_back (std::move (c));
    return channels.back().id;
}

int Project::addLane (const String& n)
{
    Lane l;
    l.id = newId();
    l.colour = (int) lanes.size();
    l.name = n.isNotEmpty() ? n : "Track " + String (lanes.size() + 1);
    lanes.push_back (l);
    return l.id;
}

void Project::removeTrack (int id)
{
    if (tracks.empty() || tracks[0].id == id)
        return;
    std::erase_if (tracks, [=] (auto& t) { return t.id == id; });
    for (auto& t : tracks)
    {
        if (t.output == id)
            t.output = 0;
        std::erase_if (t.sends, [=] (auto& s) { return s.busId == id; });
        for (auto& e : t.effects)
            if (e.sidechain == id)
                e.sidechain = 0;
    }
    for (auto& c : channels)
        if (c.trackId == id)
            c.trackId = tracks[0].id;
    for (auto& l : lanes)
        if (l.trackId == id)
            l.trackId = 0;
    dropDeadAutomation();
}

void Project::removeChannel (int id)
{
    const auto* c = channel (id);
    if (c == nullptr)
        return;
    const int tid = c->trackId;
    std::erase_if (channels, [=] (auto& x) { return x.id == id; });
    for (auto& p : patterns)
        if (p->part (id) != nullptr)
            std::erase_if (p.write().parts, [=] (auto& x) { return x.channelId == id; });

    bool used = false;
    for (auto& x : channels)
        used |= x.trackId == tid;
    for (auto& l : lanes)
        used |= l.trackId == tid;
    if (auto* t = track (tid); t != nullptr && ! used && t->kind == MixTrack::track)
        removeTrack (tid);
    dropDeadAutomation();
}

void Project::removePattern (int id)
{
    if (patterns.size() <= 1)
        return;
    std::erase_if (patterns, [=] (auto& p) { return p->id == id; });
    std::erase_if (clips, [=] (auto& c) { return c.patternId == id; });
}

void Project::removeLane (int id)
{
    std::erase_if (lanes, [=] (auto& l) { return l.id == id; });
    std::erase_if (clips, [=] (auto& c) { return c.laneId == id; });
}

bool Project::wouldCycle (int from, int to) const
{
    if (from == to)
        return true;
    std::vector<int> stack { to };
    std::vector<int> seen;
    while (! stack.empty())
    {
        const int id = stack.back();
        stack.pop_back();
        if (id == from)
            return true;
        if (std::find (seen.begin(), seen.end(), id) != seen.end())
            continue;
        seen.push_back (id);
        if (auto* t = track (id))
        {
            if (t->output != 0)
                stack.push_back (t->output);
            for (auto& s : t->sends)
                stack.push_back (s.busId);
            for (auto& o : tracks) // whoever listens to this track runs after it
                for (auto& e : o.effects)
                    if (e.sidechain == id)
                        stack.push_back (o.id);
        }
    }
    return false;
}

Project Project::createDefault()
{
    Project p;
    p.bpm = 140;
    p.addMixTrack ("Master", MixTrack::master, 0);
    p.addChannel ("Kick", InstrumentType::sampler, 0, "factory:Kicks/Kick Oak.wav");
    p.addChannel ("Snare", InstrumentType::sampler, 0, "factory:Snares/Snare Walnut.wav");
    p.addChannel ("Clap", InstrumentType::sampler, 0, "factory:Claps/Clap Room.wav");
    p.addChannel ("Closed Hat", InstrumentType::sampler, 0, "factory:Hats/Hat Thread.wav");
    p.addChannel ("Open Hat", InstrumentType::sampler, 0, "factory:Hats/Open Hat Silk.wav");
    p.addChannel ("808", InstrumentType::bass808, 1);
    p.addChannel ("Keys", InstrumentType::epiano, 0);
    p.channels[3].choke = p.channels[4].choke = 1;
    p.channels[5].root = 36;

    const int rev = p.addMixTrack ("Reverb", MixTrack::bus, 7);
    p.track (rev)->effects.push_back ({ p.newId(), EffectType::reverb, def (EffectType::reverb).presetValues (3), true });
    p.tracks[0].effects.push_back ({ p.newId(), EffectType::limiter, def (EffectType::limiter).defaults(), true });

    p.addPattern ("Pattern 1", p.barTicks());
    for (int i = 0; i < 6; ++i)
        p.addLane();
    return p;
}

//==============================================================================
static var obj (std::initializer_list<std::pair<const char*, var>> kv)
{
    auto* o = new DynamicObject();
    for (auto& [k, v] : kv)
        o->setProperty (k, v);
    return var (o);
}

template <typename C, typename F>
static var arr (const C& c, F&& f)
{
    juce::Array<var> a;
    for (auto& x : c)
        a.add (f (x));
    return var (a);
}

// Shortest decimal that reads back as exactly the same float.
static double exact (float v)
{
    for (int digits = 4; digits < 9; ++digits)
    {
        const double d = juce::String::toDecimalStringWithSignificantFigures (v, digits).getDoubleValue();
        if ((float) d == v)
            return d;
    }
    return v;
}

static var paramsToVar (const DeviceDef& d, const std::vector<float>& v)
{
    auto* o = new DynamicObject();
    for (size_t i = 0; i < d.params.size() && i < v.size(); ++i)
        o->setProperty (d.params[i].id, exact (v[i]));
    return var (o);
}

static std::vector<float> paramsFromVar (const DeviceDef& d, const var& v)
{
    auto out = d.defaults();
    for (size_t i = 0; i < d.params.size(); ++i)
        if (v.hasProperty (d.params[i].id))
        {
            const float f = (float) (double) v[d.params[i].id];
            if (std::isfinite (f))
                out[i] = d.params[i].clamp (f);
        }
    return out;
}

template <typename E>
static E typeFromId (const String& id)
{
    if (id == "plugin")
        return E::plugin;
    for (int i = 0; i < (int) E::count; ++i)
        if (id == def ((E) i).id)
            return (E) i;
    return (E) 0;
}

static var slotToVar (const PluginSlot& s)
{
    return s.id.isEmpty() ? var() : obj ({ { "id", s.id }, { "name", s.name }, { "state", s.state } });
}

static PluginSlot slotFromVar (const var& v)
{
    return { v["id"].toString(), v["name"].toString(), v["state"].toString() };
}

var Project::toVar() const
{
    return obj (
        { { "format", "loom-studio-project" },
          { "version", projectFormatVersion },
          { "name", name },
          { "bpm", bpm },
          { "sigNum", sigNum },
          { "sigDen", sigDen },
          { "keyRoot", keyRoot },
          { "scale", scale },
          { "loopStart", loopStart },
          { "loopEnd", loopEnd },
          { "nextId", nextId },
          { "channels", arr (channels,
                             [] (auto& c)
                             {
                                 return obj ({ { "id", c.id },
                                               { "name", c.name },
                                               { "colour", c.colour },
                                               { "type", def (c.type).id },
                                               { "params", paramsToVar (def (c.type), c.params) },
                                               { "sample", c.sample },
                                               { "root", c.root },
                                               { "track", c.trackId },
                                               { "gain", exact (c.gain) },
                                               { "pan", exact (c.pan) },
                                               { "mute", c.mute },
                                               { "solo", c.solo },
                                               { "choke", c.choke },
                                               { "humanTime", exact (c.humanTime) },
                                               { "humanVel", exact (c.humanVel) },
                                               { "slices", arr (c.slices, [] (float x) { return var (exact (x)); }) },
                                               { "beats", exact (c.beats) },
                                               { "plugin", slotToVar (c.plugin) } });
                             }) },
          { "patterns",
            arr (patterns,
                 [] (auto& cow)
                 {
                     auto& p = *cow;
                     return obj (
                         { { "id", p.id },
                           { "name", p.name },
                           { "colour", p.colour },
                           { "length", p.length },
                           { "swing", exact (p.swing) },
                           { "parts",
                             arr (p.parts,
                                  [] (auto& pt)
                                  {
                                      return obj (
                                          { { "channel", pt.channelId },
                                            { "length", pt.length },
                                            // [id, start, length, pitch, velocity, pan, probability, repeats, nudge, slide]
                                            { "notes", arr (pt.notes,
                                                            [] (auto& n)
                                                            {
                                                                return var (juce::Array<var> { n.id, n.start, n.length, n.pitch,
                                                                                               exact (n.velocity), exact (n.pan),
                                                                                               exact (n.probability), n.repeats,
                                                                                               n.nudge, n.slide ? 1 : 0 });
                                                            }) } });
                                  }) } });
                 }) },
          { "tracks", arr (tracks,
                           [] (auto& t)
                           {
                               return obj (
                                   { { "id", t.id },
                                     { "name", t.name },
                                     { "colour", t.colour },
                                     { "kind", (int) t.kind },
                                     { "gainDb", exact (t.gainDb) },
                                     { "pan", exact (t.pan) },
                                     { "mute", t.mute },
                                     { "solo", t.solo },
                                     { "output", t.output },
                                     { "sends", arr (t.sends, [] (auto& s)
                                                     { return obj ({ { "bus", s.busId }, { "level", exact (s.level) } }); }) },
                                     { "effects", arr (t.effects,
                                                       [] (auto& e)
                                                       {
                                                           return obj ({ { "id", e.id },
                                                                         { "type", def (e.type).id },
                                                                         { "on", e.on },
                                                                         { "params", paramsToVar (def (e.type), e.params) },
                                                                         { "sidechain", e.sidechain },
                                                                         { "plugin", slotToVar (e.plugin) } });
                                                       }) } });
                           }) },
          { "lanes", arr (lanes,
                          [] (auto& l)
                          {
                              return obj ({ { "id", l.id },
                                            { "name", l.name },
                                            { "colour", l.colour },
                                            { "height", l.height },
                                            { "mute", l.mute },
                                            { "track", l.trackId },
                                            { "target", l.isAutomation()
                                                            ? var (juce::Array<var> { (int) l.target.kind, l.target.owner, l.target.index })
                                                            : var() },
                                            // [tick, value, curve]
                                            { "points", arr (l.points, [] (auto& q)
                                                             { return var (juce::Array<var> { q.tick, exact (q.value), exact (q.curve) }); }) } });
                          }) },
          { "clips", arr (clips,
                          [] (auto& c)
                          {
                              return obj ({ { "id", c.id },
                                            { "lane", c.laneId },
                                            { "start", c.start },
                                            { "length", c.length },
                                            { "offset", c.offset },
                                            { "pattern", c.patternId },
                                            { "sample", c.sample },
                                            { "name", c.name },
                                            { "gainDb", exact (c.gainDb) },
                                            { "fadeIn", c.fadeIn },
                                            { "fadeOut", c.fadeOut },
                                            { "mute", c.mute },
                                            { "sourceBpm", exact (c.sourceBpm) },
                                            { "pitch", exact (c.pitch) } });
                          }) },
          { "markers",
            arr (markers, [] (auto& m) { return obj ({ { "id", m.id }, { "tick", m.tick }, { "name", m.name } }); }) } });
}

static float num (const var& v, const char* k, float d, float lo, float hi)
{
    const double x = v.getProperty (k, d);
    return std::isfinite (x) ? juce::jlimit (lo, hi, (float) x) : d;
}

std::optional<Project> Project::fromVar (const var& v, String& error)
{
    if (v["format"].toString() != "loom-studio-project")
    {
        error = "This is not a Loom Studio project.";
        return {};
    }
    if ((int) v["version"] > projectFormatVersion)
    {
        error = "This project was made with a newer version of Loom Studio.";
        return {};
    }

    Project p;
    p.name = v["name"].toString();
    p.bpm = num (v, "bpm", 120, 20, 400);
    p.sigNum = juce::jlimit (1, 16, (int) v.getProperty ("sigNum", 4));
    p.sigDen = (int) v.getProperty ("sigDen", 4) == 8 ? 8 : 4;
    p.keyRoot = juce::jlimit (0, 11, (int) v["keyRoot"]);
    p.scale = juce::jlimit (0, (int) scales().size() - 1, (int) v["scale"]);
    p.loopStart = juce::jmax (0, (int) v["loopStart"]);
    p.loopEnd = juce::jmax (0, (int) v["loopEnd"]);
    int maxId = 0;
    auto id = [&] (const var& x)
    {
        const int i = (int) x["id"];
        maxId = juce::jmax (maxId, i);
        return i;
    };
    auto each = [] (const var& a, auto&& fn)
    {
        if (auto* l = a.getArray())
            for (auto& x : *l)
                fn (x);
    };

    each (v["tracks"],
          [&] (const var& t)
          {
              MixTrack m;
              m.id = id (t);
              m.name = t["name"].toString();
              m.colour = t["colour"];
              m.kind = p.tracks.empty() ? MixTrack::master : (int) t["kind"] == 1 ? MixTrack::bus : MixTrack::track;
              m.gainDb = num (t, "gainDb", 0, -100, 12);
              m.pan = num (t, "pan", 0, -1, 1);
              m.mute = t["mute"];
              m.solo = t["solo"];
              m.output = t["output"];
              each (t["sends"], [&] (const var& s) { m.sends.push_back ({ (int) s["bus"], num (s, "level", 0, 0, 1) }); });
              each (t["effects"],
                    [&] (const var& e)
                    {
                        Effect fx;
                        fx.id = id (e);
                        fx.type = typeFromId<EffectType> (e["type"].toString());
                        fx.on = e["on"];
                        fx.params = paramsFromVar (def (fx.type), e["params"]);
                        fx.sidechain = e["sidechain"];
                        fx.plugin = slotFromVar (e["plugin"]);
                        m.effects.push_back (std::move (fx));
                    });
              p.tracks.push_back (std::move (m));
          });
    if (p.tracks.empty())
    {
        error = "The project file is damaged: it has no master track.";
        return {};
    }

    each (v["channels"],
          [&] (const var& c)
          {
              Channel ch;
              ch.id = id (c);
              ch.name = c["name"].toString();
              ch.colour = c["colour"];
              ch.type = typeFromId<InstrumentType> (c["type"].toString());
              ch.params = paramsFromVar (def (ch.type), c["params"]);
              ch.sample = c["sample"].toString();
              ch.root = juce::jlimit (0, 127, (int) c.getProperty ("root", 60));
              ch.trackId = c["track"];
              ch.gain = num (c, "gain", 0.8f, 0, 2);
              ch.pan = num (c, "pan", 0, -1, 1);
              ch.mute = c["mute"];
              ch.solo = c["solo"];
              ch.choke = c["choke"];
              ch.humanTime = num (c, "humanTime", 0, 0, 1);
              ch.humanVel = num (c, "humanVel", 0, 0, 1);
              ch.beats = num (c, "beats", 0, 0, 4096);
              ch.plugin = slotFromVar (c["plugin"]);
              each (c["slices"], [&] (const var& x) { ch.slices.push_back (juce::jlimit (0.0f, 1.0f, (float) (double) x)); });
              std::sort (ch.slices.begin(), ch.slices.end());
              if (ch.slices.size() > 64)
                  ch.slices.resize (64);
              p.channels.push_back (std::move (ch));
          });

    each (v["patterns"],
          [&] (const var& q)
          {
              Pattern pt;
              pt.id = id (q);
              pt.name = q["name"].toString();
              pt.colour = q["colour"];
              pt.length = juce::jlimit (stepTicks, ppq * 4 * 64, (int) q["length"]);
              pt.swing = num (q, "swing", 0, 0, 1);
              each (q["parts"],
                    [&] (const var& r)
                    {
                        Part part;
                        part.channelId = r["channel"];
                        part.length = juce::jmax (0, (int) r["length"]);
                        if (part.length > 0)
                            part.length = juce::jmax (part.length, stepTicks);
                        each (r["notes"],
                              [&] (const var& a)
                              {
                                  if (a.size() < 10)
                                      return;
                                  Note n;
                                  n.id = a[0];
                                  maxId = juce::jmax (maxId, n.id);
                                  n.start = juce::jmax (0, (int) a[1]);
                                  n.length = juce::jmax (1, (int) a[2]);
                                  n.pitch = juce::jlimit (0, 127, (int) a[3]);
                                  n.velocity = juce::jlimit (0.0f, 1.0f, (float) a[4]);
                                  n.pan = juce::jlimit (-1.0f, 1.0f, (float) a[5]);
                                  n.probability = juce::jlimit (0.0f, 1.0f, (float) a[6]);
                                  n.repeats = juce::jlimit (1, 8, (int) a[7]);
                                  n.nudge = juce::jlimit (-ppq, ppq, (int) a[8]);
                                  n.slide = (int) a[9] != 0;
                                  part.notes.push_back (n);
                              });
                        pt.parts.push_back (std::move (part));
                    });
              p.patterns.emplace_back (std::move (pt));
          });

    each (v["lanes"],
          [&] (const var& l)
          {
              Lane q { id (l), l["name"].toString(), (int) l["colour"], juce::jlimit (36, 240, (int) l.getProperty ("height", 64)),
                       (bool) l["mute"], (int) l["track"] };
              if (const auto t = l["target"]; t.size() == 3)
                  q.target = { (ParamRef::Kind) juce::jlimit (0, 6, (int) t[0]), (int) t[1], (int) t[2] };
              each (l["points"],
                    [&] (const var& x)
                    {
                        if (x.size() == 3)
                            q.points.push_back ({ juce::jmax (0, (int) x[0]), juce::jlimit (0.0f, 1.0f, (float) x[1]),
                                                  juce::jlimit (-1.0f, 1.0f, (float) x[2]) });
                    });
              std::stable_sort (q.points.begin(), q.points.end(), [] (auto& a, auto& b) { return a.tick < b.tick; });
              p.lanes.push_back (std::move (q));
          });
    each (v["clips"],
          [&] (const var& c)
          {
              Clip k;
              k.id = id (c);
              k.laneId = c["lane"];
              k.start = juce::jmax (0, (int) c["start"]);
              k.length = juce::jmax (1, (int) c["length"]);
              k.offset = juce::jmax (0, (int) c["offset"]);
              k.patternId = c["pattern"];
              k.sample = c["sample"].toString();
              k.name = c["name"].toString();
              k.gainDb = num (c, "gainDb", 0, -60, 24);
              k.fadeIn = juce::jmax (0, (int) c["fadeIn"]);
              k.fadeOut = juce::jmax (0, (int) c["fadeOut"]);
              k.mute = c["mute"];
              k.sourceBpm = num (c, "sourceBpm", 0, 0, 400);
              k.pitch = num (c, "pitch", 0, -24, 24);
              p.clips.push_back (std::move (k));
          });
    each (v["markers"], [&] (const var& m) { p.markers.push_back ({ id (m), (int) m["tick"], m["name"].toString() }); });

    p.nextId = juce::jmax ((int) v["nextId"], maxId + 1);
    if (p.patterns.empty())
        p.addPattern ("Pattern 1", p.barTicks());
    p.dropDeadAutomation();
    return p;
}

//==============================================================================
const std::vector<Scale>& scales()
{
    static const std::vector<Scale> s { { "Chromatic", { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
                                        { "Major", { 0, 2, 4, 5, 7, 9, 11 } },
                                        { "Minor", { 0, 2, 3, 5, 7, 8, 10 } },
                                        { "Harmonic minor", { 0, 2, 3, 5, 7, 8, 11 } },
                                        { "Melodic minor", { 0, 2, 3, 5, 7, 9, 11 } },
                                        { "Dorian", { 0, 2, 3, 5, 7, 9, 10 } },
                                        { "Phrygian", { 0, 1, 3, 5, 7, 8, 10 } },
                                        { "Lydian", { 0, 2, 4, 6, 7, 9, 11 } },
                                        { "Mixolydian", { 0, 2, 4, 5, 7, 9, 10 } },
                                        { "Major pentatonic", { 0, 2, 4, 7, 9 } },
                                        { "Minor pentatonic", { 0, 3, 5, 7, 10 } },
                                        { "Blues", { 0, 3, 5, 6, 7, 10 } } };
    return s;
}

bool inScale (int pitch, int root, int scale)
{
    const int d = ((pitch - root) % 12 + 12) % 12;
    for (int x : scales()[(size_t) scale].degrees)
        if (x == d)
            return true;
    return false;
}

int snapToScale (int pitch, int root, int scale)
{
    for (int i = 0; i < 12; ++i)
    {
        if (inScale (pitch - i, root, scale))
            return pitch - i;
        if (inScale (pitch + i, root, scale))
            return pitch + i;
    }
    return pitch;
}

StringArray keyNames()
{
    return { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
}

String pitchName (int p)
{
    return keyNames()[p % 12] + String (p / 12 - 1);
}
}
