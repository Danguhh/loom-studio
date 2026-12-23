#include "Starters.h"
#include "Coach.h"
#include "NoteTools.h"
#include <map>

namespace loom::write
{
const std::vector<Style>& styles()
{
    using T = InstrumentType;
    static const std::vector<Style> s {
        { "Trap", "Hard 808s, rolling hats", 134, 148, 0.0f, 2,
          { "9.....7...9.....9..8......9...6.", "9..7......8..9..9.....8...9.7...", "9.......9..7....9..6..9...8....." },
          { "........9...............9.......", "........9...............9......4" },
          { "8.6.8.6.8.6.8.6.8.6.8.6.8.6.8.6.", "8.678.6.8.678.6.8.678.6.8.678.6." },
          { "......................7.........", "..............7................." },
          { "...4......5........4.....4......", ".......4.....3.........4.....5.." },
          "Kicks/Kick Punch.wav", "Snares/Snare Trap.wav", "Hats/Hat Thread.wav", "Hats/Open Hat Short.wav", "Percussion/Rim Birch.wav",
          0.8f, T::bass808, 1, T::fm, 0, T::fm, 4, Style::held },
        { "Drill", "Sliding bass, off-beat snares", 138, 146, 0.0f, 2,
          { "9.....8.........9..7......8.....", "9..7......8.....9.....8...7....." },
          { "......8.......9.......8.......9.", "......9.......8.....9.........9." },
          { "8..6..8..6..8.6.8..6..8..6..8.6.", "8..7..6.8..7..6.8..7..6.8..7.6.6" },
          { "................................", "..............6................." },
          { "...5....4.....5....5....4.....4.", "....5.......4.......5......4...." },
          "Kicks/Kick Club.wav", "Snares/Snare Tight.wav", "Hats/Hat Crisp.wav", "Hats/Open Hat Silk.wav", "Percussion/Woodblock.wav",
          0.6f, T::bass808, 3, T::piano, 4, T::strings, 2, Style::held },
        { "Boom bap", "Dusty drums, sampled keys", 86, 96, 0.24f, 5,
          { "9......7..8.....9..7......8.....", "9.....7...9.....9.....6..78....." },
          { "....9.......9..3....9..3....9...", "....9..3....9.......9.......9.34" },
          { "8.5.8.5.8.5.8.5.8.5.8.5.8.5.8.5.", "7...7.5.7...7.5.7...7.5.7...7.5." },
          { "..............6...............6.", "..........................6....." },
          { "................................", "...........3..............3....." },
          "Kicks/Kick Dust.wav", "Snares/Snare Walnut.wav", "Hats/Hat Dark.wav", "Hats/Open Hat Silk.wav", "Percussion/Shaker.wav",
          0.05f, T::bass, 0, T::piano, 2, T::brass, 3, Style::pushed },
        { "Lo-fi", "Soft, slow and worn", 72, 84, 0.3f, 2,
          { "8.........7.....8......6..7.....", "8......6..7.....8.........7..5.." },
          { "....7.......7.......7.......7...", "....7.......7..2....7.......7.2." },
          { "6.4.6.4.6.4.6.4.6.4.6.4.6.4.6.4.", "6...5...6.4.5...6...5...6.4.5..." },
          { "................................", "..............4................." },
          { "...3......3........3......3.....", "................................" },
          "Kicks/Kick Soft.wav", "Snares/Snare Brush.wav", "Hats/Hat Pedal.wav", "Hats/Open Hat Silk.wav", "Percussion/Shaker.wav",
          0.0f, T::bass, 3, T::epiano, 4, T::pluck, 0, Style::pushed },
        { "R&B", "Lush chords, deep pocket", 64, 76, 0.12f, 2,
          { "9......6..8.....9.....7...8..5..", "9..6......8..7..9.........8....." },
          { "........9...............9.......", "........9......3........9....2.." },
          { "7.5.7.5.7.5.7.5.7.5.7.5.7.5.7.5.", "7.567.5.7.567.5.7.567.5.7.567.5." },
          { "..............5...............5.", "......5........................." },
          { "....4.....3.........4.....3..4..", "......4.....4.........4.....4..." },
          "Kicks/Kick Deep.wav", "Snares/Snare Fat.wav", "Hats/Hat Thread.wav", "Hats/Open Hat Silk.wav", "Claps/Snap.wav",
          0.5f, T::bass808, 0, T::epiano, 0, T::fm, 6, Style::held },
        { "House", "Four on the floor", 120, 127, 0.1f, 2,
          { "9...9...9...9...9...9...9...9...", "9...9...9...9..59...9...9...9.5." },
          { "....8.......8.......8.......8...", "....8.......8..3....8.......8..." },
          { "5.5.5.5.5.5.5.5.5.5.5.5.5.5.5.5.", "6464646464646464646464646464646." },
          { "..8...8...8...8...8...8...8...8.", "..8...8...8...8...8...8...8...8." },
          { "...4..4....4..4....4..4....4..4.", "......5...5.......5...5....5...." },
          "Kicks/Kick Club.wav", "Claps/Clap Wide.wav", "Hats/Hat Crisp.wav", "Hats/Open Hat Short.wav", "Percussion/Conga.wav",
          0.0f, T::bass, 4, T::organ, 3, T::piano, 3, Style::stabs },
        { "Afrobeats", "Rolling percussion, warm plucks", 100, 112, 0.16f, 1,
          { "9.....8.....7...9.....8.....7...", "9..7..8.........9..7..8...7....." },
          { "......8.......6.......8.....6...", "......8.....7.........8.....7.6." },
          { "6.466.466.466.466.466.466.466.46", "7..67..67..67..67..67..67..67..6" },
          { "................................", "..............5...............5." },
          { "4..5..4..5..4.5.4..5..4..5..4.5.", "..5..5....5..5....5..5....5..5.." },
          "Kicks/Kick Oak.wav", "Percussion/Rim Birch.wav", "Percussion/Shaker.wav", "Hats/Open Hat Silk.wav", "Percussion/Conga.wav",
          0.0f, T::bass, 0, T::pluck, 0, T::fm, 2, Style::pushed },
        { "Phonk", "Cowbells and dirty low end", 128, 136, 0.0f, 6,
          { "9.....8...9.....9.....8...9..7..", "9..8....9..8....9..8....9..8..8." },
          { "........9...............9.......", "....8.......8.......8.......8..." },
          { "8.6.8.6.8.6.8.6.8.6.8.6.8.6.8.6.", "8.8.8.8.8.8.8.8.8.8.8.8.8.8.8.8." },
          { "......7.......7.......7.......7.", "..............7...............7." },
          { "................................", "...5.....5.........5.....5......" },
          "Kicks/Kick Club.wav", "Claps/Clap Room.wav", "Hats/Hat Crisp.wav", "Hats/Open Hat Short.wav", "Percussion/Tambourine.wav",
          0.3f, T::bass808, 2, T::strings, 3, T::fm, 4, Style::held },
    };
    return s;
}

const std::vector<Progression>& progressions()
{
    static const std::vector<Progression> p {
        { "Soulful", { 3, 4, 2, 5 }, 4, true },     { "Dark", { 0, 0, 5, 4 }, 3, true },      { "Emotional", { 5, 6, 0, 0 }, 4, true },
        { "Melancholy", { 0, 5, 2, 6 }, 4, true },  { "Late night", { 0, 3, 5, 4 }, 5, true }, { "Laid back", { 3, 6, 2, 5 }, 5, true },
        { "Cinematic", { 0, 6, 5, 6 }, 3, true },   { "Soulful", { 3, 2, 1, 0 }, 5, false },   { "Uplifting", { 0, 4, 5, 3 }, 3, false },
        { "Dreamy", { 3, 0, 4, 5 }, 4, false },     { "Jazzy", { 1, 4, 0, 5 }, 5, false },     { "Nostalgic", { 0, 5, 3, 4 }, 4, false },
        { "Floating", { 0, 3, 0, 3 }, 4, false },   { "Golden hour", { 3, 4, 2, 5 }, 4, false }
    };
    return p;
}

bool isMinorScale (int scale)
{
    auto& d = scales()[(size_t) scale].degrees;
    auto has = [&] (int x) { return std::find (d.begin(), d.end(), x) != d.end(); };
    return has (3) && (scale == 0 || ! has (4));
}

int chordScale (int scale)
{
    if (scales()[(size_t) scale].degrees.size() == 7)
        return scale;
    return isMinorScale (scale) ? 2 : 1;
}

std::vector<Chord> chordsFor (const Progression& p, int key, int scale, int length)
{
    const auto& deg = scales()[(size_t) chordScale (scale)].degrees;
    std::vector<Chord> out;
    // One chord per bar for up to four bars, then the cycle repeats; short patterns split the bar.
    const int n = (int) p.degrees.size(), bar = ppq * 4, step = length >= n * bar ? juce::jmax (bar, length / n / bar * bar > 2 * bar ? 2 * bar : bar) : juce::jmax (ppq, length / n);
    std::vector<int> before { 60 };
    double centre = 62;
    for (int i = 0; i * step < length; ++i)
    {
        const int d = p.degrees[(size_t) (i % n)];
        std::vector<int> pcs;
        for (int k = 0; k < p.size; ++k)
            pcs.push_back ((key + deg[(size_t) ((d + k * 2) % 7)]) % 12);
        // Voice each chord close to the last one, so the hand moves as little as possible.
        std::vector<int> best;
        double bestCost = 1e9;
        for (size_t inv = 0; inv < pcs.size(); ++inv)
            for (int base = 48; base <= 60; base += 12)
            {
                std::vector<int> v;
                int at = base;
                for (size_t k = 0; k < pcs.size(); ++k)
                {
                    const int pc = pcs[(k + inv) % pcs.size()];
                    while (at % 12 != pc)
                        ++at;
                    v.push_back (at++);
                }
                double mean = 0, clash = 0;
                for (size_t k = 0; k < v.size(); ++k)
                {
                    mean += v[k] / (double) v.size();
                    if (k > 0 && v[k] - v[k - 1] == 1)
                        clash += k == 1 ? 3 : 1;
                }
                const double cost = std::abs (mean - centre) + 0.5 * std::abs (mean - 62) + clash + (v[0] < 50 ? (50 - v[0]) * 1.5 : 0);
                if (cost < bestCost)
                {
                    bestCost = cost;
                    best = v;
                }
            }
        centre = 0;
        for (int x : best)
            centre += x / (double) best.size();
        out.push_back ({ i * step, juce::jmin (step, length - i * step), pcs[0], best });
    }
    return out;
}

int chordRoot (const std::vector<int>& v)
{
    if (v.empty())
        return 0;
    bool has[12] {};
    for (int p : v)
        has[p % 12] = true;
    const int low = *std::min_element (v.begin(), v.end()) % 12;
    int best = low;
    double score = -1;
    for (int r = 0; r < 12; ++r)
    {
        if (! has[r])
            continue;
        double s = r == low ? 1.6 : 0;
        s += has[(r + 7) % 12] ? 2 : 0;
        s += has[(r + 3) % 12] || has[(r + 4) % 12] ? 2 : 0;
        s += has[(r + 10) % 12] || has[(r + 11) % 12] ? 0.7 : 0;
        s -= has[(r + 1) % 12] ? 0.5 : 0;
        if (s > score)
        {
            score = s;
            best = r;
        }
    }
    return best;
}

std::vector<Chord> findChords (const Notes& in, int length)
{
    // Looks at each half bar for the notes that sound longest there, then joins equal neighbours.
    std::vector<Chord> out;
    const int cell = ppq * 2;
    for (int t = 0; t < length; t += cell)
    {
        std::map<int, int> held;
        for (auto& n : in)
            if (const int o = juce::jmin (n.end(), t + cell) - juce::jmax (n.start, t); o > stepTicks / 2)
                held[n.pitch] += o;
        std::vector<int> v;
        for (auto& [p, ticks] : held)
            v.push_back (p);
        if (v.empty())
        {
            if (! out.empty())
                out.back().length += cell;
            continue;
        }
        const int root = chordRoot (v);
        if (! out.empty() && out.back().root == root)
        {
            out.back().length += cell;
            continue;
        }
        out.push_back ({ t, cell, root, v });
    }
    if (! out.empty() && out[0].start > 0)
    {
        out[0].length += out[0].start;
        out[0].start = 0;
    }
    return out;
}

KeyGuess guessKey (const Project& p)
{
    if (p.scale != 0)
        return { p.keyRoot, p.scale, true };
    double weight[12] {}, total = 0;
    for (auto& pt : p.patterns)
        for (auto& part : pt->parts)
        {
            auto* c = p.channel (part.channelId);
            if (c == nullptr || usesSample (c->type))
                continue;
            for (auto& n : part.notes)
            {
                weight[n.pitch % 12] += n.length;
                total += n.length;
            }
        }
    if (total <= 0)
        return { p.keyRoot, 2, false };
    KeyGuess best;
    double top = -1e18;
    for (int r = 0; r < 12; ++r)
        for (int sc : { 1, 2 })
        {
            double s = weight[r] * 0.6 + weight[(r + 7) % 12] * 0.3 + weight[(r + (sc == 2 ? 3 : 4)) % 12] * 0.2;
            for (int k = 0; k < 12; ++k)
                s += inScale (k, r, sc) ? weight[k] : -2 * weight[k];
            if (s > top)
            {
                top = s;
                best = { r, sc, true };
            }
        }
    return best;
}

int styleFor (const Project& p, int patternId)
{
    if (auto* pt = p.pattern (patternId))
        for (auto& part : pt->parts)
            if (auto* c = p.channel (part.channelId); c != nullptr && coach::roleOf (p, *c, &part) == coach::Role::kick)
            {
                int beats = 0;
                for (int b = 0; b < 4; ++b)
                    for (auto& n : part.notes)
                        if (n.start == b * ppq)
                        {
                            ++beats;
                            break;
                        }
                if (beats == 4 && p.bpm > 112 && p.bpm < 135)
                    return 5;
            }
    return p.bpm >= 118 ? 0 : p.bpm >= 98 ? 6 : p.bpm >= 84 ? 2 : p.bpm >= 76 ? 3 : 4;
}

//==============================================================================
static Note make (int id, int start, int length, int pitch, float vel)
{
    Note n;
    n.id = id;
    n.start = start;
    n.length = juce::jmax (30, length);
    n.pitch = juce::jlimit (0, 127, pitch);
    n.velocity = juce::jlimit (0.05f, 1.0f, vel);
    return n;
}

Notes grid (const char* steps, int length, int pitch, const NewId& id)
{
    Notes v;
    const int n = (int) std::strlen (steps);
    for (int i = 0; i * stepTicks < length; ++i)
        if (const char c = steps[i % n]; c != '.')
            v.push_back (make (id(), i * stepTicks, stepTicks, pitch, (float) (c - '0') / 9.0f));
    return v;
}

Notes hats (const Style& s, int length, int pitch, const NewId& id, juce::Random& r)
{
    auto v = grid (s.hat[(size_t) r.nextInt ((int) s.hat.size())], length, pitch, id);
    const int bar = ppq * 4;
    for (int b = 0; b * bar < length; ++b)
        if (r.nextFloat() < s.rolls)
        {
            const int at = b * bar + (r.nextBool() ? 14 : r.nextBool() ? 6 : 10) * stepTicks;
            for (auto& n : v)
                if (n.start == at)
                    n.repeats = r.nextBool() ? 3 : r.nextBool() ? 2 : 4;
        }
    return v;
}

Notes playChords (const std::vector<Chord>& cs, Style::ChordFeel feel, const NewId& id, juce::Random& r)
{
    Notes v;
    for (auto& c : cs)
    {
        auto hit = [&] (int at, int len, float vel)
        {
            if (at >= c.length)
                return;
            int i = 0;
            for (int p : c.pitches)
            {
                auto n = make (id(), c.start + at, juce::jmin (len, c.length - at) - 20, p, vel + 0.03f * (float) i + (r.nextFloat() - 0.5f) * 0.06f);
                n.nudge = i * 10;
                v.push_back (n);
                ++i;
            }
        };
        if (feel == Style::held)
            hit (0, c.length, 0.62f);
        else if (feel == Style::pushed)
        {
            hit (0, stepTicks * 9, 0.64f);
            hit (stepTicks * 10, stepTicks * 5, 0.5f);
        }
        else
            for (int s : { 0, 3, 6, 11, 14 })
                hit (s * stepTicks, stepTicks + 100, s == 0 ? 0.7f : 0.58f);
    }
    return v;
}

Notes bassLine (const std::vector<Chord>& cs, const std::vector<int>& kicks, bool slides, const NewId& id, juce::Random& r)
{
    Notes v;
    for (auto& c : cs)
    {
        std::vector<int> at { c.start };
        for (int k : kicks)
            if (k > c.start + stepTicks && k < c.start + c.length && k - at.back() >= stepTicks * 2)
                at.push_back (k);
        if (at.size() == 1 && c.length >= ppq * 4)
            at.push_back (c.start + stepTicks * 10);
        const int low = 24 + (c.root - 24 % 12 + 12) % 12, root = low < 28 ? low + 12 : low; // stays above the bottom of small speakers
        for (size_t i = 0; i < at.size(); ++i)
        {
            const int end = i + 1 < at.size() ? at[i + 1] : c.start + c.length;
            int pitch = root;
            const float x = r.nextFloat();
            const bool fifth = std::any_of (c.pitches.begin(), c.pitches.end(), [&] (int q) { return (q - c.root + 120) % 12 == 7; });
            if (i > 0 && i + 1 == at.size() && x < 0.35f)
                pitch = root + (x < 0.18f || ! fifth ? 12 : 7);
            v.push_back (make (id(), at[i], juce::jmin (end - at[i], ppq * 3) - 30, pitch, i == 0 ? 0.92f : 0.8f));
        }
    }
    if (slides && ! v.empty() && v.back().length > stepTicks * 4)
    {
        auto n = v.back();
        n.id = id();
        n.start = v.back().end() - stepTicks * 3;
        n.length = stepTicks * 2;
        n.pitch += n.pitch > 43 ? -12 : 12;
        n.slide = true;
        v.push_back (n);
    }
    return v;
}

Notes melody (const std::vector<Chord>& cs, int key, int scale, int length, const NewId& id, juce::Random& r)
{
    // A one-bar rhythm is stated, answered and varied. Strong beats land on chord tones.
    static const std::vector<std::vector<int>> rhythms { { 0, 3, 6, 10 }, { 0, 6, 8, 11, 14 }, { 2, 4, 7, 10 },
                                                         { 0, 4, 6, 12 }, { 3, 6, 8, 14 },     { 0, 2, 6, 8, 12 } };
    const int bar = ppq * 4, penta = isMinorScale (scale) ? 10 : 9;
    const auto& a = rhythms[(size_t) r.nextInt ((int) rhythms.size())];
    const auto& b = rhythms[(size_t) r.nextInt ((int) rhythms.size())];
    Notes v;
    int p = 72 + r.nextInt (5);
    std::vector<int> contour;
    for (int k = 0; k < 8; ++k)
        contour.push_back (r.nextInt (5) - 2);
    for (int m = 0; m * bar < length; ++m)
    {
        const auto& rh = m % 4 == 3 ? b : a;
        for (size_t i = 0; i < rh.size(); ++i)
        {
            const int t = m * bar + rh[i] * stepTicks;
            if (t >= length || (m % 2 == 1 && i + 1 == rh.size() && r.nextFloat() < 0.4f))
                continue;
            const Chord* c = nullptr;
            for (auto& x : cs)
                if (t >= x.start && t < x.start + x.length)
                    c = &x;
            p += contour[(i + (size_t) (m % 4 == 3 ? 3 : 0)) % contour.size()] * 2;
            while (p > 82)
                p -= 7;
            while (p < 65)
                p += 7;
            const bool strong = rh[i] % 4 == 0 || i == 0;
            int q = snapToScale (p, key, penta);
            if (strong && c != nullptr)
            {
                int near = 99;
                for (int x : c->pitches)
                    for (int o = 0; o <= 36; o += 12)
                        if (std::abs (x + o - p) < std::abs (near - p))
                            near = x + o;
                q = near;
            }
            else if (c != nullptr) // avoid a held semitone rub against the chord
                for (int x : c->pitches)
                    if ((q - x + 120) % 12 == 1)
                    {
                        q = snapToScale (q + 2, key, penta);
                        break;
                    }
            const int next = i + 1 < rh.size() ? rh[i + 1] : 16;
            v.push_back (make (id(), t, juce::jmin (next - rh[i], 6) * stepTicks - 30, q, strong ? 0.76f : 0.62f));
        }
    }
    return v;
}

//==============================================================================
int reverbBus (Project& p)
{
    for (auto& t : p.tracks)
        if (t.kind == MixTrack::bus)
            for (auto& e : t.effects)
                if (e.type == EffectType::reverb)
                    return t.id;
    const int id = p.addMixTrack ("Reverb", MixTrack::bus, 7);
    Effect e { p.newId(), EffectType::reverb, def (EffectType::reverb).presetValues (3), true };
    p.track (id)->effects.push_back (e);
    return id;
}

void tuneFor (Project& p, int channelId)
{
    auto* c = p.channel (channelId);
    if (c == nullptr)
        return;
    const bool low = c->type == InstrumentType::bass808 || c->type == InstrumentType::bass;
    if (low)
    {
        c->root = 36;
        c->gain = 0.72f;
        return;
    }
    const int track = c->trackId, bus = reverbBus (p);
    auto* t = p.track (track);
    t->sends.push_back ({ bus, 0.42f });
    Effect e { p.newId(), EffectType::eq, def (EffectType::eq).defaults(), true };
    e.params[EqP::hp] = 140;
    t->effects.push_back (e);
}

Project createStarter (int style, juce::Random& r)
{
    auto& s = styles()[(size_t) juce::jlimit (0, (int) styles().size() - 1, style)];
    Project p;
    p.name = String (s.name) + " beat";
    p.bpm = s.bpmLow + r.nextInt (s.bpmHigh - s.bpmLow + 1);
    p.keyRoot = r.nextInt (12);
    p.scale = s.scale;
    p.addMixTrack ("Master", MixTrack::master, 0);
    auto drum = [&] (const char* name, const char* ref, float gain)
    {
        const int id = p.addChannel (name, InstrumentType::sampler, 0, "factory:" + String (ref));
        p.channel (id)->gain = gain;
        return id;
    };
    const int kick = drum ("Kick", s.kickRef, 0.92f), snare = drum (String (s.snareRef).startsWith ("Claps") ? "Clap" : "Snare", s.snareRef, 0.7f),
              hat = drum ("Hat", s.hatRef, 0.38f), open = drum ("Open Hat", s.openRef, 0.3f), perc = drum ("Perc", s.percRef, 0.34f);
    p.channel (hat)->choke = p.channel (open)->choke = 1;
    p.channel (hat)->humanVel = 0.25f;
    p.channel (perc)->pan = 0.25f;
    const int bass = p.addChannel (s.bass == InstrumentType::bass808 ? "808" : "Bass", s.bass, s.bassPreset);
    const int chords = p.addChannel (def (s.chords).name, s.chords, s.chordPreset);
    const int lead = p.addChannel ("Lead", s.lead, s.leadPreset);
    for (int id : { bass, chords, lead })
        tuneFor (p, id);
    p.channel (chords)->gain = 0.66f;
    p.channel (lead)->gain = 0.5f;
    const int bus = reverbBus (p);
    p.track (p.channel (snare)->trackId)->sends.push_back ({ bus, 0.3f });
    if (style == 3 || style == 2) // worn top end
    {
        Effect e { p.newId(), EffectType::eq, def (EffectType::eq).defaults(), true };
        e.params[EqP::lp] = 8500;
        p.track (p.channel (chords)->trackId)->effects.push_back (e);
    }
    if (style == 5)
        for (int id : { chords, bass })
            p.track (p.channel (id)->trackId)->effects.push_back ({ p.newId(), EffectType::pump, def (EffectType::pump).presetValues (1), true });
    p.tracks[0].effects.push_back ({ p.newId(), EffectType::limiter, def (EffectType::limiter).defaults(), true });

    const int len = p.barTicks() * 4, id = p.addPattern (s.name, len);
    const NewId nid = [&p] { return p.newId(); };
    auto any = [&] (const std::vector<const char*>& v) { return v[(size_t) r.nextInt ((int) v.size())]; };
    std::vector<const Progression*> fit;
    for (auto& g : progressions())
        if (g.minor == isMinorScale (s.scale))
            fit.push_back (&g);
    const auto cs = chordsFor (*fit[(size_t) r.nextInt ((int) fit.size())], p.keyRoot, p.scale, len);
    auto put = [&] (int c, Notes n) { p.pattern (id)->partFor (c).notes = std::move (n); };
    const auto kicks = grid (any (s.kick), len, 60, nid);
    std::vector<int> at;
    for (auto& k : kicks)
        at.push_back (k.start);
    put (kick, kicks);
    put (snare, grid (any (s.snare), len, 60, nid));
    put (hat, hats (s, len, 60, nid, r));
    put (open, grid (any (s.open), len, 60, nid));
    put (perc, grid (any (s.perc), len, 60, nid));
    put (chords, playChords (cs, s.feel, nid, r));
    put (bass, bassLine (cs, at, s.bass == InstrumentType::bass808, nid, r));
    put (lead, melody (cs, p.keyRoot, p.scale, len, nid, r));
    p.pattern (id)->swing = s.swing;
    for (int i = 0; i < 6; ++i)
        p.addLane();
    return p;
}

//==============================================================================
void arrangeSong (Project& p, int patternId)
{
    using coach::Role;
    struct Layer
    {
        const char* name;
        std::vector<Part> parts;
        int pattern = 0, lane = 0, colour = 0, length = 0;
        float swing = 0;
    };

    Layer layers[5] { { "Drums" }, { "Bass" }, { "Chords" }, { "Melody" }, { "Extras" } };
    auto layerOf = [] (Role r)
    {
        switch (r)
        {
        case Role::kick:
        case Role::snare:
        case Role::hat:
        case Role::perc:
            return 0;
        case Role::bass:
            return 1;
        case Role::chords:
        case Role::sample:
            return 2;
        case Role::melody:
            return 3;
        default:
            return 4;
        }
    };
    // The chosen pattern leads; other patterns only fill in layers that it does not have.
    std::vector<int> order { patternId };
    for (auto& x : p.patterns)
        if (x->id != patternId)
            order.push_back (x->id);
    for (int id : order)
    {
        const Pattern pt = *std::as_const (p).pattern (id);
        std::vector<Part> found[5];
        for (auto& part : pt.parts)
            if (auto* c = p.channel (part.channelId); c != nullptr && ! part.notes.empty())
                found[layerOf (coach::roleOf (p, *c, &part))].push_back (part);
        for (int k = 0; k < 5; ++k)
            if (layers[k].parts.empty() && ! found[k].empty())
            {
                layers[k].parts = found[k];
                layers[k].length = pt.length;
                layers[k].swing = pt.swing;
            }
    }
    p.lanes.clear();
    p.clips.clear();
    p.markers.clear();
    p.loopStart = p.loopEnd = 0;
    bool have[5] {};
    for (int k = 0; k < 5; ++k)
    {
        auto& l = layers[k];
        if (l.parts.empty())
            continue;
        have[k] = true;
        l.colour = p.channel (l.parts[0].channelId)->colour;
        l.pattern = p.addPattern (l.name, l.length);
        auto* pt = p.pattern (l.pattern);
        pt->swing = l.swing;
        pt->colour = l.colour;
        for (auto part : l.parts)
        {
            for (auto& n : part.notes)
                n.id = p.newId();
            pt->parts.push_back (part);
        }
        l.lane = p.addLane (l.name);
        p.lane (l.lane)->colour = l.colour;
    }
    // A stripped drum pattern for the bridge and the way in: everything except the kick.
    int thin = 0;
    if (have[0])
    {
        std::vector<Part> rest;
        for (auto& part : layers[0].parts)
            if (coach::roleOf (p, *p.channel (part.channelId), &part) != Role::kick)
                rest.push_back (part);
        if (! rest.empty() && rest.size() < layers[0].parts.size())
        {
            thin = p.addPattern ("Drums light", layers[0].length);
            auto* pt = p.pattern (thin);
            pt->swing = layers[0].swing;
            pt->colour = layers[0].colour;
            for (auto part : rest)
            {
                for (auto& n : part.notes)
                    n.id = p.newId();
                pt->parts.push_back (part);
            }
        }
    }

    struct Section
    {
        const char* name;
        int bars;
        bool on[5];
        bool light;
    };

    const bool tuneful = have[2] || have[3];
    std::vector<Section> plan { { "Intro", 4, { ! tuneful, false, true, ! have[2], false }, true },
                                { "Verse", 8, { true, true, true, false, false }, false },
                                { "Hook", 8, { true, true, true, true, true }, false },
                                { "Verse 2", 8, { true, true, true, false, true }, false },
                                { "Bridge", 4, { true, false, true, true, false }, true },
                                { "Hook 2", 8, { true, true, true, true, true }, false },
                                { "Outro", 4, { false, false, true, false, true }, false } };
    const int bar = p.barTicks();
    int at = 0;
    for (auto& s : plan)
    {
        p.markers.push_back ({ p.newId(), at, s.name });
        bool any = false;
        for (int k = 0; k < 5; ++k)
            any |= s.on[k] && have[k];
        for (int k = 0; k < 5; ++k)
            if (have[k] && (s.on[k] || (! any && k == 0)))
                for (int t = 0; t < s.bars * bar; t += layers[k].length)
                {
                    Clip c;
                    c.id = p.newId();
                    c.laneId = layers[k].lane;
                    c.start = at + t;
                    c.length = juce::jmin (layers[k].length, s.bars * bar - t);
                    c.patternId = k == 0 && s.light && thin ? thin : layers[k].pattern;
                    p.clips.push_back (c);
                }
        at += s.bars * bar;
    }
}
}
