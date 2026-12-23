#include "FlpImport.h"
#include "../host/PluginHost.h"
#include "MidiIO.h"
#include <map>

// The format is a list of events: ids below 64 carry a byte, below 128 a word, below 192 a double word, and the rest a
// length and data. The meaning of the ids was worked out by the community, mainly the PyFLP and FLPEdit projects.
namespace loom
{
namespace
{
enum Id
{
    chEnabled = 0,
    timeSigNum = 17,
    timeSigBeat = 18,
    chType = 21,
    chRoute = 22,
    newChannel = 64,
    newPattern = 65,
    oldTempo = 66,
    insertIndex = 98, // slot index, ends each effect slot
    layerChild = 94,
    newArrangement = 99,
    cutGroup = 132,
    rootNote = 135,
    tempo = 156,
    patternLength = 164,
    patternName = 193,
    projectTitle = 194,
    samplePath = 196,
    flVersion = 199,
    pluginInternal = 201,
    pluginName = 203,
    insertName = 204,
    pluginData = 213,
    chLevels = 219,
    patternNotes = 224,
    mixerParams = 225,
    playlist = 233,
    insertFlags = 236,
    trackData = 238,
    trackName = 239
};

struct Reader
{
    const uint8_t* p;
    size_t n;

    template <typename T>
    T at (size_t i) const
    {
        T v {};
        if (i + sizeof (T) <= n)
            std::memcpy (&v, p + i, sizeof (T));
        return v;
    }
};

struct FlChannel
{
    int type = 0, route = 0, root = 60, cut = 0;
    bool on = true;
    float pan = 0, volume = 10000.0f / 12800;
    String name, internal, sample, plugin;
    std::vector<int> children; // of a layer
};

struct FlPattern
{
    String name;
    int length = 0;
    juce::MemoryBlock notes;
};

struct FlInsert
{
    String name;
    float gainDb = 0, pan = 0;
};

// Folders that FL keeps behind its own variables.
juce::File findSample (const String& ref, const juce::File& project)
{
    auto path = ref.replaceCharacter ('\\', '/');
    if (path.startsWithIgnoreCase ("%FLStudioFactoryData%"))
    {
        const auto rest = path.fromFirstOccurrenceOf ("%/", false, false);
        for (auto* root : { "C:/Program Files/Image-Line", "C:/Program Files (x86)/Image-Line" })
            if (juce::File::isAbsolutePath (root))
                for (auto& d : juce::File (root).findChildFiles (juce::File::findDirectories, false, "FL Studio*"))
                    if (auto f = d.getChildFile (rest); f.existsAsFile())
                        return f;
    }
    else if (path.startsWithIgnoreCase ("%FLStudioUserData%"))
    {
        if (auto f = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                         .getChildFile ("Image-Line/FL Studio")
                         .getChildFile (path.fromFirstOccurrenceOf ("%/", false, false));
            f.existsAsFile())
            return f;
    }
    else if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile())
        return juce::File (path);
    // Projects are often moved together with their samples.
    const auto name = path.fromLastOccurrenceOf ("/", false, false);
    for (auto& f : project.getParentDirectory().findChildFiles (juce::File::findFiles, true, "*" + name))
        if (f.getFileName().equalsIgnoreCase (name))
            return f;
    return {};
}
}

FlpImport importFlp (const juce::File& file, const juce::Array<juce::PluginDescription>& installed)
{
    FlpImport out;
    juce::MemoryBlock data;
    auto fail = [&] (const String& why)
    {
        out.status = juce::Result::fail (why);
        return out;
    };
    if (! file.loadFileAsData (data) || data.getSize() < 22)
        return fail (file.getFileName() + " could not be read.");
    const Reader r { static_cast<const uint8_t*> (data.getData()), data.getSize() };
    if (std::memcmp (r.p, "FLhd", 4) != 0 || std::memcmp (r.p + 14, "FLdt", 4) != 0)
        return fail (file.getFileName() + " is not an FL Studio project, or it is damaged.");
    const int res = r.at<uint16_t> (12);
    if (r.at<uint16_t> (8) != 0 || res < 24 || res > 960)
        return fail (file.getFileName() + " is not a full FL Studio project.");
    const double scale = (double) ppq / res;

    std::map<int, FlChannel> channels;
    std::map<int, FlPattern> patterns;
    std::map<int, FlInsert> inserts;
    std::vector<String> tracks;
    juce::MemoryBlock song;
    String title;
    double bpm = 0;
    int num = 4, den = 4, ch = -1, pat = -1, insert = 0, arrangement = -1, slotEffects = 0;
    bool wide = true, inChannels = false;
    auto text = [&] (const uint8_t* p, size_t n)
    {
        String s;
        if (wide)
            for (size_t i = 0; i + 1 < n; i += 2)
            {
                const auto c = (juce::juce_wchar) (p[i] | (p[i + 1] << 8));
                if (c == 0)
                    break;
                s << String::charToString (c);
            }
        else
            for (size_t i = 0; i < n && p[i] != 0; ++i)
                s << String::charToString ((juce::juce_wchar) p[i]);
        return s;
    };

    for (size_t i = 22; i < r.n;)
    {
        const int id = r.p[i++];
        uint32_t v = 0;
        const uint8_t* d = nullptr;
        size_t n = 0;
        if (id < 64)
        {
            v = r.at<uint8_t> (i);
            i += 1;
        }
        else if (id < 128)
        {
            v = r.at<uint16_t> (i);
            i += 2;
        }
        else if (id < 192)
        {
            v = r.at<uint32_t> (i);
            i += 4;
        }
        else
        {
            for (int shift = 0; i < r.n && shift < 35; shift += 7)
            {
                const auto b = r.p[i++];
                n |= (size_t) (b & 127) << shift;
                if (b < 128)
                    break;
            }
            if (i + n > r.n)
                return fail (file.getFileName() + " ends in the middle. It may not have been saved completely.");
            d = r.p + i;
            i += n;
        }
        auto* c = inChannels && ch >= 0 ? &channels[ch] : nullptr;
        switch (id)
        {
        case flVersion:
        {
            wide = false;
            out.version = text (d, n);
            const auto part = StringArray::fromTokens (out.version, ".", "");
            wide = part[0].getIntValue() > 11 || (part[0].getIntValue() == 11 && part[1].getIntValue() >= 5);
            break;
        }
        case tempo:
            bpm = v / 1000.0;
            break;
        case oldTempo:
            if (bpm == 0)
                bpm = v;
            break;
        case projectTitle:
            title = text (d, n);
            break;
        case timeSigNum:
            num = (int) v;
            break;
        case timeSigBeat:
            den = (int) v;
            break;
        case newChannel:
            ch = (int) v;
            inChannels = true;
            channels[ch];
            break;
        case chType:
            if (c)
                c->type = (int) v;
            break;
        case chEnabled:
            if (c)
                c->on = v != 0;
            break;
        case chRoute:
            if (c)
                c->route = (int) (int8_t) v;
            break;
        case rootNote:
            if (c)
                c->root = juce::jlimit (0, 127, (int) v);
            break;
        case cutGroup:
            if (c)
                c->cut = (int) (v & 0xffff);
            break;
        case samplePath:
            if (c)
                c->sample = text (d, n);
            break;
        case pluginInternal:
            if (c)
                c->internal = text (d, n);
            break;
        case pluginName:
            if (c)
                c->name = text (d, n);
            else if (n > 2)
                ++slotEffects;
            break;
        case layerChild:
            if (c)
                c->children.push_back ((int) v);
            break;
        case chLevels:
            if (c && n >= 8)
            {
                const Reader q { d, n };
                c->pan = juce::jlimit (-1.0f, 1.0f, (float) q.at<int32_t> (0) / 6400.0f - 1.0f);
                c->volume = juce::jlimit (0.0f, 1.0f, (float) q.at<uint32_t> (4) / 12800.0f);
            }
            break;
        case pluginData:
            if (c && c->internal == "Fruity Wrapper")
            {
                // A list of records after a version number: id, 64-bit size, data. 54 is the plugin's name.
                const Reader q { d, n };
                for (size_t k = 4; k + 12 <= n;)
                {
                    const auto rid = q.at<uint32_t> (k);
                    const auto size = (size_t) q.at<uint64_t> (k + 4);
                    k += 12;
                    if (size > n - k)
                        break;
                    if (rid == 54)
                        c->plugin = String::fromUTF8 (reinterpret_cast<const char*> (d + k), (int) size).trimCharactersAtEnd (String::charToString (0));
                    k += size;
                }
            }
            break;
        case newPattern:
            pat = (int) v;
            patterns[pat];
            break;
        case patternName:
            if (pat >= 0)
                patterns[pat].name = text (d, n);
            break;
        case patternLength:
            if (pat >= 0)
                patterns[pat].length = (int) v;
            break;
        case patternNotes:
            if (pat >= 0)
                patterns[pat].notes.append (d, n);
            break;
        case newArrangement:
            arrangement = (int) v;
            inChannels = false;
            break;
        case playlist:
            inChannels = false;
            if (song.isEmpty())
                song.append (d, n);
            break;
        case trackData:
            inChannels = false;
            if (arrangement <= 0)
                tracks.push_back ({});
            break;
        case trackName:
            if (arrangement <= 0 && ! tracks.empty())
                tracks.back() = text (d, n);
            break;
        case insertFlags: // opens each mixer insert after the first ones have been counted
            inChannels = false;
            ++insert;
            break;
        case insertName:
            inserts[juce::jmax (0, insert - 1)].name = text (d, n);
            break;
        case mixerParams:
        {
            const Reader q { d, n };
            for (size_t k = 0; k + 12 <= n; k += 12)
            {
                const int kind = q.at<uint8_t> (k + 4), where = (q.at<uint16_t> (k + 6) >> 6) & 127;
                const auto value = (float) q.at<int32_t> (k + 8);
                if (kind == 192) // the fader's curve is close to a cube, with 0 dB at 12800
                    inserts[where].gainDb = value <= 0 ? -100.0f : juce::jlimit (-100.0f, 6.0f, 60.0f * std::log10 (value / 12800.0f));
                else if (kind == 193)
                    inserts[where].pan = juce::jlimit (-1.0f, 1.0f, value / 6400.0f);
            }
            break;
        }
        default:
            break;
        }
    }
    if (channels.empty())
        return fail (file.getFileName() + " has no channels, or uses a layout that Loom cannot read yet (FL Studio " + out.version + ").");
    out.effects = slotEffects;

    Project p;
    p.name = title.trim().isNotEmpty() ? title.trim() : file.getFileNameWithoutExtension();
    p.bpm = juce::jlimit (20.0, 400.0, bpm > 0 ? bpm : 130.0);
    p.sigNum = juce::jlimit (1, 16, num);
    p.sigDen = den == 8 ? 8 : 4;
    p.addMixTrack ("Master", MixTrack::master, 0);
    p.tracks[0].gainDb = inserts[0].gainDb;
    p.tracks[0].effects.push_back ({ p.newId(), EffectType::limiter, def (EffectType::limiter).defaults(), true });

    // Channels that share an insert in FL share a mixer track here.
    std::map<int, int> trackOf, idOf;
    std::map<int, String> audioRef;
    std::set<int> playedNotes;
    for (auto& [k, q] : patterns)
        for (size_t i = 0; i + 24 <= q.notes.getSize(); i += 24)
            playedNotes.insert (Reader { static_cast<const uint8_t*> (q.notes.getData()), q.notes.getSize() }.at<uint16_t> (i + 6));
    for (auto& [k, c] : channels)
        if (c.type == 3 && playedNotes.count (k))
            playedNotes.insert (c.children.begin(), c.children.end());
    auto resolve = [&] (const String& ref)
    {
        if (ref.isEmpty())
            return String();
        const auto f = findSample (ref, file);
        if (f != juce::File())
            return f.getFullPathName();
        out.missing.addIfNotAlreadyThere (ref.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false));
        return ref.replaceCharacter ('\\', '/').startsWithChar ('%') ? "missing:" + ref : ref;
    };
    for (auto& [k, c] : channels)
    {
        if (c.type == 5)
        {
            ++out.automations;
            continue;
        }
        if (c.type == 3)
            continue; // layers only trigger other channels
        if (c.type == 4)
            audioRef[k] = resolve (c.sample);
        if (c.type == 4 && ! playedNotes.count (k))
            continue; // an audio clip, placed below
        const auto name = c.name.isNotEmpty() ? c.name : c.internal.isNotEmpty() ? c.internal : "Channel " + String (k + 1);
        auto type = InstrumentType::sampler;
        PluginSlot slot;
        String drum; // FL's drum synths become a factory sound
        if (c.type == 2 && c.internal.isNotEmpty())
        {
            const auto what = c.plugin.isNotEmpty() ? c.plugin : c.internal;
            type = instrumentForName (what + " " + name);
            for (auto& d : installed)
                if (c.plugin.isNotEmpty() && d.isInstrument && d.name.equalsIgnoreCase (c.plugin))
                {
                    type = InstrumentType::plugin;
                    slot = PluginHost::slotFor (d);
                    out.plugins.addIfNotAlreadyThere (d.name);
                }
            if (type != InstrumentType::plugin && what.containsIgnoreCase ("kick"))
            {
                type = InstrumentType::sampler;
                drum = "factory:" + drumSampleFor (35);
                out.replaced.addIfNotAlreadyThere (what + " -> a kick sample");
            }
            else if (type != InstrumentType::plugin)
                out.replaced.addIfNotAlreadyThere (what + " -> " + def (type).name);
        }
        const int id = p.addChannel (name, type, 0, type != InstrumentType::sampler ? String() : drum.isNotEmpty() ? drum : resolve (c.sample));
        auto& x = *p.channel (id);
        x.plugin = slot;
        if (type == InstrumentType::sampler)
            x.root = c.root;
        x.gain = c.volume;
        x.pan = c.pan;
        x.mute = ! c.on;
        x.choke = c.cut;
        idOf[k] = id;
        if (c.route > 0)
        {
            if (trackOf.count (c.route))
            {
                const int own = x.trackId;
                p.channel (id)->trackId = trackOf[c.route];
                p.removeTrack (own);
            }
            else
            {
                auto& t = *p.track (x.trackId);
                trackOf[c.route] = t.id;
                if (inserts[c.route].name.isNotEmpty())
                    t.name = inserts[c.route].name;
                t.gainDb = inserts[c.route].gainDb;
                t.pan = inserts[c.route].pan;
            }
        }
    }

    std::map<int, int> patternId;
    for (auto& [k, q] : patterns)
    {
        const Reader notes { static_cast<const uint8_t*> (q.notes.getData()), q.notes.getSize() };
        int end = 0;
        Pattern pt;
        for (size_t i = 0; i + 24 <= notes.n; i += 24)
        {
            const int source = notes.at<uint16_t> (i + 6);
            std::vector<int> targets; // a layer plays all of its children
            if (const auto l = channels.find (source); l != channels.end() && l->second.type == 3)
                targets = l->second.children;
            else
                targets = { source };
            std::erase_if (targets, [&] (int k) { return ! idOf.count (k); });
            if (targets.empty())
                continue;
            Note x;
            x.id = p.newId();
            x.start = juce::roundToInt (notes.at<uint32_t> (i) * scale);
            const auto len = notes.at<uint32_t> (i + 8);
            x.length = len == 0 ? stepTicks : juce::jmax (1, juce::roundToInt (len * scale)); // 0 = a step
            x.pitch = juce::jlimit (0, 127, (int) notes.at<uint16_t> (i + 12));
            x.slide = (notes.at<uint16_t> (i + 4) & 8) != 0;
            x.pan = juce::jlimit (-1.0f, 1.0f, (float) notes.at<uint8_t> (i + 20) / 64.0f - 1.0f);
            x.velocity = juce::jlimit (0.0f, 1.0f, (float) notes.at<uint8_t> (i + 21) / 128.0f);
            end = juce::jmax (end, x.start + (len == 0 ? stepTicks : juce::jmin (x.length, stepTicks)));
            for (int k : targets)
            {
                x.id = p.newId();
                pt.partFor (idOf[k]).notes.push_back (x);
            }
            ++out.notes;
        }
        if (pt.parts.empty() && q.length == 0)
            continue;
        const int bar = p.barTicks(), want = q.length > 0 ? juce::roundToInt (q.length * scale) : (juce::jmax (1, end) + bar - 1) / bar * bar;
        const int id = p.addPattern (q.name.isNotEmpty() ? q.name : "Pattern " + String (k), juce::jlimit (stepTicks, ppq * 4 * 64, want));
        p.pattern (id)->parts = std::move (pt.parts);
        patternId[k] = id;
        ++out.patterns;
    }
    if (p.patterns.empty())
        p.addPattern ("Pattern 1", p.barTicks());

    const Reader pl { static_cast<const uint8_t*> (song.getData()), song.getSize() };
    size_t stride = 0;
    for (size_t s : { 32, 60, 80, 64, 72, 88 }) // the record has grown over the years; every one starts the same way
    {
        bool ok = pl.n > 0 && pl.n % s == 0;
        for (size_t i = 0; ok && i < pl.n; i += s)
            ok = pl.at<uint16_t> (i + 4) == 20480;
        if (ok)
        {
            stride = s;
            break;
        }
    }
    std::map<int, int> laneOf;
    const int highest = out.version.isNotEmpty() && out.version.getIntValue() < 13 && out.version.getIntValue() != 12 ? 198 : 499;
    struct Item
    {
        int track;
        Clip clip;
        int route;
    };
    std::vector<Item> items;
    for (size_t i = 0; stride > 0 && i < pl.n; i += stride)
    {
        Item it { highest - (int) pl.at<uint16_t> (i + 12), {}, 0 };
        const int what = pl.at<uint16_t> (i + 6);
        auto& c = it.clip;
        c.start = juce::roundToInt (pl.at<uint32_t> (i) * scale);
        c.length = juce::jmax (1, juce::roundToInt (pl.at<uint32_t> (i + 8) * scale));
        c.mute = (pl.at<uint16_t> (i + 18) & 0x2000) != 0;
        const auto off = pl.at<uint32_t> (i + 24);
        if (what > 20480)
        {
            const auto f = patternId.find (what - 20480);
            if (f == patternId.end())
                continue;
            c.patternId = f->second;
            if (off < 0x3fffffff) // -1 when the clip starts at the beginning
                c.offset = juce::roundToInt (off * scale);
        }
        else
        {
            const auto f = audioRef.find (what);
            if (f == audioRef.end() || f->second.isEmpty())
                continue; // automation, or an empty clip
            c.sample = f->second;
            c.name = channels[what].name;
            c.gainDb = 20.0f * std::log10 (juce::jmax (0.001f, channels[what].volume / (10000.0f / 12800)));
            it.route = channels[what].route;
        }
        laneOf[it.track] = 0;
        items.push_back (it);
    }
    for (auto& [t, lane] : laneOf)
        lane = p.addLane (t >= 0 && t < (int) tracks.size() && tracks[(size_t) t].isNotEmpty() ? tracks[(size_t) t] : "Track " + String (t + 1));
    for (auto& it : items)
    {
        auto c = it.clip;
        c.id = p.newId();
        c.laneId = laneOf[it.track];
        if (c.isAudio() && p.lane (c.laneId)->trackId == 0)
        {
            if (! trackOf.count (it.route) || it.route <= 0)
            {
                const int id = p.addMixTrack (p.lane (c.laneId)->name, MixTrack::track, p.lane (c.laneId)->colour);
                if (it.route > 0)
                {
                    trackOf[it.route] = id;
                    p.track (id)->gainDb = inserts[it.route].gainDb;
                    p.track (id)->pan = inserts[it.route].pan;
                }
                p.lane (c.laneId)->trackId = id;
            }
            else
                p.lane (c.laneId)->trackId = trackOf[it.route];
        }
        p.clips.push_back (c);
        ++out.clips;
    }
    if (p.lanes.empty())
        for (int i = 0; i < 6; ++i)
            p.addLane();
    out.project = std::move (p);
    return out;
}
}
