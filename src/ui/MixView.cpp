#include "MixView.h"
#include "Browser.h"
#include "ParamBinding.h"
#include <juce_dsp/juce_dsp.h>

namespace loom
{
static const ParamDef panDef { "pan", "Pan", "", -1, 1, 0, 0, Unit::percent },
    sendDef { "send", "Send", "", 0, 1, 0, 0, Unit::percent };

MixView::MixView (Session& x) : s (x)
{
    stripPort.setViewedComponent (&stripBody, false);
    stripPort.setScrollBarsShown (false, true);
    fxPort.setViewedComponent (&fxBody, false);
    fxPort.setScrollBarsShown (true, false);
    stripBody.addAndMakeVisible (addBus);
    addBus.setTooltip ("Add a bus for grouping, sends or parallel processing");
    addBus.onClick = [this]
    {
        int id = 0;
        s.edit ("Add bus",
                [&] (Project& p)
                {
                    int n = 1;
                    for (auto& t : p.tracks)
                        n += t.kind == MixTrack::bus;
                    id = p.addMixTrack ("Bus " + String (n), MixTrack::bus, (int) p.tracks.size());
                });
        s.selectTrack (id);
    };
    addFx.onClick = [this] { addEffectMenu (addFx, s.trackId); };
    resetLoudness.setTooltip ("Restart the integrated loudness and true peak measurement");
    resetLoudness.onClick = [this] { s.engine.loudness.requestReset(); };
    split = std::make_unique<Splitter> (true);
    split->begin = [this] { return inspectorW; };
    split->moved = [this] (int) {};
    auto* sp = split.get();
    sp->begin = [this] { return -inspectorW; };
    sp->moved = [this] (int w)
    {
        inspectorW = jlimit (300, 560, -w);
        s.settings().setValue ("inspectorW", inspectorW);
        resized();
    };
    inspectorW = jlimit (300, 560, s.settings().getIntValue ("inspectorW", 344));
    for (auto* c : std::initializer_list<Component*> { &stripPort, &fxPort, &resetLoudness, sp })
        addAndMakeVisible (c);
    fxBody.addAndMakeVisible (addFx);
    s.listeners.add (this);
    viewChanged();
}

MixView::~MixView()
{
    s.listeners.remove (this);
}

void MixView::projectChanged()
{
    std::vector<int> ids, buses;
    for (auto& t : s.project().tracks)
    {
        ids.push_back (t.id);
        if (t.kind == MixTrack::bus)
            buses.push_back (t.id);
    }
    if (ids != shownTracks || buses != shownBuses)
    {
        shownTracks = ids;
        shownBuses = buses;
        rebuild();
    }
    std::vector<int> fx;
    if (auto* t = s.project().track (s.trackId))
        for (auto& e : t->effects)
        {
            fx.push_back (e.id);
            fx.push_back ((int) e.type);
        }
    if (fx != shownFx || inspected != s.trackId)
    {
        shownFx = fx;
        rebuildInspector();
    }
    for (auto& x : strips)
    {
        x->pan.refresh();
        for (size_t i = 0; i < x->sends.size(); ++i)
        {
            x->sends[i]->refresh();
            x->sends[i]->setVisible (x->showSend (i));
        }
        x->repaint();
    }
    if (masterStrip)
    {
        masterStrip->pan.refresh();
        masterStrip->repaint();
    }
    for (auto& c : cards)
        c->sync();
    repaint();
}

void MixView::viewChanged()
{
    s.engine.watchSpectrum (s.trackId);
    projectChanged();
}

void MixView::rebuild()
{
    strips.clear();
    auto& p = s.project();
    masterStrip = std::make_unique<Strip> (*this, p.tracks[0].id);
    addAndMakeVisible (*masterStrip);
    for (auto kind : { MixTrack::track, MixTrack::bus })
        for (size_t i = 1; i < p.tracks.size(); ++i)
            if (p.tracks[i].kind == kind)
            {
                strips.push_back (std::make_unique<Strip> (*this, p.tracks[i].id));
                stripBody.addAndMakeVisible (*strips.back());
            }
    resized();
}

void MixView::rebuildInspector()
{
    cards.clear();
    inspected = s.trackId;
    if (auto* t = s.project().track (s.trackId))
        for (auto& e : t->effects)
        {
            cards.push_back (std::make_unique<EffectCard> (*this, t->id, e.id));
            fxBody.addAndMakeVisible (*cards.back());
        }
    resized(); // the master has a loudness section above its effects
    fxPort.setViewPosition (0, 0);
}

void MixView::resized()
{
    auto r = getLocalBounds();
    auto insp = r.removeFromRight (inspectorW);
    split->setBounds (r.removeFromRight (6));
    const bool master = s.trackId == s.project().tracks[0].id;
    insp.removeFromTop (master ? 156 : 48);
    resetLoudness.setBounds (getWidth() - 70, 47, 58, 24);
    resetLoudness.setVisible (master);
    fxPort.setBounds (insp);
    layoutInspector();
    if (masterStrip)
        masterStrip->setBounds (r.removeFromRight (stripW + 24));
    r.removeFromRight (6);
    stripPort.setBounds (r);
    const int w = (int) strips.size() * (stripW + 2) + 84;
    addBus.setBounds (w - 76, 8, 68, 28);
    stripBody.setSize (jmax (w, 1), r.getHeight() - (w > r.getWidth() ? 10 : 0));
    if (masterStrip) // keeps every fader on one line when the scrollbar is showing
        masterStrip->setSize (masterStrip->getWidth(), stripBody.getHeight());
    int x = 0;
    for (auto& q : strips)
    {
        q->setBounds (x, 0, stripW, stripBody.getHeight());
        x += stripW + 2;
    }
}

void MixView::layoutInspector()
{
    const int w = fxPort.getMaximumVisibleWidth();
    int y = 0;
    for (auto& c : cards)
    {
        c->setSize (w, 10);
        const int h = c->idealHeight();
        c->setBounds (0, y, w, h);
        y += h + 2;
    }
    addFx.setBounds (14, y + 12, addFx.idealWidth(), 30);
    fxBody.setSize (jmax (1, w), y + 56);
}

void MixView::paint (Graphics& g)
{
    auto& t = theme::c();
    g.fillAll (t.window);
    auto r = getLocalBounds().removeFromRight (inspectorW);
    g.setColour (t.panel);
    g.fillRect (r);
    auto* tr = s.project().track (s.trackId);
    if (tr == nullptr)
        return;
    auto h = r.removeFromTop (48).reduced (16, 0);
    if (tr->kind != MixTrack::master)
    {
        g.setColour (theme::track (tr->colour));
        g.fillRoundedRectangle (h.removeFromLeft (10).toFloat().withSizeKeepingCentre (10, 10), 2);
        h.removeFromLeft (9);
    }
    theme::text (g, tr->name, h, 15, 600, t.text);
    if (tr->kind == MixTrack::master)
    {
        auto& m = s.engine.loudness;
        auto show = [] (float v) { return v < -70 ? String ("-") : String (v, 1); };
        auto b = r.removeFromTop (108).reduced (16, 0);
        theme::text (g, "Loudness", b.removeFromTop (24), 12, 500, t.faint);
        const std::pair<const char*, String> v[] = { { "Short term", show (m.shortTerm) },
                                                     { "Integrated", show (m.integrated) },
                                                     { "True peak", show (m.truePeakDb) } };
        auto row = b.removeFromTop (44);
        const int w = row.getWidth() / 3;
        for (auto& [n, x] : v)
        {
            auto c = row.removeFromLeft (w);
            theme::text (g, x, c.removeFromTop (26), 20, 500,
                         String (n) == "True peak" && m.truePeakDb > -0.1f ? t.record : t.text);
            theme::text (g, n, c, 11.5f, 400, t.faint);
        }
        b.removeFromTop (10);
        auto line = b.removeFromTop (4).toFloat();
        g.setColour (t.hover);
        g.fillRoundedRectangle (line, 2);
        const float c = jlimit (-1.0f, 1.0f, m.correlation.load()), x = line.getCentreX() + c * line.getWidth() / 2;
        g.setColour (c < 0 ? t.warn : t.accent);
        g.fillRoundedRectangle (x - 5, line.getY() - 1, 10, 6, 2);
        auto lb = b.removeFromTop (18);
        theme::text (g, "Out of phase", lb, 11, 400, t.faint);
        theme::text (g, "Stereo", lb, 11, 400, t.faint, Justification::centred);
        theme::text (g, "Mono", lb, 11, 400, t.faint, Justification::centredRight);
    }
}

void MixView::frame()
{
    if (! isShowing())
        return;
    const bool follow = s.isPlaying() && s.engine.mode() == Engine::Mode::song; // automated controls move with the song
    auto feed = [&] (Strip& x)
    {
        if (follow)
        {
            x.pan.refresh();
            if (std::abs (s.reading (x.gainRef()) - x.shownGain) > 0.005f)
                x.repaint();
        }
        if (auto* m = s.engine.meter (x.id))
            if (x.meter.push (m->peakL.exchange (0), m->peakR.exchange (0)))
                x.repaint (x.meterArea.getUnion (x.readout));
    };
    for (auto& x : strips)
        feed (*x);
    if (masterStrip)
        feed (*masterStrip);
    for (auto& c : cards)
        c->tick();
    if (++frames % 6 == 0 && s.trackId == s.project().tracks[0].id)
        repaint (getWidth() - inspectorW, 48, inspectorW, 108);
}

void MixView::addEffectMenu (Component& below, int track)
{
    PopupMenu m;
    for (int i = 0; i < (int) EffectType::count; ++i)
    {
        m.addItem (def ((EffectType) i).name,
                   [this, track, i]
                   {
                       s.edit ("Add effect",
                               [&] (Project& p)
                               {
                                   if (auto* t = p.track (track))
                                   {
                                       Effect e;
                                       e.id = p.newId();
                                       e.type = (EffectType) i;
                                       e.params = def (e.type).defaults();
                                       t->effects.push_back (e);
                                   }
                               });
                       if (s.trackId != track)
                           s.selectTrack (track);
                       fxPort.setViewPosition (0, 100000);
                   });
    }
    addPluginMenu (m, s, false,
                   [this, track] (auto& d)
                   {
                       s.addPluginEffect (track, d);
                       fxPort.setViewPosition (0, 100000);
                   });
    showMenu (m, below);
}

bool MixView::key (const KeyPress& k)
{
    int i = -1;
    for (int n = 0; n < (int) strips.size(); ++n)
        if (strips[(size_t) n]->id == s.trackId)
            i = n;
    const int c = k.getKeyCode();
    if (k.getModifiers().isAnyModifierKeyDown())
        return false;
    if (c == KeyPress::rightKey)
    {
        if (i >= 0 && i + 1 < (int) strips.size())
            s.selectTrack (strips[(size_t) i + 1]->id);
        else
            s.selectTrack (s.project().tracks[0].id);
        return true;
    }
    if (c == KeyPress::leftKey)
    {
        if (i < 0 && ! strips.empty())
            s.selectTrack (strips.back()->id);
        else if (i > 0)
            s.selectTrack (strips[(size_t) i - 1]->id);
        return true;
    }
    auto flip = [&] (const String& n, bool MixTrack::* f)
    {
        const int id = s.trackId;
        s.edit (n,
                [&] (Project& p)
                {
                    auto* t = p.track (id);
                    t->*f = ! (t->*f);
                });
        return true;
    };
    if (c == 'M')
        return flip ("Mute track", &MixTrack::mute);
    if (c == 'S')
        return flip ("Solo track", &MixTrack::solo);
    return false;
}

//==============================================================================
MixView::Strip::Strip (MixView& m, int i) : v (m), id (i)
{
    pan.compact = true;
    bindParam (pan, v.s, { ParamRef::trackPan, id }, panDef);
    pan.tint = theme::c().dim;
    addAndMakeVisible (pan);
    auto* me = track();
    if (me == nullptr || me->kind == MixTrack::master)
        return;
    for (auto& t : v.s.project().tracks)
        if (t.kind == MixTrack::bus && t.id != id && sends.size() < 3 && ! v.s.project().wouldCycle (id, t.id))
        {
            auto k = std::make_unique<Knob>();
            k->compact = true;
            const int bus = t.id;
            auto d = sendDef;
            k->bind (
                d,
                [this, bus]
                {
                    if (auto* q = track())
                        for (auto& x : q->sends)
                            if (x.busId == bus)
                                return x.level;
                    return 0.0f;
                },
                [this, bus] (float x, int g)
                {
                    v.s.edit (
                        "Send level",
                        [&] (Project& p)
                        {
                            auto* q = p.track (id);
                            if (q == nullptr)
                                return;
                            std::erase_if (q->sends, [=] (auto& y) { return y.busId == bus; });
                            if (x > 0.001f)
                                q->sends.push_back ({ bus, x });
                        },
                        g);
                },
                [this] { return v.s.doc.newGesture(); });
            k->tint = theme::track (t.colour);
            k->setTooltip ("Send to " + t.name);
            addAndMakeVisible (*k);
            sends.push_back (std::move (k));
            buses.push_back (bus);
        }
}

// Unused sends stay out of sight until the track is selected.
bool MixView::Strip::showSend (size_t i) const
{
    auto* m = track();
    if (m == nullptr || v.s.trackId == id)
        return true;
    for (auto& x : m->sends)
        if (x.busId == buses[i] && x.level > 0.001f)
            return true;
    return false;
}

void MixView::Strip::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (3);
    name = r.removeFromTop (36).reduced (10, 0);
    const bool master = track() != nullptr && track()->kind == MixTrack::master;
    const int rows = jlimit (3, 8, (getHeight() - 420) / 24 + 3);
    fx = r.removeFromTop (rows * 24 + 6).reduced (6, 2);
    const int most = v.shownBuses.empty() ? 0 : jmin (3, (int) v.shownBuses.size());
    sendArea = r.removeFromTop (most > 0 ? 20 + most * 28 : 0).reduced (10, 0);
    {
        auto q = sendArea.withTrimmedTop (18);
        for (size_t i = 0; i < sends.size(); ++i)
        {
            sends[i]->setBounds (q.removeFromTop (28).removeFromLeft (26).withSizeKeepingCentre (24, 24));
            sends[i]->setVisible (showSend (i));
        }
    }
    out = r.removeFromTop (30).reduced (6, 3);
    auto pr = r.removeFromTop (44);
    pan.setBounds (pr.withSizeKeepingCentre (34, 34));
    auto ms = r.removeFromTop (28).withSizeKeepingCentre (62, 22);
    mute = ms.removeFromLeft (29);
    ms.removeFromLeft (4);
    solo = ms;
    if (master)
        solo = {};
    readout = r.removeFromBottom (28);
    r.reduce (0, 8);
    auto mid = r.withSizeKeepingCentre (master ? 72 : 62, r.getHeight());
    fader = mid.removeFromLeft (30);
    mid.removeFromLeft (10);
    meterArea = mid.withWidth (master ? 26 : 16);
}

void MixView::Strip::paint (Graphics& g)
{
    auto& t = theme::c();
    auto* m = track();
    if (m == nullptr)
        return;
    const bool on = v.s.trackId == id, master = m->kind == MixTrack::master;
    const auto col = master ? t.accent : theme::track (m->colour);
    if (! g.getClipBounds().intersects (getLocalBounds()))
        return;
    g.fillAll (on ? t.raised : t.panel);
    g.setColour (col);
    g.fillRect (0, 0, getWidth(), 3);
    theme::text (g, m->name, name, 13, on ? 600 : 500, m->mute ? t.faint : t.text, Justification::centred);
    auto f = fx;
    const int rows = f.getHeight() / 24;
    const auto mouse = getMouseXYRelative();
    for (int i = 0; i < rows; ++i)
    {
        auto row = f.removeFromTop (24).reduced (0, 1);
        const bool have = i < (int) m->effects.size(), hot = row.contains (mouse) && isMouseOver (true);
        if (have)
        {
            auto& e = m->effects[(size_t) i];
            g.setColour (hot ? t.hover : on ? t.hover.withAlpha (0.55f) : t.raised);
            g.fillRoundedRectangle (row.toFloat(), 3);
            g.setColour (e.on ? t.accent : t.faint);
            g.fillEllipse (row.removeFromLeft (14).toFloat().withSizeKeepingCentre (5, 5).translated (1, 0));
            theme::text (g,
                         i == rows - 1 && (int) m->effects.size() > rows ? "+" + String ((int) m->effects.size() - i) + " more"
                                                                         : e.type == EffectType::plugin ? e.plugin.name : String (def (e.type).name),
                         row, 12, 400, e.on ? t.text : t.faint);
        }
        else if (i == (int) m->effects.size())
        {
            if (hot)
            {
                g.setColour (t.hover);
                g.fillRoundedRectangle (row.toFloat(), 3);
            }
            drawIcon (g, Icon::plus, row.toFloat().withSizeKeepingCentre (12, 12), hot ? t.text : t.faint.withAlpha (0.6f));
        }
    }
    if (! sends.empty())
    {
        bool any = false;
        for (size_t i = 0; i < sends.size(); ++i)
            any |= showSend (i);
        if (any)
            theme::text (g, "Sends", sendArea.withHeight (16), 11, 400, t.faint);
        for (size_t i = 0; i < sends.size(); ++i)
            if (auto* b = showSend (i) ? v.s.project().track (buses[i]) : nullptr)
                theme::text (g, b->name, Rectangle<int> (sendArea.getX() + 32, sends[i]->getY(), sendArea.getWidth() - 30, 24),
                             11.5f, 400, t.dim);
    }
    if (! master)
    {
        auto* o = m->output != 0 ? v.s.project().track (m->output) : nullptr;
        if (out.contains (mouse) && isMouseOver (true))
        {
            g.setColour (t.hover);
            g.fillRoundedRectangle (out.toFloat(), 3);
        }
        theme::text (g, o != nullptr ? o->name : String ("Master"), out, 12, 400, t.dim, Justification::centred);
    }
    auto toggle = [&] (Rectangle<int> r, const char* s, bool x, Colour c)
    {
        g.setColour (x ? c.withAlpha (0.22f) : t.hover.withAlpha (0.6f));
        g.fillRoundedRectangle (r.toFloat(), 3);
        theme::text (g, s, r, 12, 600, x ? c : t.dim, Justification::centred);
    };
    toggle (mute, "M", m->mute, t.warn);
    if (! master)
        toggle (solo, "S", m->solo, t.accent);
    const auto fr = fader.toFloat();
    const float x = fr.getCentreX();
    g.setColour (t.window);
    g.fillRoundedRectangle (x - 2, fr.getY(), 4, fr.getHeight(), 2);
    for (float d : { 6.0f, 0.0f, -6.0f, -12.0f, -24.0f, -40.0f })
    {
        const float y = fr.getBottom() - dbToPosition (d) * fr.getHeight();
        g.setColour (d == 0 ? t.dim : t.faint.withAlpha (0.45f));
        g.fillRect (fr.getX() - 2, y, 6.0f, 1.0f);
        g.fillRect (fr.getRight() - 4, y, 6.0f, 1.0f);
    }
    const float db = shownGain = v.s.reading (gainRef());
    const float y = fr.getBottom() - dbToPosition (db) * fr.getHeight();
    if (v.s.automated (gainRef()))
    {
        g.setColour (t.accent);
        g.fillEllipse (fr.getX() - 9, fr.getY() - 1, 5, 5);
    }
    const Rectangle<float> cap (x - 13, y - 9, 26, 18);
    g.setColour (dragging ? Colour (0xffc9cfd3) : Colour (0xffb0b7bc));
    g.fillRoundedRectangle (cap, 3);
    g.setColour (Colour (0xff2a2f33));
    g.fillRect (cap.getX() + 3, y - 0.75f, cap.getWidth() - 6, 1.5f);
    auto mr = meterArea.toFloat();
    const float w = (mr.getWidth() - 2) / 2;
    drawMeter (g, mr.removeFromLeft (w), meter.level[0], meter.hold[0], true);
    mr.removeFromLeft (2);
    drawMeter (g, mr, meter.level[1], meter.hold[1], true);
    auto rd = readout;
    const float pk = jmax (meter.hold[0], meter.hold[1]);
    theme::text (g, db <= -99 ? "-inf" : String (db, 1), rd.removeFromLeft (rd.getWidth() / 2), 11.5f, 500, t.text,
                 Justification::centred);
    theme::text (g, pk < 1.0e-4f ? String ("-") : String (Decibels::gainToDecibels (pk), 1), rd, 11.5f, 400,
                 pk > 1 ? t.record : t.faint, Justification::centred);
}

void MixView::Strip::mouseMove (const MouseEvent& e)
{
    setTooltip (readout.contains (e.getPosition()) ? "Fader level, and recent peak"
                : fader.contains (e.getPosition()) ? "Double-click for 0 dB, hold Shift for fine control"
                : out.contains (e.getPosition())   ? "Output"
                                                   : "");
    repaint (fx.getUnion (out));
}

void MixView::Strip::mouseDown (const MouseEvent& e)
{
    const auto pos = e.getPosition();
    auto* m = track();
    if (m == nullptr)
        return;
    if (v.s.trackId != id)
        v.s.selectTrack (id);
    m = track();
    if (e.mods.isPopupMenu())
    {
        menu();
        return;
    }
    if (mute.contains (pos))
    {
        v.s.edit ("Mute track", [&] (Project& p) { p.track (id)->mute = ! p.track (id)->mute; });
        return;
    }
    if (solo.contains (pos))
    {
        v.s.edit ("Solo track", [&] (Project& p) { p.track (id)->solo = ! p.track (id)->solo; });
        return;
    }
    if (m->kind != MixTrack::master && out.contains (pos))
    {
        outputMenu();
        return;
    }
    if (fx.contains (pos))
    {
        const int i = (pos.y - fx.getY()) / 24;
        if (i < (int) m->effects.size())
        {
            if (pos.x < fx.getX() + 16)
            {
                const int eid = m->effects[(size_t) i].id;
                v.s.edit ("Bypass effect", [&] (Project& p) { p.effect (eid)->on = ! p.effect (eid)->on; });
            }
            else if (i < (int) v.cards.size())
                v.fxPort.setViewPosition (0, v.cards[(size_t) i]->getY());
        }
        else
            v.addEffectMenu (*this, id);
        return;
    }
    if (fader.expanded (10, 10).contains (pos))
    {
        dragging = true;
        gesture = v.s.doc.newGesture();
        faderStart = dbToPosition (v.s.reading (gainRef()));
        repaint();
    }
}

void MixView::Strip::mouseDrag (const MouseEvent& e)
{
    if (! dragging)
        return;
    const float p = jlimit (
        0.0f, 1.0f,
        faderStart - (float) e.getDistanceFromDragStartY() * (e.mods.isShiftDown() ? 0.15f : 1.0f) / (float) fader.getHeight());
    float db = positionToDb (p);
    if (std::abs (db) < 0.25f)
        db = 0;
    if (p <= 0.001f)
        db = -100;
    v.s.turn (gainRef(), db, "fader", gesture);
}

void MixView::Strip::mouseDoubleClick (const MouseEvent& e)
{
    auto& s = v.s;
    const int i = id;
    if (fader.expanded (10, 10).contains (e.getPosition()))
        s.turn (gainRef(), 0, "fader", 0);
    else if (name.contains (e.getPosition()) && track()->kind != MixTrack::master)
        editText (*this, name.withSizeKeepingCentre (getWidth() - 8, 26), track()->name,
                  [&s, i] (const String& t)
                  {
                      s.edit ("Rename track",
                              [&] (Project& p)
                              {
                                  if (auto* q = p.track (i))
                                      q->name = t;
                              });
                  });
}

void MixView::Strip::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    if (e.mods.isCtrlDown() && fader.expanded (20, 0).contains (e.getPosition()))
    {
        v.s.turn (gainRef(), jlimit (-100.0f, 6.0f, v.s.reading (gainRef()) + (w.deltaY > 0 ? 0.5f : -0.5f)), "fader", 0);
        return;
    }
    auto w2 = w;
    if (std::abs (w.deltaY) > std::abs (w.deltaX))
        std::swap (w2.deltaX, w2.deltaY);
    Component::mouseWheelMove (e, w2);
}

void MixView::Strip::outputMenu()
{
    PopupMenu m;
    auto& p = v.s.project();
    const int i = id, now = track()->output;
    auto& s = v.s;
    m.addItem ("Master", true, now == 0, [&s, i] { s.edit ("Output", [&] (Project& q) { q.track (i)->output = 0; }); });
    for (auto& t : p.tracks)
        if (t.kind == MixTrack::bus && t.id != id)
            m.addItem (t.name, ! p.wouldCycle (id, t.id) || now == t.id, now == t.id,
                       [&s, i, b = t.id] { s.edit ("Output", [&] (Project& q) { q.track (i)->output = b; }); });
    showMenuAtMouse (m);
}

void MixView::Strip::menu()
{
    PopupMenu m, col;
    auto& s = v.s;
    const int i = id;
    auto* t = track();
    if (t->kind != MixTrack::master)
    {
        for (int k = 0; k < theme::trackCount(); ++k)
        {
            PopupMenu::Item it ("Colour " + String (k + 1));
            it.colour = theme::track (k);
            it.isTicked = t->colour == k;
            it.action = [&s, i, k] { s.edit ("Track colour", [&] (Project& p) { p.track (i)->colour = k; }); };
            col.addItem (std::move (it));
        }
        m.addSubMenu ("Colour", col);
    }
    m.addItem ("Reset fader and pan",
               [&s, i]
               {
                   s.edit ("Reset track",
                           [&] (Project& p)
                           {
                               p.track (i)->gainDb = 0;
                               p.track (i)->pan = 0;
                           });
               });
    addAutomateItem (m, s, gainRef(), "Automate volume");
    addAutomateItem (m, s, { ParamRef::trackPan, id }, "Automate pan");
    bool used = false;
    for (auto& c : s.project().channels)
        used |= c.trackId == id;
    if (t->kind == MixTrack::bus || (t->kind == MixTrack::track && ! used))
        m.addItem ("Delete",
                   [&s, i]
                   {
                       s.edit ("Delete track", [&] (Project& p) { p.removeTrack (i); });
                       s.viewChanged();
                   });
    showMenuAtMouse (m);
}

//==============================================================================
// Interactive EQ curve over a live spectrum of the track.
struct MixView::EffectCard::Curve : Component, Timer
{
    EffectCard& c;
    juce::dsp::FFT fft { 12 };
    std::vector<float> data = std::vector<float> (8192), mag = std::vector<float> (256, 0.0f), window;
    int band = -1, gesture = 0;
    static constexpr int freq[] = { EqP::hp, EqP::lsF, EqP::p1F, EqP::p2F, EqP::p3F, EqP::hsF, EqP::lp },
                         gain[] = { -1, EqP::lsG, EqP::p1G, EqP::p2G, EqP::p3G, EqP::hsG, -1 },
                         qs[] = { -1, -1, EqP::p1Q, EqP::p2Q, EqP::p3Q, -1, -1 };

    explicit Curve (EffectCard& x) : c (x)
    {
        window.resize (4096);
        for (int i = 0; i < 4096; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / 4095);
        startTimerHz (30);
    }

    float xOf (float hz) const { return (float) getWidth() * std::log (hz / 20) / std::log (1000.0f); }

    float hzAt (float x) const { return 20 * std::pow (1000.0f, x / (float) getWidth()); }

    float yOf (float db) const { return (float) getHeight() * (0.5f - db / 42); }

    float value (int param) const { return c.v.s.reading ({ ParamRef::effectParam, c.id, param }); }

    Point<float> handle (int b) const { return { xOf (value (freq[b])), yOf (gain[b] < 0 ? 0 : value (gain[b])) }; }

    void timerCallback() override
    {
        if (! isShowing())
            return;
        auto& e = c.v.s.engine;
        const int w = e.spectrumWrite.load();
        for (int i = 0; i < 4096; ++i)
            data[(size_t) i] = e.spectrumBuffer[(w + i) % 4096] * window[(size_t) i];
        std::fill (data.begin() + 4096, data.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform (data.data(), true);
        const double sr = e.sampleRate();
        bool moved = false;
        for (int i = 0; i < 256; ++i)
        {
            const float f0 = 20 * std::pow (1000.0f, (float) i / 256), f1 = 20 * std::pow (1000.0f, (float) (i + 1) / 256);
            const int a = jlimit (1, 2046, (int) (f0 / sr * 4096)), b = jlimit (a, 2046, (int) (f1 / sr * 4096));
            float m = 0;
            for (int k = a; k <= b; ++k)
                m = jmax (m, data[(size_t) k]);
            const float db =
                jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (m / 1024.0f, -100.0f) + 4.5f * std::log2 (f0 / 1000) + 78) / 78);
            auto& q = mag[(size_t) i];
            const float n = db > q ? db : q * 0.86f + db * 0.14f;
            moved |= std::abs (n - q) > 0.002f;
            q = n;
        }
        if (moved)
            repaint();
    }

    void paint (Graphics& g) override
    {
        auto* f = c.fx();
        if (f == nullptr)
            return;
        auto& t = theme::c();
        g.setColour (t.window);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 3);
        g.setColour (t.grid.brighter (0.05f));
        for (float hz : { 100.0f, 1000.0f, 10000.0f })
            g.fillRect (xOf (hz), 0.0f, 1.0f, (float) getHeight());
        g.fillRect (0.0f, yOf (0), (float) getWidth(), 1.0f);
        Path sp;
        sp.startNewSubPath (0, (float) getHeight());
        for (int i = 0; i < 256; ++i)
            sp.lineTo ((float) i / 255 * (float) getWidth(), (float) getHeight() * (1 - 0.85f * mag[(size_t) i]));
        sp.lineTo ((float) getWidth(), (float) getHeight());
        sp.closeSubPath();
        g.setColour (t.dim.withAlpha (0.16f));
        g.fillPath (sp);
        EqBands b;
        const double sr = c.v.s.engine.sampleRate();
        auto now = f->params;
        for (int i = 0; i < (int) now.size(); ++i)
            now[(size_t) i] = value (i);
        b.set (now.data(), sr);
        Path q;
        for (int x = 0; x <= getWidth(); x += 2)
        {
            const float y = yOf (
                jlimit (-24.0f, 24.0f,
                        (float) Decibels::gainToDecibels (b.magnitude (jmin ((double) hzAt ((float) x), sr * 0.49), sr), -60.0)));
            if (x == 0)
                q.startNewSubPath (0, y);
            else
                q.lineTo ((float) x, y);
        }
        g.setColour (f->on ? t.accent : t.faint);
        g.strokePath (q, PathStrokeType (1.8f));
        for (int i = 0; i < 7; ++i)
        {
            const auto h = handle (i);
            const auto p = Point<float> (jlimit (6.0f, (float) getWidth() - 6, h.x), h.y);
            g.setColour (t.window);
            g.fillEllipse (p.x - 5.5f, p.y - 5.5f, 11, 11);
            g.setColour (i == band ? t.text : t.accent);
            g.fillEllipse (p.x - 4, p.y - 4, 8, 8);
        }
        if (band >= 0)
        {
            auto& d = def (EffectType::eq).params;
            String l =
                String (d[(size_t) freq[band]].section) + "  " + d[(size_t) freq[band]].format (f->params[(size_t) freq[band]]);
            if (gain[band] >= 0)
                l << "  " << d[(size_t) gain[band]].format (f->params[(size_t) gain[band]]);
            theme::text (g, l, getLocalBounds().reduced (8, 5).removeFromTop (14), 11, 500, t.dim);
        }
    }

    int nearest (Point<float> p) const
    {
        int b = -1;
        float best = 18;
        for (int i = 0; i < 7; ++i)
        {
            auto h = handle (i);
            h.x = jlimit (6.0f, (float) getWidth() - 6, h.x);
            if (const float d = h.getDistanceFrom (p); d < best)
            {
                best = d;
                b = i;
            }
        }
        return b;
    }

    void mouseMove (const MouseEvent& e) override
    {
        const int b = nearest (e.position);
        if (b != band)
        {
            band = b;
            repaint();
        }
    }

    void mouseExit (const MouseEvent&) override
    {
        band = -1;
        repaint();
    }

    void mouseDown (const MouseEvent& e) override
    {
        band = nearest (e.position);
        gesture = c.v.s.doc.newGesture();
        if (e.mods.isPopupMenu())
        {
            const int b = std::exchange (band, -1);
            if (b < 0)
                return;
            PopupMenu m;
            auto ref = [&] (int param) { return ParamRef { ParamRef::effectParam, c.id, param }; };
            addAutomateItem (m, c.v.s, ref (freq[b]), "Automate frequency");
            if (gain[b] >= 0)
                addAutomateItem (m, c.v.s, ref (gain[b]), "Automate gain");
            if (qs[b] >= 0)
                addAutomateItem (m, c.v.s, ref (qs[b]), "Automate width");
            showMenuAtMouse (m);
        }
    }

    void set (int param, float v, int g)
    {
        auto& d = def (EffectType::eq).params[(size_t) param];
        c.v.s.turn ({ ParamRef::effectParam, c.id, param }, d.clamp (v), String (d.section) + " EQ", g);
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (band < 0)
            return;
        set (freq[band], hzAt (jlimit (0.0f, (float) getWidth(), e.position.x)), gesture);
        if (gain[band] >= 0)
            set (gain[band], (0.5f - e.position.y / (float) getHeight()) * 42, gesture);
    }

    void mouseDoubleClick (const MouseEvent&) override
    {
        if (band < 0)
            return;
        const int g = c.v.s.doc.newGesture();
        auto& d = def (EffectType::eq).params;
        if (gain[band] >= 0)
            set (gain[band], 0, g);
        else
            set (freq[band], d[(size_t) freq[band]].def, g);
    }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (band >= 0 && qs[band] >= 0)
            set (qs[band], value (qs[band]) * (w.deltaY > 0 ? 1.12f : 0.89f), 0);
        else
            Component::mouseWheelMove (e, w);
    }
};

MixView::EffectCard::EffectCard (MixView& m, int t, int i) : v (m), track (t), id (i), type (fx()->type)
{
    power.toggles();
    power.iconSize = 14;
    power.onClick = [this]
    {
        v.s.edit ("Bypass effect",
                  [&] (Project& p)
                  {
                      if (auto* e = p.effect (id))
                          e->on = power.getToggleState();
                  });
    };
    more.onClick = [this] { menu(); };
    preset.flat = true;
    preset.size = 12;
    preset.onOpen = [this]
    {
        PopupMenu q;
        auto& d = def (type);
        for (int k = 0; k < (int) d.presets.size(); ++k)
            q.addItem (d.presets[(size_t) k].name,
                       [this, k]
                       {
                           v.s.edit ("Effect preset",
                                     [&] (Project& p)
                                     {
                                         if (auto* e = p.effect (id))
                                             e->params = def (type).presetValues (k);
                                     });
                       });
        showMenu (q, preset);
    };
    openPlugin.onClick = [this] { v.s.openPlugin (id); };
    side.prefix = "Sidechain";
    side.size = 12;
    side.setTooltip (type == EffectType::plugin ? "Another track that feeds the plugin's side input"
                                                : "Another track that triggers this compressor, for example the kick");
    side.onOpen = [this] { sideMenu(); };
    for (auto* c : std::initializer_list<Component*> { &power, &more })
        addAndMakeVisible (c);
    addChildComponent (preset);
    addChildComponent (openPlugin);
    addChildComponent (side);
    (type == EffectType::plugin ? (Component&) openPlugin : preset).setVisible (true);
    if (type == EffectType::eq)
    {
        curve = std::make_unique<Curve> (*this);
        addAndMakeVisible (*curve);
    }
    else
    {
        auto& d = def (type);
        for (int k = 0; k < (int) d.params.size(); ++k)
        {
            auto kn = std::make_unique<Knob>();
            bindParam (*kn, v.s, { ParamRef::effectParam, id, k }, d.params[(size_t) k]);
            addAndMakeVisible (*kn);
            knobs.push_back (std::move (kn));
        }
    }
    sync();
}

const Effect* MixView::EffectCard::fx() const
{
    if (auto* t = v.s.project().track (track))
        for (auto& e : t->effects)
            if (e.id == id)
                return &e;
    return nullptr;
}

void MixView::EffectCard::sync()
{
    auto* e = fx();
    if (e == nullptr)
        return;
    power.setToggleState (e->on, dontSendNotification);
    String n = "Custom";
    auto& d = def (type);
    for (int k = 0; k < (int) d.presets.size(); ++k)
        if (d.presetValues (k) == e->params)
            n = d.presets[(size_t) k].name;
    preset.setText (n);
    auto* key = e->sidechain != 0 ? v.s.project().track (e->sidechain) : nullptr;
    side.setText (key != nullptr ? key->name : String ("Off"), key != nullptr ? std::optional (theme::track (key->colour)) : std::nullopt);
    for (auto& k : knobs)
    {
        k->refresh();
        k->setAlpha (e->on ? 1.0f : 0.5f);
    }
    if (curve)
        curve->repaint();
}

int MixView::EffectCard::idealHeight() const
{
    if (type == EffectType::eq)
        return 44 + 176;
    const int cols = jmax (1, (getWidth() - 20) / 74);
    return 44 + ((int) knobs.size() + cols - 1) / cols * 80 + (knobs.empty() ? 0 : 6) + (sidechains() ? 36 : 0);
}

bool MixView::EffectCard::sidechains() const
{
    if (type != EffectType::plugin)
        return type == EffectType::compressor;
    auto* u = v.s.plugins->live (v.s.project(), id);
    return u != nullptr && u->hasSideInput();
}

void MixView::EffectCard::sideMenu()
{
    PopupMenu m;
    auto& s = v.s;
    auto& p = s.project();
    const int now = fx()->sidechain, me = id;
    auto pick = [&s, me] (int t)
    {
        s.edit ("Sidechain",
                [&] (Project& q)
                {
                    if (auto* e = q.effect (me))
                        e->sidechain = t;
                });
    };
    m.addItem ("Off", true, now == 0, [pick] { pick (0); });
    for (auto& t : p.tracks)
        if (t.kind != MixTrack::master && t.id != track)
        {
            PopupMenu::Item it (t.name);
            it.colour = theme::track (t.colour);
            it.isTicked = t.id == now;
            it.isEnabled = t.id == now || ! p.wouldCycle (t.id, track);
            it.action = [pick, id = t.id] { pick (id); };
            m.addItem (std::move (it));
        }
    showMenu (m, side);
}

void MixView::EffectCard::resized()
{
    auto r = getLocalBounds();
    auto h = r.removeFromTop (42).reduced (10, 7);
    power.setBounds (h.removeFromLeft (28));
    more.setBounds (h.removeFromRight (28));
    h.removeFromRight (4);
    openPlugin.setBounds (h.removeFromRight (openPlugin.idealWidth()).withTrimmedLeft (0));
    preset.setBounds (h.withLeft (openPlugin.getRight() - 132));
    r.reduce (12, 0);
    side.setVisible (sidechains());
    if (side.isVisible())
        side.setBounds (r.removeFromBottom (36).withTrimmedBottom (10).withWidth (jmin (r.getWidth(), 210)));
    if (curve)
        curve->setBounds (r.withTrimmedBottom (12));
    const int cols = jmax (1, (getWidth() - 20) / 74);
    for (int i = 0; i < (int) knobs.size(); ++i)
        knobs[(size_t) i]->setBounds (r.getX() + i % cols * (r.getWidth() / cols), r.getY() + i / cols * 80, r.getWidth() / cols,
                                      72);
}

void MixView::EffectCard::paint (Graphics& g)
{
    auto& t = theme::c();
    g.setColour (t.window);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);
    auto* e = fx();
    if (e == nullptr)
        return;
    if (type == EffectType::plugin)
        theme::text (g, missing ? e->plugin.name + " (not available)" : e->plugin.name,
                     { 44, 0, (missing ? more.getX() : openPlugin.getX()) - 50, 42 }, 13.5f, 600, missing ? t.warn : e->on ? t.text : t.faint);
    else
        theme::text (g, def (type).name, { 44, 0, 130, 42 }, 13.5f, 600, e->on ? t.text : t.faint);
    if (type == EffectType::compressor || type == EffectType::limiter)
    {
        const Rectangle<float> r (45, 34, 110, 3); // gain reduction, growing from the right
        g.setColour (t.window);
        g.fillRoundedRectangle (r, 2);
        g.setColour (t.warn);
        g.fillRoundedRectangle (r.withLeft (r.getRight() - jlimit (0.0f, 1.0f, shownGr / 18) * r.getWidth()), 2);
    }
}

void MixView::EffectCard::tick()
{
    if (v.s.isPlaying() && v.s.engine.mode() == Engine::Mode::song)
        for (auto& k : knobs)
            k->refresh();
    if (type == EffectType::plugin)
    {
        const bool gone = v.s.plugins->live (v.s.project(), id) == nullptr;
        if (gone != missing || sidechains() != side.isVisible())
        {
            missing = gone;
            openPlugin.setVisible (! gone);
            v.layoutInspector();
            resized();
            repaint();
        }
    }
    if (type != EffectType::compressor && type != EffectType::limiter)
        return;
    const float n = v.s.engine.reduction (id), q = n > shownGr ? n : shownGr * 0.85f;
    if (std::abs (q - shownGr) > 0.02f)
    {
        shownGr = q;
        repaint (44, 32, 112, 8);
    }
}

void MixView::EffectCard::menu()
{
    PopupMenu m;
    auto* t = v.s.project().track (track);
    int at = 0;
    for (int i = 0; i < (int) t->effects.size(); ++i)
        if (t->effects[(size_t) i].id == id)
            at = i;
    auto& s = v.s;
    const int tr = track, me = id;
    auto shift = [&s, tr, me] (int d)
    {
        s.edit ("Move effect",
                [&] (Project& p)
                {
                    auto& e = p.track (tr)->effects;
                    for (size_t i = 0; i < e.size(); ++i)
                        if (e[i].id == me && (int) i + d >= 0 && i + (size_t) d < e.size())
                        {
                            std::swap (e[i], e[i + (size_t) d]);
                            return;
                        }
                });
    };
    m.addItem ("Move up", at > 0, false, [shift] { shift (-1); });
    m.addItem ("Move down", at + 1 < (int) t->effects.size(), false, [shift] { shift (1); });
    if (type == EffectType::plugin)
    {
        m.addSeparator();
        addPluginParams (m, s, ParamRef::effectParam, id);
    }
    else
        m.addItem ("Reset", [&s, me, ty = type]
               { s.edit ("Reset effect", [&] (Project& p) { p.effect (me)->params = def (ty).defaults(); }); });
    m.addSeparator();
    m.addItem ("Remove",
               [&s, tr, me]
               {
                   s.edit ("Remove effect",
                           [&] (Project& p)
                           {
                               std::erase_if (p.track (tr)->effects, [=] (auto& e) { return e.id == me; });
                               p.dropDeadAutomation();
                           });
               });
    showMenu (m, more);
}
}
