#include "Demo.h"

namespace loom
{
// "Night Thread": a complete, editable beat in C minor used as the bundled demo.
Project createDemoProject()
{
    Project p;
    p.name = "Night Thread";
    p.bpm = 142;
    p.keyRoot = 0;
    p.scale = 2;
    p.addMixTrack ("Master", MixTrack::master, 0);

    const int kick = p.addChannel ("Kick", InstrumentType::sampler, 0, "factory:Kicks/Kick Punch.wav");
    const int snare = p.addChannel ("Snare", InstrumentType::sampler, 0, "factory:Snares/Snare Walnut.wav");
    const int clap = p.addChannel ("Clap", InstrumentType::sampler, 0, "factory:Claps/Clap Room.wav");
    const int hat = p.addChannel ("Closed Hat", InstrumentType::sampler, 0, "factory:Hats/Hat Thread.wav");
    const int open = p.addChannel ("Open Hat", InstrumentType::sampler, 0, "factory:Hats/Open Hat Short.wav");
    const int rim = p.addChannel ("Rim", InstrumentType::sampler, 0, "factory:Percussion/Rim Birch.wav");
    const int bass = p.addChannel ("808", InstrumentType::bass808, 1);
    const int keys = p.addChannel ("Soul Keys", InstrumentType::epiano, 0);
    const int lead = p.addChannel ("Lead", InstrumentType::analog, 1);
    const int pad = p.addChannel ("Pad", InstrumentType::wavetable, 1);
    auto ch = [&] (int id) -> Channel& { return *p.channel (id); };
    ch (hat).choke = ch (open).choke = 1;
    ch (hat).humanVel = 0.25f;
    ch (hat).humanTime = 0.08f;
    ch (kick).gain = 0.95f;
    ch (snare).gain = 0.72f;
    ch (clap).gain = 0.42f;
    ch (hat).gain = 0.40f;
    ch (open).gain = 0.30f;
    ch (rim).gain = 0.38f;
    ch (rim).pan = 0.28f;
    ch (hat).pan = -0.08f;
    ch (bass).gain = 0.74f;
    ch (keys).gain = 0.95f;
    ch (lead).gain = 0.62f;
    ch (pad).gain = 0.40f;
    ch (bass).root = 36;
    ch (bass).params[Bass808P::decay] = 2200;

    const int bar = p.barTicks(), st = stepTicks;
    auto note = [&] (Pattern& pt, int c, int start, int len, int pitch, float vel) -> Note&
    {
        auto& v = pt.partFor (c).notes;
        Note n;
        n.id = p.newId();
        n.start = start;
        n.length = len;
        n.pitch = pitch;
        n.velocity = vel;
        v.push_back (n);
        return v.back();
    };
    auto hits = [&] (Pattern& pt, int c, const char* grid, int from = 0) // 1..9 velocity, . rest
    {
        for (int i = 0; grid[i] != 0; ++i)
            if (grid[i] != '.')
                note (pt, c, from + i * st, st, 60, (float) (grid[i] - '0') / 9.0f);
    };

    const int drumsA = p.addPattern ("Drums verse", bar * 2);
    {
        auto& d = *p.pattern (drumsA);
        d.swing = 0.18f;
        hits (d, kick, "9.....6...8.....9..7......8..6..");
        hits (d, snare, "........9...............9......3");
        hits (d, clap, "........8...............8.......");
        hits (d, hat, "7.5.7.5.7.5.7.5.7.5.7.5.7.5.7.5.");
        hits (d, rim, "...4......5........4.....4......");
        auto& h = d.partFor (hat).notes;
        h[7].repeats = 3;
        h[11].repeats = 2;
        h[15].repeats = 4;
    }
    const int drumsB = p.addPattern ("Drums hook", bar * 2);
    {
        auto& d = *p.pattern (drumsB);
        d.swing = 0.18f;
        hits (d, kick, "9.....7...9..6..9..8....6.9..7..");
        hits (d, snare, "........9...............9....4.3");
        hits (d, clap, "........9...............9.......");
        hits (d, hat, "8.678.6.8.678.6.8.678.6.8.678.68");
        hits (d, open, "......7...............7.......7.");
        hits (d, rim, "...5......5....3...5.....5......");
        auto& h = d.partFor (hat).notes;
        h[9].repeats = 3;
        h[19].repeats = 4;
        h[4].probability = 0.7f;
        h[14].probability = 0.7f;
    }

    struct Chord
    {
        int start, len;
        std::vector<int> v;
        int root;
    };

    const std::vector<Chord> prog { { 0, 16, { 56, 60, 63, 67, 70 }, 32 },
                                    { 16, 16, { 53, 59, 63, 70 }, 31 },
                                    { 32, 16, { 55, 58, 62, 63, 67 }, 36 },
                                    { 48, 8, { 56, 60, 61, 65 }, 34 },
                                    { 56, 8, { 55, 60, 61, 65 }, 27 } };
    const int chords = p.addPattern ("Soul chords", bar * 4);
    {
        auto& c = *p.pattern (chords);
        for (auto& k : prog)
        {
            int i = 0;
            for (int n : k.v)
            {
                note (c, keys, k.start * st, (k.len >= 16 ? 10 : 7) * st, n, 0.62f + 0.04f * (float) i).nudge = i * 14;
                ++i;
            }
            if (k.len >= 16)
            {
                i = 0;
                for (int n : k.v)
                {
                    if (i > 0)
                        note (c, keys, (k.start + 11) * st, 4 * st, n, 0.46f).nudge = i * 8;
                    ++i;
                }
            }
        }
    }
    const int pads = p.addPattern ("Pad", bar * 4);
    for (auto& k : prog)
        for (size_t i = 0; i < 3; ++i)
            note (*p.pattern (pads), pad, k.start * st, k.len * st, k.v[i] + 12, 0.55f);

    const int low = p.addPattern ("808 line", bar * 4);
    {
        auto& b = *p.pattern (low);
        note (b, bass, 0, 6 * st, 32, 0.95f);
        note (b, bass, 6 * st, 4 * st, 32, 0.8f);
        note (b, bass, 10 * st, 5 * st, 32, 0.85f);
        note (b, bass, 16 * st, 9 * st, 31, 0.95f);
        note (b, bass, 26 * st, 5 * st, 31, 0.8f);
        note (b, bass, 32 * st, 6 * st, 36, 0.95f);
        note (b, bass, 38 * st, 4 * st, 36, 0.8f);
        note (b, bass, 42 * st, 5 * st, 24, 0.9f);
        note (b, bass, 48 * st, 7 * st, 34, 0.95f);
        note (b, bass, 56 * st, 6 * st, 27, 0.95f);
        auto& s = note (b, bass, 60 * st, 3 * st, 39, 0.8f);
        s.slide = true;
    }

    const int mel = p.addPattern ("Lead melody", bar * 4);
    {
        auto& m = *p.pattern (mel);
        const int v[][3] = { { 0, 3, 79 },  { 3, 3, 75 },  { 6, 6, 72 },  { 14, 2, 74 }, { 16, 3, 75 }, { 19, 3, 74 },
                             { 22, 7, 71 }, { 30, 2, 74 }, { 32, 6, 75 }, { 38, 2, 74 }, { 40, 2, 72 }, { 42, 6, 70 },
                             { 50, 2, 68 }, { 52, 4, 72 }, { 56, 3, 77 }, { 59, 2, 75 }, { 61, 3, 72 } };
        for (auto& n : v)
            note (m, lead, n[0] * st, n[1] * st - 20, n[2], n[1] >= 6 ? 0.78f : 0.66f);
    }

    auto fx = [&] (int channelOrTrack, bool isChannel, EffectType t, std::vector<std::pair<const char*, float>> v)
    {
        Effect e { p.newId(), t, def (t).defaults(), true };
        for (auto& [k, x] : v)
            e.params[(size_t) def (t).indexOf (k)] = x;
        p.track (isChannel ? p.channel (channelOrTrack)->trackId : channelOrTrack)->effects.push_back (std::move (e));
    };
    const int rev = p.addMixTrack ("Reverb", MixTrack::bus, 7), dly = p.addMixTrack ("Delay", MixTrack::bus, 4);
    fx (rev, false, EffectType::reverb, { { "mix", 1 }, { "size", 0.6f }, { "decay", 2.6f }, { "lowcut", 260 } });
    fx (dly, false, EffectType::delay, { { "mix", 1 }, { "time", 3 }, { "feedback", 0.42f }, { "highcut", 3800 } });
    auto send = [&] (int c, int bus, float level) { p.track (p.channel (c)->trackId)->sends.push_back ({ bus, level }); };
    send (snare, rev, 0.34f);
    send (clap, rev, 0.4f);
    send (rim, rev, 0.35f);
    send (rim, dly, 0.35f);
    send (keys, rev, 0.45f);
    send (lead, rev, 0.42f);
    send (lead, dly, 0.5f);
    send (pad, rev, 0.6f);
    fx (kick, true, EffectType::saturator, { { "mode", 1 }, { "drive", 3 } });
    fx (snare, true, EffectType::compressor,
        { { "threshold", -16 }, { "ratio", 3.5f }, { "attack", 22 }, { "release", 90 }, { "makeup", 2 } });
    fx (hat, true, EffectType::eq, { { "hp", 600 } });
    fx (bass, true, EffectType::eq, { { "p1F", 240 }, { "p1G", -3 }, { "lp", 7000 } });
    fx (keys, true, EffectType::eq, { { "hp", 130 }, { "p1F", 320 }, { "p1G", -2.5f }, { "hsF", 7000 }, { "hsG", 2 } });
    fx (keys, true, EffectType::chorus, { { "mix", 0.28f }, { "rate", 0.35f } });
    fx (lead, true, EffectType::eq, { { "hp", 220 }, { "p2F", 2400 }, { "p2G", 1.5f } });
    fx (pad, true, EffectType::eq, { { "hp", 300 } });
    fx (p.tracks[0].id, false, EffectType::compressor,
        { { "threshold", -12 }, { "ratio", 1.8f }, { "attack", 30 }, { "release", 180 }, { "knee", 10 }, { "makeup", 1 } });
    fx (p.tracks[0].id, false, EffectType::limiter, { { "gain", 2.5f }, { "ceiling", -1 }, { "release", 80 } });

    const int lDrums = p.addLane ("Drums"), lBass = p.addLane ("808"), lKeys = p.addLane ("Keys"), lLead = p.addLane ("Lead"),
              lPad = p.addLane ("Pad"), lFx = p.addLane ("Texture");
    const int tex = p.addMixTrack ("Texture", MixTrack::track, 9);
    p.track (tex)->gainDb = -13;
    p.lane (lFx)->trackId = tex;
    auto tint = [&] (int lane, int pat, int channel) // one colour per part, everywhere it appears
    { p.pattern (pat)->colour = p.lane (lane)->colour = p.channel (channel)->colour; };
    tint (lDrums, drumsB, snare);
    tint (lDrums, drumsA, kick);
    tint (lBass, low, bass);
    tint (lKeys, chords, keys);
    tint (lLead, mel, lead);
    tint (lPad, pads, pad);
    p.lane (lFx)->colour = p.track (tex)->colour;
    auto place = [&] (int lane, int pat, int fromBar, int bars)
    {
        const int len = std::as_const (p).pattern (pat)->length / bar;
        for (int b = 0; b < bars; b += len)
        {
            Clip c;
            c.id = p.newId();
            c.laneId = lane;
            c.start = (fromBar + b) * bar;
            c.length = std::min (len, bars - b) * bar;
            c.patternId = pat;
            p.clips.push_back (c);
        }
    };
    auto audio = [&] (const char* ref, const char* name, int fromBar, double seconds, int fadeIn, int fadeOut, float gain)
    {
        Clip c;
        c.id = p.newId();
        c.laneId = lFx;
        c.start = fromBar * bar;
        c.length = (int) (seconds * p.bpm / 60.0 * ppq);
        c.sample = ref;
        c.name = name;
        c.fadeIn = fadeIn;
        c.fadeOut = fadeOut;
        c.gainDb = gain;
        p.clips.push_back (c);
    };
    place (lKeys, chords, 0, 40);
    place (lDrums, drumsA, 4, 8);
    place (lDrums, drumsB, 12, 8);
    place (lDrums, drumsA, 20, 8);
    place (lDrums, drumsB, 28, 8);
    place (lBass, low, 4, 32);
    place (lLead, mel, 8, 12);
    place (lLead, mel, 28, 8);
    place (lPad, pads, 12, 8);
    place (lPad, pads, 28, 12);
    audio ("factory:Textures/Vinyl Dust.wav", "Vinyl Dust", 0, 6.7, ppq * 2, ppq * 2, 4);
    audio ("factory:Textures/Riser.wav", "Riser", 10, 3.38, 0, 120, 0);
    audio ("factory:Cymbals/Crash Amber.wav", "Crash", 12, 3.0, 0, ppq, 2);
    audio ("factory:Textures/Riser.wav", "Riser", 26, 3.38, 0, 120, 0);
    audio ("factory:Cymbals/Crash Amber.wav", "Crash", 28, 3.0, 0, ppq, 2);
    audio ("factory:Textures/Vinyl Dust.wav", "Vinyl Dust", 36, 6.7, ppq, ppq * 4, 4);
    for (auto [b, n] : std::vector<std::pair<int, const char*>> {
             { 0, "Intro" }, { 4, "Verse" }, { 12, "Hook" }, { 20, "Verse 2" }, { 28, "Hook 2" }, { 36, "Outro" } })
        p.markers.push_back ({ p.newId(), b * bar, n });
    return p;
}
}
