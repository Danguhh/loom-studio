#include "MidiIO.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace loom
{
using juce::MidiMessage;

InstrumentType instrumentForName (const String& n)
{
    auto has = [&] (std::initializer_list<const char*> words)
    {
        for (auto* w : words)
            if (n.containsIgnoreCase (w))
                return true;
        return false;
    };
    if (has ({ "808", "sub" }))
        return InstrumentType::bass808;
    if (has ({ "bass" }))
        return InstrumentType::bass;
    if (has ({ "rhodes", "electric piano", "e.piano", "epiano", "wurl", "keys" }))
        return InstrumentType::epiano;
    if (has ({ "piano" }))
        return InstrumentType::piano;
    if (has ({ "organ" }))
        return InstrumentType::organ;
    if (has ({ "guitar", "pluck", "harp", "slayer" }))
        return InstrumentType::pluck;
    if (has ({ "string", "violin", "cello", "viola", "choir", "orchest" }))
        return InstrumentType::strings;
    if (has ({ "brass", "trumpet", "horn", "trombone", "sax" }))
        return InstrumentType::brass;
    if (has ({ "bell", "fm", "sytrus", "mallet", "marimba", "vibraphone" }))
        return InstrumentType::fm;
    if (has ({ "pad", "wave", "harmor", "serum", "vital", "flex" }))
        return InstrumentType::wavetable;
    return InstrumentType::analog;
}

static InstrumentType instrumentForProgram (int p)
{
    if (p < 4)
        return InstrumentType::piano;
    if (p < 8)
        return InstrumentType::epiano;
    if (p < 16)
        return InstrumentType::fm;
    if (p < 24)
        return InstrumentType::organ;
    if (p < 32)
        return InstrumentType::pluck;
    if (p < 40)
        return InstrumentType::bass;
    if (p < 56)
        return InstrumentType::strings;
    if (p < 72)
        return InstrumentType::brass;
    return p >= 88 && p < 96 ? InstrumentType::wavetable : InstrumentType::analog;
}

String drumSampleFor (int p)
{
    switch (p)
    {
    case 35:
        return "Kicks/Kick Deep.wav";
    case 36:
        return "Kicks/Kick Oak.wav";
    case 37:
        return "Percussion/Rim Birch.wav";
    case 38:
        return "Snares/Snare Walnut.wav";
    case 39:
        return "Claps/Clap Room.wav";
    case 40:
        return "Snares/Snare Fat.wav";
    case 41:
    case 43:
    case 45:
        return "Percussion/Tom Low.wav";
    case 47:
    case 48:
    case 50:
        return "Percussion/Tom Mid.wav";
    case 42:
        return "Hats/Hat Thread.wav";
    case 44:
        return "Hats/Hat Pedal.wav";
    case 46:
        return "Hats/Open Hat Silk.wav";
    case 49:
    case 52:
    case 55:
    case 57:
        return "Cymbals/Crash Amber.wav";
    case 51:
    case 53:
    case 59:
        return "Cymbals/Ride Glass.wav";
    case 54:
        return "Percussion/Tambourine.wav";
    case 56:
        return "Percussion/Cowbell.wav";
    case 69:
    case 70:
    case 82:
        return "Percussion/Shaker.wav";
    case 76:
    case 77:
        return "Percussion/Woodblock.wav";
    default:
        return "Percussion/Conga.wav";
    }
}

MidiImport importMidi (Project& p, const juce::File& f, int into, int intoPattern)
{
    MidiImport out;
    juce::MidiFile mf;
    juce::FileInputStream in (f);
    if (! in.openedOk() || ! mf.readFrom (in) || mf.getTimeFormat() <= 0)
    {
        out.status = juce::Result::fail (f.getFileName() + " is not a MIDI file that Loom can read.");
        return out;
    }
    const double scale = (double) ppq / mf.getTimeFormat();

    struct Voice
    {
        String name;
        int program = 0;
        bool drums = false;
        std::vector<Note> notes;
    };

    std::vector<Voice> voices;
    double bpm = 0;
    int num = 0, den = 0, last = 0;
    for (int t = 0; t < mf.getNumTracks(); ++t)
    {
        auto seq = *mf.getTrack (t);
        seq.updateMatchedPairs();
        String name;
        int program[17] {};
        std::map<int, Voice> byChannel;
        for (auto* e : seq)
        {
            auto& m = e->message;
            if (m.isTrackNameEvent())
                name = m.getTextFromTextMetaEvent().trim();
            else if (m.isTempoMetaEvent() && bpm == 0)
                bpm = 60.0 / m.getTempoSecondsPerQuarterNote();
            else if (m.isTimeSignatureMetaEvent() && num == 0)
                m.getTimeSignatureInfo (num, den);
            else if (m.isProgramChange())
                program[m.getChannel()] = m.getProgramChangeNumber();
            else if (m.isNoteOn())
            {
                auto& v = byChannel[m.getChannel()];
                if (v.notes.empty())
                    v.program = program[m.getChannel()];
                Note n;
                n.start = juce::jmax (0, juce::roundToInt (m.getTimeStamp() * scale));
                n.length = e->noteOffObject != nullptr
                               ? juce::jmax (1, juce::roundToInt ((e->noteOffObject->message.getTimeStamp() - m.getTimeStamp()) * scale))
                               : stepTicks;
                n.pitch = m.getNoteNumber();
                n.velocity = m.getFloatVelocity();
                last = juce::jmax (last, n.start + 1);
                v.notes.push_back (n);
            }
        }
        for (auto& [ch, v] : byChannel)
        {
            v.drums = ch == 10;
            v.name = name.isNotEmpty() && byChannel.size() == 1 ? name : name + (name.isEmpty() ? "Part " : " ") + String (ch);
            voices.push_back (std::move (v));
        }
    }
    if (voices.empty())
    {
        out.status = juce::Result::fail (f.getFileName() + " has no notes in it.");
        return out;
    }

    if (into != 0)
    {
        auto* pt = p.pattern (intoPattern);
        if (pt == nullptr || p.channel (into) == nullptr)
            return out;
        const int bar = p.barTicks(), most = ppq * 4 * 64 / bar * bar;
        pt->length = juce::jlimit (pt->length, juce::jmax (pt->length, most), (last + bar - 1) / bar * bar);
        auto& part = pt->partFor (into);
        part.length = 0;
        for (auto& v : voices)
            for (auto n : v.notes)
                if (n.start < pt->length)
                {
                    n.id = p.newId();
                    part.notes.push_back (n);
                }
        out.patternId = intoPattern;
        out.patterns = 1;
        return out;
    }

    // An empty project takes on the tempo and meter of the file. An existing beat keeps its own.
    bool fresh = p.clips.empty();
    for (auto& q : p.patterns)
        for (auto& part : q->parts)
            fresh &= part.notes.empty();
    if (fresh && bpm > 0)
        p.bpm = juce::jlimit (20.0, 400.0, std::round (bpm * 100) / 100);
    if (fresh && num > 0 && num <= 16 && (den == 4 || den == 8))
    {
        p.sigNum = num;
        p.sigDen = den;
    }

    std::vector<std::pair<int, std::vector<Note>>> lines; // channel id and its notes
    for (auto& v : voices)
        if (v.drums)
        {
            std::map<int, std::vector<Note>> hits;
            for (auto n : v.notes)
            {
                const int key = n.pitch;
                n.pitch = 60;
                hits[key].push_back (n);
            }
            for (auto& [key, notes] : hits)
            {
                const auto ref = drumSampleFor (key);
                const int id = p.addChannel (ref.fromLastOccurrenceOf ("/", false, false).upToLastOccurrenceOf (".", false, false),
                                             InstrumentType::sampler, 0, "factory:" + ref);
                if (key == 42 || key == 44 || key == 46)
                    p.channel (id)->choke = 1;
                lines.push_back ({ id, std::move (notes) });
            }
        }
        else
            lines.push_back ({ p.addChannel (v.name, instrumentForProgram (v.program)), std::move (v.notes) });
    out.channels = (int) lines.size();

    const int bar = p.barTicks(), bars = (last + bar - 1) / bar, chunk = bars <= 16 ? bars : 8;
    const auto base = f.getFileNameWithoutExtension();
    int lane = 0;
    const int songStart = (p.songEnd() + bar - 1) / bar * bar;
    for (int b = 0; b < bars; b += chunk)
    {
        const int from = b * bar, len = juce::jmin (chunk, bars - b) * bar;
        const int id = p.addPattern (bars <= 16 ? base : base + " " + String (b / chunk + 1), len);
        auto* pt = p.pattern (id);
        for (auto& [ch, notes] : lines)
        {
            Part part;
            part.channelId = ch;
            for (auto n : notes)
                if (n.start >= from && n.start < from + len)
                {
                    n.id = p.newId();
                    n.start -= from;
                    part.notes.push_back (n);
                }
            if (! part.notes.empty())
                pt->parts.push_back (std::move (part));
        }
        if (out.patternId == 0)
            out.patternId = id;
        ++out.patterns;
        if (bars > 16)
        {
            if (lane == 0)
                lane = p.addLane (base);
            Clip c;
            c.id = p.newId();
            c.laneId = lane;
            c.patternId = id;
            c.start = songStart + from;
            c.length = len;
            p.clips.push_back (c);
        }
    }
    return out;
}

juce::Result exportMidi (const Project& p, int patternId, const juce::File& f)
{
    std::map<int, juce::MidiMessageSequence> tracks;
    std::map<int, int> number; // MIDI channel per Loom channel, leaving 10 for drums free
    for (auto& c : p.channels)
    {
        const int k = (int) number.size() % 15;
        number[c.id] = k < 9 ? k + 1 : k + 2;
    }
    auto write = [&] (const Pattern& pt, int at, int offset, int length)
    {
        for (auto& part : pt.parts)
        {
            const int cycle = pt.partLength (part.channelId);
            for (int k = offset / cycle; k * cycle < offset + length; ++k)
                for (auto& n : part.notes)
                {
                    if (n.start >= cycle)
                        continue;
                    forEachHit (n,
                                [&] (double st, double len, float vel)
                                {
                                    const double cell = stepTicks * 2, half = stepTicks, s = pt.swing * 100.0,
                                                 base = std::floor (st / cell) * cell, x = st - base;
                                    if (st >= 0)
                                        st = base + (x < half ? x * (half + s) / half : half + s + (x - half) * (half - s) / half);
                                    const double t = juce::jmax (0.0, k * cycle + st - offset);
                                    if (k * cycle + n.start < offset || t >= length)
                                        return;
                                    const int ch = number[part.channelId];
                                    tracks[part.channelId].addEvent (MidiMessage::noteOn (ch, n.pitch, juce::jlimit (0.008f, 1.0f, vel)), at + t);
                                    tracks[part.channelId].addEvent (MidiMessage::noteOff (ch, n.pitch),
                                                                     at + juce::jmin ((double) length, t + juce::jmax (1.0, len)));
                                });
                }
        }
    };
    if (patternId != 0)
    {
        if (auto* pt = p.pattern (patternId))
            write (*pt, 0, 0, pt->length);
    }
    else
        for (auto& c : p.clips)
            if (auto* l = p.lane (c.laneId); ! c.isAudio() && ! c.mute && l != nullptr && ! l->mute)
                if (auto* pt = p.pattern (c.patternId))
                    write (*pt, c.start, c.offset, c.length);
    if (tracks.empty())
        return juce::Result::fail ("There are no notes to export.");

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    juce::MidiMessageSequence head;
    head.addEvent (MidiMessage::textMetaEvent (3, p.name));
    head.addEvent (MidiMessage::timeSignatureMetaEvent (p.sigNum, p.sigDen));
    head.addEvent (MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / p.bpm)));
    mf.addTrack (head);
    for (auto& c : p.channels)
        if (auto it = tracks.find (c.id); it != tracks.end())
        {
            it->second.addEvent (MidiMessage::textMetaEvent (3, c.name));
            it->second.sort();
            mf.addTrack (it->second);
        }
    juce::TemporaryFile temp (f);
    {
        juce::FileOutputStream os (temp.getFile());
        if (! os.openedOk() || ! mf.writeTo (os, 1))
            return juce::Result::fail ("Could not write " + f.getFullPathName());
    }
    return temp.overwriteTargetFileWithTemporary() ? juce::Result::ok() : juce::Result::fail ("Could not replace " + f.getFullPathName());
}
}
