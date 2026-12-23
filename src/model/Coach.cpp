#include "Coach.h"
#include <map>
#include <set>
#include "NoteTools.h"

namespace loom::coach
{
using namespace write;

Role roleOf (const Project&, const Channel& c, const Part* part)
{
    // The name decides first, because people rename channels; the sample's file name is the fallback.
    const String names[2] = { c.name.toLowerCase(),
                              c.type == InstrumentType::sampler
                                  ? c.sample.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false).toLowerCase()
                                  : String() };
    auto any = [&] (std::initializer_list<const char*> w)
    {
        for (auto& t : names)
            for (auto* x : w)
                if (t.contains (x))
                    return true;
        return false;
    };
    auto drum = [] (const String& t)
    {
        struct Word
        {
            const char* text;
            Role role;
        };

        static constexpr Word words[] = {
            { "808", Role::bass },    { "bass", Role::bass },   { "sub", Role::bass },     { "kick", Role::kick },      { "rim", Role::perc },
            { "perc", Role::perc },   { "snare", Role::snare }, { "clap", Role::snare },   { "snap", Role::snare },     { "hat", Role::hat },
            { "hh", Role::hat },      { "shaker", Role::perc }, { "conga", Role::perc },   { "tom", Role::perc },       { "tamb", Role::perc },
            { "cowbell", Role::perc }, { "block", Role::perc }, { "ride", Role::perc },    { "crash", Role::perc },     { "cymbal", Role::perc },
            { "bongo", Role::perc },  { "vinyl", Role::texture }, { "riser", Role::texture }, { "downlifter", Role::texture }, { "noise", Role::texture },
        };
        for (auto& w : words)
            if (t.contains (w.text))
                return w.role;
        return Role::none;
    };
    if (c.type == InstrumentType::chop)
        return Role::sample;
    if (c.type == InstrumentType::bass808 || c.type == InstrumentType::bass)
        return Role::bass;
    if (c.type == InstrumentType::sampler)
    {
        for (auto& t : names)
            if (const auto r = drum (t); r != Role::none)
                return r;
        if (part == nullptr || part->notes.empty())
            return Role::none;
        std::set<int> pitches;
        for (auto& n : part->notes)
            pitches.insert (n.pitch);
        if (pitches.size() < 3)
            return Role::perc;
    }
    if (part == nullptr || part->notes.empty())
        return any ({ "pad", "string", "choir" }) ? Role::pad : Role::none;
    double sounding = 0, covered = 0, pitch = 0;
    std::map<int, int> starts;
    for (auto& n : part->notes)
    {
        sounding += n.length;
        pitch += n.pitch / (double) part->notes.size();
        ++starts[n.start / (stepTicks)];
    }
    int last = 0;
    auto sorted = part->notes;
    std::sort (sorted.begin(), sorted.end(), [] (auto& a, auto& b) { return a.start < b.start; });
    for (auto& n : sorted)
    {
        covered += juce::jmax (0, n.end() - juce::jmax (last, n.start));
        last = juce::jmax (last, n.end());
    }
    const double thick = covered > 0 ? sounding / covered : 0;
    if (pitch < 46 && thick < 1.6)
        return Role::bass;
    if (thick >= 1.8)
        return any ({ "pad", "string", "choir" }) ? Role::pad : Role::chords;
    return Role::melody;
}

namespace
{
struct Layer
{
    const Channel* channel;
    Notes notes; // looped out to the length of the current pattern
    Role role;
    int patternId;
};

// Everything heard together with the current pattern: the pattern itself, and whatever the arrangement plays on top of it.
struct Scene
{
    const Project& p;
    const Pattern& pat;
    std::vector<Layer> layers;

    Scene (const Project& pr, const Pattern& q) : p (pr), pat (q)
    {
        std::set<int> ids { pat.id };
        for (auto& a : p.clips)
            if (a.patternId == pat.id)
                for (auto& b : p.clips)
                    if (! b.isAudio() && b.start < a.end() && a.start < b.end())
                        ids.insert (b.patternId);
        for (int id : ids)
            if (auto* x = p.pattern (id))
                for (auto& part : x->parts)
                    if (auto* c = p.channel (part.channelId); c != nullptr && ! part.notes.empty())
                    {
                        Layer l { c, {}, roleOf (p, *c, &part), id };
                        const int len = juce::jmax (stepTicks, x->partLength (c->id));
                        for (int at = 0; at < pat.length; at += len)
                            for (auto n : part.notes)
                                if (n.start < len && at + n.start < pat.length)
                                {
                                    n.start += at;
                                    l.notes.push_back (n);
                                }
                        layers.push_back (std::move (l));
                    }
    }

    const Layer* find (Role r) const
    {
        for (auto& l : layers)
            if (l.role == r)
                return &l;
        return nullptr;
    }

    Notes tonal() const
    {
        Notes v;
        for (auto& l : layers)
            if (l.role == Role::chords || l.role == Role::pad)
                v.insert (v.end(), l.notes.begin(), l.notes.end());
        if (v.empty())
            for (auto& l : layers)
                if (l.role == Role::bass)
                    v.insert (v.end(), l.notes.begin(), l.notes.end());
        return v;
    }

    std::vector<int> starts (Role r) const
    {
        std::vector<int> v;
        for (auto& l : layers)
            if (l.role == r)
                for (auto& n : l.notes)
                    v.push_back (n.start);
        std::sort (v.begin(), v.end());
        return v;
    }
};

// Uses an existing silent channel for that role before adding a new one.
int channelFor (Project& p, int patternId, Role role, const String& name, InstrumentType type, int preset, const String& sample, float gain,
                bool& made)
{
    made = false;
    for (auto& c : p.channels)
    {
        auto* pt = std::as_const (p).pattern (patternId);
        auto* part = pt != nullptr ? pt->part (c.id) : nullptr;
        if ((part == nullptr || part->notes.empty()) && (roleOf (p, c, nullptr) == role || (c.type == type && ! usesSample (type) && c.name == name)))
            return c.id;
    }
    made = true;
    const int id = p.addChannel (name, type, preset, sample);
    p.channel (id)->gain = gain;
    return id;
}

String joined (const StringArray& a)
{
    if (a.size() < 2)
        return a.joinIntoString ("");
    auto b = a;
    const auto last = b[b.size() - 1];
    b.remove (b.size() - 1);
    return b.joinIntoString (", ") + " and " + last;
}
}

std::vector<Suggestion> suggest (const Project& p, int patternId, int styleIndex, int variation)
{
    std::vector<Suggestion> out;
    auto* pat = p.pattern (patternId);
    if (pat == nullptr)
        return out;
    const Scene sc (p, *pat);
    const auto& style = styles()[(size_t) (styleIndex >= 0 ? styleIndex : styleFor (p, patternId))];
    const int seed = variation * 7919 + 17, len = pat->length;
    const auto key = guessKey (p);
    const String keyText = keyNames()[key.root] + " " + String (scales()[(size_t) key.scale].name).toLowerCase(), feel = String (style.name).toLowerCase() == "r&b" ? "R&B" : String (style.name).toLowerCase();
    const bool empty = sc.layers.empty();

    auto drums = [&] (const char* id, Role role, const char* name, const char* ref, float gain, const String& title, const String& why,
                      std::function<Notes (int pitch, const NewId&, juce::Random&)> notes)
    {
        Suggestion s { id, Area::drums, title, why, {}, false, 0, true };
        s.apply = [=, sample = "factory:" + String (ref), nm = String (name)] (Project& q)
        {
            bool made = false;
            const int c = channelFor (q, patternId, role, nm, InstrumentType::sampler, 0, sample, gain, made);
            juce::Random r (seed + 1);
            const int root = q.channel (c)->root;
            q.pattern (patternId)->partFor (c).notes = notes (root, [&q] { return q.newId(); }, r);
        };
        out.push_back (std::move (s));
    };
    auto gridOf = [=] (std::vector<const char*> v)
    {
        return [=] (int pitch, const NewId& nid, juce::Random&)
        { return grid (v[(size_t) variation % v.size()], len, pitch, nid); };
    };

    //==== what is missing
    const auto* kick = sc.find (Role::kick);
    const auto* snare = sc.find (Role::snare);
    const auto* hat = sc.find (Role::hat);
    const auto* chords = sc.find (Role::chords);
    const auto* bass = sc.find (Role::bass);
    const auto* mel = sc.find (Role::melody);
    const auto* loop = sc.find (Role::sample);

    if (kick == nullptr)
        drums ("kick", Role::kick, "Kick", style.kickRef, 0.92f, empty ? "Start with a kick" : "Add a kick",
               "There is no kick yet. This is a " + feel + " groove that fits " + String (juce::roundToInt (p.bpm)) + " BPM.", gridOf (style.kick));
    if (snare == nullptr)
        drums ("snare", Role::snare, String (style.snareRef).startsWith ("Claps") ? "Clap" : "Snare", style.snareRef, 0.7f, "Add a snare",
               "Nothing marks the backbeat. A snare gives the listener something to nod to.", gridOf (style.snare));
    if (hat == nullptr)
        drums ("hats", Role::hat, "Hat", style.hatRef, 0.38f, "Add hi-hats",
               "Hats fill the space between kick and snare and set how fast the beat feels.",
               [st = style, len] (int pitch, const NewId& nid, juce::Random& r) { return hats (st, len, pitch, nid, r); });

    const Notes tonal = sc.tonal();
    auto found = findChords (tonal, len);
    if (chords == nullptr && loop == nullptr && sc.find (Role::pad) == nullptr)
    {
        // Rank the progressions by how well they sit under the melody or bass that is already there.
        std::vector<std::pair<double, const Progression*>> ranked;
        for (auto& g : progressions())
        {
            if (g.minor != isMinorScale (key.scale))
                continue;
            double fit = 0;
            for (auto& c : chordsFor (g, key.root, key.scale, len))
                for (auto& l : sc.layers)
                    if (l.role == Role::melody || l.role == Role::bass)
                        for (auto& n : l.notes)
                            if (n.start >= c.start && n.start < c.start + c.length)
                                for (int x : c.pitches)
                                    if ((x - n.pitch) % 12 == 0)
                                        fit += n.length * (l.role == Role::bass && n.pitch % 12 == c.root ? 2.0 : 1.0);
            ranked.push_back ({ -fit, &g });
        }
        std::stable_sort (ranked.begin(), ranked.end(), [] (auto& a, auto& b) { return a.first < b.first; });
        const auto g = *ranked[(size_t) variation % ranked.size()].second;
        const bool fits = mel != nullptr || bass != nullptr;
        Suggestion s { "chords", Area::music, "Add " + String (g.mood).toLowerCase() + " chords",
                       "A " + String (def (style.chords).name).toLowerCase() + " progression in " + keyText
                           + (fits ? ", chosen because it shares notes with what you already wrote." : ". Chords give the beat its mood."),
                       {}, false, 0, true };
        s.apply = [=, st = style] (Project& q)
        {
            bool made = false;
            const int c = channelFor (q, patternId, Role::chords, def (st.chords).name, st.chords, st.chordPreset, {}, 0.62f, made);
            if (made)
                tuneFor (q, c);
            juce::Random r (seed + 2);
            q.pattern (patternId)->partFor (c).notes = playChords (chordsFor (g, key.root, key.scale, len), st.feel, [&q] { return q.newId(); }, r);
            if (q.scale == 0)
            {
                q.keyRoot = key.root;
                q.scale = key.scale;
            }
        };
        out.push_back (std::move (s));
    }
    std::vector<Chord> under = found;
    if (under.empty())
    {
        Progression drone { "", { 0, 0, isMinorScale (key.scale) ? 5 : 3, 4 }, 3, true };
        under = chordsFor (drone, key.root, key.scale, len);
    }
    if (bass == nullptr && ! empty)
    {
        const auto kicks = sc.starts (Role::kick);
        const bool eight = style.bass == InstrumentType::bass808;
        Suggestion s { "bass", Area::music, eight ? "Add an 808 line" : "Add a bass line",
                       String (tonal.empty() ? "It stays in " + keyText : "It plays the roots of your chords")
                           + (kicks.empty() ? "." : " and lands with the kick, so the low end hits together."),
                       {}, false, 0, true };
        s.apply = [=, st = style] (Project& q)
        {
            bool made = false;
            const int c = channelFor (q, patternId, Role::bass, eight ? "808" : "Bass", st.bass, st.bassPreset, {}, 0.72f, made);
            if (made)
                tuneFor (q, c);
            juce::Random r (seed + 3);
            q.pattern (patternId)->partFor (c).notes = bassLine (under, kicks, eight, [&q] { return q.newId(); }, r);
        };
        out.push_back (std::move (s));
    }
    if (mel == nullptr && ! tonal.empty())
    {
        Suggestion s { "melody", Area::music, "Add a melody",
                       "The harmony has room on top. Strong beats use notes from your chords and the rest stays in " + keyText + ".", {}, false, 0, true };
        s.apply = [=, st = style] (Project& q)
        {
            bool made = false;
            const int c = channelFor (q, patternId, Role::melody, "Lead", st.lead, st.leadPreset, {}, 0.46f, made);
            if (made)
                tuneFor (q, c);
            juce::Random r (seed + 4);
            q.pattern (patternId)->partFor (c).notes = melody (under, key.root, key.scale, len, [&q] { return q.newId(); }, r);
        };
        out.push_back (std::move (s));
    }

    //==== making it move
    if (hat != nullptr && hat->patternId == patternId && p.bpm >= 118 && std::none_of (hat->notes.begin(), hat->notes.end(), [] (auto& n) { return n.repeats > 1; })
        && hat->notes.size() >= 6)
    {
        Suggestion s { "rolls", Area::drums, "Add hat rolls", "Every hat is a single hit. A few quick rolls before the snare keep a loop from sounding static.",
                       {}, false, 0, true };
        s.apply = [=, id = hat->channel->id] (Project& q)
        {
            juce::Random r (seed + 5);
            auto& v = q.pattern (patternId)->partFor (id).notes;
            const int bar = ppq * 4;
            for (int b = 0; b * bar < len; ++b)
            {
                std::vector<Note*> can;
                for (auto& n : v)
                    if (n.start / bar == b && n.start % bar >= ppq)
                        can.push_back (&n);
                if (! can.empty())
                    can[(size_t) r.nextInt ((int) can.size())]->repeats = 2 + r.nextInt (3);
            }
        };
        out.push_back (std::move (s));
    }
    if (kick != nullptr && snare != nullptr && hat != nullptr && sc.find (Role::perc) == nullptr)
        drums ("perc", Role::perc, "Perc", String (style.percRef).isNotEmpty() ? style.percRef : "Percussion/Rim Birch.wav", 0.34f, "Add percussion",
               "Quiet off-beat hits give the groove a second layer without crowding the main drums.",
               [st = style, len, variation] (int pitch, const NewId& nid, juce::Random&)
               {
                   auto v = grid (st.perc[(size_t) variation % st.perc.size()], len, pitch, nid);
                   return v.empty() ? grid ("...4......5........4.....4......", len, pitch, nid) : v;
               });
    if (snare != nullptr && snare->patternId == patternId && p.bpm < 118 && snare->notes.size() >= 2
        && std::none_of (snare->notes.begin(), snare->notes.end(), [] (auto& n) { return n.velocity < 0.5f; }))
    {
        Suggestion s { "ghosts", Area::drums, "Add ghost snares", "Very soft snare hits around the backbeat make programmed drums feel played.", {}, false, 0, true };
        s.apply = [=, id = snare->channel->id] (Project& q)
        {
            juce::Random r (seed + 6);
            auto& v = q.pattern (patternId)->partFor (id).notes;
            const int bar = ppq * 4, root = q.channel (id)->root;
            for (int b = 0; b * bar < len; ++b)
                for (int st : { r.nextBool() ? 7 : 9, r.nextBool() ? 15 : 10 })
                {
                    const int t = b * bar + st * stepTicks;
                    if (t < len && std::none_of (v.begin(), v.end(), [=] (auto& n) { return std::abs (n.start - t) < stepTicks; }))
                    {
                        Note n;
                        n.id = q.newId();
                        n.start = t;
                        n.pitch = root;
                        n.velocity = 0.2f + 0.12f * r.nextFloat();
                        v.push_back (n);
                    }
                }
        };
        out.push_back (std::move (s));
    }
    if (hat != nullptr && pat->swing < 0.02f && style.swing > 0.08f && hat->patternId == patternId)
    {
        Suggestion s { "swing", Area::drums, "Add some swing",
                       "The hats sit exactly on the grid. " + String (juce::roundToInt (style.swing * 100)) + " % swing is typical for " + feel + ".", {} };
        s.apply = [=, w = style.swing] (Project& q) { q.pattern (patternId)->swing = w; };
        out.push_back (std::move (s));
    }
    if (hat != nullptr && hat->patternId == patternId && hat->channel->humanVel < 0.05f && hat->notes.size() >= 6)
    {
        float lo = 1, hi = 0;
        for (auto& n : hat->notes)
        {
            lo = juce::jmin (lo, n.velocity);
            hi = juce::jmax (hi, n.velocity);
        }
        if (hi - lo < 0.06f)
        {
            Suggestion s { "human", Area::drums, "Loosen the hats", "Every hat hits equally hard. Small level and timing changes make them breathe.", {} };
            s.apply = [id = hat->channel->id] (Project& q)
            {
                q.channel (id)->humanVel = 0.35f;
                q.channel (id)->humanTime = 0.15f;
            };
            out.push_back (std::move (s));
        }
    }
    if (chords != nullptr && sc.find (Role::pad) == nullptr && (mel != nullptr || bass != nullptr))
    {
        Suggestion s { "strings", Area::music, "Layer strings", "Long strings behind the chords fill the background and make a hook feel bigger.", {}, false, 0, true };
        s.apply = [=] (Project& q)
        {
            bool made = false;
            static constexpr int presets[4] = { 0, 3, 4, 5 };
            const int c = channelFor (q, patternId, Role::pad, "Strings", InstrumentType::strings, presets[variation % 4], {}, 0.34f, made);
            if (made)
                tuneFor (q, c);
            auto& v = q.pattern (patternId)->partFor (c).notes;
            v.clear();
            for (auto& ch : found)
            {
                auto pitches = ch.pitches;
                std::sort (pitches.begin(), pitches.end());
                const size_t from = pitches.size() > 3 ? pitches.size() - 3 : 0;
                for (size_t i = from; i < pitches.size(); ++i)
                {
                    Note n;
                    n.id = q.newId();
                    n.start = ch.start;
                    n.length = ch.length - 30;
                    n.pitch = pitches[i] + (pitches[i] < 60 ? 12 : 0);
                    n.velocity = 0.6f;
                    v.push_back (n);
                }
            }
        };
        out.push_back (std::move (s));
    }

    //==== things that can be fixed
    if (p.scale != 0)
    {
        int wrong = 0;
        StringArray names;
        for (auto& l : sc.layers)
            if (l.patternId == patternId && ! usesSample (l.channel->type))
            {
                int here = 0;
                for (auto& n : pat->part (l.channel->id)->notes)
                    here += ! inScale (n.pitch, p.keyRoot, p.scale);
                if (here > 0)
                    names.add (l.channel->name);
                wrong += here;
            }
        if (wrong > 0)
        {
            Suggestion s { "key", Area::music, "Move " + String (wrong) + (wrong == 1 ? " note" : " notes") + " into key",
                           joined (names) + (wrong == 1 ? " has a note" : " has notes") + " outside " + keyText + ". Keep them if you like the tension.", {} };
            if (names.size() > 1)
                s.why = joined (names) + " have notes outside " + keyText + ". Keep them if you like the tension.";
            s.apply = [=] (Project& q)
            {
                for (auto& part : q.pattern (patternId)->parts)
                    if (auto* c = q.channel (part.channelId); c != nullptr && ! usesSample (c->type))
                        tools::snapToKey (part.notes, {}, q.keyRoot, q.scale);
            };
            out.push_back (std::move (s));
        }
    }
    if (chords != nullptr && chords->patternId == patternId && bass != nullptr)
    {
        int low = 0;
        for (auto& n : chords->notes)
            low += n.pitch < 48;
        if (low * 4 > (int) chords->notes.size())
        {
            Suggestion s { "mud", Area::music, "Lift the low chord notes", chords->channel->name + " plays in the same range as the bass, which sounds muddy.", {} };
            s.apply = [=, id = chords->channel->id] (Project& q)
            {
                for (auto& n : q.pattern (patternId)->partFor (id).notes)
                    if (n.pitch < 48)
                        n.pitch += 12;
            };
            out.push_back (std::move (s));
        }
    }

    //==== the song
    int clips = 0;
    for (auto& c : p.clips)
        clips += ! c.isAudio();
    if (clips == 0 && sc.layers.size() >= 3)
    {
        const int bars = 44;
        Suggestion s { "arrange", Area::song, "Turn this loop into a song",
                       "Splits the layers and lays out intro, verses, hooks, bridge and outro over " + String (bars) + " bars. Your pattern is kept.", {}, true };
        s.apply = [=] (Project& q) { arrangeSong (q, patternId); };
        s.from = p.barTicks() * 2;
        out.push_back (std::move (s));
    }
    if (clips > 0)
    {
        bool riser = false;
        for (auto& c : p.clips)
            riser |= c.isAudio() && c.name.containsIgnoreCase ("riser");
        std::vector<int> hooks;
        for (auto& m : p.markers)
            if ((m.name.containsIgnoreCase ("hook") || m.name.containsIgnoreCase ("chorus") || m.name.containsIgnoreCase ("drop")) && m.tick >= p.barTicks() * 2)
                hooks.push_back (m.tick);
        if (! riser && ! hooks.empty())
        {
            Suggestion s { "riser", Area::song, "Build into the hook", "A riser before each hook and a crash on its first beat make the change land.", {}, true };
            s.from = juce::jmax (0, hooks[0] - p.barTicks() * 2);
            s.apply = [=] (Project& q)
            {
                const int lane = q.addLane ("Effects"), tr = q.addMixTrack ("Effects", MixTrack::track, q.lane (lane)->colour);
                q.lane (lane)->trackId = tr;
                q.track (tr)->gainDb = -9;
                for (int h : hooks)
                {
                    const int rise = (int) (3.38 * q.bpm / 60 * ppq), start = juce::jmax (0, h - rise);
                    Clip a;
                    a.id = q.newId();
                    a.laneId = lane;
                    a.start = start;
                    a.length = h - start;
                    a.offset = rise - (h - start);
                    a.sample = "factory:Textures/Riser.wav";
                    a.name = "Riser";
                    q.clips.push_back (a);
                    Clip b;
                    b.id = q.newId();
                    b.laneId = lane;
                    b.start = h;
                    b.length = (int) (3.0 * q.bpm / 60 * ppq);
                    b.fadeOut = ppq;
                    b.sample = "factory:Cymbals/Crash Amber.wav";
                    b.name = "Crash";
                    q.clips.push_back (b);
                }
            };
            out.push_back (std::move (s));
        }
    }

    //==== the mix
    auto has = [&] (const MixTrack& t, EffectType e)
    {
        for (auto& x : t.effects)
            if (x.type == e)
                return true;
        return false;
    };
    if (! empty && ! has (p.tracks[0], EffectType::limiter))
    {
        Suggestion s { "limiter", Area::mix, "Protect the master", "There is no limiter on the master, so loud moments can clip.", {} };
        s.apply = [] (Project& q) { q.tracks[0].effects.push_back ({ q.newId(), EffectType::limiter, def (EffectType::limiter).defaults(), true }); };
        out.push_back (std::move (s));
    }
    if (bass != nullptr)
    {
        std::vector<int> ids;
        StringArray names;
        for (auto& l : sc.layers)
            if (l.role == Role::chords || l.role == Role::melody || l.role == Role::pad || l.role == Role::sample)
                if (auto* t = p.track (l.channel->trackId); t != nullptr && t->kind == MixTrack::track && ! has (*t, EffectType::eq)
                                                            && std::find (ids.begin(), ids.end(), t->id) == ids.end())
                {
                    ids.push_back (t->id);
                    names.add (l.channel->name);
                }
        if (! ids.empty())
        {
            Suggestion s { "lowcut", Area::mix, "Clear space for the bass", "Cuts the lows on " + joined (names) + ", where only the kick and bass are needed.", {} };
            s.apply = [ids] (Project& q)
            {
                for (int id : ids)
                    if (auto* t = q.track (id))
                    {
                        Effect e { q.newId(), EffectType::eq, def (EffectType::eq).defaults(), true };
                        e.params[EqP::hp] = 140;
                        t->effects.insert (t->effects.begin(), e);
                    }
            };
            out.push_back (std::move (s));
        }
    }
    {
        std::vector<int> ids;
        StringArray names;
        for (auto& l : sc.layers)
            if (l.role == Role::snare || l.role == Role::melody || l.role == Role::chords)
                if (auto* t = p.track (l.channel->trackId);
                    t != nullptr && t->kind == MixTrack::track && t->sends.empty() && ! has (*t, EffectType::reverb) && std::find (ids.begin(), ids.end(), t->id) == ids.end())
                {
                    ids.push_back (t->id);
                    names.add (l.channel->name);
                }
        if (! ids.empty() && sc.layers.size() >= 3)
        {
            Suggestion s { "space", Area::mix, "Add some space", joined (names) + (names.size() == 1 ? " is" : " are") + " completely dry. A little shared reverb puts them in one room.", {} };
            s.apply = [ids] (Project& q)
            {
                const int bus = reverbBus (q);
                for (int id : ids)
                    if (auto* t = q.track (id))
                        t->sends.push_back ({ bus, 0.36f });
            };
            out.push_back (std::move (s));
        }
    }
    return out;
}
}
