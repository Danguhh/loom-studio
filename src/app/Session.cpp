#include "Session.h"
#include "../model/AudioTools.h"

namespace loom
{
Session::Session() : doc (pool)
{
    data = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Loom Studio");
    data.createDirectory();
    juce::PropertiesFile::Options o;
    o.millisecondsBeforeSaving = 800;
    o.storageFormat = juce::PropertiesFile::storeAsXML;
    props = std::make_unique<juce::PropertiesFile> (data.getChildFile ("settings.xml"), o);
    scratch.resize (8192 * 4);
    plugins = std::make_unique<PluginHost> (data);
    plugins->extraFolders.addLines (props->getValue ("pluginFolders"));
    plugins->extraFolders.removeEmptyStrings();
    doc.beforeWrite = [this] (Project& p) { plugins->writeStates (p); };
    engine.setThreads (juce::jlimit (0, 6, juce::SystemStats::getNumCpus() / 2 - 1));
    pool.onReady = [this] { triggerAsyncUpdate(); };
    doc.onChange = [this]
    {
        validateSelection();
        endAudition();
        triggerAsyncUpdate();
        listeners.call ([] (Listener& l) { l.projectChanged(); });
    };
    engine.prepare (48000);
    afterLoad();
}

Session::~Session()
{
    pool.onReady = nullptr;
    recorder.finish();
    cancelPendingUpdate();
    for (auto& d : juce::MidiInput::getAvailableDevices())
        devices.removeMidiInputDeviceCallback (d.identifier, this);
    devices.removeAudioCallback (this);
    devices.closeAudioDevice();
    props->saveIfNeeded();
}

void Session::handleAsyncUpdate()
{
    plugins->lastError = {};
    engine.setProject (guest && ! original ? *guest : project(), pool, false);
    if (! guest)
        plugins->keepOnly (project());
    if (plugins->lastError.isNotEmpty() && notify)
        notify (plugins->lastError);
}

void Session::validateSelection()
{
    auto& p = project();
    if (p.channel (channelId) == nullptr)
        channelId = p.channels.empty() ? 0 : p.channels[0].id;
    if (p.pattern (patternId) == nullptr)
    {
        patternId = p.patterns[0]->id;
        engine.setPattern (patternId);
    }
    if (p.track (trackId) == nullptr)
        trackId = p.tracks[0].id;
    if (auto* l = p.lane (recordLane); recordLane != 0 && (l == nullptr || l->isAutomation()))
        recordLane = 0;
    midiChannelId = channelId;
}

void Session::afterLoad()
{
    endAudition();
    engine.stop();
    engine.seek (0);
    playStart = 0;
    channelId = patternId = trackId = 0;
    armLane (0);
    recent.clear();
    validateSelection();
    plugins->forgetStates();
    handleAsyncUpdate();
    pool.trim();
    viewChanged();
}

void Session::setWorkspace (Workspace w)
{
    if (w == workspace)
        return;
    workspace = w;
    if (! isPlaying())
        setMode (w == Workspace::arrange ? Engine::Mode::song : w == Workspace::mix ? engine.mode() : Engine::Mode::pattern);
    viewChanged();
}

void Session::selectChannel (int id)
{
    channelId = id;
    midiChannelId = id;
    if (auto* c = project().channel (id))
        trackId = c->trackId;
    viewChanged();
}

void Session::selectPattern (int id)
{
    endAudition();
    patternId = id;
    engine.setPattern (id);
    viewChanged();
}

void Session::selectTrack (int id)
{
    trackId = id;
    viewChanged();
}

//==============================================================================
void Session::togglePlay()
{
    if (auditioning())
    {
        endAudition();
        return;
    }
    if (isPlaying())
    {
        stop();
        return;
    }
    playStart = engine.position();
    const bool take = recordArmed && recordLane != 0 && engine.mode() == Engine::Mode::song;
    if (engine.mode() == Engine::Mode::song && project().songEnd() == 0 && ! take)
    {
        if (notify)
            notify ("The arrangement is empty. Add a clip, or switch to Pattern to hear the current pattern.");
        return;
    }
    if (engine.mode() == Engine::Mode::song && playStart >= project().songEnd() && ! take)
    {
        playStart = 0;
        engine.seek (0);
    }
    recordGesture = doc.newGesture();
    if (take)
        beginTake();
    engine.play();
}

void Session::stop()
{
    if (auditioning())
    {
        endAudition();
        return;
    }
    const bool was = isPlaying();
    engine.stop();
    if (takeRunning())
        finishTake();
    engine.seek (was ? playStart : 0.0); // a second press returns to the start
    if (! was)
        playStart = 0;
}

void Session::setRecordArmed (bool b)
{
    endAudition();
    if (takeRunning())
        stop();
    recordArmed = b;
    engine.setRecording (b);
    if (! b)
        armLane (0);
    else if (engine.mode() == Engine::Mode::song && ! isPlaying())
    {
        if (workspace == Workspace::beat || workspace == Workspace::compose) // these record notes
            setMode (Engine::Mode::pattern);
        else if (recordLane == 0 && notify)
            notify (workspace == Workspace::mix ? "Knob and fader moves are recorded."
                                                : "Knob and fader moves are recorded. To record sound, press the red dot on a track.");
    }
    viewChanged();
}

void Session::setMode (Engine::Mode m)
{
    endAudition();
    if (m != engine.mode())
    {
        playStart = 0;
        engine.setMode (m);
        viewChanged();
    }
}

void Session::setLooping (bool b)
{
    looping = b;
    engine.setLooping (b);
    viewChanged();
}

void Session::setMetronome (bool b)
{
    metronome = b;
    engine.setMetronome (b);
    settings().setValue ("metronome", b);
    viewChanged();
}

void Session::seek (double t)
{
    endAudition();
    if (takeRunning()) // a take is one continuous piece
        stop();
    playStart = t;
    engine.seek (t);
}

double Session::playhead() const
{
    const double p = engine.position();
    if (engine.mode() == Engine::Mode::song)
        return p;
    auto* pt = pattern();
    return pt != nullptr ? std::fmod (p, (double) pt->length) : p;
}

double Session::patternTick() const
{
    if (! isPlaying())
        return -1;
    const double p = engine.position();
    if (engine.mode() == Engine::Mode::pattern)
        return p;
    auto* pt = pattern();
    if (pt != nullptr)
        for (auto& c : project().clips)
            if (c.patternId == patternId && p >= c.start && p < c.end())
                if (auto* l = project().lane (c.laneId); l != nullptr && ! l->mute)
                    return p - c.start + c.offset;
    return -1;
}

void Session::audition (int ch, int pitch, float v, int ticks)
{
    engine.noteOn (ch, pitch, v, (int64_t) (ticks * 60.0 / (project().bpm * ppq) * engine.sampleRate()));
}

void Session::previewSample (const String& ref)
{
    lastPreview = pool.get (ref);
    if (lastPreview != nullptr)
        engine.preview (lastPreview, (float) settings().getDoubleValue ("previewGain", 0.6));
    else if (notify)
        notify ("That file could not be read as audio.");
}

void Session::beginAudition (Project p, bool song, double from, int pattern)
{
    if (! auditioning())
    {
        if (isPlaying())
            stop();
        before = { engine.mode(), engine.position() };
    }
    else
        engine.stop();
    guest = std::move (p);
    original = false;
    guestSong = song;
    guestPattern = pattern != 0 ? pattern : guest->patterns[0]->id;
    engine.setRecording (false);
    engine.setMetronome (false);
    engine.setLooping (true);
    engine.setProject (*guest, pool, false);
    engine.setMode (song ? Engine::Mode::song : Engine::Mode::pattern);
    engine.setPattern (guestPattern);
    engine.seek (from);
    engine.play();
    viewChanged();
}

void Session::auditionOriginal (bool b)
{
    if (! auditioning() || b == original)
        return;
    original = b;
    engine.setProject (b ? project() : *guest, pool, false);
    viewChanged();
}

void Session::endAudition()
{
    if (! auditioning())
        return;
    guest.reset();
    original = false;
    engine.stop();
    engine.setMode (before.mode);
    engine.setPattern (patternId);
    engine.seek (before.position);
    engine.setRecording (recordArmed);
    engine.setMetronome (metronome);
    engine.setLooping (looping);
    engine.setProject (project(), pool, false);
    viewChanged();
}

double Session::auditionPosition() const
{
    if (! auditioning())
        return 0;
    const auto* pt = guest->pattern (guestPattern);
    const double len = guestSong ? guest->songEnd() : pt != nullptr ? pt->length : 0;
    return len > 0 ? std::fmod (engine.position(), len) / len : 0;
}

//==============================================================================
int Session::addChannel (InstrumentType type, int preset, const String& sample, const String& name)
{
    int id = 0;
    edit ("Add channel",
          [&] (Project& p)
          {
              id = p.addChannel (name, type, preset, sample);
              auto* c = p.channel (id);
              if (type == InstrumentType::bass808 || type == InstrumentType::bass)
                  c->root = 36;
              if (type == InstrumentType::chop)
                  if (auto smp = pool.get (sample))
                      analyse (*c, *smp, 0.5f, 0);
          });
    selectChannel (id);
    return id;
}

int Session::addInstrument (InstrumentType t)
{
    if (t == InstrumentType::sampler)
        return addChannel (t, 0, "factory:Kicks/Kick Oak.wav", def (t).name);
    if (t == InstrumentType::chop)
        for (auto& c : project().channels) // the last sample in use that is long enough to cut up
            if (auto s = c.sample.isNotEmpty() ? pool.get (c.sample) : nullptr; s != nullptr && s->seconds() > 1.5)
                return addChannel (t, 0, c.sample, c.name + " chop");
    return addChannel (t, 0, {}, def (t).name);
}

void Session::setInstrument (int id, InstrumentType t, int preset)
{
    edit ("Change instrument",
          [&] (Project& p)
          {
              if (auto* c = p.channel (id))
              {
                  c->type = t;
                  c->plugin = {};
                  c->params = def (t).presetValues (preset);
                  if (t == InstrumentType::chop && c->slices.empty())
                      if (auto smp = pool.get (c->sample))
                          analyse (*c, *smp, 0.5f, 0);
              }
              p.dropDeadAutomation();
          });
}

void Session::setSample (int id, const String& ref)
{
    auto s = pool.get (ref);
    if (s == nullptr)
    {
        if (notify)
            notify ("That file could not be read as audio.");
        return;
    }
    edit ("Replace sample",
          [&] (Project& p)
          {
              if (auto* c = p.channel (id))
              {
                  if (! usesSample (c->type))
                  {
                      c->type = InstrumentType::sampler;
                      c->plugin = {};
                      c->params = def (c->type).defaults();
                  }
                  c->slices.clear();
                  if (c->type == InstrumentType::sampler)
                  {
                      c->params[SamplerP::start] = 0;
                      c->params[SamplerP::end] = 1;
                  }
                  else
                      analyse (*c, *s, 0.5f, 0);
                  c->sample = ref;
                  c->name = s->name;
              }
          });
}

void Session::analyse (Channel& c, const Sample& s, float sensitivity, int even)
{
    c.root = 60;
    c.slices = even > 0 ? audio::sliceEvenly (even) : audio::sliceAtTransients (s, sensitivity);
    if (c.beats <= 0)
        c.beats = (float) audio::detectTempo (s).beats;
}

int Session::chopSample (const String& ref, const String& name)
{
    if (pool.get (ref) == nullptr)
    {
        if (notify)
            notify ("That file could not be read as audio.");
        return 0;
    }
    return addChannel (InstrumentType::chop, 0, ref, name);
}

void Session::convertToChop (int id)
{
    auto* old = project().channel (id);
    auto s = old != nullptr ? pool.get (old->sample) : nullptr;
    if (s == nullptr)
        return;
    edit ("Chop into slices",
          [&] (Project& p)
          {
              auto* c = p.channel (id);
              const float tune = c->params[SamplerP::tune], fine = c->params[SamplerP::fine];
              c->type = InstrumentType::chop;
              c->params = def (c->type).defaults();
              c->params[(size_t) def (c->type).indexOf ("tune")] = tune;
              c->params[(size_t) def (c->type).indexOf ("fine")] = fine;
              c->beats = 0;
              analyse (*c, *s, 0.5f, 0);
          });
}

void Session::setSlices (int id, float sensitivity, int even)
{
    auto* old = project().channel (id);
    if (auto s = old != nullptr ? pool.get (old->sample) : nullptr)
        edit ("Slice sample", [&] (Project& p) { analyse (*p.channel (id), *s, sensitivity, even); });
}

void Session::writeSlices (int id)
{
    auto* old = project().channel (id);
    auto s = old != nullptr ? pool.get (old->sample) : nullptr;
    if (s == nullptr || old->slices.empty())
        return;
    edit ("Write slices to pattern",
          [&] (Project& p)
          {
              auto& c = *p.channel (id);
              auto* pt = p.pattern (patternId);
              const double beats = c.beats > 0 ? c.beats : s->seconds() * p.bpm / 60.0, total = beats * ppq;
              const int bar = p.barTicks();
              pt->length = juce::jmax (pt->length, juce::jmin (64, juce::jmax (1, (int) std::ceil (total / bar - 0.05))) * bar);
              auto& part = pt->partFor (id);
              part.length = 0;
              part.notes.clear();
              for (size_t i = 0; i < c.slices.size(); ++i)
              {
                  const double a = c.slices[i] * total, b = i + 1 < c.slices.size() ? c.slices[i + 1] * total : total;
                  Note n;
                  n.id = p.newId();
                  n.pitch = 60 + (int) i;
                  n.velocity = 0.85f;
                  n.start = juce::roundToInt (a);
                  // Close to the grid means on the grid; anything else keeps the feel of the recording.
                  if (const int g = juce::roundToInt (a / stepTicks) * stepTicks; std::abs (g - n.start) < stepTicks / 5)
                      n.start = g;
                  n.length = juce::jmax (30, juce::roundToInt (b) - n.start);
                  if (n.start < pt->length && n.pitch < 128)
                      part.notes.push_back (n);
              }
          });
}

int Session::addAudioClip (const String& ref, int laneId, int tick)
{
    auto s = pool.get (ref);
    if (s == nullptr)
    {
        if (notify)
            notify ("That file could not be read as audio.");
        return 0;
    }
    int id = 0;
    edit ("Add audio clip",
          [&] (Project& p)
          {
              if (auto* l = p.lane (laneId); l == nullptr || l->isAutomation())
                  laneId = p.addLane();
              auto* l = p.lane (laneId);
              if (l->trackId == 0 || p.track (l->trackId) == nullptr)
              {
                  const int colour = l->colour;
                  const auto name = l->name;
                  const int t = p.addMixTrack (name, MixTrack::track, colour);
                  p.lane (laneId)->trackId = t;
              }
              Clip c;
              c.id = id = p.newId();
              c.laneId = laneId;
              c.start = tick;
              c.sample = ref;
              c.name = s->name;
              c.length = juce::jmax (1, (int) std::ceil (s->seconds() * p.bpm / 60.0 * ppq));
              p.clips.push_back (c);
          });
    return id;
}

//==============================================================================
String Session::openAudio()
{
    auto xml = props->getXmlValue ("audioDevice");
    // The input stays closed until it is wanted: opening it can switch a Bluetooth headset to phone quality.
    auto err = devices.initialise (props->getValue ("input").isNotEmpty() ? 256 : 0, 2, xml.get(), true);
    if (devices.getCurrentAudioDevice() == nullptr && props->getValue ("input").isNotEmpty())
        err = devices.initialise (0, 2, nullptr, true); // the microphone is gone or busy: playing must still work
    inputChanged();
    for (auto& d : juce::MidiInput::getAvailableDevices())
        if (! props->getBoolValue ("midiOff:" + d.identifier, false))
        {
            devices.setMidiInputDeviceEnabled (d.identifier, true);
            devices.addMidiInputDeviceCallback (d.identifier, this);
        }
    devices.addAudioCallback (this);
    setMetronome (props->getBoolValue ("metronome", false));
    return err;
}

void Session::saveAudioSettings()
{
    if (auto x = devices.createStateXml())
        props->setValue ("audioDevice", x.get());
}

void Session::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    engine.prepare (d->getCurrentSampleRate());
    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
        handleAsyncUpdate();
    else
        triggerAsyncUpdate();
}

void Session::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n,
                                                const juce::AudioIODeviceCallbackContext&)
{
    const int half = (int) scratch.size() / 4;
    const int a = inputLeft, b = inputRight;
    const float *inL = a < numIn ? in[a] : nullptr, *inR = b < numIn ? in[b] : inL;
    for (int done = 0; done < n;)
    {
        const int k = juce::jmin (half, n - done);
        float *l = scratch.data(), *r = l + half, *sl = r + half, *sr = sl + half;
        if (inL != nullptr) // copied first, as some drivers hand out the same memory for input and output
        {
            std::copy_n (inL + done, k, sl);
            std::copy_n (inR + done, k, sr);
            float pk = inputPeak;
            for (int i = 0; i < k; ++i)
                pk = juce::jmax (pk, std::abs (sl[i]), std::abs (sr[i]));
            inputPeak = pk;
            recorder.push (sl, sr, k, engine.clock());
        }
        engine.process (l, r, k, inL != nullptr ? sl : nullptr, inL != nullptr ? sr : nullptr);
        if (numOut == 1 && out[0] != nullptr)
            for (int i = 0; i < k; ++i)
                out[0][done + i] = 0.5f * (l[i] + r[i]);
        else
            for (int c = 0; c < numOut; ++c)
                if (out[c] != nullptr)
                {
                    if (c < 2)
                        std::copy_n (c == 0 ? l : r, k, out[c] + done);
                    else
                        std::fill_n (out[c] + done, k, 0.0f);
                }
        done += k;
    }
}

void Session::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    if (m.isNoteOn())
        engine.noteOn (midiChannelId, m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff())
        engine.noteOff (midiChannelId, m.getNoteNumber());
}

int Session::dropouts() const
{
    auto* d = devices.getCurrentAudioDevice();
    return engine.dropouts() + (d != nullptr ? juce::jmax (0, d->getXRunCount()) : 0);
}

void Session::place (Project& p, int channel, int patternId, const std::vector<Engine::Recorded>& notes, double base, int snap, bool fit)
{
    auto* pt = p.pattern (patternId);
    if (pt == nullptr || p.channel (channel) == nullptr)
        return;
    if (fit)
    {
        double end = 0;
        for (auto& r : notes)
            end = juce::jmax (end, r.start - base + 1);
        const int bar = p.barTicks();
        pt->length = juce::jmax (pt->length, juce::jlimit (1, 64, (int) std::ceil (end / bar)) * bar);
        pt->partFor (channel).length = 0;
    }
    const int len = pt->partLength (channel);
    for (auto& r : notes)
    {
        Note n;
        n.id = p.newId();
        n.pitch = r.pitch;
        n.velocity = r.velocity;
        n.start = (int) std::fmod (juce::jmax (0.0, r.start - base), (double) len);
        if (snap > 0)
            n.start = ((n.start + snap / 2) / snap * snap) % len;
        n.length = juce::jlimit (30, len, (int) (r.end - r.start));
        pt->partFor (channel).notes.push_back (n);
    }
}

void Session::commitRecording()
{
    const auto all = engine.takeRecorded();
    if (auditioning() || all.empty())
        return;
    recent.insert (recent.end(), all.begin(), all.end());
    while (recent.size() > 4000)
        recent.pop_front();
    std::map<int, std::vector<Engine::Recorded>> byChannel;
    for (auto& r : all)
        if (r.armed)
            byChannel[r.channelId].push_back (r);
    if (byChannel.empty() || engine.mode() != Engine::Mode::pattern)
        return;
    edit (
        "Record notes",
        [&] (Project& p)
        {
            for (auto& [ch, v] : byChannel)
                place (p, ch, patternId, v, 0, settings().getBoolValue ("quantiseRecording", true) ? snap : 0, false);
        },
        recordGesture);
}

void Session::capture()
{
    commitRecording();
    // The last phrase on this channel: everything back to the first pause longer than two bars.
    std::vector<Engine::Recorded> v;
    const double pause = project().barTicks() * 2.0;
    for (auto it = recent.rbegin(); it != recent.rend(); ++it)
    {
        if (it->channelId != channelId || it->armed)
            continue;
        if (! v.empty() && (it->rolling != v.back().rolling || v.back().start - it->end > pause || it->start > v.back().start + pause))
            break;
        v.push_back (*it);
    }
    if (v.empty())
    {
        if (notify)
            notify ("Nothing to capture yet. Play something on this channel first, with record off.");
        return;
    }
    std::reverse (v.begin(), v.end());
    const auto* pt = pattern();
    const double first = std::min_element (v.begin(), v.end(), [] (auto& a, auto& b) { return a.start < b.start; })->start;
    const bool rolling = v.front().rolling && engine.mode() == Engine::Mode::pattern;
    // Played along with the pattern: keep its place in the loop. Played on its own: begin with the first note.
    const double base = rolling ? std::floor (first / pt->length) * pt->length : first;
    const auto* part = pt->part (channelId);
    const bool empty = part == nullptr || part->notes.empty();
    int target = patternId;
    edit ("Capture",
          [&] (Project& p)
          {
              if (! empty)
              {
                  target = p.addPattern ("Captured " + p.channel (channelId)->name, p.barTicks());
                  p.pattern (target)->swing = p.pattern (patternId)->swing;
              }
              place (p, channelId, target, v, base, rolling && settings().getBoolValue ("quantiseRecording", true) ? snap : 0, true);
          });
    std::erase_if (recent, [this] (auto& r) { return r.channelId == channelId; });
    if (target != patternId)
        selectPattern (target);
    if (notify)
        notify (String (v.size()) + (v.size() == 1 ? " note captured" : " notes captured") + (empty ? "" : " in a new pattern"));
}

//==============================================================================
bool Session::automated (const ParamRef& r) const
{
    auto* l = project().automation (r);
    return l != nullptr && ! l->mute && ! l->points.empty();
}

float Session::reading (const ParamRef& r) const
{
    auto& p = project();
    if (engine.mode() == Engine::Mode::song && automated (r))
        return p.fromNorm (r, automationAt (p.automation (r)->points, engine.position()));
    return p.value (r);
}

static void setValue (Project& p, const ParamRef& r, float v)
{
    switch (p.exists (r) ? r.kind : ParamRef::none)
    {
    case ParamRef::trackGain:
        p.track (r.owner)->gainDb = v;
        break;
    case ParamRef::trackPan:
        p.track (r.owner)->pan = v;
        break;
    case ParamRef::channelGain:
        p.channel (r.owner)->gain = v;
        break;
    case ParamRef::channelPan:
        p.channel (r.owner)->pan = v;
        break;
    case ParamRef::channelParam:
        if (auto* c = p.channel (r.owner); r.index < (int) c->params.size())
            c->params[(size_t) r.index] = v;
        break;
    case ParamRef::effectParam:
        if (auto* e = p.effect (r.owner); r.index < (int) e->params.size())
            e->params[(size_t) r.index] = v;
        break;
    case ParamRef::none:
        break;
    }
}

void Session::turn (const ParamRef& r, float v, const String& name, int gesture)
{
    const bool song = engine.mode() == Engine::Mode::song;
    if (song && recordArmed && isPlaying() && ! takeRunning())
    {
        const int now = juce::jmax (0, (int) engine.position());
        const auto it = lastWritten.find (gesture);
        const int from = it != lastWritten.end() && it->second <= now ? it->second : now;
        edit (
            "Record " + name,
            [&] (Project& p)
            {
                const float n = p.toNorm (r, v), was = p.toNorm (r, reading (r));
                if (p.automation (r) == nullptr)
                {
                    const int id = p.addLane (p.describe (r));
                    p.lane (id)->target = r;
                    p.lane (id)->height = 56;
                    p.lane (id)->points = { { 0, was, 0 } };
                }
                auto& pts = p.lane (p.automation (r)->id)->points;
                std::erase_if (pts, [&] (auto& q) { return q.tick > from && q.tick <= now; });
                auto at = std::upper_bound (pts.begin(), pts.end(), now, [] (int t, auto& q) { return t < q.tick; });
                if (from == now && ! pts.empty()) // hold the old value up to the moment the hand moved
                    at = pts.insert (at, { now, was, 0 }) + 1;
                at = pts.insert (at, { now, n, 0 });
                // A steady move needs no point for every mouse event.
                if (const auto k = at - pts.begin(); k >= 2 && at->tick - pts[(size_t) k - 2].tick < stepTicks)
                {
                    auto &a = pts[(size_t) k - 2], &b = pts[(size_t) k - 1];
                    if (b.tick > a.tick && b.tick < now
                        && std::abs (a.value + (n - a.value) * (float) (b.tick - a.tick) / (float) (now - a.tick) - b.value) < 0.004f)
                        pts.erase (at - 1);
                }
            },
            gesture);
        lastWritten.clear();
        lastWritten[gesture] = now;
        return;
    }
    if (song && automated (r))
    {
        auto* l = project().automation (r);
        if (l->points.size() == 1)
            edit ("Change " + name, [&] (Project& p) { p.lane (l->id)->points[0].value = p.toNorm (r, v); }, gesture);
        else if (const double now = juce::Time::getMillisecondCounterHiRes(); notify && now - lastHint > 4000)
        {
            lastHint = now;
            notify ("This follows its automation line in Arrange. Edit the line, or record new moves with R.");
        }
        return;
    }
    edit ("Change " + name, [&] (Project& p) { setValue (p, r, v); }, gesture);
}

void Session::automate (const ParamRef& r)
{
    auto& p = project();
    if (! p.exists (r))
        return;
    if (p.automation (r) == nullptr)
    {
        float now = p.toNorm (r, p.value (r));
        String name = p.describe (r);
        const bool plugged = (r.kind == ParamRef::channelParam && p.channel (r.owner)->type == InstrumentType::plugin)
                             || (r.kind == ParamRef::effectParam && p.effect (r.owner)->type == EffectType::plugin);
        if (plugged)
            if (auto* u = plugins->live (p, r.owner))
            {
                now = u->param (r.index);
                name += u->paramName (r.index);
            }
        edit ("Add automation",
              [&] (Project& q)
              {
                  const int id = q.addLane (name);
                  auto* l = q.lane (id);
                  if (auto* c = q.channel (r.owner))
                      l->colour = c->colour;
                  else if (auto* t = q.track (r.kind == ParamRef::effectParam ? q.trackOfEffect (r.owner) : r.owner))
                      l->colour = t->colour;
                  l->target = r;
                  l->height = 56;
                  l->points = { { 0, now, 0 } };
              });
    }
    revealLane = project().automation (r)->id;
    setWorkspace (Workspace::arrange);
    viewChanged();
    if (notify)
        notify ("Click to add points, right-click to remove them. Hold Alt and drag to bend the line.");
}

//==============================================================================
bool Session::hasInput() const
{
    auto* d = devices.getCurrentAudioDevice();
    return d != nullptr && ! d->getActiveInputChannels().isZero();
}

StringArray Session::inputChoices() const
{
    StringArray v;
    if (auto* d = devices.getCurrentAudioDevice())
    {
        const int n = d->getActiveInputChannels().countNumberOfSetBits();
        for (int i = 0; i < n; ++i)
            v.add (String (i + 1));
        for (int i = 0; i + 1 < n; i += 2)
            v.add (String (i + 1) + " + " + String (i + 2));
    }
    return v;
}

void Session::inputChanged()
{
    const auto choices = inputChoices();
    const auto want = props->getValue ("inputChannel", "1"), use = choices.contains (want) ? want : String ("1");
    inputLeft = juce::jmax (0, use.getIntValue() - 1);
    inputRight = use.contains ("+") ? use.fromFirstOccurrenceOf ("+", false, false).trim().getIntValue() - 1 : inputLeft.load();
    setMonitoring (monitoring());
}

void Session::setMonitoring (bool b)
{
    props->setValue ("monitorInput", b);
    auto* l = project().lane (recordLane);
    engine.setMonitor (b && recordArmed && l != nullptr ? (l->trackId != 0 ? l->trackId : project().tracks[0].id) : 0);
}

String Session::openInput (const String& name)
{
    const auto before = devices.getAudioDeviceSetup();
    String err;
    // Some drivers claim more channels than they can open, so plain stereo is the second try.
    for (int channels : { 32, 2 })
    {
        auto setup = before;
        setup.inputDeviceName = name;
        setup.useDefaultInputChannels = false;
        setup.inputChannels.clear();
        if (name.isNotEmpty())
            setup.inputChannels.setRange (0, channels, true);
        err = devices.setAudioDeviceSetup (setup, true);
        if (name.isEmpty() || hasInput())
            break;
    }
    if (devices.getCurrentAudioDevice() == nullptr)
        devices.setAudioDeviceSetup (before, true); // a refused input must not take the speakers with it
    props->setValue ("input", hasInput() ? name : String());
    saveAudioSettings();
    inputChanged();
    return err;
}

void Session::armLane (int id)
{
    if (takeRunning())
        stop();
    if (id != 0 && ! hasInput())
    {
        // First use: open the system's default input.
        const auto now = devices.getAudioDeviceSetup();
        auto* type = devices.getCurrentDeviceTypeObject();
        String err = "No microphone or line input was found.";
        if (type != nullptr)
        {
            const auto names = type->getDeviceNames (true);
            if (! type->hasSeparateInputsAndOutputs())
                err = openInput (now.outputDeviceName);
            else if (names.contains (now.inputDeviceName))
                err = openInput (now.inputDeviceName);
            else if (! names.isEmpty())
                err = openInput (names[juce::jlimit (0, names.size() - 1, type->getDefaultDeviceIndex (true))]);
        }
        if (! hasInput())
        {
            if (notify)
                notify (("The input could not be opened. " + err).trim() + " Choose one in Settings.");
            id = 0;
        }
    }
    if (id == 0 && recordLane != 0) // the dot switched recording on, so it switches it off too
    {
        recordArmed = false;
        engine.setRecording (false);
    }
    recordLane = id;
    if (id != 0)
    {
        recordArmed = true;
        engine.setRecording (true);
        if (! isPlaying())
            setMode (Engine::Mode::song);
        if (auto* l = project().lane (id); l->trackId == 0 || project().track (l->trackId) == nullptr)
            edit ("Arm track",
                  [&] (Project& p)
                  {
                      const auto x = *p.lane (id);
                      const int t = p.addMixTrack (x.name, MixTrack::track, x.colour);
                      p.lane (id)->trackId = t;
                  });
    }
    setMonitoring (monitoring());
    viewChanged();
}

void Session::beginTake()
{
    auto* d = devices.getCurrentAudioDevice();
    if (d == nullptr || ! hasInput())
        return;
    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S");
    const auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Loom Studio/Recordings");
    const auto name = juce::File::createLegalFileName (project().lane (recordLane)->name + " " + stamp + ".wav");
    if (! recorder.start (dir.getChildFile (name).getNonexistentSibling(), d->getCurrentSampleRate(), inputLeft == inputRight ? 1 : 2))
    {
        if (notify)
            notify ("Could not write to " + dir.getFullPathName() + ".");
        return;
    }
    takeStart = playStart;
    takeBegan = juce::Time::getMillisecondCounterHiRes();
    auto& p = project();
    const bool loops = looping && p.loopEnd > p.loopStart && playStart < p.loopEnd;
    takeLoopStart = loops ? p.loopStart : 0;
    takeLoopEnd = loops ? p.loopEnd : 0;
    engine.setOpenEnd (true);
}

void Session::finishTake()
{
    const double from = takeStart;
    takeStart = -1;
    engine.setOpenEnd (false);
    recorder.finish();
    auto* d = devices.getCurrentAudioDevice();
    const double rate = recorder.rate, perSample = project().bpm * ppq / 60.0 / rate;
    // What was heard left the speakers late and what was played came in late. Shift the take back by both.
    const auto lag = d != nullptr ? d->getInputLatencyInSamples() + d->getOutputLatencyInSamples() + engine.masterLatency() : 0;
    const double skip = (double) juce::jmax ((juce::int64) 0, engine.startClock() - recorder.firstClock + lag);
    const double total = ((double) recorder.written - skip) * perSample;
    if (recorder.lost && notify)
        notify ("The disk could not keep up. Parts of the recording are missing.");
    if (recorder.firstClock < 0 || total < ppq / 8.0)
    {
        recorder.file.deleteFile();
        return;
    }

    struct Pass
    {
        double start, offset, length;
    };

    std::vector<Pass> passes;
    double at = from, done = 0;
    while (total - done > 1)
    {
        const double len = takeLoopEnd > at ? juce::jmin (total - done, takeLoopEnd - at) : total - done;
        passes.push_back ({ at, skip * perSample + done, len });
        done += len;
        at = takeLoopStart;
    }
    // The last full pass is the one kept in place. A short leftover from pressing stop is not a take.
    size_t best = passes.size() - 1;
    if (passes.size() > 1 && passes.back().length < (takeLoopEnd - takeLoopStart) * 0.9)
        --best;
    const auto ref = pool.refFor (recorder.file);
    const int lane = recordLane;
    edit ("Record audio",
          [&] (Project& p)
          {
              if (p.lane (lane) == nullptr)
                  return;
              std::vector<Clip> older; // what was there before, and the other passes
              const auto& keep = passes[best];
              std::erase_if (p.clips,
                             [&] (auto& c)
                             {
                                 const bool hit = c.laneId == lane && c.isAudio() && c.start < keep.start + keep.length && c.end() > keep.start;
                                 if (hit)
                                     older.push_back (c);
                                 return hit;
                             });
              for (size_t i = 0; i < passes.size(); ++i)
              {
                  Clip c;
                  c.id = p.newId();
                  c.laneId = lane;
                  c.sample = ref;
                  c.start = juce::roundToInt (passes[i].start);
                  c.length = juce::jmax (30, juce::roundToInt (passes[i].length));
                  c.offset = juce::roundToInt (passes[i].offset);
                  c.name = p.lane (lane)->name + (passes.size() > 1 ? " take " + String (i + 1) : String());
                  if (i == best)
                      p.clips.push_back (c);
                  else if (i < best)
                      older.push_back (c);
              }
              size_t where = 0;
              while (p.lanes[where].id != lane)
                  ++where;
              const auto base = p.lanes[where];
              // Clips that do not overlap share a lane, so nothing is lost and the list stays short.
              std::vector<std::pair<int, std::vector<Clip>>> rows;
              for (auto& c : older)
              {
                  auto row = std::find_if (rows.begin(), rows.end(), [&] (auto& r)
                                           { return std::none_of (r.second.begin(), r.second.end(), [&] (auto& o) { return o.start < c.end() && o.end() > c.start; }); });
                  if (row == rows.end())
                  {
                      Lane l;
                      l.id = p.newId();
                      l.name = base.name + " (older take)";
                      l.colour = base.colour;
                      l.height = 40;
                      l.mute = true;
                      l.trackId = base.trackId;
                      p.lanes.insert (p.lanes.begin() + (int) (where + 1 + rows.size()), l);
                      rows.push_back ({ l.id, {} });
                      row = rows.end() - 1;
                  }
                  c.laneId = row->first;
                  row->second.push_back (c);
                  p.clips.push_back (c);
              }
          });
}

//==============================================================================
Project Session::snapshot() const
{
    auto p = project();
    plugins->writeStates (p);
    return p;
}

int Session::addPluginChannel (const juce::PluginDescription& d)
{
    int id = 0;
    edit ("Add " + d.name,
          [&] (Project& p)
          {
              id = p.addChannel (d.name, InstrumentType::plugin);
              p.channel (id)->plugin = PluginHost::slotFor (d);
          });
    selectChannel (id);
    handleAsyncUpdate();
    if (openPlugin)
        openPlugin (id);
    return id;
}

void Session::setPlugin (int ch, const juce::PluginDescription& d)
{
    edit ("Change instrument",
          [&] (Project& p)
          {
              if (auto* c = p.channel (ch))
              {
                  c->type = InstrumentType::plugin;
                  c->params.clear();
                  c->plugin = PluginHost::slotFor (d);
              }
              p.dropDeadAutomation();
          });
    handleAsyncUpdate();
    if (openPlugin)
        openPlugin (ch);
}

int Session::addPluginEffect (int track, const juce::PluginDescription& d)
{
    int id = 0;
    edit ("Add " + d.name,
          [&] (Project& p)
          {
              if (auto* t = p.track (track))
              {
                  Effect e;
                  e.id = id = p.newId();
                  e.type = EffectType::plugin;
                  e.plugin = PluginHost::slotFor (d);
                  t->effects.push_back (e);
              }
          });
    if (trackId != track)
        selectTrack (track);
    handleAsyncUpdate();
    if (openPlugin)
        openPlugin (id);
    return id;
}

void Session::onFrame()
{
    // Meter decay is per frame, so displays faster than about 80 Hz skip some refreshes to keep one look everywhere.
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastFrame < 12.0)
        return;
    lastFrame = now;
    commitRecording();
    if (takeRunning() && ! isPlaying() && juce::Time::getMillisecondCounterHiRes() - takeBegan > 500)
        finishTake(); // stopped by something other than the stop button
    if (++frames % 60 == 0)
        engine.collectGarbage();
    if (frames % 15 == 0)
    {
        if (plugins->anyTouched())
            doc.touch();
        if (plugins->latencyMoved())
            triggerAsyncUpdate();
    }
    if (now - lastBackup > 20000.0)
    {
        lastBackup = now;
        doc.writeRecovery (data.getChildFile ("Recovery"));
    }
    listeners.call ([] (Listener& l) { l.frame(); });
}
}
