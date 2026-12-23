#include "NoteTools.h"

namespace loom::tools
{
static std::vector<Note*> pick (Notes& v, const Ids& ids)
{
    std::vector<Note*> out;
    for (auto& n : v)
        if (ids.empty() || ids.count (n.id))
            out.push_back (&n);
    return out;
}

// Notes that start together (within a 1/32) form a chord, lowest first.
static std::vector<std::vector<Note*>> chords (Notes& v, const Ids& ids)
{
    auto p = pick (v, ids);
    std::sort (p.begin(), p.end(),
               [] (auto* a, auto* b) { return a->start != b->start ? a->start < b->start : a->pitch < b->pitch; });
    std::vector<std::vector<Note*>> out;
    for (auto* n : p)
    {
        if (out.empty() || n->start - out.back()[0]->start > ppq / 8)
            out.push_back ({});
        out.back().push_back (n);
    }
    for (auto& c : out)
        std::sort (c.begin(), c.end(), [] (auto* a, auto* b) { return a->pitch < b->pitch; });
    return out;
}

const std::vector<ChordType>& chordTypes()
{
    static const std::vector<ChordType> t { { "Single notes", { 0 } },
                                            { "Scale triad", {} },
                                            { "Scale seventh", {} },
                                            { "Scale ninth", {} },
                                            { "Major", { 0, 4, 7 } },
                                            { "Minor", { 0, 3, 7 } },
                                            { "Major 7", { 0, 4, 7, 11 } },
                                            { "Minor 7", { 0, 3, 7, 10 } },
                                            { "Dominant 7", { 0, 4, 7, 10 } },
                                            { "Major 9", { 0, 4, 7, 11, 14 } },
                                            { "Minor 9", { 0, 3, 7, 10, 14 } },
                                            { "Sus 2", { 0, 2, 7 } },
                                            { "Sus 4", { 0, 5, 7 } },
                                            { "Diminished 7", { 0, 3, 6, 9 } },
                                            { "Octave", { 0, 12 } },
                                            { "Fifth", { 0, 7 } } };
    return t;
}

std::vector<int> chordPitches (int root, int type, int key, int scale)
{
    std::vector<int> out;
    if (type >= 1 && type <= 3)
    {
        const int sc = scale == 0 ? 1 : scale; // chromatic has no thirds to stack, so use major
        int p = snapToScale (root, key, sc);
        out.push_back (p);
        for (int k = 0; k < type + 1; ++k)
        {
            for (int step = 0; step < 2; ++step)
                do
                    ++p;
                while (! inScale (p, key, sc));
            out.push_back (p);
        }
    }
    else
        for (int i : chordTypes()[(size_t) type].intervals)
            out.push_back (root + i);
    std::erase_if (out, [] (int p) { return p > 127; });
    return out;
}

void quantise (Notes& v, const Ids& ids, int grid, float s)
{
    if (grid <= 0)
        return;
    for (auto* n : pick (v, ids))
    {
        const int target = (n->start + n->nudge + grid / 2) / grid * grid, now = n->start + n->nudge;
        n->start = juce::jmax (0, now + juce::roundToInt ((float) (target - now) * s));
        n->nudge = 0;
    }
}

void humanise (Notes& v, const Ids& ids, float a, juce::Random& r)
{
    for (auto* n : pick (v, ids))
    {
        n->nudge = juce::jlimit (-stepTicks / 2, stepTicks / 2, n->nudge + juce::roundToInt ((r.nextFloat() * 2 - 1) * a * 40));
        n->velocity = juce::jlimit (0.05f, 1.0f, n->velocity * (1 + (r.nextFloat() * 2 - 1) * a * 0.3f));
    }
}

void strum (Notes& v, const Ids& ids, int t, bool down)
{
    for (auto& c : chords (v, ids))
        for (size_t i = 0; i < c.size(); ++i)
        {
            const int off = (int) (down ? c.size() - 1 - i : i) * t;
            c[i]->nudge = off;
        }
}

void legato (Notes& v, const Ids& ids, int len)
{
    auto cs = chords (v, ids);
    for (size_t i = 0; i < cs.size(); ++i)
    {
        const int next = i + 1 < cs.size() ? cs[i + 1][0]->start : len;
        for (auto* n : cs[i])
            if (next > n->start)
                n->length = next - n->start;
    }
}

void invert (Notes& v, const Ids& ids, bool up)
{
    for (auto& c : chords (v, ids))
    {
        if (c.size() < 2)
            continue;
        auto* n = up ? c.front() : c.back();
        const int p = n->pitch + (up ? 12 : -12);
        if (p >= 0 && p <= 127)
            n->pitch = p;
    }
}

void transpose (Notes& v, const Ids& ids, int st)
{
    auto p = pick (v, ids);
    for (auto* n : p)
        if (n->pitch + st < 0 || n->pitch + st > 127)
            return;
    for (auto* n : p)
        n->pitch += st;
}

void transposeInScale (Notes& v, const Ids& ids, int deg, int key, int scale)
{
    for (auto* n : pick (v, ids))
    {
        int p = snapToScale (n->pitch, key, scale);
        for (int i = 0; i < std::abs (deg); ++i)
            do
                p += deg > 0 ? 1 : -1;
            while (! inScale (p, key, scale));
        if (p >= 0 && p <= 127)
            n->pitch = p;
    }
}

void snapToKey (Notes& v, const Ids& ids, int key, int scale)
{
    for (auto* n : pick (v, ids))
        n->pitch = juce::jlimit (0, 127, snapToScale (n->pitch, key, scale));
}

void reverse (Notes& v, const Ids& ids)
{
    auto p = pick (v, ids);
    if (p.empty())
        return;
    int a = p[0]->start, b = p[0]->end();
    for (auto* n : p)
    {
        a = juce::jmin (a, n->start);
        b = juce::jmax (b, n->end());
    }
    for (auto* n : p)
        n->start = a + b - n->end();
}

void arpeggiate (Notes& v, const Ids& ids, int rate, Arp mode, const std::function<int()>& newId, juce::Random& r)
{
    Notes made;
    Ids used;
    for (auto& c : chords (v, ids))
    {
        if (c.size() < 2)
            continue;
        int end = 0;
        for (auto* n : c)
        {
            end = juce::jmax (end, n->end());
            used.insert (n->id);
        }
        std::vector<int> order;
        const int k = (int) c.size();
        for (int i = 0; i < k; ++i)
            order.push_back (i);
        if (mode == Arp::down)
            std::reverse (order.begin(), order.end());
        if (mode == Arp::upDown)
            for (int i = k - 2; i > 0; --i)
                order.push_back (i);
        int i = 0;
        for (int t = c[0]->start; t < end; t += rate, ++i)
        {
            auto n = *c[(size_t) (mode == Arp::random ? r.nextInt (k) : order[(size_t) i % order.size()])];
            n.id = newId();
            n.start = t;
            n.nudge = 0;
            n.length = juce::jmin (rate, end - t);
            made.push_back (n);
        }
    }
    std::erase_if (v, [&] (auto& n) { return used.count (n.id) > 0; });
    v.insert (v.end(), made.begin(), made.end());
}

void split (Notes& v, const Ids& ids, int t, const std::function<int()>& newId)
{
    Notes made;
    for (auto* n : pick (v, ids))
        if (t > n->start && t < n->end())
        {
            auto b = *n;
            b.id = newId();
            b.start = t;
            b.length = n->end() - t;
            b.nudge = 0;
            n->length = t - n->start;
            made.push_back (b);
        }
    v.insert (v.end(), made.begin(), made.end());
}

void merge (Notes& v, const Ids& ids)
{
    auto p = pick (v, ids);
    std::sort (p.begin(), p.end(),
               [] (auto* a, auto* b) { return a->pitch != b->pitch ? a->pitch < b->pitch : a->start < b->start; });
    Ids gone;
    Note* head = nullptr;
    for (auto* n : p)
    {
        if (head != nullptr && head->pitch == n->pitch)
        {
            head->length = juce::jmax (head->end(), n->end()) - head->start;
            gone.insert (n->id);
        }
        else
            head = n;
    }
    std::erase_if (v, [&] (auto& n) { return gone.count (n.id) > 0; });
}

void vary (Notes& v, const Ids& ids, int key, int scale, juce::Random& r)
{
    // Keeps rhythm and strong beats; moves some weaker notes to neighbouring scale tones.
    for (auto* n : pick (v, ids))
    {
        if (n->start % ppq == 0 || r.nextFloat() > 0.4f)
            continue;
        int p = snapToScale (n->pitch, key, scale);
        const int d = r.nextBool() ? 1 : -1;
        for (int i = 0, k = 1 + r.nextInt (2); i < k; ++i)
            do
                p += d;
            while (! inScale (p, key, scale));
        if (p >= 0 && p <= 127)
            n->pitch = p;
    }
}
}
