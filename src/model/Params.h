#pragma once
#include <juce_core/juce_core.h>
#include <vector>

// Declarative parameter tables for every stock instrument and effect. The DSP reads
// values by index, the project file stores them by id, and the UI lays itself out from
// the section names, so a new parameter only has to be declared once.
namespace loom
{
using juce::String;
using juce::StringArray;

enum class Unit
{
    none,
    percent,
    db,
    hz,
    ms,
    seconds,
    semitones,
    cents,
    ratio,
    choice,
    toggle
};

struct ParamDef
{
    const char* id;
    const char* name;
    const char* section;
    float min, max, def;
    float mid; // value shown at the centre of the knob (0 = linear)
    Unit unit;
    const char* choices = ""; // "A|B|C" for Unit::choice

    float toNorm (float value) const;
    float fromNorm (float norm) const;
    String format (float value) const;
    float parse (const String&) const;

    float clamp (float v) const { return juce::jlimit (min, max, v); }

    StringArray choiceList() const { return StringArray::fromTokens (choices, "|", ""); }
};

struct Preset
{
    const char* name;
    std::vector<std::pair<const char*, float>> values;
};

struct DeviceDef
{
    const char* id;
    const char* name;
    const char* blurb;
    std::vector<ParamDef> params;
    std::vector<Preset> presets;

    int indexOf (const String& paramId) const;
    std::vector<float> defaults() const;
    std::vector<float> presetValues (int presetIndex) const;
};

enum class InstrumentType
{
    sampler,
    bass808,
    epiano,
    analog,
    wavetable,
    bass,
    chop,
    piano,
    fm,
    pluck,
    strings,
    brass,
    organ,
    count,
    plugin // hosted VST3, described by Channel::plugin instead of a parameter table
};
enum class EffectType
{
    eq,
    compressor,
    saturator,
    chorus,
    delay,
    reverb,
    limiter,
    bend,
    pump,
    count,
    plugin
};

const DeviceDef& def (InstrumentType);
const DeviceDef& def (EffectType);

// Fader scale shared by the mixer, the meters and volume automation. 0..1 against decibels.
float positionToDb (float pos);
float dbToPosition (float db);

// Parameter indices. The order must match the tables in Params.cpp (checked by the tests).
namespace SamplerP
{
enum
{
    tune,
    fine,
    start,
    end,
    reverse,
    loop,
    mode,
    attack,
    decay,
    sustain,
    release,
    cutoff,
    reso,
    count
};
}

namespace Bass808P
{
enum
{
    decay,
    release,
    glide,
    pitchAmt,
    pitchTime,
    click,
    harmonics,
    drive,
    tone,
    count
};
}

namespace EPianoP
{
enum
{
    bell,
    bark,
    body,
    decay,
    release,
    warmth,
    tremRate,
    tremDepth,
    width,
    count
};
}

namespace AnalogP
{
enum
{
    wave1,
    wave2,
    semi2,
    detune,
    mix,
    sub,
    noise,
    unison,
    spread,
    cutoff,
    reso,
    envAmt,
    keytrack,
    fA,
    fD,
    fS,
    fR,
    a,
    d,
    s,
    r,
    lfoRate,
    lfoAmt,
    lfoDest,
    count
};
}

namespace WaveP
{
enum
{
    table,
    position,
    posEnv,
    posLfo,
    lfoRate,
    unison,
    detune,
    spread,
    sub,
    cutoff,
    reso,
    envAmt,
    fA,
    fD,
    fS,
    fR,
    a,
    d,
    s,
    r,
    count
};
}

namespace BassP
{
enum
{
    shape,
    sub,
    cutoff,
    reso,
    envAmt,
    envDecay,
    drive,
    glide,
    a,
    d,
    s,
    r,
    count
};
}

namespace ChopP
{
enum
{
    tune,
    fine,
    mode,
    reverse,
    attack,
    release,
    cutoff,
    reso,
    spread,
    count
};
}

namespace PianoP
{
enum
{
    bright,
    hammer,
    felt,
    detune,
    decay,
    release,
    width,
    count
};
}

namespace FmP
{
enum
{
    ratio1,
    index1,
    decay1,
    ratio2,
    index2,
    decay2,
    mix,
    feedback,
    detune,
    a,
    d,
    s,
    r,
    width,
    count
};
}

namespace PluckP
{
enum
{
    bright,
    decay,
    position,
    mute,
    body,
    drive,
    release,
    width,
    count
};
}

namespace StringsP
{
enum
{
    tone,
    ensemble,
    octave,
    formant,
    air,
    vibrato,
    a,
    r,
    width,
    count
};
}

namespace BrassP
{
enum
{
    blare,
    mute,
    section,
    scoop,
    vibrato,
    attack,
    sustain,
    release,
    width,
    count
};
}

namespace OrganP
{
enum
{
    sub,
    fund,
    third,
    octave,
    quint,
    high,
    perc,
    click,
    release,
    speed,
    depth,
    drive,
    count
};
}

namespace EqP
{
enum
{
    hp,
    lsF,
    lsG,
    p1F,
    p1G,
    p1Q,
    p2F,
    p2G,
    p2Q,
    p3F,
    p3G,
    p3Q,
    hsF,
    hsG,
    lp,
    count
};
}

namespace CompP
{
enum
{
    threshold,
    ratio,
    attack,
    release,
    knee,
    makeup,
    mix,
    count
};
}

namespace SatP
{
enum
{
    mode,
    drive,
    tone,
    output,
    mix,
    count
};
}

namespace ChorusP
{
enum
{
    rate,
    depth,
    mix,
    count
};
}

namespace DelayP
{
enum
{
    time,
    feedback,
    pingpong,
    lowcut,
    highcut,
    mix,
    count
};
}

namespace ReverbP
{
enum
{
    size,
    decay,
    predelay,
    damping,
    lowcut,
    width,
    mix,
    count
};
}

namespace BendP
{
enum
{
    mode,
    length,
    slice,
    mix,
    count
};
}

namespace PumpP
{
enum
{
    rate,
    depth,
    shape,
    hold,
    count
};
}

namespace LimiterP
{
enum
{
    gain,
    ceiling,
    release,
    count
};
}
}
