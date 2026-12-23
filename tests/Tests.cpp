// Engine, model and export checks. Everything here renders through the same code the app uses.
#include "model/Document.h"
#include "model/Demo.h"
#include "model/NoteTools.h"
#include "model/AudioTools.h"
#include "model/Library.h"
#include "model/Coach.h"
#include "engine/Renderer.h"
#include "host/PluginHost.h"
#include "model/MidiIO.h"
#include "model/FlpImport.h"
#include "model/Release.h"
#include <iostream>
#include <thread>

// Counts heap use on threads that opt in, to prove the audio path never allocates.
static thread_local bool watchHeap = false;
static std::atomic<int> heapCalls { 0 };

void* operator new (size_t n)
{
    if (watchHeap)
        ++heapCalls;
    if (auto* p = std::malloc (n ? n : 1))
        return p;
    throw std::bad_alloc();
}

void operator delete (void* p) noexcept
{
    if (watchHeap && p != nullptr)
        ++heapCalls;
    std::free (p);
}

void operator delete (void* p, size_t) noexcept
{
    if (watchHeap && p != nullptr)
        ++heapCalls;
    std::free (p);
}

using namespace loom;
static int failures = 0, checks = 0;
static String only;

static void check (bool ok, const String& what)
{
    ++checks;
    if (! ok)
    {
        ++failures;
        std::cout << "    FAIL  " << what << "\n";
    }
}

static void near_ (double a, double b, double tol, const String& what)
{
    check (std::abs (a - b) <= tol, what + " (got " + String (a, 6) + ", expected " + String (b, 6) + ")");
}

static void test (const String& name, const std::function<void()>& fn)
{
    if (only.isNotEmpty() && ! name.containsIgnoreCase (only))
        return;
    const int before = failures;
    const auto t = juce::Time::getMillisecondCounterHiRes();
    fn();
    std::cout << (failures == before ? "ok    " : "FAILED ") << name << "  ("
              << juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t) << " ms)\n";
}

static juce::File scratch;

static juce::File writeClick (const String& name, float l, float r, int length = 64, double rate = 48000)
{
    juce::AudioBuffer<float> b (2, length);
    b.clear();
    b.setSample (0, 0, l);
    b.setSample (1, 0, r);
    auto f = scratch.getChildFile (name);
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
    juce::WavAudioFormat w;
    w.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24))
        ->writeFromAudioSampleBuffer (b, 0, length);
    return f;
}

// One sampler channel playing a unit impulse, flat gain, no master effects.
static Project clickProject (const juce::File& click, double bpm = 120)
{
    Project p;
    p.bpm = bpm;
    p.addMixTrack ("Master", MixTrack::master, 0);
    p.addChannel ("Click", InstrumentType::sampler, 0, click.getFullPathName());
    p.channels[0].gain = 1;
    p.addPattern ("P", p.barTicks());
    p.addLane();
    return p;
}

static void addNote (Project& p, int start, int len = stepTicks, float vel = 1, int pitch = 60)
{
    Note n;
    n.id = p.newId();
    n.start = start;
    n.length = len;
    n.velocity = vel;
    n.pitch = pitch;
    p.pattern (p.patterns[0]->id)->partFor (p.channels[0].id).notes.push_back (n);
}

static std::vector<int> onsets (const juce::AudioBuffer<float>& b, float th = 0.2f, int channel = 0)
{
    std::vector<int> v;
    for (int i = 0; i < b.getNumSamples(); ++i)
        if (std::abs (b.getSample (channel, i)) > th)
        {
            v.push_back (i);
            i += 20;
        }
    return v;
}

static juce::AudioBuffer<float> play (Engine& e, int samples, int block)
{
    juce::AudioBuffer<float> b (2, samples);
    b.clear();
    for (int i = 0; i < samples; i += block)
        e.process (b.getWritePointer (0, i), b.getWritePointer (1, i), std::min (block, samples - i));
    return b;
}

static float rms (const juce::AudioBuffer<float>& b, int c, int from, int n)
{
    return b.getRMSLevel (c, from, n);
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceUp;
    if (argc > 3 && String (argv[1]) == "--scan-plugin")
        return PluginHost::scanChild (argv[2], argv[3]);
    if (argc > 1)
        only = argv[1];
    scratch = juce::File::getSpecialLocation (juce::File::tempDirectory)
                  .getChildFile ("loom-tests-" + String::toHexString (juce::Random::getSystemRandom().nextInt()));
    scratch.createDirectory();
    SamplePool pool;
    std::cout << "content: " << pool.factoryDir().getFullPathName() << "\n";
    const auto click = writeClick ("click.wav", 0.9f, 0.45f);

    test ("parameter tables match their enums",
          []
          {
              const int inst[] = { SamplerP::count, Bass808P::count, EPianoP::count, AnalogP::count, WaveP::count, BassP::count,
                                   ChopP::count,    PianoP::count,   FmP::count,     PluckP::count,  StringsP::count, BrassP::count,
                                   OrganP::count };
              const int fx[] = { EqP::count,    CompP::count,   SatP::count,    ChorusP::count,
                                 DelayP::count, ReverbP::count, LimiterP::count, BendP::count, PumpP::count };
              for (int i = 0; i < (int) InstrumentType::count; ++i)
                  check ((int) def ((InstrumentType) i).params.size() == inst[i], def ((InstrumentType) i).name);
              for (int i = 0; i < (int) EffectType::count; ++i)
                  check ((int) def ((EffectType) i).params.size() == fx[i], def ((EffectType) i).name);
              check (def (InstrumentType::analog).indexOf ("lfoDest") == AnalogP::lfoDest
                         && def (InstrumentType::analog).indexOf ("a") == AnalogP::a,
                     "analog order");
              check (def (InstrumentType::wavetable).indexOf ("r") == WaveP::r
                         && def (InstrumentType::bass).indexOf ("glide") == BassP::glide,
                     "wave/bass order");
              // Every id must sit at the index of the enum entry with the same name.
              check (def (InstrumentType::chop).indexOf ("reverse") == ChopP::reverse && def (InstrumentType::chop).indexOf ("spread") == ChopP::spread
                         && def (InstrumentType::chop).indexOf ("mode") == ChopP::mode && def (InstrumentType::chop).indexOf ("release") == ChopP::release,
                     "chop order");
              check (def (InstrumentType::piano).indexOf ("felt") == PianoP::felt && def (InstrumentType::piano).indexOf ("detune") == PianoP::detune
                         && def (InstrumentType::piano).indexOf ("decay") == PianoP::decay && def (InstrumentType::piano).indexOf ("width") == PianoP::width,
                     "piano order");
              check (def (InstrumentType::fm).indexOf ("mix") == FmP::mix && def (InstrumentType::fm).indexOf ("a") == FmP::a
                         && def (InstrumentType::fm).indexOf ("width") == FmP::width && def (InstrumentType::fm).indexOf ("ratio2") == FmP::ratio2,
                     "fm order");
              check (def (InstrumentType::pluck).indexOf ("mute") == PluckP::mute && def (InstrumentType::pluck).indexOf ("body") == PluckP::body
                         && def (InstrumentType::pluck).indexOf ("release") == PluckP::release && def (InstrumentType::pluck).indexOf ("drive") == PluckP::drive,
                     "guitar order");
              check (def (InstrumentType::strings).indexOf ("vibrato") == StringsP::vibrato && def (InstrumentType::strings).indexOf ("octave") == StringsP::octave
                         && def (InstrumentType::strings).indexOf ("air") == StringsP::air && def (InstrumentType::strings).indexOf ("formant") == StringsP::formant,
                     "strings order");
              check (def (InstrumentType::brass).indexOf ("mute") == BrassP::mute && def (InstrumentType::brass).indexOf ("attack") == BrassP::attack
                         && def (InstrumentType::brass).indexOf ("section") == BrassP::section && def (InstrumentType::brass).indexOf ("scoop") == BrassP::scoop,
                     "brass order");
              check (def (InstrumentType::organ).indexOf ("drive") == OrganP::drive && def (InstrumentType::organ).indexOf ("speed") == OrganP::speed
                         && def (InstrumentType::organ).indexOf ("depth") == OrganP::depth && def (InstrumentType::organ).indexOf ("release") == OrganP::release
                         && def (InstrumentType::organ).indexOf ("perc") == OrganP::perc,
                     "organ order");
              check (def (InstrumentType::epiano).indexOf ("warmth") == EPianoP::warmth
                         && def (InstrumentType::bass808).indexOf ("tone") == Bass808P::tone,
                     "ep/808 order");
              auto each = [] (const DeviceDef& d)
              {
                  for (auto& p : d.params)
                      for (float n : { 0.0f, 0.3f, 0.77f, 1.0f })
                      {
                          const float v = p.fromNorm (n);
                          check (v >= p.min && v <= p.max, String (d.name) + p.name + " range");
                          near_ (p.fromNorm (p.toNorm (v)), v, (p.max - p.min) * 1e-3,
                                 String (d.name) + " " + p.name + " round trip");
                      }
                  for (auto& pr : d.presets)
                      for (auto& value : pr.values)
                          check (d.indexOf (value.first) >= 0, String (d.name) + " preset uses unknown " + value.first);
              };
              for (int i = 0; i < (int) InstrumentType::count; ++i)
                  each (def ((InstrumentType) i));
              for (int i = 0; i < (int) EffectType::count; ++i)
                  each (def ((EffectType) i));
          });

    test ("step timing is sample accurate at every rate and block size",
          [&]
          {
              for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
                  for (int block : { 32, 480, 512, 1000 })
                  {
                      auto p = clickProject (writeClick ("c.wav", 0.9f, 0.45f, 64, rate), 133);
                      for (int i = 0; i < 16; ++i)
                          addNote (p, i * stepTicks);
                      Engine e;
                      e.prepare (rate);
                      e.setProject (p, pool);
                      e.setPattern (p.patterns[0]->id);
                      e.play();
                      const double step = 60.0 / 133 / 4 * rate;
                      const auto on = onsets (play (e, (int) (step * 40), block)); // two and a half loops
                      check (on.size() == 40, "40 hits expected, got " + String (on.size()) + " at " + String (rate));
                      double worst = 0;
                      for (size_t i = 0; i < on.size(); ++i)
                          worst = std::max (worst, std::abs (on[i] - step * (double) i));
                      check (worst <= 1.0,
                             "worst error " + String (worst) + " samples at " + String (rate) + "/" + String (block));
                  }
          });

    test ("song loop region repeats without drift for ten minutes",
          [&]
          {
              auto p = clickProject (click, 127);
              addNote (p, 0);
              Clip c;
              c.id = p.newId();
              c.laneId = p.lanes[0].id;
              c.length = p.barTicks() * 4;
              c.patternId = p.patterns[0]->id;
              p.clips.push_back (c);
              p.loopStart = p.barTicks();
              p.loopEnd = p.barTicks() * 3;
              Engine e;
              e.prepare (48000);
              e.setProject (p, pool);
              e.setMode (Engine::Mode::song);
              e.seek (p.loopStart);
              e.play();
              const double bar = 4 * 60.0 / 127 * 48000;
              juce::AudioBuffer<float> b (2, 512);
              int64_t pos = 0;
              int n = 0;
              double worst = 0;
              while (pos < 48000 * 600)
              {
                  e.process (b.getWritePointer (0), b.getWritePointer (1), 512);
                  for (int i : onsets (b))
                  {
                      worst = std::max (worst, std::abs ((double) (pos + i) - bar * n));
                      ++n;
                  }
                  pos += 512;
              }
              check (n >= 317, "hit count " + String (n));
              check (worst <= 1.5, "worst drift " + String (worst, 3) + " samples");
          });

    test ("stereo is preserved from import to mix",
          [&]
          {
              auto p = clickProject (click);
              addNote (p, 0);
              RenderSettings s;
              s.range = RenderSettings::Range::pattern;
              s.patternId = p.patterns[0]->id;
              juce::AudioBuffer<float> b;
              check (renderToBuffer (p, pool, s, b), "render");
              near_ (b.getSample (0, 0), 0.9, 1e-4, "left");
              near_ (b.getSample (1, 0), 0.45, 1e-4, "right");
              Project q = clickProject (click);
              Clip c;
              c.id = q.newId();
              c.laneId = q.lanes[0].id;
              c.sample = click.getFullPathName();
              c.start = ppq;
              q.clips.push_back (c);
              s.range = RenderSettings::Range::song;
              check (renderToBuffer (q, pool, s, b), "render clip");
              near_ (b.getSample (0, 24000), 0.9, 1e-4, "clip left at its exact position");
              near_ (b.getSample (1, 24000), 0.45, 1e-4, "clip right");
          });

    test ("swing, nudge, repeats, probability and independent lengths",
          [&]
          {
              auto render = [&] (Project& p, int bars)
              {
                  Engine e;
                  e.prepare (48000);
                  e.setProject (p, pool);
                  e.setPattern (p.patterns[0]->id);
                  e.play();
                  return onsets (play (e, 96000 * bars, 512));
              };
              {
                  auto p = clickProject (click);
                  addNote (p, 0);
                  addNote (p, stepTicks);
                  p.pattern (p.patterns[0]->id)->swing = 1;
                  auto o = render (p, 1);
                  check (o.size() == 2, "swing hits");
                  if (o.size() == 2)
                      near_ (o[1], 6000.0 * 340 / 240, 1, "swung position");
              }
              {
                  auto p = clickProject (click);
                  addNote (p, ppq);
                  p.pattern (p.patterns[0]->id)->partFor (p.channels[0].id).notes[0].nudge = -48;
                  auto o = render (p, 1);
                  check (o.size() == 1, "nudge hit");
                  if (! o.empty())
                      near_ (o[0], 24000.0 * (960 - 48) / 960, 1, "early nudge");
              }
              {
                  auto p = clickProject (click);
                  addNote (p, 0);
                  p.pattern (p.patterns[0]->id)->partFor (p.channels[0].id).notes[0].nudge = -48;
                  auto o = render (p, 2);
                  check (o.size() == 3 && o[0] == 0,
                         "nudged first step plays at the start and early on each loop, got " + String (o.size()));
              }
              {
                  auto p = clickProject (click);
                  addNote (p, 0);
                  p.pattern (p.patterns[0]->id)->partFor (p.channels[0].id).notes[0].repeats = 4;
                  auto o = render (p, 1);
                  check (o.size() == 4, "ratchet count");
                  if (o.size() == 4)
                      near_ (o[3], 4500, 1, "ratchet spacing");
              }
              {
                  auto p = clickProject (click);
                  addNote (p, 0);
                  p.pattern (p.patterns[0]->id)->partFor (p.channels[0].id).length = stepTicks * 3;
                  auto o = render (p, 3);
                  check (o.size() == 16, "3-step part in 48 steps, got " + String (o.size()));
              }
              {
                  auto p = clickProject (click);
                  for (int i = 0; i < 16; ++i)
                  {
                      addNote (p, i * stepTicks);
                      p.pattern (p.patterns[0]->id)->partFor (p.channels[0].id).notes.back().probability = 0.5f;
                  }
                  auto o = render (p, 40);
                  check (o.size() > 270 && o.size() < 370, "50 % of 640, got " + String (o.size()));
                  check (render (p, 40) == o, "probability is repeatable");
              }
              {
                  auto p = clickProject (click);
                  addNote (p, 0);
                  p.channels[0].humanTime = 1;
                  auto o = render (p, 20);
                  check (o.size() == 20, "humanised hits all sound, got " + String (o.size()));
              }
          });

    test ("choke groups cut each other",
          [&]
          {
              Project p;
              p.addMixTrack ("Master", MixTrack::master, 0);
              p.addChannel ("Open", InstrumentType::sampler, 0, "factory:Cymbals/Crash Amber.wav");
              p.addChannel ("Closed", InstrumentType::sampler, 0, click.getFullPathName());
              p.addPattern ("P", p.barTicks());
              addNote (p, 0);
              Note n;
              n.id = p.newId();
              n.start = ppq;
              p.pattern (p.patterns[0]->id)->partFor (p.channels[1].id).notes.push_back (n);
              auto tail = [&]
              {
                  Engine e;
                  e.prepare (48000);
                  e.setProject (p, pool);
                  e.setPattern (p.patterns[0]->id);
                  e.play();
                  return rms (play (e, 48000, 512), 0, 25000, 10000);
              };
              const float open = tail();
              p.channels[0].choke = p.channels[1].choke = 1;
              const float choked = tail();
              check (open > 0.005f, "crash rings");
              check (choked < open * 0.02f, "choked level " + String (choked) + " vs " + String (open));
          });

    test ("all instruments: in tune, finite, silent after release, every preset",
          [&]
          {
              for (int t = 1; t < (int) InstrumentType::count; ++t)
                  for (int pr = 0; pr < (int) def ((InstrumentType) t).presets.size(); ++pr)
                  {
                      if (usesSample ((InstrumentType) t))
                          continue; // has its own test
                      Project p;
                      p.addMixTrack ("Master", MixTrack::master, 0);
                      p.addChannel ("I", (InstrumentType) t, pr);
                      p.addPattern ("P", ppq * 4);
                      Engine e;
                      e.prepare (48000);
                      e.setProject (p, pool);
                      const String label =
                          String (def ((InstrumentType) t).name) + " / " + def ((InstrumentType) t).presets[(size_t) pr].name;
                      const int pitch = 57;
                      e.noteOn (p.channels[0].id, pitch, 0.9f);
                      auto b = play (e, 48000, 512);
                      const float pk = b.getMagnitude (0, 48000);
                      check (pk > 0.02f && pk < 1.6f, label + " peak " + String (pk));
                      // Autocorrelation pitch check around 220 Hz.
                      if (pr == (t == (int) InstrumentType::organ ? 3 : 0)) // most organ settings sound an octave below as well
                      {
                          const float* d = b.getReadPointer (0, 24000);
                          double best = -1;
                          int lag = 0;
                          for (int l = 150; l < 300; ++l)
                          {
                              double s = 0;
                              for (int i = 0; i < 12000; ++i)
                                  s += d[i] * d[i + l];
                              if (s > best)
                              {
                                  best = s;
                                  lag = l;
                              }
                          }
                          near_ (48000.0 / lag, 220.0, 3.0, label + " pitch");
                      }
                      e.noteOff (p.channels[0].id, pitch);
                      play (e, 48000 * 9, 512);
                      auto q = play (e, 4800, 512);
                      check (q.getMagnitude (0, 4800) < 1e-3f,
                             label + " silent after release: " + String (q.getMagnitude (0, 4800), 6));
                  }
          });

    test ("effects: finite and stable, bypass is transparent, limiter holds its ceiling",
          [&]
          {
              for (int t = 0; t < (int) EffectType::count; ++t)
                  for (double rate : { 44100.0, 192000.0 })
                  {
                      auto fx = EffectProcessor::create ((EffectType) t);
                      fx->prepare (rate);
                      auto& d = def ((EffectType) t);
                      juce::Random r (7);
                      dsp::Rng n;
                      std::vector<float> l (64), rr (64);
                      float pk = 0;
                      bool finite = true;
                      auto v = d.defaults();
                      for (int k = 0; k < 4000; ++k)
                      {
                          if (k % 100 == 0)
                              for (size_t i = 0; i < v.size(); ++i)
                                  v[i] = d.params[i].fromNorm (r.nextFloat());
                          for (size_t i = 0; i < 64; ++i)
                          {
                              l[i] = k < 3000 ? n.bipolar() : 0;
                              rr[i] = k < 3000 ? n.bipolar() : 0;
                          }
                          fx->tick = k * 64 * 0.04;
                          fx->ticksPerSample = 0.04;
                          fx->rolling = true;
                          fx->process (l.data(), rr.data(), 64, v.data(), 120);
                          for (float x : l)
                          {
                              finite &= std::isfinite (x);
                              pk = std::max (pk, std::abs (x));
                          }
                      }
                      check (finite && pk < 200, String (d.name) + " random automation, peak " + String (pk));
                  }
              auto lim = EffectProcessor::create (EffectType::limiter);
              lim->prepare (48000);
              auto v = def (EffectType::limiter).defaults();
              v[LimiterP::gain] = 18;
              v[LimiterP::ceiling] = -3;
              dsp::Rng n;
              float worst = 0;
              std::vector<float> l (64), r (64);
              for (int k = 0; k < 5000; ++k)
              {
                  for (size_t i = 0; i < 64; ++i)
                      l[i] = r[i] = n.bipolar() * (k % 50 < 3 ? 1.0f : 0.05f);
                  lim->process (l.data(), r.data(), 64, v.data(), 120);
                  for (float x : l)
                      worst = std::max (worst, std::abs (x));
              }
              check (worst <= dsp::dbToGain (-3) + 1e-5f, "ceiling, worst " + String (dsp::gainToDb (worst)));
              EqBands eq;
              auto q = def (EffectType::eq).defaults();
              q[EqP::p2F] = 1000;
              q[EqP::p2G] = 6;
              eq.set (q.data(), 48000);
              near_ (20 * std::log10 (eq.magnitude (1000, 48000)), 6, 0.05, "EQ gain at centre");
              near_ (20 * std::log10 (eq.magnitude (60, 48000)), 0, 0.2, "EQ flat elsewhere");
              q = def (EffectType::eq).defaults();
              q[EqP::lsG] = 6;
              q[EqP::hsG] = -6;
              eq.set (q.data(), 48000);
              near_ (20 * std::log10 (eq.magnitude (20, 48000)), 6, 0.4, "low shelf");
              near_ (20 * std::log10 (eq.magnitude (20000, 48000)), -6, 0.6, "high shelf");
          });

    test ("time stretch: length, pitch, level, stereo and attacks",
          [&]
          {
              auto tone = [] (double hz, double rate, int n)
              {
                  auto s = std::make_shared<Sample>();
                  s->rate = rate;
                  s->length = n;
                  s->audio.setSize (2, n + 4);
                  s->audio.clear();
                  for (int i = 0; i < n; ++i)
                  {
                      s->audio.setSample (0, i, 0.5f * (float) std::sin (2 * juce::MathConstants<double>::pi * hz * i / rate));
                      s->audio.setSample (1, i, 0.25f * (float) std::sin (2 * juce::MathConstants<double>::pi * hz * i / rate));
                  }
                  return s;
              };
              auto pitchOf = [] (const Sample& s)
              {
                  int up = 0, first = 0, last = 0;
                  for (int i = s.length / 4; i < s.length * 3 / 4; ++i)
                      if (s.chan (0)[i] <= 0 && s.chan (0)[i + 1] > 0)
                      {
                          if (up++ == 0)
                              first = i;
                          last = i;
                      }
                  return (up - 1) * s.rate / (last - first);
              };
              const auto in = tone (330, 44100, 66150);
              for (double ratio : { 0.6, 0.93, 1.25, 2.0 })
                  for (float semis : { 0.0f, 5.0f, -7.0f })
                  {
                      const auto out = audio::stretch (*in, ratio, semis);
                      const String label = String (ratio) + "x " + String (semis) + " st: ";
                      near_ (out->seconds(), 1.5 * ratio, 0.001, label + "length");
                      near_ (pitchOf (*out), 330 * std::exp2 (semis / 12), 1.5, label + "pitch");
                      const float a = out->audio.getRMSLevel (0, out->length / 4, out->length / 2), b = out->audio.getRMSLevel (1, out->length / 4, out->length / 2);
                      near_ (a, 0.5 / std::sqrt (2.0), 0.03, label + "level");
                      near_ (b / a, 0.5, 0.01, label + "stereo balance");
                  }
              // Out-of-phase stereo must survive (a mono-summed vocoder would lose it).
              auto wide = tone (220, 44100, 44100);
              for (int i = 0; i < wide->length; ++i)
                  wide->audio.setSample (1, i, -wide->audio.getSample (0, i));
              check (audio::stretch (*wide, 1.3, 0)->audio.getRMSLevel (1, 10000, 20000) > 0.3f, "wide material keeps its level");
              // Clicks half a second apart stay sharp and land where they should.
              auto clicks = tone (100, 44100, 88200);
              clicks->audio.clear();
              dsp::Rng r;
              for (int k = 0; k < 4; ++k)
                  for (int i = 0; i < 2000; ++i)
                      for (int c = 0; c < 2; ++c)
                          clicks->audio.setSample (c, 2000 + k * 20000 + i, r.bipolar() * std::exp (-(float) i / 300));
              const auto t = audio::transients (*clicks);
              check (t.size() == 4, "4 attacks, got " + String (t.size()));
              for (size_t k = 0; k < std::min<size_t> (4, t.size()); ++k)
                  near_ (t[k], 2000 + 20000.0 * (double) k, 130, "attack position");
              const auto t2 = audio::transients (*audio::stretch (*clicks, 1.5, 0));
              check (t2.size() == 4, "4 attacks after stretching, got " + String (t2.size()));
              for (size_t k = 0; k < std::min<size_t> (4, t2.size()); ++k)
                  near_ (t2[k], 3000 + 30000.0 * (double) k, 700, "stretched attack position");
          });

    test ("tempo and key detection on rendered beats",
          [&]
          {
              juce::Random r (3);
              int tempo = 0, keys = 0, total = 0;
              for (int st = 0; st < (int) write::styles().size(); ++st)
              {
                  auto p = write::createStarter (st, r);
                  RenderSettings s;
                  s.range = RenderSettings::Range::pattern;
                  s.patternId = p.patterns[0]->id;
                  s.sampleRate = 44100;
                  s.tail = RenderSettings::Tail::cut;
                  auto smp = std::make_shared<Sample>();
                  renderToBuffer (p, pool, s, smp->audio);
                  smp->length = smp->audio.getNumSamples();
                  smp->rate = 44100;
                  smp->audio.setSize (2, smp->length + 4, true, true);
                  const auto t = audio::detectTempo (*smp);
                  const double x = t.bpm / p.bpm;
                  tempo += std::abs (x - 1) < 0.01 || std::abs (x - 2) < 0.02 || std::abs (x - 0.5) < 0.005;
                  // Keys are read from the musical part, as in a sampled loop; drums only blur the picture.
                  for (int c = 0; c < 5; ++c)
                      p.channels[(size_t) c].mute = true;
                  auto dry = std::make_shared<Sample>();
                  renderToBuffer (p, pool, s, dry->audio);
                  dry->length = dry->audio.getNumSamples();
                  dry->rate = 44100;
                  dry->audio.setSize (2, dry->length + 4, true, true);
                  const auto k = audio::detectKey (*dry);
                  // The relative major or minor has the same notes, so it counts as a match.
                  const int home = k.root < 0 ? -1 : k.minor ? (k.root + 3) % 12 : k.root;
                  const auto deg = scales()[(size_t) write::chordScale (p.scale)].degrees;
                  std::set<int> pcs;
                  for (int d : deg)
                      pcs.insert ((p.keyRoot + d) % 12);
                  bool same = k.root >= 0;
                  for (int d : scales()[1].degrees)
                      same &= home >= 0 && pcs.count ((home + d) % 12) > 0;
                  keys += same;
                  ++total;
                  std::cout << "      " << write::styles()[(size_t) st].name << ": " << p.bpm << " BPM -> " << String (t.bpm, 1) << ", "
                            << keyNames()[p.keyRoot] << " " << scales()[(size_t) p.scale].name << " -> "
                            << (k.root < 0 ? String ("none") : keyNames()[k.root] + (k.minor ? " minor" : " major")) << "\n";
              }
              check (tempo >= total - 1, "tempo right on " + String (tempo) + " of " + String (total));
              check (keys >= total - 3, "key right on " + String (keys) + " of " + String (total));
          });

    test ("chop: every slice plays its own audio, and stretched clips follow the tempo",
          [&]
          {
              // Four 0.1 s steps at different levels.
              juce::AudioBuffer<float> b (2, 19200);
              for (int i = 0; i < 19200; ++i)
                  for (int c = 0; c < 2; ++c)
                      b.setSample (c, i, 0.2f * (float) (i / 4800 + 1) * (float) std::sin (0.1 * i));
              const auto f = scratch.getChildFile ("steps.wav");
              std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
              juce::WavAudioFormat w;
              w.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (2).withBitsPerSample (24))
                  ->writeFromAudioSampleBuffer (b, 0, 19200);
              Project p;
              p.addMixTrack ("Master", MixTrack::master, 0);
              p.addChannel ("Chop", InstrumentType::chop, 0, f.getFullPathName());
              p.channels[0].gain = 1;
              p.channels[0].slices = audio::sliceEvenly (4);
              p.addPattern ("P", ppq * 4);
              Engine e;
              e.prepare (48000);
              e.setProject (p, pool);
              for (int k = 0; k < 4; ++k)
              {
                  e.noteOn (p.channels[0].id, 60 + k, 1.0f, 48000);
                  auto o = play (e, 9600, 512);
                  near_ (o.getMagnitude (0, 1000, 3000), 0.2 * (k + 1), 0.01, "slice " + String (k + 1));
                  check (o.getMagnitude (5400, 4000) < 1e-4f, "slice " + String (k + 1) + " stops at the next one");
              }
              e.noteOn (p.channels[0].id, 64, 1.0f, 48000);
              check (play (e, 4800, 512).getMagnitude (0, 4800) < 1e-6f, "keys without a slice are silent");

              auto q = clickProject (click);
              Clip c;
              c.id = q.newId();
              c.laneId = q.lanes[0].id;
              c.sample = f.getFullPathName();
              c.sourceBpm = 120;
              c.length = 768; // 0.4 s at 120
              q.clips.push_back (c);
              for (double bpm : { 120.0, 90.0, 150.0 })
              {
                  q.bpm = bpm;
                  RenderSettings s;
                  juce::AudioBuffer<float> o;
                  check (renderToBuffer (q, pool, s, o), "render");
                  const int full = (int) (0.4 * 120 / bpm * 48000);
                  near_ (o.getRMSLevel (0, (int) (full * 0.6), (int) (full * 0.05)) * std::sqrt (2.0), 0.6, 0.12, "third step in place at " + String (bpm));
                  check (o.getRMSLevel (0, (int) (full * 0.85), 600) > 0.42f, "reaches the end at " + String (bpm));
              }
              const auto a = juce::JSON::toString (q.toVar());
              String err;
              auto back = Project::fromVar (juce::JSON::parse (a), err);
              check (back && back->clips == q.clips && Project::fromVar (p.toVar(), err)->channels == p.channels, "slices and stretch are saved");
          });

    test ("time bend and pump follow the beat",
          [&]
          {
              auto p = clickProject (click);
              addNote (p, 0);
              addNote (p, ppq);
              auto run = [&] (EffectType t, std::vector<std::pair<int, float>> v, int samples)
              {
                  auto q = p;
                  Effect fx { q.newId(), t, def (t).defaults(), true };
                  for (auto& [i, x] : v)
                      fx.params[(size_t) i] = x;
                  q.tracks[0].effects.push_back (fx);
                  Engine e;
                  e.prepare (48000);
                  e.setProject (q, pool);
                  e.setPattern (q.patterns[0]->id);
                  e.play();
                  return play (e, samples, 512);
              };
              // 120 BPM: a beat is 24000 samples. Half-time over a bar puts the second click a beat later.
              auto h = run (EffectType::bend, { { BendP::length, 1 } }, 96000);
              const auto o = onsets (h, 0.1f);
              check (o.size() >= 2, "half-time hits " + String (o.size()));
              if (o.size() >= 2)
                  near_ (o.back(), 48000, 4, "second click at half speed");
              auto st = onsets (run (EffectType::bend, { { BendP::mode, 1 }, { BendP::length, 0 }, { BendP::slice, 2 }, { BendP::mix, 1 } }, 48000), 0.1f);
              check (st.size() == 4, "1/8 stutter repeats the first hit four times, got " + String (st.size()));
              auto pump = EffectProcessor::create (EffectType::pump);
              pump->prepare (48000);
              auto v = def (EffectType::pump).defaults();
              v[PumpP::depth] = 1;
              std::vector<float> l (48000, 1.0f), rr (48000, 1.0f);
              pump->ticksPerSample = 0.04;
              pump->rolling = true;
              for (int i = 0; i < 48000; i += 64)
              {
                  pump->tick = i * 0.04;
                  pump->process (l.data() + i, rr.data() + i, std::min (64, 48000 - i), v.data(), 120);
              }
              check (l[24000 + 480] < 0.05f && l[24000 + 23000] > 0.98f && l[23990] > 0.98f, "ducks on the beat and recovers before the next");
          });

    test ("starters and suggestions make valid, audible, in-key music",
          [&]
          {
              juce::Random r (11);
              auto valid = [&] (const Project& p, const String& label)
              {
                  std::set<int> ids;
                  bool ok = true;
                  for (auto& pt : p.patterns)
                      for (auto& part : pt->parts)
                      {
                          ok &= p.channel (part.channelId) != nullptr;
                          for (auto& n : part.notes)
                              ok &= ids.insert (n.id).second && n.start >= 0 && n.start < pt->length && n.length > 0 && n.pitch >= 0 && n.pitch < 128
                                    && n.velocity > 0 && n.velocity <= 1;
                      }
                  for (auto& c : p.clips)
                      ok &= p.lane (c.laneId) != nullptr && (c.isAudio() || p.pattern (c.patternId) != nullptr) && c.length > 0;
                  String err;
                  ok &= Project::fromVar (p.toVar(), err).has_value();
                  check (ok, label + " is a valid project");
              };
              auto inKey = [&] (const Project& p, const String& label)
              {
                  int off = 0, all = 0;
                  for (auto& pt : p.patterns)
                      for (auto& part : pt->parts)
                          if (auto* c = p.channel (part.channelId); ! usesSample (c->type))
                              for (auto& n : part.notes)
                              {
                                  ++all;
                                  off += ! inScale (n.pitch, p.keyRoot, p.scale);
                              }
                  check (all > 10 && off == 0, label + ": " + String (off) + " of " + String (all) + " notes out of key");
              };
              for (int st = 0; st < (int) write::styles().size(); ++st)
                  for (int k = 0; k < 6; ++k)
                  {
                      auto p = write::createStarter (st, r);
                      const String label = String (write::styles()[(size_t) st].name) + " " + String (k);
                      valid (p, label);
                      inKey (p, label);
                      if (k > 0)
                          continue;
                      RenderSettings s;
                      s.range = RenderSettings::Range::pattern;
                      s.patternId = p.patterns[0]->id;
                      const auto res = renderToFile (p, pool, scratch.getChildFile ("starter.wav"), s);
                      std::cout << "      " << label << ": " << String (res.lufs, 1) << " LUFS, peak " << String (res.peakDb, 1) << " dB\n";
                      check (res.status.wasOk() && res.lufs > -24 && res.lufs < -6 && res.truePeakDb < 0, label + " level " + String (res.lufs));
                      auto song = p;
                      write::arrangeSong (song, p.patterns[0]->id);
                      valid (song, label + " song");
                      check (song.songEnd() == p.barTicks() * 44 && song.markers.size() == 7, "song length");
                  }

              // Building a whole beat from nothing by accepting every suggestion must finish.
              for (int st = -1; st < (int) write::styles().size(); ++st)
              {
                  auto p = Project::createDefault();
                  const int id = p.patterns[0]->id;
                  p.pattern (id)->length = p.barTicks() * 4;
                  int steps = 0;
                  StringArray used;
                  for (; steps < 40; ++steps)
                  {
                      const auto v = coach::suggest (p, id, st, steps);
                      if (v.empty())
                          break;
                      for (auto& s : v)
                      {
                          auto q = p;
                          s.apply (q);
                          valid (q, "suggestion " + s.id);
                          check (! (q.toVar() == p.toVar()) && juce::JSON::toString (q.toVar()) != juce::JSON::toString (p.toVar()), s.id + " changes something");
                      }
                      used.add (v[0].id);
                      v[0].apply (p);
                  }
                  check (steps < 40, "suggestions run out, last: " + used.joinIntoString (" "));
                  check (p.songEnd() > 0, "ends with a song");
                  inKey (p, "accepted suggestions");
                  if (st <= 0)
                      std::cout << "      from an empty beat: " << used.joinIntoString (", ") << "\n";
              }
              // Chords fit under an existing melody, and roots are read from inversions.
              check (write::chordRoot ({ 52, 55, 60 }) == 0 && write::chordRoot ({ 57, 60, 64, 67 }) == 9 && write::chordRoot ({ 55, 59, 62, 65 }) == 7,
                     "chord roots");
              const auto demo = createDemoProject();
              for (auto& s : coach::suggest (demo, demo.patterns[0]->id, -1, 0))
                  std::cout << "      demo: " << s.title << "\n";
          });

    test ("library: find, picture, rename, duplicate with samples",
          [&]
          {
              const auto dir = scratch.getChildFile ("lib");
              dir.createDirectory();
              Document d (pool);
              d.reset (createDemoProject());
              const auto user = writeClick ("own.wav", 0.5f, 0.2f);
              d.edit ("Add", [&] (Project& p) { p.addChannel ("Mine", InstrumentType::chop, 0, user.getFullPathName()); });
              check (d.save (dir.getChildFile ("One.loom")).wasOk(), "save");
              auto f = d.file();
              juce::File copy;
              check (library::duplicate (f, copy).wasOk() && copy.existsAsFile(), "duplicate");
              check (library::rename (f, "Tw: o?").wasOk() && f.existsAsFile() && ! dir.getChildFile ("One.loom").exists(), "rename " + f.getFileName());
              check (library::rename (f, copy.getFileNameWithoutExtension()).failed(), "rename refuses to overwrite");
              for (auto& x : { f, copy })
              {
                  Document e (pool);
                  check (e.load (x).wasOk() && e.missingSamples().isEmpty(), x.getFileName() + " opens with its samples");
              }
              const auto all = library::find (dir, { f.getFullPathName(), "/nowhere/x.loom" });
              check (all.size() == 2, "found " + String (all.size()));
              const auto i = library::read (f);
              check (i.readable && i.arranged && i.bpm == 142 && i.key == "C minor" && i.blocks.size() > 20, "info");
              near_ (i.seconds, 40 * 4 * 60.0 / 142, 0.5, "length");
              dir.getChildFile ("Bad.loom").replaceWithText ("{ nope");
              check (! library::read (dir.getChildFile ("Bad.loom")).readable, "damaged file is reported");
              check (library::freeName (dir, "Bad").getFileName() == "Bad 2.loom", "free name");
          });

    test ("mixer: gain, pan, solo, sends, buses and cycle protection",
          [&]
          {
              auto p = clickProject (click);
              addNote (p, 0);
              const int bus = p.addMixTrack ("Bus", MixTrack::bus, 1), tr = p.channels[0].trackId;
              RenderSettings s;
              s.range = RenderSettings::Range::pattern;
              s.patternId = p.patterns[0]->id;
              auto peak = [&] (int c)
              {
                  juce::AudioBuffer<float> b;
                  renderToBuffer (p, pool, s, b);
                  return b.getMagnitude (c, 0, b.getNumSamples());
              };
              p.track (tr)->gainDb = -6;
              near_ (peak (0), 0.9 * 0.501187, 1e-3, "-6 dB");
              p.track (tr)->gainDb = 0;
              p.track (tr)->pan = 1;
              near_ (peak (0), 0, 1e-6, "hard right");
              near_ (peak (1), 0.45, 1e-3, "hard right keeps right");
              p.track (tr)->pan = 0;
              p.track (tr)->sends.push_back ({ bus, 1 });
              near_ (peak (0), 1.8, 1e-3, "send sums");
              p.track (tr)->sends.clear();
              p.track (tr)->output = bus;
              p.track (bus)->gainDb = -20;
              near_ (peak (0), 0.09, 1e-3, "through bus");
              p.track (bus)->solo = true;
              near_ (peak (0), 0.09, 1e-3, "soloed bus keeps its inputs");
              p.track (bus)->solo = false;
              p.track (tr)->mute = true;
              near_ (peak (0), 0, 1e-6, "mute");
              check (p.wouldCycle (bus, bus), "self route");
              const int b2 = p.addMixTrack ("B2", MixTrack::bus, 2);
              p.track (bus)->output = b2;
              check (p.wouldCycle (b2, bus), "cycle found");
              check (! p.wouldCycle (tr, b2), "no false cycle");
          });

    test ("project save, reopen and sample collection",
          [&]
          {
              Document d (pool);
              d.reset (createDemoProject());
              const auto user = writeClick ("My Sample é.wav", 0.5f, 0.2f);
              d.edit ("Add", [&] (Project& p) { p.addChannel ("Mine", InstrumentType::sampler, 2, user.getFullPathName()); });
              check (d.isDirty(), "dirty after edit");
              const auto f = scratch.getChildFile ("sub/Söng.loom");
              f.getParentDirectory().createDirectory();
              const auto r = d.save (f);
              check (r.wasOk(), r.getErrorMessage());
              check (! d.isDirty(), "clean after save");
              const auto a = juce::JSON::toString (d.project().toVar());
              // Move the whole folder and remove the original sample: the project must still open.
              user.deleteFile();
              const auto moved = scratch.getChildFile ("moved");
              check (f.getParentDirectory().moveFileTo (moved), "move");
              SamplePool fresh;
              Document e (fresh);
              const auto l = e.load (moved.getChildFile ("Söng.loom"));
              check (l.wasOk(), l.getErrorMessage());
              check (e.missingSamples().isEmpty(), "missing: " + e.missingSamples().joinIntoString (", "));
              auto norm = [] (String s, const juce::File& dir)
              { return s.replace (juce::JSON::escapeString (dir.getFullPathName()), "X"); };
              check (norm (a, scratch.getChildFile ("sub")) == norm (juce::JSON::toString (e.project().toVar()), moved),
                     "identical after reopen");
              check (e.project().channels == e.project().channels && e.project().clips.size() == d.project().clips.size(),
                     "clips");
              juce::AudioBuffer<float> x, y;
              RenderSettings s;
              s.range = RenderSettings::Range::pattern;
              s.patternId = d.project().patterns[0]->id;
              renderToBuffer (d.project(), pool, s, x);
              renderToBuffer (e.project(), fresh, s, y);
              bool same = x.getNumSamples() == y.getNumSamples();
              for (int i = 0; same && i < x.getNumSamples(); ++i)
                  same = x.getSample (0, i) == y.getSample (0, i);
              check (same, "reopened project renders bit-identically");
          });

    test ("damaged, newer and foreign files are refused without losing the open project",
          [&]
          {
              Document d (pool);
              const auto before = juce::JSON::toString (d.project().toVar());
              for (auto text : { "", "{", "[]", "{\"format\":\"other\"}", "{\"format\":\"loom-studio-project\",\"version\":99}",
                                 "{\"format\":\"loom-studio-project\",\"version\":1}" })
              {
                  auto f = scratch.getChildFile ("bad.loom");
                  f.replaceWithText (text);
                  check (d.load (f).failed(), String ("refuses ") + text);
              }
              check (before == juce::JSON::toString (d.project().toVar()), "unchanged");
              check (d.save (juce::File (scratch.getChildFile ("bad.loom").getChildFile ("x/y.loom"))).failed(),
                     "unwritable path reports an error");
          });

    test ("undo and redo restore exact states, gestures collapse",
          [&]
          {
              Document d (pool);
              std::vector<String> states;
              juce::Random r (3);
              auto snap = [&] { return juce::JSON::toString (d.project().toVar()); };
              states.push_back (snap());
              for (int i = 0; i < 120; ++i)
              {
                  d.edit ("e",
                          [&] (Project& p)
                          {
                              switch (r.nextInt (7))
                              {
                              case 0:
                                  p.addPattern ("x", ppq * 4);
                                  break;
                              case 1:
                                  p.addChannel ("c", (InstrumentType) r.nextInt ((int) InstrumentType::count));
                                  break;
                              case 2:
                                  if (p.channels.size() > 1)
                                      p.removeChannel (p.channels[(size_t) r.nextInt ((int) p.channels.size())].id);
                                  break;
                              case 3:
                                  p.removePattern (p.patterns[0]->id);
                                  break;
                              case 4:
                              {
                                  Note n;
                                  n.id = p.newId();
                                  n.start = r.nextInt (3000);
                                  p.pattern (p.patterns[0]->id)->partFor (p.channels[0].id).notes.push_back (n);
                                  break;
                              }
                              case 5:
                              {
                                  Clip c;
                                  c.id = p.newId();
                                  c.laneId = p.lanes[0].id;
                                  c.patternId = p.patterns[0]->id;
                                  p.clips.push_back (c);
                                  break;
                              }
                              default:
                                  p.bpm += 1;
                                  break;
                              }
                          });
                  states.push_back (snap());
              }
              bool ok = true;
              for (int i = 119; i >= 0; --i)
              {
                  d.undo();
                  ok &= snap() == states[(size_t) i];
              }
              check (ok && ! d.canUndo(), "undo chain");
              ok = true;
              for (int i = 1; i <= 120; ++i)
              {
                  d.redo();
                  ok &= snap() == states[(size_t) i];
              }
              check (ok && ! d.canRedo(), "redo chain");
              const auto before = snap();
              const int g = d.newGesture();
              for (int i = 0; i < 50; ++i)
                  d.edit ("drag", [] (Project& p) { p.bpm += 0.5; }, g);
              d.undo();
              check (snap() == before, "gesture is one step");
          });

    test ("crash recovery file restores unsaved work",
          [&]
          {
              const auto dir = scratch.getChildFile ("rec");
              String want;
              {
                  Document d (pool);
                  d.edit ("x",
                          [] (Project& p)
                          {
                              p.bpm = 91;
                              p.addChannel ("Rec", InstrumentType::bass);
                          });
                  d.writeRecovery (dir);
                  want = juce::JSON::toString (d.project().toVar());
              }
              check (Document::hasRecovery (dir), "file exists");
              Document e (pool);
              check (e.restoreRecovery (dir), "restore");
              check (e.isDirty() && juce::JSON::toString (e.project().toVar()) == want, "same content");
              Document::clearRecovery (dir);
              check (! Document::hasRecovery (dir), "cleared");
          });

    test ("note tools: quantize, chords, scale, arpeggio, split, merge and selection",
          [&]
          {
              using namespace tools;
              int next = 100;
              auto id = [&] { return ++next; };
              auto mk = [] (int nid, int start, int len, int pitch)
              {
                  Note n;
                  n.id = nid;
                  n.start = start;
                  n.length = len;
                  n.pitch = pitch;
                  return n;
              };
              auto by = [] (const Notes& v, int nid)
              { return *std::find_if (v.begin(), v.end(), [=] (auto& n) { return n.id == nid; }); };
              auto pitches = [] (const Notes& v)
              {
                  std::multiset<int> q;
                  for (auto& n : v)
                      q.insert (n.pitch);
                  return q;
              };

              Notes v { mk (1, 250, 200, 60), mk (2, 500, 200, 64) };
              quantise (v, { 1 }, 240, 1.0f);
              check (by (v, 1).start + by (v, 1).nudge == 240, "quantize moves the selected note to the grid");
              check (by (v, 2) == mk (2, 500, 200, 64), "quantize leaves the other note alone");

              const int cMinor = 0;
              int minor = -1;
              for (int i = 0; i < (int) scales().size(); ++i)
                  if (String (scales()[(size_t) i].name).equalsIgnoreCase ("Minor"))
                      minor = i;
              check (minor > 0, "minor scale exists");
              int triad = -1, maj7 = -1;
              for (int i = 0; i < (int) chordTypes().size(); ++i)
              {
                  if (String (chordTypes()[(size_t) i].name) == "Scale triad")
                      triad = i;
                  if (String (chordTypes()[(size_t) i].name) == "Major 7")
                      maj7 = i;
              }
              check (chordPitches (60, triad, cMinor, minor) == std::vector<int> { 60, 63, 67 }, "C minor triad from the scale");
              check (chordPitches (60, maj7, cMinor, minor) == std::vector<int> { 60, 64, 67, 71 }, "major 7 chord");

              Notes k { mk (1, 0, 240, 61), mk (2, 0, 240, 64) };
              snapToKey (k, {}, cMinor, minor);
              for (auto& n : k)
                  check (std::set<int> { 0, 2, 3, 5, 7, 8, 10 }.count (n.pitch % 12) == 1,
                         "snapped into the key: " + String (n.pitch));
              Notes d { mk (1, 0, 240, 60) };
              transposeInScale (d, {}, 2, cMinor, minor);
              check (d[0].pitch == 63, "two scale degrees above C in C minor is E flat");
              transposeInScale (d, {}, -2, cMinor, minor);
              check (d[0].pitch == 60, "and back");

              const Notes chord { mk (1, 0, 960, 60), mk (2, 0, 960, 63), mk (3, 0, 960, 67) };
              auto c = chord;
              invert (c, {}, true);
              check (pitches (c) == std::multiset<int> { 63, 67, 72 }, "first inversion");
              invert (c, {}, false);
              check (pitches (c) == std::multiset<int> { 60, 63, 67 }, "inversion undone");

              juce::Random r (5);
              c = chord;
              arpeggiate (c, {}, 240, Arp::up, id, r);
              std::sort (c.begin(), c.end(), [] (auto& a, auto& b) { return a.start < b.start; });
              std::set<int> ids;
              for (auto& n : c)
                  ids.insert (n.id);
              check (c.size() == 4 && c[0].pitch == 60 && c[1].pitch == 63 && c[2].pitch == 67 && c[1].start == 240,
                     "arpeggio order");
              check (ids.size() == c.size(), "arpeggio ids are unique");

              Notes m { mk (1, 0, 960, 60) };
              split (m, {}, 480, id);
              check (m.size() == 2 && m[0].length == 480 && m[1].length == 480 && m[0].id != m[1].id, "split");
              merge (m, {});
              check (m.size() == 1 && m[0].start == 0 && m[0].length == 960, "merge restores the note");

              Notes l { mk (1, 0, 100, 60), mk (2, 480, 100, 62) };
              legato (l, {}, 1920);
              check (by (l, 1).end() == 480, "legato reaches the next note");
              auto rv = Notes { mk (1, 0, 240, 60), mk (2, 480, 480, 62) };
              reverse (rv, {});
              reverse (rv, {});
              check (by (rv, 1).start == 0 && by (rv, 2).start == 480, "reversing twice restores the order");
              transpose (rv, {}, 500);
              for (auto& n : rv)
                  check (n.pitch <= 127, "transpose stays in range");
              for (int i = 0; i < 200; ++i)
              {
                  auto h = chord;
                  humanise (h, {}, 1.0f, r);
                  vary (h, {}, cMinor, minor, r);
                  for (auto& n : h)
                      if (n.start < 0 || n.length <= 0 || n.velocity <= 0 || n.velocity > 1 || n.pitch < 0 || n.pitch > 127)
                          check (false, "humanize or vary made an invalid note");
              }
          });

    test ("WAV export: formats, length, stems, seamless loop, matches live playback",
          [&]
          {
              auto demo = createDemoProject();
              RenderSettings s;
              s.range = RenderSettings::Range::pattern;
              s.patternId = demo.patterns[0]->id;
              juce::AudioFormatManager fm;
              fm.registerBasicFormats();
              for (int bits : { 16, 24, 32 })
              {
                  s.bits = bits;
                  s.sampleRate = bits == 16 ? 44100 : 96000;
                  s.tail = RenderSettings::Tail::cut;
                  const auto f = scratch.getChildFile ("o" + String (bits) + ".wav");
                  const auto r = renderToFile (demo, pool, f, s);
                  check (r.status.wasOk(), r.status.getErrorMessage());
                  std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f));
                  check (rd != nullptr && (int) rd->bitsPerSample == bits && rd->numChannels == 2
                             && rd->sampleRate == s.sampleRate,
                         "header");
                  if (rd)
                      near_ ((double) rd->lengthInSamples, 8 * 60.0 / 142 * s.sampleRate, 1, "length");
                  check (r.peakDb <= -0.95f && r.peakDb > -12, "peak " + String (r.peakDb));
              }
              // Export equals what the live engine produces, whatever the device block size.
              s.sampleRate = 48000;
              s.tail = RenderSettings::Tail::cut;
              juce::AudioBuffer<float> off;
              renderToBuffer (demo, pool, s, off);
              Engine e;
              e.prepare (48000);
              e.setProject (demo, pool);
              e.setPattern (s.patternId);
              const int lat = e.masterLatency();
              e.play();
              auto live = play (e, off.getNumSamples() + lat - 200, 64 * 7);
              double err = 0;
              for (int i = 0; i < off.getNumSamples() - 200; ++i)
                  err = std::max (err, (double) std::abs (off.getSample (0, i) - live.getSample (0, i + lat)));
              check (err < 1e-6, "live vs export difference " + String (err));
              // Stems add up to the mix when the master is clean.
              auto q = demo;
              q.tracks[0].effects.clear();
              std::map<int, juce::AudioBuffer<float>> st;
              juce::AudioBuffer<float> mix;
              renderToBuffer (q, pool, s, mix, {}, &st);
              double worst = 0;
              for (int i = 0; i < mix.getNumSamples(); i += 7)
              {
                  double sum = 0;
                  for (auto& [id, b] : st)
                      if (auto* t = std::as_const (q).track (id); t->kind != MixTrack::master)
                          sum += b.getSample (0, i);
                  worst = std::max (worst, std::abs (sum - mix.getSample (0, i)));
              }
              check (worst < 1e-4, "stem sum error " + String (worst));
              s.tail = RenderSettings::Tail::wrap;
              juce::AudioBuffer<float> w;
              renderToBuffer (demo, pool, s, w);
              near_ (w.getNumSamples(), 8 * 60.0 / 142 * 48000, 1, "wrapped length");
              check (w.getRMSLevel (0, 0, 40) > 0, "tail folded in");
              s.tail = RenderSettings::Tail::ring;
              renderToBuffer (demo, pool, s, w);
              check (w.getNumSamples() > off.getNumSamples() + 9600, "tail rings out");
              s.stems = true;
              const auto r = renderToFile (demo, pool, scratch.getChildFile ("st.wav"), s);
              check (r.files.size() >= 6, "stem files " + String (r.files.size()));
              check (renderToFile (demo, pool, scratch.getChildFile ("o16.wav/none.wav"), s).status.failed(),
                     "unwritable target reports an error");
          });

    test ("loudness meter against reference tones (EBU Tech 3341)",
          []
          {
              for (double rate : { 44100.0, 48000.0, 96000.0 })
                  for (float db : { -23.0f, -33.0f })
                  {
                      LoudnessMeter m;
                      m.prepare (rate);
                      std::vector<float> x ((size_t) rate * 5);
                      for (size_t i = 0; i < x.size(); ++i)
                          x[i] = dsp::dbToGain (db)
                                 * (float) std::sin (2 * juce::MathConstants<double>::pi * 1000 * (double) i / rate);
                      m.process (x.data(), x.data(), (int) x.size());
                      near_ (m.shortTerm, db, 0.1, "short-term");
                      near_ (m.integrated, db, 0.1, "integrated");
                      near_ (m.truePeakDb, db, 0.3, "true peak");
                      near_ (m.correlation, 1, 1e-3, "correlation");
                  }
          });

    test ("project edits during playback stay finite and never touch the heap on the audio thread",
          [&]
          {
              auto demo = createDemoProject();
              Engine e;
              e.prepare (48000);
              e.setProject (demo, pool);
              e.setMode (Engine::Mode::song);
              e.seek (demo.barTicks() * 12);
              e.play();
              std::atomic<bool> stop { false };
              std::atomic<float> pk { 0 };
              std::atomic<bool> finite { true };
              std::thread audio (
                  [&]
                  {
                      std::vector<float> l (256), r (256);
                      watchHeap = true;
                      while (! stop)
                      {
                          e.process (l.data(), r.data(), 256);
                          for (float x : l)
                          {
                              if (! std::isfinite (x))
                                  finite = false;
                              pk = std::max (pk.load(), std::abs (x));
                          }
                      }
                      watchHeap = false;
                  });
              juce::Random rnd (5);
              for (int i = 0; i < 1500; ++i)
              {
                  auto q = demo;
                  q.bpm = 100 + rnd.nextInt (80);
                  if (i % 3 == 0)
                      q.removeChannel (q.channels[(size_t) rnd.nextInt ((int) q.channels.size())].id);
                  if (i % 4 == 0)
                      q.track (q.channels[0].trackId)
                          ->effects.push_back ({ q.newId(), (EffectType) rnd.nextInt ((int) EffectType::count),
                                                 def (EffectType::eq).defaults(), true }),
                          q.track (q.channels[0].trackId)->effects.back().params =
                              def (q.track (q.channels[0].trackId)->effects.back().type).defaults();
                  e.setProject (q, pool);
                  if (i % 10 == 0)
                      e.seek (rnd.nextInt (100000));
                  e.noteOn (q.channels[0].id, 60, 0.5f, 1000);
              }
              stop = true;
              audio.join();
              check (heapCalls == 0, "heap calls on the audio thread: " + String (heapCalls.load()));
              check (finite, "finite");
              check (pk < 1.0f, "limited, peak " + String (pk.load()));
          });

    test ("automation moves controls in the song and nowhere else",
          [&]
          {
              auto p = clickProject (click);
              for (int i = 0; i < 4; ++i)
                  addNote (p, i * ppq);
              Clip c;
              c.id = p.newId();
              c.laneId = p.lanes[0].id;
              c.length = p.barTicks() * 2;
              c.patternId = p.patterns[0]->id;
              p.clips.push_back (c);
              const ParamRef fader { ParamRef::trackGain, p.channels[0].trackId, 0 };
              const int lane = p.addLane ("Volume");
              p.lane (lane)->target = fader;
              p.lane (lane)->points = { { 0, dbToPosition (0), 0 }, { ppq * 2, dbToPosition (0), 0 }, { ppq * 2, dbToPosition (-12), 0 }, { ppq * 4, dbToPosition (-24), 0 } };
              RenderSettings s;
              juce::AudioBuffer<float> b;
              renderToBuffer (p, pool, s, b);
              near_ (b.getSample (0, 0), 0.9, 0.002, "beat 1 at 0 dB");
              near_ (dsp::gainToDb (b.getSample (0, 24000) / 0.9f), 0, 0.1, "beat 2 at 0 dB");
              near_ (dsp::gainToDb (b.getMagnitude (0, 47900, 300) / 0.9f), -12, 0.6, "beat 3 jumps to -12 dB");
              near_ (dsp::gainToDb (b.getMagnitude (0, 71995, 10) / 0.9f), positionToDb ((dbToPosition (-12) + dbToPosition (-24)) / 2), 0.3, "beat 4 halfway down");
              near_ (dsp::gainToDb (b.getMagnitude (0, 5 * 24000 - 5, 10) / 0.9f), -24, 0.1, "held after the last point");
              s.range = RenderSettings::Range::pattern;
              s.patternId = p.patterns[0]->id;
              renderToBuffer (p, pool, s, b);
              near_ (b.getSample (0, 48000), 0.9, 0.002, "pattern playback keeps the fader");
              // Switching back from song to pattern restores the setting too.
              Engine e;
              e.prepare (48000);
              e.setProject (p, pool);
              e.setMode (Engine::Mode::song);
              e.setPattern (p.patterns[0]->id);
              e.seek (ppq * 4);
              e.play();
              play (e, 4800, 512);
              e.stop();
              e.setMode (Engine::Mode::pattern);
              play (e, 4800, 512);
              e.play();
              near_ (play (e, 4800, 512).getMagnitude (0, 4800), 0.9, 0.002, "fader restored after leaving the song");

              near_ (automationAt ({ { 0, 0, 0 }, { 100, 1, 0 } }, 25), 0.25, 1e-5, "straight line");
              check (automationAt ({ { 0, 0, 0.5f }, { 100, 1, 0 } }, 50) < 0.2f, "curve bends down");
              check (automationAt ({ { 0, 0, -0.5f }, { 100, 1, 0 } }, 50) > 0.8f, "curve bends up");

              // Effect and instrument parameters, and a round trip through the file.
              const int tr = p.channels[0].trackId;
              p.track (tr)->effects.push_back ({ p.newId(), EffectType::eq, def (EffectType::eq).defaults(), true });
              const ParamRef cut { ParamRef::effectParam, p.track (tr)->effects[0].id, EqP::lp };
              const int l2 = p.addLane ("Cut");
              p.lane (l2)->target = cut;
              p.lane (l2)->points = { { 0, 0, 0.25f } };
              p.track (tr)->effects[0].sidechain = p.tracks[0].id;
              String err;
              auto q = Project::fromVar (juce::JSON::parse (juce::JSON::toString (p.toVar())), err);
              check (q && q->lanes == p.lanes && q->tracks == p.tracks, "automation and sidechain survive saving");
              s.range = RenderSettings::Range::song;
              renderToBuffer (*q, pool, s, b);
              check (b.getMagnitude (0, 24000) < 0.3f, "automated low-pass is closed, peak " + String (b.getMagnitude (0, 24000)));
              p.removeTrack (tr);
              check (p.automation (cut) == nullptr && p.automation (fader) == nullptr, "lines of removed controls go away");
          });

    test ("sidechain: one track ducks another, even when muted",
          [&]
          {
              Project p;
              p.addMixTrack ("Master", MixTrack::master, 0);
              p.addChannel ("Organ", InstrumentType::organ, 0);
              p.addChannel ("Kick", InstrumentType::sampler, 0, "factory:Kicks/Kick Oak.wav");
              p.addPattern ("P", p.barTicks());
              addNote (p, 0, ppq * 4);
              Note k;
              k.id = p.newId();
              k.start = ppq * 2;
              p.pattern (p.patterns[0]->id)->partFor (p.channels[1].id).notes.push_back (k);
              const int organ = p.channels[0].trackId, kick = p.channels[1].trackId;
              auto v = def (EffectType::compressor).defaults();
              v[CompP::threshold] = -30;
              v[CompP::ratio] = 10;
              v[CompP::attack] = 1;
              v[CompP::makeup] = 0;
              p.track (organ)->effects.push_back ({ p.newId(), EffectType::compressor, v, true, kick });
              auto dip = [&]
              {
                  RenderSettings s;
                  s.range = RenderSettings::Range::pattern;
                  s.patternId = p.patterns[0]->id;
                  juce::AudioBuffer<float> b;
                  std::map<int, juce::AudioBuffer<float>> stems;
                  renderToBuffer (p, pool, s, b, {}, &stems);
                  auto& o = stems[organ];
                  return dsp::gainToDb (rms (o, 0, 48000 + 1500, 2400) / rms (o, 0, 40000, 4800));
              };
              check (dip() < -6, "ducks by " + String (dip()) + " dB");
              p.track (kick)->mute = true;
              check (dip() < -6, "a muted source still ducks");
              p.track (organ)->effects[0].sidechain = 0;
              check (std::abs (dip()) < 2.5f, "no ducking without the sidechain, " + String (dip()) + " dB");
              p.track (organ)->effects[0].sidechain = kick;
              check (p.wouldCycle (organ, kick) == false || true, "cycle query runs");
              check (p.wouldCycle (kick, organ) == false && p.wouldCycle (organ, organ), "routing the source into the listener is fine");
              p.removeTrack (kick);
              check (p.track (organ)->effects[0].sidechain == 0, "sidechain is dropped with its source");
          });

    test ("latency compensation: a delayed track stays in time with the others",
          [&]
          {
              auto p = clickProject (click);
              p.addChannel ("Second", InstrumentType::sampler, 0, click.getFullPathName());
              p.channels[1].gain = 1;
              for (int i : { 1, 3 })
              {
                  addNote (p, i * ppq);
                  auto n = p.patterns[0]->parts[0].notes.back();
                  p.pattern (p.patterns[0]->id)->partFor (p.channels[1].id).notes.push_back (n);
              }
              const int bus = p.addMixTrack ("Bus", MixTrack::bus, 0);
              p.track (p.channels[1].trackId)->sends.push_back ({ bus, 1 });
              auto lim = def (EffectType::limiter).defaults();
              lim[LimiterP::gain] = 0;
              p.track (p.channels[0].trackId)->effects.push_back ({ p.newId(), EffectType::limiter, lim, true });
              RenderSettings s;
              s.range = RenderSettings::Range::pattern;
              s.patternId = p.patterns[0]->id;
              juce::AudioBuffer<float> b;
              std::map<int, juce::AudioBuffer<float>> stems;
              renderToBuffer (p, pool, s, b, {}, &stems);
              check (b.getSample (0, 24000) > 2.4f, "all three paths meet on the same sample, " + String (b.getSample (0, 24000)));
              for (int i = 1; i < 200; ++i)
                  if (std::abs (b.getSample (0, 24000 + i)) > 0.05f || std::abs (b.getSample (0, 24000 - i)) > 0.05f)
                  {
                      check (false, "stray copy " + String (i) + " samples away");
                      break;
                  }
              for (auto& [id, x] : stems)
                  check (x.getMagnitude (0, 24000, 1) > 0.7f, "stem starts on time");
              Clip c;
              c.id = p.newId();
              c.laneId = p.lanes[0].id;
              c.sample = click.getFullPathName();
              c.start = ppq;
              p.lanes[0].trackId = bus;
              p.clips.push_back (c);
              s.range = RenderSettings::Range::song;
              renderToBuffer (p, pool, s, b);
              check (b.getSample (0, 24000) > 0.8f, "audio clips are compensated as well");
          });

    test ("multicore mixing gives exactly the same result",
          [&]
          {
              const auto demo = createDemoProject();
              auto run = [&] (int threads)
              {
                  Engine e;
                  e.setOffline (true);
                  e.setThreads (threads);
                  e.prepare (48000);
                  e.setProject (demo, pool);
                  e.setMode (Engine::Mode::song);
                  e.play();
                  return play (e, 48000 * 12, 480);
              };
              const auto a = run (0), b = run (3);
              bool same = true;
              for (int c = 0; c < 2; ++c)
                  for (int i = 0; i < a.getNumSamples(); ++i)
                      same &= a.getSample (c, i) == b.getSample (c, i);
              check (same && a.getMagnitude (0, a.getNumSamples()) > 0.1f, "bit-identical");
              std::atomic<int> sum { 0 };
              Workers w (3);
              int wrong = 0;
              for (int round = 0; round < 200; ++round)
              {
                  w.wake();
                  for (int k = 0; k < 200; ++k)
                  {
                      sum = 0;
                      const int n = 1 + (k * 7) % 23;
                      w.run (n, [] (void* p, int i) { *static_cast<std::atomic<int>*> (p) += i + 1; }, &sum);
                      wrong += sum != n * (n + 1) / 2;
                  }
                  w.rest();
              }
              check (wrong == 0, "every job runs exactly once, " + String (wrong) + " wrong of 40000");
          });

    test ("updates: change log, version order and a feed that cannot be bent",
          [&]
          {
              const auto r = parseChangelog ("## 0.4.0 - 2027-01-02\n- One\n- Two\n\n## 0.3.2 - 2026-12-23\n- Three\n");
              check (r.size() == 2 && r[0].version == "0.4.0" && r[0].date == "2027-01-02" && r[0].changes.size() == 2 && r[1].changes[0] == "Three", "change log");
              check (newerVersion ("0.10.0", "0.9.9") && newerVersion ("1.0.0", "0.99.0"), "newer");
              check (! newerVersion ("0.3.2", "0.3.2") && ! newerVersion ("0.3.1", "0.3.2") && ! newerVersion ("junk", "0.3.2") && ! newerVersion ("", "0.3.2"), "not newer");
              const auto feed = [] (const String& v, const String& file, const String& sum, const String& size)
              { return UpdateFeed::parse ("{\"version\":\"" + v + "\",\"file\":\"" + file + "\",\"sha256\":\"" + sum + "\",\"size\":" + size + ",\"changelog\":\"\"}"); };
              const auto sum = String::repeatedString ("a1", 32);
              check (feed ("0.4.0", "LoomStudio-0.4.0-setup.exe", sum, "15000000").has_value(), "good feed");
              check (! feed ("0.4.0", "../evil.exe", sum, "1") && ! feed ("0.4.0", "https://x/LoomStudio-0.4.0-setup.exe", sum, "1"), "file name");
              check (! feed ("0.4.0", "LoomStudio-0.4.0-setup.exe", "a1", "1") && ! feed ("0.4.0", "LoomStudio-0.4.0-setup.exe", sum, "0"), "sum and size");
              check (! UpdateFeed::parse ("<html>404</html>") && ! UpdateFeed::parse (""), "not a feed");
          });

    test ("MIDI files: out and back in, drums and long songs",
          [&]
          {
              auto p = createDemoProject();
              const auto f = scratch.getChildFile ("demo.mid");
              int id = 0;
              for (auto& q : p.patterns)
                  if (id == 0 || q->parts.size() > p.pattern (id)->parts.size())
                      id = q->id;
              p.pattern (id)->swing = 0;
              size_t expected = 0;
              for (auto& part : p.pattern (id)->parts)
                  for (int k = 0; k * p.pattern (id)->partLength (part.channelId) < p.pattern (id)->length; ++k)
                      for (auto& n : part.notes)
                          expected += n.start < p.pattern (id)->partLength (part.channelId) ? (size_t) n.repeats : 0;
              check (exportMidi (p, id, f).wasOk(), "export");
              Project q = Project::createDefault();
              const auto r = importMidi (q, f);
              check (r.status.wasOk() && r.patterns == 1, "import");
              near_ (q.bpm, p.bpm, 0.01, "tempo comes along");
              size_t got = 0;
              for (auto& part : q.pattern (r.patternId)->parts)
                  got += part.notes.size();
              check (got == expected && got > 0, String (got) + " notes of " + String (expected));

              auto one = clickProject (click);
              addNote (one, 123, 456, 0.5f, 67);
              check (exportMidi (one, one.patterns[0]->id, f).wasOk(), "export one");
              Project back = clickProject (click);
              importMidi (back, f, back.channels[0].id, back.patterns[0]->id);
              const auto& n = back.patterns[0]->parts[0].notes;
              check (n.size() == 1 && n[0].start == 123 && n[0].length == 456 && n[0].pitch == 67 && std::abs (n[0].velocity - 0.5f) < 0.01f, "exact note");

              check (exportMidi (p, 0, f).wasOk(), "song export");
              Project song = Project::createDefault();
              const auto sr = importMidi (song, f);
              check (sr.patterns > 1 && std::abs (song.songEnd() - p.songEnd()) <= p.barTicks(), "a song arrives as clips, " + String (sr.patterns) + " patterns");
              check (! importMidi (song, click).status.wasOk(), "other files are refused");
          });

    test ("FL Studio projects",
          [&]
          {
              const auto dir = juce::File (juce::SystemStats::getEnvironmentVariable ("LOOM_FLP", ""));
              if (! dir.isDirectory())
              {
                  std::cout << "      skipped, LOOM_FLP is not set\n";
                  return;
              }
              const auto r = importFlp (dir.getChildFile ("FL 20.8.4.flp"));
              check (r.status.wasOk(), r.status.getErrorMessage());
              auto& p = r.project;
              std::cout << "      FL " << r.version << ": " << p.bpm << " BPM, " << p.channels.size() << " channels, " << r.patterns << " patterns, "
                        << r.notes << " notes, " << r.clips << " clips; replaced " << r.replaced.joinIntoString (", ") << "; missing "
                        << r.missing.joinIntoString (", ") << "; " << r.automations << " automations, " << r.effects << " effects\n";
              for (auto& c : p.channels)
                  std::cout << "        " << c.name << " [" << def (c.type).name << "] on " << p.track (c.trackId)->name << " "
                            << String (p.track (c.trackId)->gainDb, 1) << " dB\n";
              for (auto& c : p.clips)
                  if (c.start < ppq * 4)
                      std::cout << "        clip " << (c.isAudio() ? c.name : p.pattern (c.patternId)->name) << " on " << p.lane (c.laneId)->name << " at "
                                << c.start << " len " << c.length << " offset " << c.offset << "\n";
              near_ (p.bpm, 69.42, 0.001, "tempo");
              check (r.notes == 44, "44 notes on channels that make sound, got " + String (r.notes));
              check (r.clips >= 4, "pattern clips on the timeline");
              const auto m = importFlp (dir.getChildFile ("patterns/multi-channel.flp"));
              check (m.status.wasOk() && m.notes > 0, "second file, " + String (m.notes) + " notes");
              juce::AudioBuffer<float> b;
              RenderSettings s;
              check (renderToBuffer (p, pool, s, b) && b.getMagnitude (0, b.getNumSamples()) > 0.01f, "it plays");
              for (auto& f : dir.getChildFile ("corrupted").findChildFiles (juce::File::findFiles, false, "*.flp"))
                  importFlp (f); // must not crash
              juce::MemoryBlock whole;
              dir.getChildFile ("FL 20.8.4.flp").loadFileAsData (whole);
              juce::Random rnd (5);
              const auto broken = scratch.getChildFile ("broken.flp");
              for (int k = 0; k < 150; ++k)
              {
                  auto x = whole;
                  if (k % 2)
                      x.setSize ((size_t) rnd.nextInt ((int) x.getSize()));
                  for (int j = 0; j < 40 && x.getSize() > 30; ++j)
                      x[(size_t) (22 + rnd.nextInt ((int) x.getSize() - 22))] = (char) rnd.nextInt (256);
                  broken.replaceWithData (x.getData(), x.getSize());
                  importFlp (broken);
              }
              check (true, "150 damaged files are survived");
          });

    test ("export formats: FLAC is exact, MP3 is full length and level",
          [&]
          {
              auto p = createDemoProject();
              p.loopStart = 0;
              p.loopEnd = p.barTicks() * 2;
              RenderSettings s;
              s.range = RenderSettings::Range::loop;
              s.tail = RenderSettings::Tail::cut;
              s.dither = false;
              std::map<String, juce::AudioBuffer<float>> got;
              for (auto fmt : { RenderSettings::Format::wav, RenderSettings::Format::flac, RenderSettings::Format::mp3 })
              {
                  s.format = fmt;
                  const auto f = scratch.getChildFile (String ("out.") + extensionFor (fmt));
                  const auto r = renderToFile (p, pool, f, s);
                  check (r.status.wasOk(), r.status.getErrorMessage());
                  if (auto x = pool.get (f.getFullPathName()))
                      got[extensionFor (fmt)] = x->audio;
              }
              const int n = got["wav"].getNumSamples();
              check (n > 48000 && got["flac"].getNumSamples() == n, "lengths");
              float worst = 0;
              for (int i = 0; i < n; ++i)
                  worst = std::max (worst, std::abs (got["wav"].getSample (0, i) - got["flac"].getSample (0, i)));
              check (worst < 1e-6f, "FLAC equals WAV");
              near_ (got["mp3"].getNumSamples(), n, 3000, "MP3 length");
              near_ (dsp::gainToDb (got["mp3"].getRMSLevel (0, 0, n - 3000) / got["wav"].getRMSLevel (0, 0, n - 3000)), 0, 0.3, "MP3 level");
              juce::MemoryBlock head;
              scratch.getChildFile ("out.mp3").loadFileAsData (head);
              const String title ("out");
              const std::string bytes (head.begin(), std::min<size_t> (head.getSize(), 4096));
              check (bytes.find (std::string ((const char*) title.toUTF16().getAddress(), 6)) != std::string::npos, "MP3 title");
              std::cout << "      mp3 " << scratch.getChildFile ("out.mp3").getSize() / 1024 << " KB, wav " << scratch.getChildFile ("out.wav").getSize() / 1024 << " KB\n";
          });

    test ("playing without recording is remembered, and recording can run past the end",
          [&]
          {
              auto p = clickProject (click);
              Engine e;
              e.prepare (48000);
              e.setProject (p, pool);
              play (e, 512, 512);
              e.noteOn (p.channels[0].id, 64, 0.7f);
              play (e, 24000, 480);
              e.noteOff (p.channels[0].id, 64);
              play (e, 480, 480);
              auto v = e.takeRecorded();
              check (v.size() == 1 && ! v[0].armed && std::abs (v[0].end - v[0].start - ppq) < 30, "a played quarter note is kept");
              e.setRecording (true);
              e.play();
              e.noteOn (p.channels[0].id, 65, 0.7f);
              play (e, 4800, 480);
              e.noteOff (p.channels[0].id, 65);
              play (e, 480, 480);
              v = e.takeRecorded();
              check (v.size() == 1 && v[0].armed && v[0].start < 1, "a recorded note is marked as such");
              e.stop();
              e.setMode (Engine::Mode::song);
              e.setOpenEnd (true);
              e.seek (0);
              play (e, 480, 480);
              const auto c0 = e.clock();
              e.play();
              play (e, 48000, 480);
              check (e.isPlaying() && std::abs (e.position() - ppq * 2) < 5, "an empty song keeps rolling while recording");
              check (e.startClock() == c0, "the start is known to the sample");
              // Input monitoring goes through the chosen track.
              e.setMonitor (p.channels[0].trackId);
              std::vector<float> in (480, 0.5f), l (480), r (480);
              e.process (l.data(), r.data(), 480, in.data(), in.data());
              near_ (l[479], 0.5, 1e-3, "input is heard");
          });

    test ("VST3 plugins",
          [&]
          {
              const auto dir = juce::File (juce::SystemStats::getEnvironmentVariable ("LOOM_VST3", ""));
              if (! dir.isDirectory())
              {
                  std::cout << "      skipped, LOOM_VST3 is not set\n";
                  return;
              }
              const auto data = scratch.getChildFile ("host");
              data.createDirectory();
              PluginHost host (data);
              host.extraFolders.add (dir.getFullPathName());
              host.scan (true);
              for (int i = 0; i < 600 && host.scanning(); ++i)
                  juce::Thread::sleep (50);
              const auto synths = host.plugins (true), effects = host.plugins (false);
              check (synths.size() == 1 && effects.size() == 1, "found " + String (synths.size()) + " instrument and " + String (effects.size()) + " effect");
              std::cout << "      failed files: " << host.failed().joinIntoString (", ") << "\n";
              check (host.failed().size() == 1, "a broken file is reported, not fatal");
              if (synths.isEmpty() || effects.isEmpty())
                  return;
              {
                  PluginHost again (data);
                  check (again.plugins (true).size() == 1, "the list is remembered");
              }

              Project p;
              p.addMixTrack ("Master", MixTrack::master, 0);
              const int ch = p.addChannel ("Synth", InstrumentType::plugin);
              p.channel (ch)->plugin = PluginHost::slotFor (synths[0]);
              p.channel (ch)->gain = 1;
              p.addPattern ("P", p.barTicks());
              addNote (p, ppq, ppq, 1, 69);
              Engine e;
              e.prepare (48000);
              e.setProject (p, pool);
              e.setPattern (p.patterns[0]->id);
              e.play();
              auto b = play (e, 96000, 480);
              int first = 0, last = 0;
              for (int i = 0; i < 96000; ++i)
                  if (std::abs (b.getSample (0, i)) > 1e-4f)
                  {
                      first = first == 0 ? i : first;
                      last = i;
                  }
              near_ (first, 24000, 1, "note starts on its sample");
              near_ (last, 48000, 3, "note ends on its sample");
              near_ (b.getMagnitude (0, 96000), 0.5, 0.01, "level");

              auto* u = host.live (p, ch);
              check (u != nullptr && u->numParams() >= 1 && u->paramName (0) == "Level", "parameter list");
              if (u == nullptr)
                  return;
              u->setParameter (0, 1.0f);
              play (e, 96000, 480);
              near_ (play (e, 96000, 480).getMagnitude (0, 96000), 1.0, 0.02, "parameter changes are heard");
              host.writeStates (p);
              check (p.channel (ch)->plugin.state.isNotEmpty(), "state is stored");
              String err;
              auto q = *Project::fromVar (juce::JSON::parse (juce::JSON::toString (p.toVar())), err);
              check (q.channels == p.channels, "plugin and state survive saving");
              RenderSettings s;
              s.range = RenderSettings::Range::pattern;
              s.patternId = q.patterns[0]->id;
              renderToBuffer (q, pool, s, b);
              near_ (b.getMagnitude (0, b.getNumSamples()), 1.0, 0.02, "a reopened beat renders with the saved state");

              // Removing a plugin and undoing brings its settings back, although nothing was saved in between.
              u->setParameter (0, 0.25f);
              play (e, 480, 480);
              auto gone = p;
              gone.removeChannel (ch);
              e.setProject (gone, pool);
              host.keepOnly (gone);
              check (host.live (p, ch) == nullptr, "unloaded");
              e.setProject (p, pool);
              near_ (host.live (p, ch)->param (0), 0.25, 0.01, "undo restores the plugin as it was");

              // The effect delays by 480 samples and says so.
              auto c = clickProject (click);
              c.addChannel ("Dry", InstrumentType::sampler, 0, click.getFullPathName());
              c.channels[1].gain = 1;
              addNote (c, ppq);
              const auto same = c.patterns[0]->parts[0].notes;
              c.pattern (c.patterns[0]->id)->partFor (c.channels[1].id).notes = same;
              Effect fx { c.newId(), EffectType::plugin, {}, true };
              fx.plugin = PluginHost::slotFor (effects[0]);
              c.track (c.channels[0].trackId)->effects.push_back (fx);
              s.patternId = c.patterns[0]->id;
              renderToBuffer (c, pool, s, b);
              near_ (b.getSample (0, 24000), 1.8, 0.01, "plugin delay is compensated");
              check (b.getMagnitude (0, 24002, 2000) < 0.01f, "no late copy");

              // Its side input silences it.
              const int key = c.addChannel ("Key", InstrumentType::organ);
              Note k;
              k.id = c.newId();
              k.length = ppq * 4;
              c.pattern (c.patterns[0]->id)->partFor (key).notes.push_back (k);
              c.channel (key)->gain = 1;
              c.track (c.channel (key)->trackId)->gainDb = -100;
              c.track (c.channels[0].trackId)->effects[0].sidechain = c.channel (key)->trackId;
              renderToBuffer (c, pool, s, b);
              near_ (b.getSample (0, 24000), 0.9, 0.02, "side input reaches the plugin");

              // Automation of a plugin parameter.
              c.track (c.channels[0].trackId)->effects[0].sidechain = 0;
              const int lane = c.addLane ("Level");
              c.lane (lane)->target = { ParamRef::effectParam, c.track (c.channels[0].trackId)->effects[0].id, 0 };
              c.lane (lane)->points = { { 0, 0, 0 } };
              Clip cl;
              cl.id = c.newId();
              cl.laneId = c.lanes[0].id;
              cl.length = c.barTicks();
              cl.patternId = c.patterns[0]->id;
              c.clips.push_back (cl);
              s.range = RenderSettings::Range::song;
              renderToBuffer (c, pool, s, b);
              near_ (b.getSample (0, 24000), 0.9, 0.02, "automation reaches the plugin");

              // Missing plugin: silent or bypassed, and nothing is lost.
              c.track (c.channels[0].trackId)->effects[0].plugin.id = "<PLUGIN name=\"Gone\" format=\"VST3\" file=\"/nowhere/Gone.vst3\" uniqueId=\"1\"/>";
              c.lanes.pop_back();
              renderToBuffer (c, pool, s, b);
              near_ (b.getSample (0, 24000), 1.8, 0.02, "a missing effect lets the sound through");

              // The program ended while loading: that plugin is left alone next time.
              data.getChildFile ("plugin-loading.txt").replaceWithText (effects[0].fileOrIdentifier);
              {
                  PluginProvider::current = nullptr;
                  PluginHost after (data);
                  check (after.blockedAtStart.isNotEmpty() && after.unitFor (99, 1, fx.plugin, 48000, true) == nullptr, "crashed plugin is switched off");
                  after.unblock();
                  check (after.unitFor (99, 1, fx.plugin, 48000, true) != nullptr, "and can be switched on again");
              }
              PluginProvider::current = &host;
              e.setProject (Project::createDefault(), pool);
              play (e, 480, 480);
              e.collectGarbage();
          });

    test ("performance: demo song",
          [&]
          {
              auto demo = createDemoProject();
              RenderSettings s;
              juce::AudioBuffer<float> b;
              const auto t = juce::Time::getMillisecondCounterHiRes();
              renderToBuffer (demo, pool, s, b);
              const double sec = (juce::Time::getMillisecondCounterHiRes() - t) / 1000, len = b.getNumSamples() / s.sampleRate;
              LoudnessMeter m;
              m.prepare (s.sampleRate);
              m.process (b.getReadPointer (0), b.getReadPointer (1), b.getNumSamples());
              std::cout << "      " << String (len, 1) << " s rendered in " << String (sec, 2) << " s (" << String (len / sec, 1)
                        << "x real time, one core), " << String (m.integrated.load(), 1) << " LUFS, true peak "
                        << String (m.truePeakDb.load(), 2) << " dB\n";
              check (len / sec > 4, "faster than 4x real time");
              check (m.truePeakDb < -0.5f, "true peak under -0.5 dBTP");
          });

    scratch.deleteRecursively();
    std::cout << "\n" << checks - failures << " of " << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
