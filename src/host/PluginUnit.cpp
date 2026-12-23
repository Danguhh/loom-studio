#include "PluginUnit.h"

namespace loom
{
std::shared_ptr<PluginUnit> PluginUnit::wrap (std::unique_ptr<juce::AudioPluginInstance> p, bool offline)
{
    return { new PluginUnit (std::move (p), offline), [] (PluginUnit* u)
             {
                 auto* mm = juce::MessageManager::getInstanceWithoutCreating();
                 if (mm == nullptr || mm->isThisTheMessageThread())
                     delete u;
                 else
                     juce::MessageManager::callAsync ([u] { delete u; });
             } };
}

PluginUnit::PluginUnit (std::unique_ptr<juce::AudioPluginInstance> p, bool offline) : plugin (std::move (p))
{
    auto& a = *plugin;
    instrument = a.getPluginDescription().isInstrument;
    // One stereo pair in and out, plus a side input when there is one. Everything else stays off.
    for (bool in : { true, false })
        for (int i = 1; i < a.getBusCount (in); ++i)
            if (auto* b = a.getBus (in, i))
                b->enable (in && i == 1);
    for (bool in : { true, false })
        if (auto* b = a.getBusCount (in) > 0 ? a.getBus (in, 0) : nullptr)
        {
            b->enable (true);
            if (! b->setCurrentLayout (juce::AudioChannelSet::stereo()))
                b->setCurrentLayout (juce::AudioChannelSet::mono());
        }
    a.setPlayHead (this);
    a.setNonRealtime (offline);
    a.addListener (this);
    midi.ensureSize (8192);
}

PluginUnit::~PluginUnit()
{
    plugin->removeListener (this);
    plugin->setPlayHead (nullptr);
    if (rate > 0)
        plugin->releaseResources();
}

void PluginUnit::prepare (double r)
{
    if (r == rate)
        return;
    auto& a = *plugin;
    const juce::ScopedLock sl (a.getCallbackLock());
    if (rate > 0)
        a.releaseResources();
    rate = r;
    a.setRateAndBufferSizeDetails (r, chunkSize);
    a.prepareToPlay (r, chunkSize);
    mainIn = a.getBusCount (true) > 0 ? a.getChannelCountOfBus (true, 0) : 0;
    mainOut = a.getBusCount (false) > 0 ? a.getChannelCountOfBus (false, 0) : 0;
    sideStart = mainIn;
    sideChannels = a.getBusCount (true) > 1 && a.getBus (true, 1)->isEnabled() ? a.getChannelCountOfBus (true, 1) : 0;
    buffer.setSize (juce::jmax (2, a.getTotalNumInputChannels(), a.getTotalNumOutputChannels()), chunkSize);
    delay = juce::jmax (0, a.getLatencySamples());
    for (auto& n : notes)
        n = {};
}

void PluginUnit::addNote (const NoteEvent& e, int n)
{
    const int at = juce::jlimit (0, juce::jmax (0, n - 1), e.offset), pitch = juce::jlimit (0, 127, juce::roundToInt (e.pitch));
    auto end = [&] (Sounding& s)
    {
        midi.addEvent (juce::MidiMessage::noteOff (1, s.pitch), at);
        s = {};
    };
    switch (e.type)
    {
    case NoteEvent::on:
    {
        Sounding* free = nullptr;
        for (auto& s : notes)
        {
            if (s.pitch == pitch)
                end (s);
            if (free == nullptr && s.pitch < 0)
                free = &s;
        }
        if (free == nullptr)
            return;
        midi.addEvent (juce::MidiMessage::noteOn (1, pitch, juce::jlimit (0.01f, 1.0f, e.velocity)), at);
        *free = { pitch, e.duration < 0 ? -1 : e.duration + at };
        break;
    }
    case NoteEvent::off:
        for (auto& s : notes)
            if (s.pitch == pitch)
                end (s);
        break;
    case NoteEvent::slide: // a slide has no portable MIDI meaning, so it is left out rather than faked
        break;
    case NoteEvent::choke:
    case NoteEvent::allOff:
        for (auto& s : notes)
            if (s.pitch >= 0)
                end (s);
        if (e.type == NoteEvent::choke)
            midi.addEvent (juce::MidiMessage::allSoundOff (1), at);
        break;
    }
}

void PluginUnit::process (float* l, float* r, int n, const NoteEvent* ev, int numEv, const float* keyL, const float* keyR,
                          const Time& t)
{
    auto& a = *plugin;
    const juce::ScopedTryLock sl (a.getCallbackLock());
    if (! sl.isLocked() || rate <= 0 || a.isSuspended())
    {
        if (instrument)
        {
            std::fill_n (l, n, 0.0f);
            std::fill_n (r, n, 0.0f);
        }
        return;
    }
    time = t;
    midi.clear();
    for (auto& s : notes) // notes whose time is up
        if (s.pitch >= 0 && s.left >= 0)
        {
            if (s.left < n)
            {
                midi.addEvent (juce::MidiMessage::noteOff (1, s.pitch), (int) s.left);
                s = {};
            }
            else
                s.left -= n;
        }
    for (int i = 0; i < numEv; ++i)
    {
        addNote (ev[i], n);
        for (auto& s : notes) // only notes begun in this very block still count from its start
            if (ev[i].type == NoteEvent::on && s.pitch == juce::roundToInt (ev[i].pitch) && s.left >= 0)
            {
                if (s.left < n)
                {
                    midi.addEvent (juce::MidiMessage::noteOff (1, s.pitch), (int) s.left);
                    s = {};
                }
                else
                    s.left -= n;
            }
    }

    buffer.clear();
    if (mainIn > 0)
    {
        if (mainIn == 1)
            for (int i = 0; i < n; ++i)
                buffer.setSample (0, i, 0.5f * (l[i] + r[i]));
        else
        {
            buffer.copyFrom (0, 0, l, n);
            buffer.copyFrom (1, 0, r, n);
        }
    }
    if (keyL != nullptr && sideChannels > 0)
    {
        buffer.copyFrom (sideStart, 0, keyL, n);
        if (sideChannels > 1)
            buffer.copyFrom (sideStart + 1, 0, keyR, n);
    }
    juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), n);
    a.processBlock (view, midi);
    if (mainOut > 0)
    {
        juce::FloatVectorOperations::copy (l, buffer.getReadPointer (0), n);
        juce::FloatVectorOperations::copy (r, buffer.getReadPointer (mainOut > 1 ? 1 : 0), n);
    }
}

void PluginUnit::setParameter (int i, float v)
{
    if (auto* p = plugin->getParameters()[i])
        p->setValue (v);
}

juce::Optional<juce::AudioPlayHead::PositionInfo> PluginUnit::getPosition() const
{
    PositionInfo p;
    const double quarter = time.tick / ppq, bar = 4.0 * time.sigNum / time.sigDen,
                 seconds = time.ticksPerSample > 0 ? time.tick / time.ticksPerSample / rate : 0;
    p.setBpm (time.bpm);
    p.setPpqPosition (quarter);
    p.setPpqPositionOfLastBarStart (std::floor (quarter / bar) * bar);
    p.setTimeSignature (TimeSignature { time.sigNum, time.sigDen });
    p.setIsPlaying (time.rolling);
    p.setTimeInSeconds (seconds);
    p.setTimeInSamples ((int64_t) (seconds * rate));
    return p;
}

juce::String PluginUnit::state() const
{
    juce::MemoryBlock b;
    plugin->getStateInformation (b);
    return juce::Base64::toBase64 (b.getData(), b.getSize());
}

void PluginUnit::setState (const juce::String& s)
{
    juce::MemoryOutputStream m;
    if (s.isNotEmpty() && juce::Base64::convertFromBase64 (m, s))
    {
        settingState = true;
        plugin->setStateInformation (m.getData(), (int) m.getDataSize());
        settingState = false;
        delay = juce::jmax (0, plugin->getLatencySamples());
    }
}

int PluginUnit::numParams() const
{
    return plugin->getParameters().size();
}

juce::String PluginUnit::paramName (int i) const
{
    auto* p = plugin->getParameters()[i];
    return p != nullptr ? p->getName (40) : juce::String();
}

juce::String PluginUnit::paramText (int i) const
{
    auto* p = plugin->getParameters()[i];
    return p != nullptr ? (p->getCurrentValueAsText() + " " + p->getLabel()).trim() : juce::String();
}

float PluginUnit::param (int i) const
{
    auto* p = plugin->getParameters()[i];
    return p != nullptr ? p->getValue() : 0.0f;
}

void PluginUnit::audioProcessorParameterChanged (juce::AudioProcessor*, int i, float)
{
    if (! settingState)
    {
        lastTouched = i;
        touched = true;
    }
}

void PluginUnit::audioProcessorChanged (juce::AudioProcessor* a, const ChangeDetails& d)
{
    if (d.latencyChanged)
    {
        delay = juce::jmax (0, a->getLatencySamples());
        latencyChanged = true;
    }
    if (! settingState)
        touched = true;
}
}
