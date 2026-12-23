#include "Params.h"
#include <cmath>

namespace loom
{
// Piecewise scale shared by faders and meters: +6 dB at the top, more travel around 0 dB.
static constexpr float scaleDb[] = { -100, -60, -40, -24, -12, -6, 0, 6 };
static constexpr float scalePos[] = { 0, 0.04f, 0.14f, 0.32f, 0.54f, 0.68f, 0.84f, 1.0f };

float dbToPosition (float db)
{
    for (int i = 1; i < 8; ++i)
        if (db <= scaleDb[i])
            return juce::jmax (0.0f, juce::jmap (db, scaleDb[i - 1], scaleDb[i], scalePos[i - 1], scalePos[i]));
    return 1;
}

float positionToDb (float p)
{
    for (int i = 1; i < 8; ++i)
        if (p <= scalePos[i])
            return juce::jmap (p, scalePos[i - 1], scalePos[i], scaleDb[i - 1], scaleDb[i]);
    return 6;
}

float ParamDef::toNorm (float v) const
{
    v = clamp (v);
    if (unit == Unit::choice || unit == Unit::toggle || mid <= min || mid >= max)
        return (v - min) / (max - min);
    const float skew = std::log (0.5f) / std::log ((mid - min) / (max - min));
    return std::pow ((v - min) / (max - min), skew);
}

float ParamDef::fromNorm (float n) const
{
    n = juce::jlimit (0.0f, 1.0f, n);
    float v;
    if (unit == Unit::choice || unit == Unit::toggle || mid <= min || mid >= max)
        v = min + n * (max - min);
    else
    {
        const float skew = std::log (0.5f) / std::log ((mid - min) / (max - min));
        v = min + (max - min) * std::pow (n, 1.0f / skew);
    }
    if (unit == Unit::choice || unit == Unit::toggle || unit == Unit::semitones)
        v = std::round (v);
    return clamp (v);
}

// JUCE takes 0 decimal places to mean as many as it likes.
static String digits (float v, int places)
{
    return places == 0 ? String (juce::roundToInt (v)) : String (v, places);
}

String ParamDef::format (float v) const
{
    switch (unit)
    {
    case Unit::percent:
        return String (juce::roundToInt (v * 100.0f)) + " %";
    case Unit::db:
        return (v > 0.04f ? "+" : "") + String (std::abs (v) < 0.05f ? 0.0f : v, 1) + " dB";
    case Unit::hz:
        return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : digits (v, v < 10.0f ? 2 : 0) + " Hz";
    case Unit::ms:
        return v >= 1000.0f ? String (v / 1000.0f, 2) + " s" : digits (v, v < 10.0f ? 1 : 0) + " ms";
    case Unit::seconds:
        return String (v, 2) + " s";
    case Unit::semitones:
        return (v > 0 ? "+" : "") + String (juce::roundToInt (v)) + " st";
    case Unit::cents:
        return (v >= 0.5f ? "+" : "") + String (juce::roundToInt (v)) + " ct";
    case Unit::ratio:
        return String (v, 1) + ":1";
    case Unit::choice:
        return choiceList()[juce::roundToInt (v)];
    case Unit::toggle:
        return v > 0.5f ? "On" : "Off";
    case Unit::none:
        break;
    }
    return digits (v, max - min > 20 ? 0 : 2);
}

float ParamDef::parse (const String& t) const
{
    const auto s = t.trim().toLowerCase();
    if (unit == Unit::choice)
    {
        const auto list = choiceList();
        for (int i = 0; i < list.size(); ++i)
            if (list[i].equalsIgnoreCase (t.trim()))
                return (float) i;
    }
    if (unit == Unit::toggle && (s == "on" || s == "off"))
        return s == "on" ? 1.0f : 0.0f;
    float v = s.getFloatValue();
    if (unit == Unit::percent)
        v /= 100.0f;
    if (unit == Unit::hz && s.containsChar ('k'))
        v *= 1000.0f;
    if (unit == Unit::ms && s.endsWithChar ('s') && ! s.endsWith ("ms"))
        v *= 1000.0f;
    return clamp (v);
}

int DeviceDef::indexOf (const String& pid) const
{
    for (size_t i = 0; i < params.size(); ++i)
        if (pid == params[i].id)
            return (int) i;
    return -1;
}

std::vector<float> DeviceDef::defaults() const
{
    std::vector<float> v;
    for (auto& p : params)
        v.push_back (p.def);
    return v;
}

std::vector<float> DeviceDef::presetValues (int i) const
{
    auto v = defaults();
    if (juce::isPositiveAndBelow (i, (int) presets.size()))
        for (auto& [pid, value] : presets[(size_t) i].values)
            if (const int idx = indexOf (pid); idx >= 0)
                v[(size_t) idx] = params[(size_t) idx].clamp (value);
    return v;
}

#define LOOM_ADSR(sec, A, D, S, R)                                                                                               \
    { "a", "Attack", sec, 0.5f, 5000, A, 120, Unit::ms }, { "d", "Decay", sec, 5, 8000, D, 500, Unit::ms },                      \
        { "s", "Sustain", sec, 0, 1, S, 0, Unit::percent },                                                                      \
    {                                                                                                                            \
        "r", "Release", sec, 5, 8000, R, 400, Unit::ms                                                                           \
    }
#define LOOM_FADSR(sec, A, D, S, R)                                                                                              \
    { "fA", "Attack", sec, 0.5f, 5000, A, 120, Unit::ms }, { "fD", "Decay", sec, 5, 8000, D, 500, Unit::ms },                    \
        { "fS", "Sustain", sec, 0, 1, S, 0, Unit::percent },                                                                     \
    {                                                                                                                            \
        "fR", "Release", sec, 5, 8000, R, 400, Unit::ms                                                                          \
    }

const DeviceDef& def (InstrumentType t)
{
    if (t == InstrumentType::plugin)
    {
        static const DeviceDef hosted { "plugin", "Plugin", "", {}, {} };
        return hosted;
    }
    static const std::vector<DeviceDef> defs {
        { "sampler",
          "Sampler",
          "Plays any audio file, one-shot or pitched",
          { { "tune", "Tune", "Pitch", -36, 36, 0, 0, Unit::semitones },
            { "fine", "Fine", "Pitch", -100, 100, 0, 0, Unit::cents },
            { "start", "Start", "Region", 0, 1, 0, 0, Unit::percent },
            { "end", "End", "Region", 0, 1, 1, 0, Unit::percent },
            { "reverse", "Reverse", "Region", 0, 1, 0, 0, Unit::toggle },
            { "loop", "Loop", "Region", 0, 1, 0, 0, Unit::toggle },
            { "mode", "Mode", "Region", 0, 1, 0, 0, Unit::choice, "One-shot|Gate" },
            { "attack", "Attack", "Envelope", 0, 2000, 0, 80, Unit::ms },
            { "decay", "Decay", "Envelope", 5, 10000, 10000, 700, Unit::ms },
            { "sustain", "Sustain", "Envelope", 0, 1, 1, 0, Unit::percent },
            { "release", "Release", "Envelope", 2, 5000, 40, 250, Unit::ms },
            { "cutoff", "Cutoff", "Filter", 20, 20000, 20000, 1000, Unit::hz },
            { "reso", "Resonance", "Filter", 0, 1, 0, 0, Unit::percent } },
          { { "One-shot", {} },
            { "Tight one-shot", { { "decay", 180 }, { "sustain", 0 } } },
            { "Pitched keys", { { "mode", 1 }, { "release", 220 } } },
            { "Reversed swell", { { "reverse", 1 }, { "attack", 40 } } },
            { "Dusty lo-fi", { { "cutoff", 3800 }, { "reso", 0.12f }, { "fine", -14 } } } } },

        { "808",
          "808",
          "Tuned sub bass with pitch punch and drive",
          { { "decay", "Decay", "Body", 80, 8000, 1500, 900, Unit::ms },
            { "release", "Release", "Body", 5, 2000, 90, 200, Unit::ms },
            { "glide", "Glide", "Body", 0, 600, 70, 120, Unit::ms },
            { "pitchAmt", "Punch", "Attack", 0, 36, 16, 0, Unit::semitones },
            { "pitchTime", "Punch time", "Attack", 4, 200, 26, 40, Unit::ms },
            { "click", "Click", "Attack", 0, 1, 0.25f, 0, Unit::percent },
            { "harmonics", "Harmonics", "Tone", 0, 1, 0.2f, 0, Unit::percent },
            { "drive", "Drive", "Tone", 0, 1, 0.35f, 0, Unit::percent },
            { "tone", "Brightness", "Tone", 120, 12000, 2600, 1500, Unit::hz } },
          { { "Deep and round", { { "drive", 0.15f }, { "harmonics", 0.08f }, { "click", 0.1f } } },
            { "Trap punch", { { "drive", 0.45f }, { "harmonics", 0.25f }, { "pitchAmt", 22 } } },
            { "Distorted", { { "drive", 0.85f }, { "harmonics", 0.5f }, { "tone", 5200 } } },
            { "Long slide", { { "decay", 4200 }, { "glide", 160 }, { "drive", 0.4f } } },
            { "Short stab", { { "decay", 380 }, { "release", 40 }, { "click", 0.5f } } } } },

        { "epiano",
          "Electric Piano",
          "Tine piano with velocity bark and tremolo",
          { { "bell", "Bell", "Tone", 0, 1, 0.4f, 0, Unit::percent },
            { "bark", "Bark", "Tone", 0, 1, 0.45f, 0, Unit::percent },
            { "body", "Body", "Tone", 0, 1, 0.5f, 0, Unit::percent },
            { "decay", "Decay", "Envelope", 400, 12000, 4200, 3000, Unit::ms },
            { "release", "Release", "Envelope", 20, 3000, 260, 300, Unit::ms },
            { "warmth", "Brightness", "Tone", 400, 16000, 5200, 3000, Unit::hz },
            { "tremRate", "Rate", "Tremolo", 0.1f, 12, 4.6f, 3, Unit::hz },
            { "tremDepth", "Depth", "Tremolo", 0, 1, 0.25f, 0, Unit::percent },
            { "width", "Width", "Tremolo", 0, 1, 0.6f, 0, Unit::percent } },
          { { "Soul stage", {} },
            { "Mellow suitcase",
              { { "bell", 0.2f }, { "bark", 0.25f }, { "warmth", 2600 }, { "tremDepth", 0.4f }, { "tremRate", 3.6f } } },
            { "Bright tines", { { "bell", 0.75f }, { "warmth", 11000 }, { "tremDepth", 0.1f } } },
            { "Gritty bark", { { "bark", 0.9f }, { "body", 0.75f }, { "warmth", 6500 } } },
            { "Tape dream", { { "warmth", 1700 }, { "tremDepth", 0.55f }, { "tremRate", 2.1f }, { "release", 900 } } } } },

        { "analog",
          "Analog",
          "Two-oscillator subtractive synthesizer",
          { { "wave1", "Wave", "Oscillators", 0, 3, 0, 0, Unit::choice, "Saw|Square|Triangle|Sine" },
            { "wave2", "Wave 2", "Oscillators", 0, 3, 0, 0, Unit::choice, "Saw|Square|Triangle|Sine" },
            { "semi2", "Pitch 2", "Oscillators", -24, 24, 0, 0, Unit::semitones },
            { "detune", "Detune", "Oscillators", 0, 60, 9, 15, Unit::cents },
            { "mix", "Mix", "Oscillators", 0, 1, 0.5f, 0, Unit::percent },
            { "sub", "Sub", "Oscillators", 0, 1, 0, 0, Unit::percent },
            { "noise", "Noise", "Oscillators", 0, 1, 0, 0, Unit::percent },
            { "unison", "Voices", "Oscillators", 1, 7, 1, 0, Unit::choice, "0|1|2|3|4|5|6|7" },
            { "spread", "Spread", "Oscillators", 0, 1, 0.5f, 0, Unit::percent },
            { "cutoff", "Cutoff", "Filter", 30, 20000, 6000, 1000, Unit::hz },
            { "reso", "Resonance", "Filter", 0, 1, 0.1f, 0, Unit::percent },
            { "envAmt", "Envelope", "Filter", -60, 60, 0, 0, Unit::semitones },
            { "keytrack", "Key track", "Filter", 0, 1, 0.3f, 0, Unit::percent },
            LOOM_FADSR ("Filter envelope", 2, 400, 0, 300),
            LOOM_ADSR ("Amp envelope", 3, 400, 0.8f, 220),
            { "lfoRate", "Rate", "Modulation", 0.05f, 20, 5, 3, Unit::hz },
            { "lfoAmt", "Amount", "Modulation", 0, 1, 0, 0, Unit::percent },
            { "lfoDest", "Target", "Modulation", 0, 2, 0, 0, Unit::choice, "Pitch|Filter|Volume" } },
          { { "Init", {} },
            { "Velvet lead",
              { { "wave1", 0 },
                { "wave2", 2 },
                { "mix", 0.45f },
                { "detune", 6 },
                { "cutoff", 2600 },
                { "envAmt", 14 },
                { "fD", 600 },
                { "a", 12 },
                { "s", 0.75f },
                { "r", 260 },
                { "lfoRate", 5.2f },
                { "lfoAmt", 0.06f } } },
            { "Warm pad",
              { { "unison", 5 },
                { "detune", 16 },
                { "spread", 0.9f },
                { "cutoff", 1400 },
                { "envAmt", 10 },
                { "fA", 900 },
                { "fD", 2500 },
                { "fS", 0.5f },
                { "a", 700 },
                { "s", 0.9f },
                { "r", 1600 } } },
            { "Pluck",
              { { "wave2", 1 },
                { "cutoff", 420 },
                { "envAmt", 46 },
                { "reso", 0.2f },
                { "fD", 210 },
                { "d", 420 },
                { "s", 0 },
                { "r", 200 } } },
            { "Glass keys",
              { { "wave1", 3 },
                { "wave2", 2 },
                { "semi2", 12 },
                { "mix", 0.3f },
                { "detune", 3 },
                { "cutoff", 7000 },
                { "d", 1600 },
                { "s", 0.15f },
                { "r", 500 } } },
            { "Super saw",
              { { "unison", 7 }, { "detune", 24 }, { "spread", 1 }, { "cutoff", 12000 }, { "s", 0.9f }, { "r", 350 } } },
            { "Whistle",
              { { "wave1", 3 },
                { "wave2", 3 },
                { "mix", 0.1f },
                { "noise", 0.05f },
                { "a", 30 },
                { "s", 1 },
                { "lfoRate", 5.6f },
                { "lfoAmt", 0.12f } } } } },

        { "wavetable",
          "Wavetable",
          "Morphing wavetable synthesizer",
          { { "table", "Table", "Wavetable", 0, 4, 0, 0, Unit::choice, "Classic|Vowel|Pulse|Harmonic|Metal" },
            { "position", "Position", "Wavetable", 0, 1, 0.3f, 0, Unit::percent },
            { "posEnv", "Env to pos", "Wavetable", -1, 1, 0, 0, Unit::percent },
            { "posLfo", "LFO to pos", "Wavetable", 0, 1, 0.1f, 0, Unit::percent },
            { "lfoRate", "LFO rate", "Wavetable", 0.02f, 20, 0.35f, 2, Unit::hz },
            { "unison", "Voices", "Unison", 1, 7, 3, 0, Unit::choice, "0|1|2|3|4|5|6|7" },
            { "detune", "Detune", "Unison", 0, 60, 12, 15, Unit::cents },
            { "spread", "Spread", "Unison", 0, 1, 0.7f, 0, Unit::percent },
            { "sub", "Sub", "Unison", 0, 1, 0.1f, 0, Unit::percent },
            { "cutoff", "Cutoff", "Filter", 30, 20000, 9000, 1000, Unit::hz },
            { "reso", "Resonance", "Filter", 0, 1, 0.05f, 0, Unit::percent },
            { "envAmt", "Envelope", "Filter", -60, 60, 0, 0, Unit::semitones },
            LOOM_FADSR ("Mod envelope", 2, 700, 0, 300),
            LOOM_ADSR ("Amp envelope", 5, 600, 0.8f, 300) },
          { { "Slow morph", {} },
            { "Choir haze",
              { { "table", 1 },
                { "position", 0.4f },
                { "posLfo", 0.3f },
                { "lfoRate", 0.18f },
                { "a", 450 },
                { "s", 0.9f },
                { "r", 1400 },
                { "cutoff", 5200 } } },
            { "Crystal bells",
              { { "table", 4 },
                { "position", 0.35f },
                { "posEnv", 0.4f },
                { "unison", 2 },
                { "fD", 900 },
                { "d", 1900 },
                { "s", 0 },
                { "r", 900 } } },
            { "Hollow pluck",
              { { "table", 2 },
                { "position", 0.7f },
                { "posEnv", -0.5f },
                { "cutoff", 900 },
                { "envAmt", 36 },
                { "fD", 240 },
                { "d", 500 },
                { "s", 0 } } },
            { "Organ drift",
              { { "table", 3 },
                { "position", 0.5f },
                { "unison", 1 },
                { "posLfo", 0.25f },
                { "a", 8 },
                { "s", 1 },
                { "r", 120 } } } } },

        { "bass",
          "Bass",
          "Monophonic bass synthesizer with glide",
          { { "shape", "Shape", "Oscillator", 0, 1, 0.2f, 0, Unit::percent },
            { "sub", "Sub", "Oscillator", 0, 1, 0.5f, 0, Unit::percent },
            { "cutoff", "Cutoff", "Filter", 30, 12000, 420, 600, Unit::hz },
            { "reso", "Resonance", "Filter", 0, 1, 0.25f, 0, Unit::percent },
            { "envAmt", "Envelope", "Filter", 0, 60, 24, 0, Unit::semitones },
            { "envDecay", "Env decay", "Filter", 20, 3000, 260, 300, Unit::ms },
            { "drive", "Drive", "Oscillator", 0, 1, 0.25f, 0, Unit::percent },
            { "glide", "Glide", "Oscillator", 0, 600, 45, 120, Unit::ms },
            LOOM_ADSR ("Amp envelope", 2, 500, 0.8f, 80) },
          { { "Round finger", { { "cutoff", 300 }, { "envAmt", 18 }, { "reso", 0.1f } } },
            { "Acid line",
              { { "shape", 0 }, { "sub", 0.1f }, { "reso", 0.75f }, { "envAmt", 40 }, { "envDecay", 190 }, { "drive", 0.5f } } },
            { "Growl", { { "shape", 0.8f }, { "drive", 0.8f }, { "cutoff", 700 }, { "envAmt", 20 } } },
            { "Pure sub", { { "shape", 0 }, { "sub", 1 }, { "cutoff", 140 }, { "envAmt", 6 }, { "drive", 0.1f } } },
            { "Plucked", { { "cutoff", 240 }, { "envAmt", 38 }, { "envDecay", 130 }, { "d", 350 }, { "s", 0 } } } } },

        { "chop",
          "Chop",
          "Slices a sample across the keys, starting at C4",
          { { "tune", "Tune", "Pitch", -24, 24, 0, 0, Unit::semitones },
            { "fine", "Fine", "Pitch", -100, 100, 0, 0, Unit::cents },
            { "mode", "Play", "Slices", 0, 2, 0, 0, Unit::choice, "Slice|Hold|Through" },
            { "reverse", "Reverse", "Slices", 0, 1, 0, 0, Unit::toggle },
            { "attack", "Attack", "Envelope", 0, 500, 0, 40, Unit::ms },
            { "release", "Release", "Envelope", 2, 3000, 30, 200, Unit::ms },
            { "cutoff", "Cutoff", "Filter", 20, 20000, 20000, 1000, Unit::hz },
            { "reso", "Resonance", "Filter", 0, 1, 0, 0, Unit::percent },
            { "spread", "Spread", "Filter", 0, 1, 0, 0, Unit::percent } },
          { { "Clean chops", {} },
            { "Held chops", { { "mode", 1 }, { "release", 90 } } },
            { "Pitched up soul", { { "tune", 4 }, { "cutoff", 9000 } } },
            { "Slowed down", { { "tune", -4 }, { "cutoff", 5200 }, { "release", 160 } } },
            { "Backwards", { { "reverse", 1 }, { "attack", 20 } } } } },

        { "piano",
          "Piano",
          "Modelled grand piano with soft and worn voices",
          { { "bright", "Brightness", "Tone", 0, 1, 0.5f, 0, Unit::percent },
            { "hammer", "Hammer", "Tone", 0, 1, 0.35f, 0, Unit::percent },
            { "felt", "Felt", "Tone", 0, 1, 0, 0, Unit::percent },
            { "detune", "Worn", "Tone", 0, 1, 0.12f, 0, Unit::percent },
            { "decay", "Decay", "Envelope", 0.2f, 3, 1, 1, Unit::none },
            { "release", "Release", "Envelope", 30, 4000, 260, 400, Unit::ms },
            { "width", "Width", "Tone", 0, 1, 0.6f, 0, Unit::percent } },
          { { "Studio grand", {} },
            { "Felt upright", { { "bright", 0.22f }, { "felt", 0.7f }, { "hammer", 0.6f }, { "detune", 0.25f }, { "width", 0.4f } } },
            { "Dusty sample", { { "bright", 0.3f }, { "detune", 0.75f }, { "decay", 0.6f }, { "hammer", 0.2f }, { "felt", 0.35f } } },
            { "Bright pop", { { "bright", 0.85f }, { "hammer", 0.45f }, { "width", 0.85f } } },
            { "Dark ballad", { { "bright", 0.16f }, { "decay", 1.5f }, { "release", 900 } } } } },

        { "fm",
          "FM",
          "Bells, mallets and digital keys",
          { { "ratio1", "Bell ratio", "Strike", 0.5f, 14, 3.5f, 4, Unit::none },
            { "index1", "Bell", "Strike", 0, 1, 0.4f, 0, Unit::percent },
            { "decay1", "Bell decay", "Strike", 20, 8000, 900, 700, Unit::ms },
            { "ratio2", "Body ratio", "Body", 0.5f, 8, 1, 2, Unit::none },
            { "index2", "Body", "Body", 0, 1, 0.25f, 0, Unit::percent },
            { "decay2", "Body decay", "Body", 20, 8000, 2000, 900, Unit::ms },
            { "mix", "Balance", "Body", 0, 1, 0.5f, 0, Unit::percent },
            { "feedback", "Edge", "Body", 0, 1, 0, 0, Unit::percent },
            { "detune", "Detune", "Body", 0, 40, 4, 12, Unit::cents },
            LOOM_ADSR ("Amp envelope", 1, 2400, 0, 500),
            { "width", "Width", "Body", 0, 1, 0.6f, 0, Unit::percent } },
          { { "Dark bell", {} },
            { "Music box",
              { { "ratio1", 7 }, { "index1", 0.18f }, { "decay1", 260 }, { "ratio2", 4 }, { "index2", 0.06f }, { "d", 1300 }, { "r", 700 } } },
            { "Marimba",
              { { "ratio1", 4 }, { "index1", 0.35f }, { "decay1", 70 }, { "index2", 0.04f }, { "d", 600 }, { "r", 300 }, { "detune", 0 } } },
            { "Digital keys",
              { { "ratio1", 14 }, { "index1", 0.14f }, { "decay1", 500 }, { "index2", 0.22f }, { "decay2", 1600 }, { "d", 3200 }, { "r", 260 } } },
            { "Ice pluck",
              { { "ratio1", 2.76f }, { "index1", 0.55f }, { "decay1", 180 }, { "index2", 0.3f }, { "decay2", 240 }, { "d", 700 }, { "width", 1 } } },
            { "Metal bass",
              { { "ratio1", 0.5f }, { "index1", 0.4f }, { "decay1", 500 }, { "index2", 0.6f }, { "decay2", 380 }, { "feedback", 0.4f },
                { "d", 1500 }, { "s", 0.3f }, { "r", 90 }, { "width", 0.1f } } },
            { "Breath flute",
              { { "ratio1", 1 }, { "index1", 0.12f }, { "decay1", 8000 }, { "index2", 0.1f }, { "decay2", 8000 }, { "a", 70 }, { "s", 0.85f },
                { "r", 220 }, { "detune", 3 }, { "width", 0.3f } } } } },

        { "pluck",
          "Guitar",
          "Plucked string model",
          { { "bright", "Brightness", "String", 0, 1, 0.55f, 0, Unit::percent },
            { "decay", "Ring", "String", 0.2f, 12, 4, 3, Unit::seconds },
            { "position", "Pick spot", "String", 0.04f, 0.5f, 0.18f, 0, Unit::percent },
            { "mute", "Palm mute", "String", 0, 1, 0, 0, Unit::percent },
            { "body", "Body", "Tone", 0, 1, 0.5f, 0, Unit::percent },
            { "drive", "Drive", "Tone", 0, 1, 0, 0, Unit::percent },
            { "release", "Release", "Tone", 10, 3000, 160, 200, Unit::ms },
            { "width", "Width", "Tone", 0, 1, 0.4f, 0, Unit::percent } },
          { { "Nylon", { { "bright", 0.36f }, { "position", 0.26f }, { "body", 0.65f }, { "decay", 3 } } },
            { "Steel", { { "bright", 0.72f }, { "position", 0.13f }, { "decay", 5.5f } } },
            { "Clean electric", { { "bright", 0.6f }, { "body", 0.12f }, { "position", 0.22f }, { "decay", 6 }, { "drive", 0.12f } } },
            { "Muted funk", { { "mute", 0.65f }, { "bright", 0.7f }, { "body", 0.2f }, { "release", 60 } } },
            { "Harp", { { "bright", 0.42f }, { "position", 0.45f }, { "body", 0.3f }, { "decay", 7 }, { "release", 1800 }, { "width", 0.9f } } },
            { "Overdriven", { { "bright", 0.7f }, { "drive", 0.75f }, { "body", 0.1f }, { "decay", 9 }, { "width", 0.2f } } } } },

        { "strings",
          "Strings",
          "Bowed ensemble, tape strings and choir",
          { { "tone", "Brightness", "Section", 0, 1, 0.5f, 0, Unit::percent },
            { "ensemble", "Ensemble", "Section", 0, 1, 0.6f, 0, Unit::percent },
            { "octave", "Octave", "Section", 0, 1, 0.15f, 0, Unit::percent },
            { "formant", "Voices", "Section", 0, 1, 0, 0, Unit::percent },
            { "air", "Bow", "Section", 0, 1, 0.2f, 0, Unit::percent },
            { "vibrato", "Vibrato", "Section", 0, 1, 0.35f, 0, Unit::percent },
            { "a", "Attack", "Envelope", 2, 3000, 130, 250, Unit::ms },
            { "r", "Release", "Envelope", 20, 5000, 450, 500, Unit::ms },
            { "width", "Width", "Section", 0, 1, 0.8f, 0, Unit::percent } },
          { { "Soul section", {} },
            { "Slow cinema", { { "tone", 0.32f }, { "a", 900 }, { "r", 1800 }, { "octave", 0.35f } } },
            { "Short bows", { { "a", 12 }, { "r", 130 }, { "air", 0.5f }, { "tone", 0.62f }, { "vibrato", 0 } } },
            { "Tape strings", { { "tone", 0.26f }, { "ensemble", 0.35f }, { "vibrato", 0.6f }, { "a", 60 }, { "width", 0.35f } } },
            { "Choir", { { "formant", 0.9f }, { "tone", 0.45f }, { "a", 260 }, { "r", 900 }, { "octave", 0 }, { "air", 0.35f } } },
            { "High silk", { { "octave", 0.8f }, { "tone", 0.6f }, { "a", 300 }, { "r", 900 } } } } },

        { "brass",
          "Brass",
          "Horn section with swells and stabs",
          { { "blare", "Blare", "Tone", 0, 1, 0.5f, 0, Unit::percent },
            { "mute", "Mute", "Tone", 0, 1, 0, 0, Unit::percent },
            { "section", "Section", "Tone", 0, 1, 0.5f, 0, Unit::percent },
            { "scoop", "Scoop", "Playing", 0, 1, 0.25f, 0, Unit::percent },
            { "vibrato", "Vibrato", "Playing", 0, 1, 0.2f, 0, Unit::percent },
            { "attack", "Attack", "Playing", 5, 1500, 45, 120, Unit::ms },
            { "sustain", "Sustain", "Playing", 0, 1, 0.75f, 0, Unit::percent },
            { "release", "Release", "Playing", 20, 2000, 140, 200, Unit::ms },
            { "width", "Width", "Tone", 0, 1, 0.6f, 0, Unit::percent } },
          { { "Soul horns", {} },
            { "Horn stab", { { "attack", 12 }, { "sustain", 0.25f }, { "blare", 0.75f }, { "release", 90 } } },
            { "Soft flugel", { { "blare", 0.15f }, { "section", 0 }, { "attack", 70 }, { "vibrato", 0.4f }, { "width", 0.2f } } },
            { "Muted trumpet", { { "mute", 0.85f }, { "section", 0 }, { "blare", 0.6f }, { "vibrato", 0.35f }, { "width", 0.2f } } },
            { "Slow swell", { { "attack", 800 }, { "blare", 0.6f }, { "release", 700 }, { "scoop", 0 } } } } },

        { "organ",
          "Organ",
          "Drawbar organ with a rotating speaker",
          { { "sub", "16'", "Drawbars", 0, 1, 0.8f, 0, Unit::percent },
            { "fund", "8'", "Drawbars", 0, 1, 1, 0, Unit::percent },
            { "third", "5 1/3'", "Drawbars", 0, 1, 0.7f, 0, Unit::percent },
            { "octave", "4'", "Drawbars", 0, 1, 0.3f, 0, Unit::percent },
            { "quint", "2 2/3'", "Drawbars", 0, 1, 0.1f, 0, Unit::percent },
            { "high", "2' and up", "Drawbars", 0, 1, 0.1f, 0, Unit::percent },
            { "perc", "Percussion", "Keys", 0, 1, 0.35f, 0, Unit::percent },
            { "click", "Key click", "Keys", 0, 1, 0.25f, 0, Unit::percent },
            { "release", "Release", "Keys", 5, 1500, 35, 120, Unit::ms },
            { "speed", "Rotor", "Speaker", 0, 1, 0, 0, Unit::choice, "Slow|Fast" },
            { "depth", "Depth", "Speaker", 0, 1, 0.55f, 0, Unit::percent },
            { "drive", "Drive", "Speaker", 0, 1, 0.25f, 0, Unit::percent } },
          { { "Jazz club", {} },
            { "Gospel full",
              { { "octave", 0.8f }, { "quint", 0.6f }, { "high", 0.8f }, { "speed", 1 }, { "drive", 0.45f }, { "perc", 0 } } },
            { "Warm bed", { { "sub", 0.6f }, { "third", 0.25f }, { "octave", 0.1f }, { "quint", 0 }, { "high", 0 }, { "perc", 0 }, { "click", 0 },
                { "release", 300 }, { "drive", 0.1f } } },
            { "House stab", { { "sub", 0 }, { "third", 0 }, { "octave", 0.5f }, { "quint", 0.7f }, { "high", 0.2f }, { "perc", 0.8f }, { "depth", 0.2f } } },
            { "Chapel", { { "sub", 1 }, { "third", 0.1f }, { "octave", 0.8f }, { "quint", 0.2f }, { "high", 0.7f }, { "perc", 0 }, { "click", 0 },
                { "depth", 0.1f }, { "drive", 0 }, { "release", 420 } } } } }
    };
    return defs[(size_t) t];
}

const DeviceDef& def (EffectType t)
{
    if (t == EffectType::plugin)
    {
        static const DeviceDef hosted { "plugin", "Plugin", "", {}, {} };
        return hosted;
    }
    static const std::vector<DeviceDef> defs {
        { "eq",
          "EQ",
          "Seven-band parametric equalizer",
          { { "hp", "Low cut", "Low cut", 20, 2000, 20, 150, Unit::hz },
            { "lsF", "Freq", "Low shelf", 30, 1000, 110, 160, Unit::hz },
            { "lsG", "Gain", "Low shelf", -18, 18, 0, 0, Unit::db },
            { "p1F", "Freq", "Low mid", 40, 16000, 300, 900, Unit::hz },
            { "p1G", "Gain", "Low mid", -18, 18, 0, 0, Unit::db },
            { "p1Q", "Q", "Low mid", 0.2f, 12, 0.9f, 1.5f, Unit::none },
            { "p2F", "Freq", "Mid", 40, 16000, 1200, 900, Unit::hz },
            { "p2G", "Gain", "Mid", -18, 18, 0, 0, Unit::db },
            { "p2Q", "Q", "Mid", 0.2f, 12, 0.9f, 1.5f, Unit::none },
            { "p3F", "Freq", "High mid", 40, 16000, 4000, 900, Unit::hz },
            { "p3G", "Gain", "High mid", -18, 18, 0, 0, Unit::db },
            { "p3Q", "Q", "High mid", 0.2f, 12, 0.9f, 1.5f, Unit::none },
            { "hsF", "Freq", "High shelf", 1000, 18000, 9000, 6000, Unit::hz },
            { "hsG", "Gain", "High shelf", -18, 18, 0, 0, Unit::db },
            { "lp", "High cut", "High cut", 500, 20000, 20000, 6000, Unit::hz } },
          { { "Flat", {} },
            { "Clear low end", { { "hp", 120 } } },
            { "Vocal presence", { { "hp", 90 }, { "p1G", -2.5f }, { "p3G", 2.5f }, { "hsG", 2 } } },
            { "Lo-fi band", { { "hp", 260 }, { "lp", 4200 }, { "p2G", 3 } } } } },
        { "comp",
          "Compressor",
          "Smooth stereo-linked compressor",
          { { "threshold", "Threshold", "", -60, 0, -18, 0, Unit::db },
            { "ratio", "Ratio", "", 1, 20, 3, 4, Unit::ratio },
            { "attack", "Attack", "", 0.1f, 200, 12, 15, Unit::ms },
            { "release", "Release", "", 10, 2000, 120, 200, Unit::ms },
            { "knee", "Knee", "", 0, 24, 6, 0, Unit::db },
            { "makeup", "Makeup", "", 0, 24, 0, 0, Unit::db },
            { "mix", "Mix", "", 0, 1, 1, 0, Unit::percent } },
          { { "Gentle", {} },
            { "Drum punch", { { "threshold", -20 }, { "ratio", 4 }, { "attack", 28 }, { "release", 90 }, { "makeup", 3 } } },
            { "Parallel crush",
              { { "threshold", -36 }, { "ratio", 12 }, { "attack", 2 }, { "release", 70 }, { "makeup", 12 }, { "mix", 0.35f } } },
            { "Bus glue",
              { { "threshold", -14 },
                { "ratio", 2 },
                { "attack", 30 },
                { "release", 200 },
                { "knee", 10 },
                { "makeup", 1 } } } } },
        { "sat",
          "Saturator",
          "Harmonic warmth, clipping and grit",
          { { "mode", "Mode", "", 0, 2, 0, 0, Unit::choice, "Warm|Soft clip|Hard clip" },
            { "drive", "Drive", "", 0, 36, 6, 0, Unit::db },
            { "tone", "Tone", "", 500, 20000, 20000, 6000, Unit::hz },
            { "output", "Output", "", -24, 12, 0, 0, Unit::db },
            { "mix", "Mix", "", 0, 1, 1, 0, Unit::percent } },
          { { "Warm", {} },
            { "Drum clipper", { { "mode", 1 }, { "drive", 5 } } },
            { "Heavy grit", { { "drive", 20 }, { "tone", 7000 }, { "output", -4 } } } } },
        { "chorus",
          "Chorus",
          "Wide stereo chorus",
          { { "rate", "Rate", "", 0.05f, 6, 0.6f, 1, Unit::hz },
            { "depth", "Depth", "", 0, 1, 0.5f, 0, Unit::percent },
            { "mix", "Mix", "", 0, 1, 0.4f, 0, Unit::percent } },
          { { "Classic", {} }, { "Slow wide", { { "rate", 0.2f }, { "depth", 0.8f }, { "mix", 0.5f } } } } },
        { "delay",
          "Delay",
          "Tempo-synced stereo delay",
          { { "time", "Time", "", 0, 7, 3, 0, Unit::choice, "1/16|1/8T|1/8|1/8D|1/4|1/4D|1/2|1/1" },
            { "feedback", "Feedback", "", 0, 0.95f, 0.38f, 0, Unit::percent },
            { "pingpong", "Ping-pong", "", 0, 1, 1, 0, Unit::toggle },
            { "lowcut", "Low cut", "", 20, 2000, 220, 200, Unit::hz },
            { "highcut", "High cut", "", 500, 20000, 5200, 4000, Unit::hz },
            { "mix", "Mix", "", 0, 1, 0.25f, 0, Unit::percent } },
          { { "Dotted eighth", {} },
            { "Quarter echo", { { "time", 4 }, { "pingpong", 0 } } },
            { "Return (100% wet)", { { "mix", 1 } } } } },
        { "reverb",
          "Reverb",
          "Dense algorithmic reverb",
          { { "size", "Size", "", 0, 1, 0.55f, 0, Unit::percent },
            { "decay", "Decay", "", 0.2f, 12, 2.2f, 2.5f, Unit::seconds },
            { "predelay", "Pre-delay", "", 0, 150, 14, 30, Unit::ms },
            { "damping", "Damping", "", 800, 18000, 5500, 5000, Unit::hz },
            { "lowcut", "Low cut", "", 20, 1000, 180, 200, Unit::hz },
            { "width", "Width", "", 0, 1, 1, 0, Unit::percent },
            { "mix", "Mix", "", 0, 1, 0.22f, 0, Unit::percent } },
          { { "Room", { { "size", 0.25f }, { "decay", 0.7f }, { "predelay", 4 } } },
            { "Plate", { { "size", 0.45f }, { "decay", 1.8f }, { "damping", 9000 } } },
            { "Hall", { { "size", 0.8f }, { "decay", 3.4f }, { "predelay", 28 } } },
            { "Return (100% wet)", { { "mix", 1 } } } } },
        { "limiter",
          "Limiter",
          "Look-ahead peak limiter",
          { { "gain", "Gain", "", 0, 24, 0, 0, Unit::db },
            { "ceiling", "Ceiling", "", -12, 0, -1, 0, Unit::db },
            { "release", "Release", "", 5, 1000, 90, 120, Unit::ms } },
          { { "Safe ceiling", {} }, { "Loud", { { "gain", 6 }, { "release", 60 } } } } },
        { "bend",
          "Time Bend",
          "Half-time, stutter and reverse, locked to the beat",
          { { "mode", "Mode", "", 0, 2, 0, 0, Unit::choice, "Half-time|Stutter|Reverse" },
            { "length", "Window", "", 0, 3, 2, 0, Unit::choice, "1/2|1 bar|2 bars|4 bars" },
            { "slice", "Slice", "", 0, 4, 2, 0, Unit::choice, "1/32|1/16|1/8|1/8D|1/4" },
            { "mix", "Mix", "", 0, 1, 1, 0, Unit::percent } },
          { { "Half-time", {} },
            { "Half-time blend", { { "mix", 0.5f } } },
            { "Stutter 1/8", { { "mode", 1 }, { "length", 0 } } },
            { "Stutter 1/16", { { "mode", 1 }, { "length", 0 }, { "slice", 1 } } },
            { "Reverse bars", { { "mode", 2 }, { "length", 1 } } } } },
        { "pump",
          "Pump",
          "Rhythmic ducking, like a sidechain on every beat",
          { { "rate", "Rate", "", 0, 3, 1, 0, Unit::choice, "1/8|1/4|1/2|1 bar" },
            { "depth", "Depth", "", 0, 1, 0.7f, 0, Unit::percent },
            { "shape", "Shape", "", 0, 1, 0.5f, 0, Unit::percent },
            { "hold", "Hold", "", 0, 0.5f, 0.05f, 0, Unit::percent } },
          { { "Quarter pump", {} },
            { "Gentle", { { "depth", 0.4f } } },
            { "Hard house", { { "depth", 1 }, { "shape", 0.65f }, { "hold", 0.1f } } } } }
    };
    return defs[(size_t) t];
}
}
