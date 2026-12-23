#include "Renderer.h"
#include <lame.h>

namespace loom
{
bool renderToBuffer (const Project& source, SamplePool& pool, const RenderSettings& s, juce::AudioBuffer<float>& out,
                     const std::function<bool (double)>& progress, std::map<int, juce::AudioBuffer<float>>* stems,
                     juce::StringArray* missing)
{
    Project p = source;
    double start = 0, length = p.songEnd();
    if (s.range == RenderSettings::Range::loop && p.loopEnd > p.loopStart)
    {
        start = p.loopStart;
        length = p.loopEnd - p.loopStart;
    }
    if (s.range == RenderSettings::Range::pattern)
    {
        auto* pt = std::as_const (p).pattern (s.patternId);
        length = pt != nullptr ? pt->length : 0;
    }
    if (length <= 0)
        return false;

    Engine e;
    e.setOffline (true);
    e.setThreads (juce::jlimit (0, 5, juce::SystemStats::getNumCpus() / 2 - 1));
    e.prepare (s.sampleRate);
    e.setProject (p, pool);
    if (missing != nullptr)
        *missing = e.missingPlugins;
    const bool song = s.range != RenderSettings::Range::pattern;
    e.setMode (song ? Engine::Mode::song : Engine::Mode::pattern);
    e.setPattern (s.patternId);
    e.setLooping (false);
    e.seek (start);
    e.play();

    const int latency = e.masterLatency();
    const int body = (int) std::llround (length * 60.0 * s.sampleRate / (p.bpm * ppq));
    const int maxTail = s.tail == RenderSettings::Tail::cut ? latency : (int) (s.sampleRate * 15) + latency;
    out.setSize (2, body + maxTail + chunkSize);
    out.clear();

    int done = 0;
    if (stems != nullptr)
        e.trackTap = [&] (int id, const float* l, const float* r, int n)
        {
            auto& b = (*stems)[id];
            if (b.getNumSamples() == 0)
            {
                b.setSize (2, out.getNumSamples());
                b.clear();
            }
            b.copyFrom (0, done, l, n);
            b.copyFrom (1, done, r, n);
        };

    int quiet = 0;
    bool stopped = false;
    while (done < body + maxTail)
    {
        if (! stopped && done >= body)
        {
            e.finish();
            stopped = true;
        }
        const int n = std::min (chunkSize, stopped ? body + maxTail - done : body - done);
        e.process (out.getWritePointer (0, done), out.getWritePointer (1, done), n);
        if (stopped)
        {
            quiet = out.getMagnitude (done, n) < 0.0001f ? quiet + n : 0;
            if (done > body + latency && quiet > s.sampleRate * 0.4)
            {
                done += n;
                break;
            }
        }
        done += n;
        if (progress && (done / chunkSize) % 256 == 0 && ! progress (std::min (1.0, (double) done / body)))
            return false;
    }
    if (done - quiet > body + latency)
        done -= std::max (0, quiet - (int) (s.sampleRate * 0.05));

    auto finish = [&] (juce::AudioBuffer<float>& b, int skip)
    {
        const int have = done - skip, len = s.tail == RenderSettings::Tail::ring ? std::max (body, have) : body;
        juce::AudioBuffer<float> r (2, len);
        r.clear();
        for (int c = 0; c < 2; ++c)
        {
            r.copyFrom (c, 0, b, c, skip, std::min (len, have));
            if (s.tail == RenderSettings::Tail::wrap)
                for (int i = body; i < have; ++i)
                    r.addSample (c, i % body, b.getSample (c, skip + i));
        }
        b = std::move (r);
    };
    finish (out, latency);
    if (stems != nullptr)
        for (auto& [id, b] : *stems)
            finish (b, e.latency (id));
    return true;
}

const char* extensionFor (RenderSettings::Format f)
{
    return f == RenderSettings::Format::flac ? "flac" : f == RenderSettings::Format::mp3 ? "mp3" : "wav";
}

static bool encodeMp3 (juce::OutputStream& out, const juce::AudioBuffer<float>& b, double rate, const String& title)
{
    std::unique_ptr<lame_global_flags, decltype (&lame_close)> g (lame_init(), &lame_close);
    if (g == nullptr)
        return false;
    lame_set_num_channels (g.get(), 2);
    lame_set_in_samplerate (g.get(), (int) rate);
    lame_set_out_samplerate (g.get(), std::fmod (rate, 44100) < 1 ? 44100 : 48000);
    lame_set_mode (g.get(), JOINT_STEREO);
    lame_set_VBR (g.get(), vbr_off);
    lame_set_brate (g.get(), 320);
    lame_set_quality (g.get(), 2);
    id3tag_init (g.get());
    id3tag_v2_only (g.get());
    std::vector<unsigned short> wide { 0xfeff };   // LAME reads the byte order from this mark
    for (const auto* c = title.toUTF16().getAddress(); *c != 0; ++c)
        wide.push_back ((unsigned short) *c);
    wide.push_back (0);
    id3tag_set_textinfo_utf16 (g.get(), "TIT2", wide.data());
    if (lame_init_params (g.get()) < 0)
        return false;
    const auto start = out.getPosition();
    std::vector<unsigned char> buf (1 << 16);
    constexpr int step = 4096;
    for (int i = 0; i < b.getNumSamples(); i += step)
    {
        const int n = std::min (step, b.getNumSamples() - i);
        const int got = lame_encode_buffer_ieee_float (g.get(), b.getReadPointer (0, i), b.getReadPointer (1, i), n, buf.data(), (int) buf.size());
        if (got < 0 || ! out.write (buf.data(), (size_t) got))
            return false;
    }
    const int last = lame_encode_flush (g.get(), buf.data(), (int) buf.size());
    if (last < 0 || ! out.write (buf.data(), (size_t) last))
        return false;
    // The first audio frame carries the exact length, so players can trim the encoder's padding.
    const auto end = out.getPosition();
    const size_t tag = lame_get_lametag_frame (g.get(), buf.data(), buf.size());
    if (tag > 0 && tag <= buf.size() && out.setPosition (start + (juce::int64) lame_get_id3v2_tag (g.get(), nullptr, 0)))
    {
        out.write (buf.data(), tag);
        out.setPosition (end);
    }
    return true;
}

static juce::Result writeAudio (const juce::File& f, juce::AudioBuffer<float>& b, const RenderSettings& s)
{
    const bool mp3 = s.format == RenderSettings::Format::mp3, flac = s.format == RenderSettings::Format::flac;
    const int bits = flac ? std::min (24, s.bits) : s.bits;
    if (bits < 32 && s.dither && ! mp3)
    {
        dsp::Rng rng;
        const float lsb = 1.0f / (float) (1 << (bits - 1));
        for (int c = 0; c < b.getNumChannels(); ++c)
            for (auto *d = b.getWritePointer (c), *e = d + b.getNumSamples(); d != e; ++d)
                *d += (rng.unit() - rng.unit()) * lsb;
    }
    juce::TemporaryFile temp (f);
    {
        std::unique_ptr<juce::OutputStream> stream (temp.getFile().createOutputStream());
        if (stream == nullptr)
            return juce::Result::fail ("Could not write to " + f.getFullPathName());
        bool ok = false;
        if (mp3)
            ok = encodeMp3 (*stream, b, s.sampleRate, f.getFileNameWithoutExtension());
        else
        {
            juce::WavAudioFormat wav;
            juce::FlacAudioFormat fl;
            auto writer = (flac ? (juce::AudioFormat&) fl : wav)
                              .createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                            .withSampleRate (s.sampleRate)
                                                            .withNumChannels (2)
                                                            .withBitsPerSample (bits)
                                                            .withSampleFormat (bits == 32 ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                                                                                          : juce::AudioFormatWriterOptions::SampleFormat::integral));
            ok = writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        if (! ok)
            return juce::Result::fail ("Could not write audio to " + f.getFullPathName() + ". The disk may be full.");
    }
    if (! temp.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Could not replace " + f.getFullPathName() + ". It may be open in another program.");
    return juce::Result::ok();
}

RenderResult renderToFile (const Project& p, SamplePool& pool, const juce::File& target, const RenderSettings& s,
                          const std::function<bool (double)>& progress)
{
    RenderResult r;
    juce::AudioBuffer<float> mix;
    std::map<int, juce::AudioBuffer<float>> stems;
    if (! renderToBuffer (p, pool, s, mix, progress, s.stems ? &stems : nullptr, &r.missingPlugins))
    {
        r.status = juce::Result::fail ("Nothing was exported.");
        return r;
    }
    if (s.normalise)
        if (const float pk = mix.getMagnitude (0, mix.getNumSamples()); pk > 1.0e-5f)
            mix.applyGain (dsp::dbToGain (-0.3f) / pk);

    LoudnessMeter meter;
    meter.prepare (s.sampleRate);
    meter.process (mix.getReadPointer (0), mix.getReadPointer (1), mix.getNumSamples());
    r.lufs = meter.integrated;
    r.truePeakDb = meter.truePeakDb;
    r.peakDb = dsp::gainToDb (mix.getMagnitude (0, mix.getNumSamples()));
    r.seconds = mix.getNumSamples() / s.sampleRate;

    r.status = writeAudio (target, mix, s);
    if (r.status.failed())
        return r;
    r.files.add (target);
    if (s.stems)
    {
        const auto dir = target.getSiblingFile (target.getFileNameWithoutExtension() + " Stems");
        if (! dir.createDirectory())
        {
            r.status = juce::Result::fail ("Could not create " + dir.getFullPathName());
            return r;
        }
        int i = 0;
        for (auto& t : p.tracks)
        {
            if (t.id == p.tracks[0].id || ! stems.count (t.id)
                || stems[t.id].getMagnitude (0, stems[t.id].getNumSamples()) < 1.0e-5f)
                continue;
            const auto f =
                dir.getChildFile (String (++i).paddedLeft ('0', 2) + " " + juce::File::createLegalFileName (t.name) + "." + extensionFor (s.format));
            if (r.status = writeAudio (f, stems[t.id], s); r.status.failed())
                return r;
            r.files.add (f);
        }
    }
    return r;
}
}
