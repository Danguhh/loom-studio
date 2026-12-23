#include "DevicePanel.h"
#include "Browser.h"
#include "ParamBinding.h"
#include "../engine/Dsp.h"
#include "../engine/Instruments.h"
#include "../model/AudioTools.h"

namespace loom
{
static constexpr int cellW = 66, cellH = 78, headerH = 42;

// The knobs worth reaching for first. Everything else is behind "All controls".
static std::vector<const char*> mainKnobs (InstrumentType t)
{
    switch (t)
    {
    case InstrumentType::sampler:
        return { "tune", "reverse", "loop", "attack", "release", "cutoff", "reso" };
    case InstrumentType::bass808:
        return { "decay", "glide", "pitchAmt", "click", "harmonics", "drive", "tone" };
    case InstrumentType::epiano:
        return { "warmth", "bell", "bark", "decay", "release", "tremDepth" };
    case InstrumentType::analog:
        return { "wave1", "detune", "cutoff", "reso", "envAmt", "a", "d", "r" };
    case InstrumentType::wavetable:
        return { "table", "position", "posLfo", "detune", "cutoff", "reso", "a", "r" };
    case InstrumentType::bass:
        return { "shape", "sub", "cutoff", "reso", "envAmt", "drive", "glide" };
    case InstrumentType::chop:
        return { "tune", "mode", "reverse", "attack", "release", "cutoff" };
    case InstrumentType::piano:
        return { "bright", "hammer", "felt", "detune", "decay", "release" };
    case InstrumentType::fm:
        return { "index1", "decay1", "index2", "decay2", "mix", "feedback" };
    case InstrumentType::pluck:
        return { "bright", "decay", "position", "mute", "body", "drive" };
    case InstrumentType::strings:
        return { "tone", "ensemble", "octave", "formant", "vibrato", "a", "r" };
    case InstrumentType::brass:
        return { "blare", "mute", "section", "scoop", "vibrato", "attack", "release" };
    case InstrumentType::organ:
        return { "sub", "fund", "octave", "high", "perc", "speed", "drive" };
    default:
        return {};
    }
}

DevicePanel::DevicePanel (Session& x) : s (x)
{
    typeBox.onOpen = [this]
    {
        PopupMenu m;
        auto* c = s.channel();
        if (c == nullptr)
            return;
        fillInstrumentMenu (m, c->type, [this] (InstrumentType t) { s.setInstrument (s.channelId, t, 0); });
        addPluginMenu (m, s, true, [this] (auto& d) { s.setPlugin (s.channelId, d); });
        showMenu (m, typeBox);
    };
    presetBox.onOpen = [this]
    {
        PopupMenu m;
        auto* c = s.channel();
        if (c == nullptr)
            return;
        const int now = matchingPreset();
        for (int i = 0; i < (int) def (c->type).presets.size(); ++i)
            m.addItem (def (c->type).presets[(size_t) i].name, true, i == now,
                       [this, i]
                       {
                           s.setInstrument (s.channelId, s.channel()->type, i);
                           lastPreset = i;
                       });
        showMenu (m, presetBox);
    };
    prev.onClick = [this] { step (-1); };
    next.onClick = [this] { step (1); };
    collapse.onClick = [this]
    {
        if (onCollapse)
            onCollapse();
    };
    more.setTooltip ("Show every control of this instrument, or only the main ones");
    more.toggles().setToggleState (s.settings().getBoolValue ("deviceMore", false), dontSendNotification);
    more.onClick = [this]
    {
        s.settings().setValue ("deviceMore", more.getToggleState());
        rebuild();
        if (onExpand)
            onExpand();
    };
    chop.setTooltip ("Cut this sample into slices you can play and rearrange");
    chop.onClick = [this] { s.convertToChop (s.channelId); };
    sliceBox.setTooltip ("Where the sample is cut");
    sliceBox.onOpen = [this] { sliceMenu(); };
    write.setTooltip ("Puts one note per slice in the pattern, so you can move them around");
    write.onClick = [this]
    {
        s.writeSlices (s.channelId);
        if (s.notify)
            s.notify ("Slices written. Rearrange them in Compose.");
    };
    openPlugin.onClick = [this] { s.openPlugin (s.channelId); };
    autoPlugin.setTooltip ("Draw a line for one of the plugin's controls in Arrange");
    autoPlugin.onClick = [this]
    {
        PopupMenu m;
        addPluginParams (m, s, ParamRef::channelParam, s.channelId);
        showMenu (m, autoPlugin);
    };
    viewport.setViewedComponent (&body, false);
    viewport.setScrollBarsShown (false, true);
    body.setInterceptsMouseClicks (false, true);
    body.addAndMakeVisible (visual);
    for (auto* c : std::initializer_list<Component*> { &typeBox, &presetBox, &prev, &next, &collapse, &viewport, &more })
        addAndMakeVisible (c);
    for (auto* c : std::initializer_list<Component*> { &sliceBox, &chop, &write, &openPlugin, &autoPlugin })
        addChildComponent (c);
    s.listeners.add (this);
    projectChanged();
}

DevicePanel::~DevicePanel()
{
    s.listeners.remove (this);
}

int DevicePanel::matchingPreset() const
{
    if (auto* c = s.channel())
        for (int i = 0; i < (int) def (c->type).presets.size(); ++i)
            if (def (c->type).presetValues (i) == c->params)
                return i;
    return -1;
}

void DevicePanel::step (int d)
{
    auto* c = s.channel();
    if (c == nullptr || c->type == InstrumentType::plugin)
        return;
    const int n = (int) def (c->type).presets.size(), m = matchingPreset(), base = m >= 0 ? m : lastPreset;
    lastPreset = (base + d + n) % n;
    s.setInstrument (c->id, c->type, lastPreset);
    s.audition (s.channelId, s.channel()->root, 0.8f, ppq);
}

void DevicePanel::projectChanged()
{
    auto* c = s.channel();
    if (c == nullptr ? shownChannel != 0 : (shownChannel != c->id || shownType != c->type))
        rebuild();
    if (c != nullptr)
    {
        typeBox.setText (c->type == InstrumentType::plugin ? c->plugin.name : String (def (c->type).name));
        const int m = matchingPreset();
        presetBox.setText (m >= 0 ? String (def (c->type).presets[(size_t) m].name) : "Custom");
        for (auto& k : knobs)
            if (k)
                k->refresh();
        chop.setVisible (c->type == InstrumentType::sampler && c->sample.isNotEmpty());
        sliceBox.setVisible (c->type == InstrumentType::chop && c->sample.isNotEmpty());
        write.setVisible (sliceBox.isVisible());
        sliceBox.setText (String ((int) c->slices.size()) + (c->slices.size() == 1 ? " slice" : " slices"));
    }
    visual.repaint();
    repaint();
}

// Automated knobs move with the song.
void DevicePanel::frame()
{
    if (! isShowing())
        return;
    if (s.isPlaying() && s.engine.mode() == Engine::Mode::song)
        for (auto& k : knobs)
            if (k)
                k->refresh();
    if (auto* c = s.channel(); c != nullptr && c->type == InstrumentType::plugin)
        if (const bool gone = s.plugins->live (s.project(), c->id) == nullptr; gone != shownMissing)
        {
            shownMissing = gone;
            openPlugin.setVisible (! gone);
            autoPlugin.setVisible (! gone);
            repaint();
        }
}

void DevicePanel::rebuild()
{
    knobs.clear();
    sections.clear();
    auto* c = s.channel();
    shownChannel = c != nullptr ? c->id : 0;
    for (auto* x : std::initializer_list<Component*> { &typeBox, &presetBox, &prev, &next, &viewport, &more })
        x->setVisible (c != nullptr && (x == &typeBox || c->type != InstrumentType::plugin));
    for (auto* x : { &openPlugin, &autoPlugin })
        x->setVisible (c != nullptr && c->type == InstrumentType::plugin);
    shownMissing = false;
    for (auto* x : std::initializer_list<Component*> { &sliceBox, &chop, &write })
        x->setVisible (false);
    if (c == nullptr)
        return;
    shownType = c->type;
    auto& d = def (c->type);
    const int id = c->id;
    std::vector<int> order;
    if (expanded())
        for (int i = 0; i < (int) d.params.size(); ++i)
            order.push_back (i);
    else
        for (auto* k : mainKnobs (c->type))
            if (const int i = d.indexOf (k); i >= 0)
                order.push_back (i);
    knobs.resize (d.params.size());
    for (int i : order)
    {
        const String sec = expanded() ? d.params[(size_t) i].section : "";
        auto it = std::find_if (sections.begin(), sections.end(), [&] (auto& q) { return q.name == sec; });
        if (it == sections.end())
        {
            sections.push_back ({ sec, {}, {} });
            it = sections.end() - 1;
        }
        it->params.push_back (i);
        auto k = std::make_unique<Knob>();
        auto shownAs = d.params[(size_t) i];
        if (! expanded() && String (shownAs.id) == "tremDepth")
            shownAs.name = "Tremolo"; // no section title above it here
        bindParam (*k, s, { ParamRef::channelParam, id, i }, shownAs);
        k->tint = theme::track (c->colour);
        body.addAndMakeVisible (*k);
        knobs[(size_t) i] = std::move (k);
    }
    visual.setTooltip (c->type == InstrumentType::sampler ? "Drag the markers to trim the sample"
                        : c->type == InstrumentType::chop
                            ? "Click a slice to hear it. Drag a line to move it, double-click to add one, right-click to remove it."
                            : "The sound of one note. Click to hear it.");
    resized();
}

void DevicePanel::resized()
{
    auto r = getLocalBounds();
    auto h = r.removeFromTop (headerH).reduced (12, 7);
    collapse.setBounds (h.removeFromRight (28));
    const bool narrow = getWidth() < 1000;
    h.removeFromLeft (nameWidth() + 28);
    typeBox.setBounds (h.removeFromLeft (narrow ? 112 : 150));
    h.removeFromLeft (8);
    presetBox.setBounds (h.removeFromLeft (narrow ? 140 : 190));
    h.removeFromLeft (4);
    prev.setBounds (h.removeFromLeft (28));
    next.setBounds (h.removeFromLeft (28));
    h.removeFromRight (4);
    more.setButtonText (narrow ? "" : "All controls");
    more.setBounds (h.removeFromRight (narrow ? 32 : more.idealWidth()));
    h.removeFromLeft (16);
    chop.setBounds (h.withWidth (jmin (h.getWidth(), chop.idealWidth())));
    sliceBox.setBounds (h.removeFromLeft (jmin (106, h.getWidth())));
    h.removeFromLeft (8);
    write.setBounds (h.removeFromLeft (jmin (h.getWidth(), write.idealWidth())));
    viewport.setBounds (r);
    {
        auto b = r.withSizeKeepingCentre (openPlugin.idealWidth() + 8 + autoPlugin.idealWidth(), 32).translated (0, -6);
        openPlugin.setBounds (b.removeFromLeft (openPlugin.idealWidth()));
        autoPlugin.setBounds (b.removeFromRight (autoPlugin.idealWidth()));
    }

    const auto* ch = s.channel();
    const bool wide = ch != nullptr && usesSample (ch->type);
    int needed = 0;
    for (auto& sec : sections)
        needed += (int) sec.params.size() * cellW + 26;
    const int rowsFit = r.getHeight() >= cellH * 2 + 32 ? 2 : 1,
              vw = expanded() ? jlimit (180, wide ? 620 : 340, r.getWidth() * (wide ? 2 : 1) / 5)
                              : jlimit (180, wide ? 1200 : 420, r.getWidth() - needed - 54);
    int x = 14 + vw + 26;
    const int top = expanded() ? 6 : -10;
    for (auto& sec : sections)
    {
        const int n = (int) sec.params.size(), cols = (n + rowsFit - 1) / rowsFit;
        sec.area = { x, top, cols * cellW, 22 };
        for (int i = 0; i < n; ++i)
            knobs[(size_t) sec.params[(size_t) i]]->setBounds (x + (i % cols) * cellW, top + 24 + (i / cols) * cellH, cellW,
                                                               cellH - 8);
        x += cols * cellW + 26;
    }
    const bool scroll = x > r.getWidth();
    body.setSize (jmax (x, r.getWidth()), r.getHeight() - (scroll ? 10 : 0));
    visual.setBounds (14, top + 4, vw, expanded() ? jmin (body.getHeight() - 20, 176) : body.getHeight() - 14);
    if (! expanded())
        visual.setTopLeftPosition (14, 4);
}

void DevicePanel::paint (Graphics& g)
{
    auto& t = theme::c();
    g.fillAll (t.panel);
    auto* c = s.channel();
    if (c == nullptr)
    {
        theme::text (g, "Add a channel to edit its instrument", getLocalBounds(), 13, 400, t.faint, Justification::centred);
        return;
    }
    auto h = getLocalBounds().removeFromTop (headerH).reduced (14, 7);
    g.setColour (theme::track (c->colour));
    g.fillRoundedRectangle (h.removeFromLeft (10).toFloat().withSizeKeepingCentre (10, 10), 2);
    h.removeFromLeft (9);
    theme::text (g, c->name, h.removeFromLeft (nameWidth()), 14, 600, t.text);
    if (c->type == InstrumentType::plugin && shownMissing)
        theme::text (g, c->plugin.name + " is not available on this computer. Its settings are kept with the beat.",
                     viewport.getBounds(), 13, 400, t.warn, Justification::centred);
    const int dx = viewport.getX() - viewport.getViewPositionX();
    for (auto& sec : sections)
        if (expanded())
            theme::text (g, sec.name, sec.area.translated (dx + 6, viewport.getY()), 11.5f, 500, t.faint);
}

void DevicePanel::itemDropped (const SourceDetails& d)
{
    auto t = StringArray::fromTokens (d.description.toString(), "|", "");
    if (s.channel() == nullptr)
        return;
    if (t[0] == "sample")
        s.setSample (s.channelId, t[1]);
    else if (t[0] == "plugin")
    {
        for (auto& x : s.plugins->plugins (true))
            if (x.createIdentifierString() == t[1])
            {
                s.setPlugin (s.channelId, x);
                break;
            }
    }
    else
        s.setInstrument (s.channelId, (InstrumentType) t[1].getIntValue(), t[2].getIntValue());
}

void DevicePanel::filesDropped (const StringArray& f, int, int)
{
    if (s.channel() != nullptr && ! f.isEmpty())
        s.setSample (s.channelId, f[0]);
}

//==============================================================================
void DevicePanel::sliceMenu()
{
    PopupMenu m;
    const int id = s.channelId;
    m.addSectionHeader ("Cut at every hit");
    const std::pair<const char*, float> amounts[] = { { "Only the strong hits", 0.25f }, { "Most hits", 0.5f }, { "Every little hit", 0.8f } };
    for (auto& [n, a] : amounts)
        m.addItem (n, [this, id, a = a] { s.setSlices (id, a, 0); });
    m.addSectionHeader ("Cut into equal parts");
    for (int k : { 4, 8, 16, 32 })
        m.addItem (String (k) + " slices", [this, id, k] { s.setSlices (id, 0, k); });
    if (auto* c = s.channel(); c != nullptr && c->beats > 0)
        if (auto smp = s.pool.get (c->sample))
        {
            const double bpm = c->beats * 60.0 / smp->seconds();
            const auto shown = std::abs (bpm - std::round (bpm)) < 0.05 ? String (roundToInt (bpm)) : String (bpm, 1);
            m.addSeparator();
            m.addItem ("Set the beat to " + shown + " BPM, the likely tempo of the sample",
                       [this, bpm] { s.edit ("Tempo", [&] (Project& p) { p.bpm = std::round (bpm * 10) / 10; }); });
        }
    showMenu (m, sliceBox);
}

//==============================================================================
static float handleX (Rectangle<float> r, float v)
{
    return r.getX() + v * r.getWidth();
}

void DevicePanel::Visual::paint (Graphics& g)
{
    auto& t = theme::c();
    auto r = getLocalBounds().toFloat();
    g.setColour (t.window);
    g.fillRoundedRectangle (r, 4);
    auto* c = s.channel();
    if (c == nullptr)
        return;
    const auto col = theme::track (c->colour);
    auto& p = c->params;
    if (c->type == InstrumentType::chop)
    {
        paintChop (g, *c);
        return;
    }
    if (c->type > InstrumentType::chop)
    {
        paintSound (g, *c);
        return;
    }
    const bool small = getHeight() < 120;
    r.reduce (1, small ? 5.0f : 8.0f);

    if (c->type == InstrumentType::sampler)
    {
        auto smp = s.pool.get (c->sample);
        if (smp == nullptr)
        {
            theme::text (g, c->sample.isEmpty() ? "Drop a sample here" : "Sample is missing", getLocalBounds(), 13, 400,
                         c->sample.isEmpty() ? t.faint : t.warn, Justification::centred);
            return;
        }
        const bool rev = p[SamplerP::reverse] > 0.5f;
        const float a = p[SamplerP::start], b = p[SamplerP::end];
        drawWaveform (g, *smp, r, rev ? smp->length : 0, rev ? 0 : smp->length, col, true);
        const float xa = handleX (r, rev ? 1 - b : a), xb = handleX (r, rev ? 1 - a : b);
        g.setColour (t.window.withAlpha (0.72f));
        g.fillRect (r.withRight (xa));
        g.fillRect (r.withLeft (xb));
        g.setColour (t.text);
        for (float x : { xa, xb })
        {
            const float lx = jlimit (r.getX(), r.getRight() - 1.5f, x);
            g.fillRect (lx, r.getY() - 8, 1.5f, r.getHeight() + 16);
        }
        return;
    }

    auto curve = [&] (Rectangle<float> a, auto&& fn, Colour cc, bool fill)
    {
        if (a.getHeight() < 4)
            return;
        Path q;
        for (int i = 0; i <= 160; ++i)
        {
            const float x = (float) i / 160, y = jlimit (0.0f, 1.0f, (float) fn (x));
            const Point<float> pt (a.getX() + x * a.getWidth(), a.getBottom() - y * a.getHeight());
            if (i == 0)
                q.startNewSubPath (pt);
            else
                q.lineTo (pt);
        }
        if (fill)
        {
            Path f (q);
            f.lineTo (a.getBottomRight());
            f.lineTo (a.getBottomLeft());
            f.closeSubPath();
            g.setColour (cc.withAlpha (0.13f));
            g.fillPath (f);
        }
        g.setColour (cc);
        g.strokePath (q, PathStrokeType (1.7f, PathStrokeType::curved));
    };
    auto label = [&] (Rectangle<float>& a, const String& l) // takes its own line above the curve
    {
        if (a.getHeight() > 4)
            theme::text (g, l, a.removeFromTop (15).toNearestInt(), 11, 400, t.faint);
    };
    r.reduce (12, 2);
    auto top = r.removeFromTop (r.getHeight() * 0.48f), bottom = r.withTrimmedTop (r.getHeight() * 0.12f);
    if (small) // room for one curve only
    {
        bottom = getLocalBounds().toFloat().reduced (13, 6);
        top = {};
    }
    auto adsr = [&] (float a, float d, float sus, float rel)
    {
        const float total = a + d + rel + 250;
        return [=] (float x)
        {
            const float ms = x * total;
            if (ms < a)
                return ms / a;
            if (ms < a + d + 250)
                return sus + (1 - sus) * std::exp (-4.6f * (ms - a) / d);
            const float l = sus + (1 - sus) * std::exp (-4.6f * (d + 250) / d);
            return l * std::exp (-4.6f * (ms - a - d - 250) / rel);
        };
    };
    auto filter = [&] (float hz, float reso)
    {
        return [=] (float x)
        {
            const float f = 20 * std::pow (1000.0f, x), w = f / hz, k = 1.41f - 1.36f * reso,
                        m = 1.0f / std::sqrt ((1 - w * w) * (1 - w * w) + k * k * w * w);
            return 0.55f + 20 * std::log10 (jmax (1.0e-4f, m)) / 60.0f;
        };
    };

    switch (c->type)
    {
    case InstrumentType::bass808:
        label (top, "Pitch");
        curve (
            top, [&] (float x)
            { return 0.12f + 0.8f * p[Bass808P::pitchAmt] / 36.0f * std::exp (-3.0f * x * 200.0f / p[Bass808P::pitchTime]); },
            t.dim, false);
        label (bottom, "Level");
        curve (bottom, [&] (float x) { return std::exp (-4.6f * x * 4000.0f / p[Bass808P::decay]); }, col, true);
        break;
    case InstrumentType::epiano:
        label (top, "Tone");
        curve (
            top,
            [&] (float x)
            {
                const float w = x * 4 * MathConstants<float>::pi;
                return 0.5f + 0.3f * std::sin (w + 1.8f * p[EPianoP::bark] * (std::sin (w) + 0.35f * std::cos (2 * w)))
                       + 0.08f * p[EPianoP::bell] * std::sin (14 * w) + 0.08f * p[EPianoP::body] * std::sin (w * 2);
            },
            t.dim, false);
        label (bottom, "Level");
        curve (bottom, [&] (float x) { return std::exp (-4.6f * x * 8000.0f / p[EPianoP::decay]); }, col, true);
        break;
    case InstrumentType::analog:
        label (top, "Filter");
        curve (top, filter (p[AnalogP::cutoff], p[AnalogP::reso]), t.dim, false);
        label (bottom, "Envelope");
        curve (bottom, adsr (p[AnalogP::a], p[AnalogP::d], p[AnalogP::s], p[AnalogP::r]), col, true);
        break;
    case InstrumentType::bass:
        label (top, "Filter");
        curve (top, filter (p[BassP::cutoff], p[BassP::reso]), t.dim, false);
        label (bottom, "Envelope");
        curve (bottom, adsr (p[BassP::a], p[BassP::d], p[BassP::s], p[BassP::r]), col, true);
        break;
    case InstrumentType::wavetable:
    {
        const auto whole = getLocalBounds().toFloat().reduced (16, 12);
        const int table = roundToInt (p[WaveP::table]);
        float buf[161];
        for (int k = 8; k >= 0; --k)
        {
            const float pos = (float) k / 8, d = (float) k / 8;
            const bool here = roundToInt (p[WaveP::position] * 8) == k;
            wavetablePreview (table, here ? p[WaveP::position] : pos, buf, 160);
            buf[160] = buf[0];
            const auto a = Rectangle<float> (whole.getX() + d * 34, whole.getBottom() - whole.getHeight() * (0.44f + 0.56f * d),
                                             whole.getWidth() - 34, whole.getHeight() * 0.44f);
            curve (
                a, [&] (float x) { return 0.5f + 0.34f * buf[jlimit (0, 160, (int) (x * 160))]; },
                here ? col : t.hover.brighter (0.1f), here);
        }
        break;
    }
    default:
        break;
    }
}

void DevicePanel::Visual::paintSound (Graphics& g, const Channel& c)
{
    if (sound == nullptr || soundType != c.type || soundRoot != c.root || soundParams != c.params)
    {
        soundType = c.type;
        soundRoot = c.root;
        soundParams = c.params;
        constexpr double rate = 24000, seconds = 1.6;
        auto inst = Instrument::create (c.type);
        inst->prepare (rate);
        auto out = std::make_shared<Sample>();
        out->rate = rate;
        out->length = (int) (rate * seconds) / chunkSize * chunkSize;
        out->audio.setSize (1, out->length + 4);
        out->audio.clear();
        NoteEvent on;
        on.pitch = (float) c.root;
        on.duration = (int64_t) (rate * 1.1);
        float l[chunkSize], r[chunkSize], loudest = 0;
        for (int at = 0; at < out->length; at += chunkSize)
        {
            inst->process (l, r, chunkSize, c.params.data(), nullptr, &on, at == 0 ? 1 : 0);
            for (int i = 0; i < chunkSize; ++i)
            {
                const float x = 0.5f * (l[i] + r[i]);
                out->audio.setSample (0, at + i, x);
                loudest = jmax (loudest, std::abs (x));
            }
        }
        out->audio.applyGain (0.95f / jmax (0.01f, loudest));
        out->buildPeaks();
        sound = out;
    }
    drawWaveform (g, *sound, getLocalBounds().toFloat().reduced (10, 8), 0, sound->length, theme::track (c.colour));
}

void DevicePanel::Visual::paintChop (Graphics& g, const Channel& c)
{
    auto& t = theme::c();
    const auto col = theme::track (c.colour);
    auto smp = s.pool.get (c.sample);
    if (smp == nullptr)
    {
        theme::text (g, c.sample.isEmpty() ? "Drop a sample here to chop it" : "Sample is missing", getLocalBounds(), 13, 400,
                     c.sample.isEmpty() ? t.faint : t.warn, Justification::centred);
        return;
    }
    const auto r = getLocalBounds().toFloat();
    const int n = (int) c.slices.size();
    auto xOf = [&] (int i) { return r.getX() + r.getWidth() * (i < n ? c.slices[(size_t) i] : 1.0f); };
    for (int i = 0; i < n; ++i)
    {
        const Rectangle<float> a (xOf (i), r.getY(), xOf (i + 1) - xOf (i), r.getHeight());
        if (i == hoverSlice || i % 2 == 1)
        {
            g.setColour (i == hoverSlice ? t.hover : t.panel.withAlpha (0.7f));
            g.fillRect (a);
        }
    }
    drawWaveform (g, *smp, r.reduced (0, 7), 0, smp->length, col, false);
    for (int i = 0; i < n; ++i)
    {
        const float x = xOf (i);
        if (i > 0)
        {
            g.setColour (dragging == 3 && slice == i ? t.accent : t.text.withAlpha (0.75f));
            g.fillRect (x, r.getY(), 1.0f, r.getHeight());
        }
        if (xOf (i + 1) - x > 17)
            theme::text (g, String (i + 1), Rectangle<float> (x + 4, r.getY() + 2, 24, 13).toNearestInt(), 10.5f, 500, t.text);
    }
}

int DevicePanel::Visual::markerAt (const Channel& c, int x) const
{
    int best = -1;
    float d = 6;
    for (int i = 1; i < (int) c.slices.size(); ++i)
        if (const float k = std::abs (c.slices[(size_t) i] * (float) getWidth() - (float) x); k < d)
        {
            best = i;
            d = k;
        }
    return best;
}

int DevicePanel::Visual::sliceAt (const Channel& c, int x) const
{
    const float p = (float) x / (float) getWidth();
    return (int) (std::upper_bound (c.slices.begin(), c.slices.end(), p) - c.slices.begin()) - 1;
}

void DevicePanel::Visual::playSlice (int i)
{
    auto* c = s.channel();
    auto smp = s.pool.get (c->sample);
    if (smp == nullptr || i < 0)
        return;
    const float a = c->slices[(size_t) i], b = i + 1 < (int) c->slices.size() ? c->slices[(size_t) i + 1] : 1.0f;
    s.audition (c->id, 60 + i, 0.85f, jmax (30, (int) ((b - a) * smp->seconds() * s.project().bpm / 60 * ppq)));
}

void DevicePanel::Visual::mouseUp (const MouseEvent&)
{
    dragging = 0;
    repaint();
}

void DevicePanel::Visual::mouseDoubleClick (const MouseEvent& e)
{
    auto* c = s.channel();
    if (c == nullptr || c->type != InstrumentType::chop || c->sample.isEmpty() || markerAt (*c, e.x) >= 0 || c->slices.size() >= 64)
        return;
    const float x = jlimit (0.0f, 1.0f, (float) e.x / (float) getWidth());
    s.edit ("Add slice",
            [&] (Project& p)
            {
                auto& v = p.channel (s.channelId)->slices;
                v.insert (std::upper_bound (v.begin(), v.end(), x), x);
            });
}

void DevicePanel::Visual::mouseMove (const MouseEvent& e)
{
    auto* c = s.channel();
    if (c != nullptr && c->type == InstrumentType::chop)
    {
        const bool line = markerAt (*c, e.x) >= 0;
        setMouseCursor (line ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
        hoverSlice = line ? -1 : sliceAt (*c, e.x);
        repaint();
        return;
    }
    if (c == nullptr || c->type != InstrumentType::sampler)
    {
        setMouseCursor (MouseCursor::NormalCursor);
        return;
    }
    const auto r = getLocalBounds().toFloat();
    const bool rev = c->params[SamplerP::reverse] > 0.5f;
    const float a = c->params[SamplerP::start], b = c->params[SamplerP::end];
    const bool near =
        std::abs (handleX (r, rev ? 1 - a : a) - (float) e.x) < 7 || std::abs (handleX (r, rev ? 1 - b : b) - (float) e.x) < 7;
    setMouseCursor (near ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
}

void DevicePanel::Visual::mouseDown (const MouseEvent& e)
{
    auto* c = s.channel();
    dragging = 0;
    if (c == nullptr)
        return;
    if (c->type == InstrumentType::chop)
    {
        const int m = markerAt (*c, e.x);
        if (m >= 0 && e.mods.isPopupMenu())
            s.edit ("Remove slice", [&] (Project& p)
                    {
                        auto& v = p.channel (s.channelId)->slices;
                        v.erase (v.begin() + m);
                    });
        else if (m >= 0)
        {
            dragging = 3;
            slice = m;
            gesture = s.doc.newGesture();
        }
        else if (! c->slices.empty())
            playSlice (sliceAt (*c, e.x));
        return;
    }
    if (c->type == InstrumentType::sampler)
    {
        const auto r = getLocalBounds().toFloat();
        const bool rev = c->params[SamplerP::reverse] > 0.5f;
        const float a = c->params[SamplerP::start], b = c->params[SamplerP::end];
        const float da = std::abs (handleX (r, rev ? 1 - a : a) - (float) e.x),
                    db = std::abs (handleX (r, rev ? 1 - b : b) - (float) e.x);
        if (jmin (da, db) < 9)
        {
            dragging = da < db ? 1 : 2;
            gesture = s.doc.newGesture();
            return;
        }
    }
    s.audition (c->id, c->root, 0.85f, ppq);
}

void DevicePanel::Visual::mouseDrag (const MouseEvent& e)
{
    if (dragging == 0)
        return;
    if (dragging == 3)
    {
        s.edit (
            "Move slice",
            [&] (Project& p)
            {
                auto& v = p.channel (s.channelId)->slices;
                const float lo = v[(size_t) slice - 1] + 0.001f, hi = slice + 1 < (int) v.size() ? v[(size_t) slice + 1] - 0.001f : 0.999f;
                if (lo < hi)
                    v[(size_t) slice] = jlimit (lo, hi, (float) e.x / (float) getWidth());
            },
            gesture);
        return;
    }
    s.edit (
        "Trim sample",
        [&] (Project& p)
        {
            auto& v = p.channel (s.channelId)->params;
            float x = jlimit (0.0f, 1.0f, (float) e.x / (float) getWidth());
            if (v[SamplerP::reverse] > 0.5f)
                x = 1 - x;
            if (dragging == 1)
                v[SamplerP::start] = jmin (x, v[SamplerP::end] - 0.002f);
            else
                v[SamplerP::end] = jmax (x, v[SamplerP::start] + 0.002f);
        },
        gesture);
}
}
