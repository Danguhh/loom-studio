#include "AudioTools.h"
#include <juce_events/juce_events.h>

namespace loom
{
void Sample::buildPeaks()
{
    for (int c = 0; c < audio.getNumChannels(); ++c)
    {
        auto& p = peaks[c];
        p.clear();
        for (int i = 0; i < length; i += peakBlock)
        {
            const auto r =
                juce::FloatVectorOperations::findMinAndMax (audio.getReadPointer (c, i), juce::jmin (peakBlock, length - i));
            p.push_back ({ r.getStart(), r.getEnd() });
        }
    }
}

Sample::Peak Sample::range (int ch, double from, double to) const
{
    const int c = juce::jmin (ch, audio.getNumChannels() - 1);
    const int a = juce::jlimit (0, juce::jmax (0, length - 1), (int) from),
              b = juce::jlimit (a + 1, juce::jmax (a + 1, length), (int) std::ceil (to));
    Peak out { 0, 0 };
    if (length == 0)
        return out;
    if (b - a <= peakBlock * 2)
    {
        const auto r = juce::FloatVectorOperations::findMinAndMax (audio.getReadPointer (c, a), b - a);
        return { r.getStart(), r.getEnd() };
    }
    const auto& p = peaks[c];
    out = { 1, -1 };
    for (int i = a / peakBlock; i <= juce::jmin ((b - 1) / peakBlock, (int) p.size() - 1); ++i)
    {
        out.lo = juce::jmin (out.lo, p[(size_t) i].lo);
        out.hi = juce::jmax (out.hi, p[(size_t) i].hi);
    }
    return out;
}

SamplePool::SamplePool()
{
    manager.registerBasicFormats();
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    for (auto dir = exe.getParentDirectory(); ! dir.isRoot(); dir = dir.getParentDirectory())
        if (dir.getChildFile ("content/Kicks").isDirectory())
        {
            factory = dir.getChildFile ("content");
            break;
        }
}

juce::File SamplePool::resolve (const juce::String& ref) const
{
    if (ref.startsWith ("factory:"))
        return factory.getChildFile (ref.fromFirstOccurrenceOf (":", false, false));
    return juce::File::isAbsolutePath (ref) ? juce::File (ref) : juce::File();
}

juce::String SamplePool::refFor (const juce::File& f) const
{
    if (factory.isDirectory() && f.isAChildOf (factory))
        return "factory:" + f.getRelativePathFrom (factory).replaceCharacter ('\\', '/');
    return f.getFullPathName();
}

bool SamplePool::isAudioFile (const juce::File& f) const
{
    return f.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3");
}

SamplePtr SamplePool::get (const juce::String& ref)
{
    if (ref.isEmpty())
        return {};
    const juce::ScopedLock sl (lock);
    if (auto it = cache.find (ref); it != cache.end())
        return it->second;

    const auto file = resolve (ref);
    std::unique_ptr<juce::AudioFormatReader> reader (file.existsAsFile() ? manager.createReaderFor (file) : nullptr);
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > 0x3fffffff || reader->sampleRate <= 0)
        return {};

    auto s = std::make_shared<Sample>();
    s->ref = ref;
    s->name = file.getFileNameWithoutExtension();
    s->rate = reader->sampleRate;
    s->length = (int) reader->lengthInSamples;
    s->audio.setSize (juce::jlimit (1, 2, (int) reader->numChannels), s->length + 4);
    s->audio.clear();
    if (! reader->read (&s->audio, 0, s->length, 0, true, true))
        return {};
    s->buildPeaks();
    cache[ref] = s;
    return s;
}

SamplePool::~SamplePool()
{
    *alive = false;
    workers.removeAllJobs (true, 30000);
}

SamplePtr SamplePool::stretched (const juce::String& ref, double ratio, float semis, bool wait)
{
    const auto base = get (ref);
    if (base == nullptr)
        return {};
    const auto key = ref + "|" + juce::String (ratio, 5) + "|" + juce::String (semis, 2);
    {
        const juce::ScopedLock sl (lock);
        SamplePtr newest;
        uint32_t when = 0;
        int waiting = 0;
        for (auto& [k, v] : stretches)
        {
            if (k == key && v.sample != nullptr)
            {
                v.used = ++clock;
                return v.sample;
            }
            waiting += v.sample == nullptr;
            if (v.ref == ref && v.sample != nullptr && v.used >= when)
            {
                newest = v.sample;
                when = v.used;
            }
        }
        if (! wait)
        {
            // A dragged tempo asks for many versions; the last one is requested again once these are done.
            if (! stretches.count (key) && waiting < 4)
            {
                std::erase_if (stretches, [&] (auto& e)
                               { return e.second.sample != nullptr && e.second.sample.use_count() == 1 && e.second.used + 8 < clock; });
                stretches[key] = { ref, nullptr, ++clock };
                workers.addJob (
                    [this, key, base, ratio, semis, ok = alive]
                    {
                        auto made = audio::stretch (*base, ratio, semis);
                        {
                            const juce::ScopedLock l (lock);
                            stretches[key].sample = made;
                        }
                        juce::MessageManager::callAsync (
                            [this, ok]
                            {
                                if (*ok && onReady)
                                    onReady();
                            });
                    });
            }
            return newest;
        }
    }
    auto made = audio::stretch (*base, ratio, semis);
    const juce::ScopedLock sl (lock);
    stretches[key] = { ref, made, ++clock };
    return made;
}

void SamplePool::trim()
{
    const juce::ScopedLock sl (lock);
    for (auto it = stretches.begin(); it != stretches.end();)
        it = it->second.sample != nullptr && it->second.sample.use_count() == 1 ? stretches.erase (it) : std::next (it);
    for (auto it = cache.begin(); it != cache.end();)
        it = it->second.use_count() == 1 ? cache.erase (it) : std::next (it);
}
}
