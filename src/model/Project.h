#pragma once
#include "Params.h"
#include <functional>
#include <memory>
#include <optional>

namespace loom
{
constexpr int ppq = 960;           // ticks per quarter note
constexpr int stepTicks = ppq / 4; // one sequencer step = 1/16
constexpr int projectFormatVersion = 3;

// Copy-on-write holder, so undo snapshots share every pattern that did not change.
template <typename T>
class Cow
{
public:
    Cow() : p (std::make_shared<T>()) {}

    explicit Cow (T v) : p (std::make_shared<T> (std::move (v))) {}

    const T& operator*() const { return *p; }

    const T* operator->() const { return p.get(); }

    T& write()
    {
        if (p.use_count() > 1)
            p = std::make_shared<T> (*p);
        return *p;
    }

private:
    std::shared_ptr<T> p;
};

// A sequencer step and a piano-roll note are the same object; the step grid is only a
// different view of the notes, so switching between the two never loses information.
struct Note
{
    int id = 0;
    int start = 0, length = stepTicks; // ticks
    int pitch = 60;
    float velocity = 0.8f, pan = 0.0f, probability = 1.0f;
    int repeats = 1;    // ratchet count
    int nudge = 0;      // microtiming, ticks
    bool slide = false; // glides sounding voices to this pitch

    int end() const { return start + length; }

    bool operator== (const Note&) const = default;
};

struct Part
{
    int channelId = 0;
    int length = 0; // ticks, 0 = follow pattern length
    std::vector<Note> notes;
    bool operator== (const Part&) const = default;
};

struct Pattern
{
    int id = 0;
    String name;
    int colour = 0;
    int length = ppq * 4;
    float swing = 0.0f;
    std::vector<Part> parts;

    const Part* part (int channelId) const;
    Part& partFor (int channelId);
    int partLength (int channelId) const;
    bool operator== (const Pattern&) const = default;
};

// A hosted plugin. The state is what the plugin itself last reported, base64 encoded.
struct PluginSlot
{
    String id;   // juce::PluginDescription as XML, empty for stock devices
    String name; // shown while the plugin is missing
    String state;
    bool operator== (const PluginSlot&) const = default;
};

struct Channel
{
    int id = 0;
    String name;
    int colour = 0;
    InstrumentType type = InstrumentType::sampler;
    std::vector<float> params;
    String sample; // "factory:Kicks/Kick Oak.wav" or an absolute path
    int root = 60;
    int trackId = 0; // mixer track
    float gain = 0.8f, pan = 0.0f;
    bool mute = false, solo = false;
    int choke = 0; // 0 = none
    float humanTime = 0.0f, humanVel = 0.0f;
    std::vector<float> slices; // Chop: start of each slice, 0..1, sorted, first is 0
    float beats = 0;           // Chop: musical length of the sample in quarter notes, 0 = unknown
    PluginSlot plugin;         // InstrumentType::plugin
    bool operator== (const Channel&) const = default;
};

inline bool usesSample (InstrumentType t)
{
    return t == InstrumentType::sampler || t == InstrumentType::chop;
}

struct Effect
{
    int id = 0;
    EffectType type = EffectType::eq;
    std::vector<float> params;
    bool on = true;
    int sidechain = 0; // mixer track whose signal drives a compressor or a plugin's side input, 0 = none
    PluginSlot plugin; // EffectType::plugin
    bool operator== (const Effect&) const = default;
};

struct Send
{
    int busId = 0;
    float level = 0.0f;
    bool operator== (const Send&) const = default;
};

struct MixTrack
{
    enum Kind
    {
        track,
        bus,
        master
    };

    int id = 0;
    String name;
    int colour = 0;
    Kind kind = track;
    float gainDb = 0.0f, pan = 0.0f;
    bool mute = false, solo = false;
    std::vector<Effect> effects;
    std::vector<Send> sends;
    int output = 0; // bus id, 0 = master
    bool operator== (const MixTrack&) const = default;
};

struct Clip
{
    int id = 0, laneId = 0;
    int start = 0, length = ppq * 4, offset = 0;
    int patternId = 0; // 0 = audio clip
    String sample, name;
    float gainDb = 0.0f;
    int fadeIn = 0, fadeOut = 0;
    bool mute = false;
    float sourceBpm = 0; // 0 = plays at its own speed, otherwise it follows the project tempo
    float pitch = 0;     // semitones, without changing the length

    bool isAudio() const { return patternId == 0; }

    double stretchFor (double projectBpm) const { return sourceBpm > 0 ? sourceBpm / projectBpm : 1.0; }

    bool isStretched (double projectBpm) const
    {
        return std::abs (pitch) > 0.001f || std::abs (stretchFor (projectBpm) - 1.0) > 1.0e-4;
    }

    int end() const { return start + length; }

    bool operator== (const Clip&) const = default;
};

// Anything a knob can point at, so automation, menus and the engine agree on what moves.
struct ParamRef
{
    enum Kind
    {
        none,
        trackGain,
        trackPan,
        channelGain,
        channelPan,
        channelParam,
        effectParam
    };

    Kind kind = none;
    int owner = 0; // track, channel or effect id
    int index = 0; // parameter index for the last two kinds

    bool operator== (const ParamRef&) const = default;
};

struct AutoPoint
{
    int tick = 0;
    float value = 0; // 0..1 along the control's travel
    float curve = 0; // -1..1, bend of the segment that starts here
    bool operator== (const AutoPoint&) const = default;
};

struct Lane
{
    int id = 0;
    String name;
    int colour = 0, height = 64;
    bool mute = false;
    int trackId = 0; // mixer track used by audio clips
    ParamRef target; // set on automation lanes, which hold points instead of clips
    std::vector<AutoPoint> points; // sorted by tick

    bool isAutomation() const { return target.kind != ParamRef::none; }

    bool operator== (const Lane&) const = default;
};

struct Marker
{
    int id = 0, tick = 0;
    String name;
    bool operator== (const Marker&) const = default;
};

struct Project
{
    String name = "Untitled";
    double bpm = 120.0;
    int sigNum = 4, sigDen = 4;
    int keyRoot = 0, scale = 0;
    std::vector<Cow<Pattern>> patterns;
    std::vector<Channel> channels;
    std::vector<MixTrack> tracks; // tracks[0] is always the master
    std::vector<Lane> lanes;
    std::vector<Clip> clips;
    std::vector<Marker> markers;
    int loopStart = 0, loopEnd = 0; // song loop, active when loopEnd > loopStart
    int nextId = 1;
    uint32_t epoch = nextEpoch(); // tells apart the plugins of two projects that use the same ids; not saved

    static uint32_t nextEpoch();

    int newId() { return nextId++; }

    int barTicks() const { return ppq * 4 * sigNum / sigDen; }

    int songEnd() const;

    const Pattern* pattern (int id) const;
    Pattern* pattern (int id);
    const Channel* channel (int id) const;
    Channel* channel (int id);
    const MixTrack* track (int id) const;
    MixTrack* track (int id);
    const Lane* lane (int id) const;
    Lane* lane (int id);
    const Clip* clip (int id) const;
    Clip* clip (int id);
    Effect* effect (int id);
    const Effect* effect (int id) const;
    int trackOfEffect (int effectId) const;
    const Lane* automation (const ParamRef&) const;
    bool exists (const ParamRef&) const;
    const ParamDef& paramDef (const ParamRef&) const; // plain 0..1 for plugin parameters
    float value (const ParamRef&) const;
    float fromNorm (const ParamRef&, float) const;  // automation 0..1 to the control's own value
    float toNorm (const ParamRef&, float) const;
    String describe (const ParamRef&) const; // "Bass  Cutoff"
    void dropDeadAutomation();               // removes lanes whose target is gone
    void eachPlugin (const std::function<void (int id, PluginSlot&)>&);

    // Building blocks shared by the UI, the demo project and the tests.
    int addPattern (const String& name, int lengthTicks);
    int addMixTrack (const String& name, MixTrack::Kind, int colour);
    int addChannel (const String& name, InstrumentType, int preset = 0, const String& sample = {});
    int addLane (const String& name = {});
    void removeChannel (int id);
    void removePattern (int id);
    void removeTrack (int id);
    void removeLane (int id);
    bool wouldCycle (int fromTrack, int toTrack) const; // follows outputs, sends and sidechains

    static Project createDefault();

    juce::var toVar() const;
    static std::optional<Project> fromVar (const juce::var&, String& error);
};

struct Scale
{
    const char* name;
    std::vector<int> degrees;
};

const std::vector<Scale>& scales();
bool inScale (int pitch, int root, int scale);
int snapToScale (int pitch, int root, int scale);
String pitchName (int pitch);
StringArray keyNames();

// Value of an automation lane at a tick, 0..1. Holds the first and last point outside their range.
float automationAt (const std::vector<AutoPoint>&, double tick);

// Applies repeats to a note. Used by the engine and by previews.
template <typename Fn>
void forEachHit (const Note& n, Fn&& fn)
{
    const int r = juce::jmax (1, n.repeats);
    for (int i = 0; i < r; ++i)
        fn (n.start + n.nudge + (double) n.length * i / r, (double) n.length / r,
            r == 1 ? n.velocity : n.velocity * (0.72f + 0.28f * (float) (i + 1) / (float) r));
}
}
