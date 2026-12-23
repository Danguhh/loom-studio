#include "BeatView.h"
#include "Browser.h"
#include "ParamBinding.h"

namespace loom
{
static constexpr int toolbarH = 52, laneH = 104, laneSmallH = 66;

BeatView::BeatView (Session& x) : s (x), patterns (x)
{
    swing.label = "Swing";
    swing.min = 0;
    swing.max = 1;
    swing.step = 0.01;
    swing.pixelsPerStep = 2;
    swing.setTooltip ("Delays every second 1/16 for groove");
    swing.get = [this]
    {
        auto* p = s.pattern();
        return p != nullptr ? (double) p->swing : 0.0;
    };
    swing.format = [] (double v) { return String (roundToInt (v * 100)) + " %"; };
    swing.parse = [] (const String& t) { return t.getDoubleValue() / 100; };
    swing.newGesture = [this] { return s.doc.newGesture(); };
    swing.set = [this] (double v, int g)
    { s.edit ("Swing", [&] (Project& p) { p.pattern (s.patternId)->swing = (float) v; }, g); };
    laneMode.setItems ({ "Velocity", "Chance", "Repeat", "Timing", "Pan" });
    laneMode.onSelect = [this] (int) { lane.repaint(); };
    laneMode.tips = { "How hard each step hits", "How often each step plays", "Rolls and ratchets: 1 to 8 hits per step",
                      "Push a step early or late", "Left and right position per step" };
    detail.setTooltip ("Velocity, chance, rolls, timing and pan for each step of the selected channel");
    detail.toggles().setToggleState (s.settings().getBoolValue ("stepDetail", false), dontSendNotification);
    detail.onClick = [this]
    {
        s.settings().setValue ("stepDetail", detail.getToggleState());
        resized();
    };
    viewport.setViewedComponent (&rack, false);
    viewport.setScrollBarsShown (true, false);
    hbar.setAutoHide (true);
    hbar.addListener (&barListener);
    for (auto* c : std::initializer_list<Component*> { &patterns, &swing, &detail, &viewport, &lane, &hbar, &laneMode })
        addAndMakeVisible (c);
    s.listeners.add (this);
    projectChanged();
}

BeatView::~BeatView()
{
    s.listeners.remove (this);
}

int BeatView::steps() const
{
    auto* p = s.pattern();
    return p != nullptr ? p->length / stepTicks : 16;
}

int BeatView::stepAt (int x) const
{
    for (int i = 0, n = steps(); i < n; ++i)
        if (x >= stepX (i) && x < stepX (i) + stepW)
            return i;
    return -1;
}

bool BeatView::melodic (const Channel& c) const
{
    auto* p = s.pattern();
    auto* pt = p != nullptr ? p->part (c.id) : nullptr;
    if (pt == nullptr || pt->notes.empty())
        return c.type != InstrumentType::sampler && c.type != InstrumentType::bass808 && c.type != InstrumentType::bass;
    for (auto& n : pt->notes)
        if (n.pitch != c.root || n.slide || n.length > stepTicks)
            return true;
    return false;
}

const Note* BeatView::noteAt (int ch, int step) const
{
    auto* p = s.pattern();
    auto* pt = p != nullptr ? p->part (ch) : nullptr;
    if (pt != nullptr)
        for (auto& n : pt->notes)
            if ((n.start + stepTicks / 2) / stepTicks == step)
                return &n;
    return nullptr;
}

void BeatView::setStep (int ch, int step, bool on, int g)
{
    if ((noteAt (ch, step) != nullptr) == on)
        return;
    s.edit (
        on ? "Add step" : "Remove step",
        [&] (Project& p)
        {
            auto& v = p.pattern (s.patternId)->partFor (ch).notes;
            if (on)
            {
                Note n;
                n.id = p.newId();
                n.start = step * stepTicks;
                n.pitch = p.channel (ch)->root;
                v.push_back (n);
            }
            else
                std::erase_if (v, [=] (auto& n) { return (n.start + stepTicks / 2) / stepTicks == step; });
        },
        g);
    if (on && ! s.isPlaying())
        s.audition (ch, s.project().channel (ch)->root);
}

void BeatView::projectChanged()
{
    layoutSteps();
    swing.repaint();
    laneMode.repaint();
    repaint();
}

void BeatView::layoutSteps()
{
    const int n = jmax (1, steps()), avail = viewport.getMaximumVisibleWidth() - headW - 18 - (n - 1) / 4 * 6;
    stepW = jlimit (22, 64, avail / n);
    rowH = 46;
    const int full = n * stepW + (n - 1) / 4 * 6, view = viewport.getMaximumVisibleWidth() - headW - 12;
    scroll = jlimit (0, jmax (0, full - view), scroll);
    hbar.setVisible (full > view);
    hbar.setRangeLimits (0, full);
    hbar.setCurrentRange (scroll, view, dontSendNotification);
    rack.setSize (jmax (10, viewport.getMaximumVisibleWidth()), (int) s.project().channels.size() * rowH + addRowH + 8);
    lights.resize (s.project().channels.size(), 0);
    hits.resize (lights.size(), 0);
}

void BeatView::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (toolbarH).reduced (14, 10);
    patterns.setBounds (top.removeFromLeft (patterns.idealWidth()));
    top.removeFromLeft (8);
    swing.setBounds (top.removeFromLeft (118));
    detail.setBounds (top.removeFromRight (detail.idealWidth()));
    const bool open = detail.getToggleState();
    lane.setVisible (open);
    laneMode.setVisible (open);
    auto low = r.removeFromBottom (open ? (getHeight() < 520 ? laneSmallH : laneH) + 12 : 0);
    lane.setBounds (low);
    laneMode.setBounds (low.getX() + 14, low.getY() + 34, headW - 34, 28);
    hbar.setBounds (r.removeFromBottom (10).withTrimmedLeft (headW));
    viewport.setBounds (r);
    layoutSteps();
}

void BeatView::paint (Graphics& g)
{
    auto& t = theme::c();
    g.fillAll (t.window);
    g.setColour (t.panel);
    g.fillRect (0, 0, getWidth(), toolbarH);
}

void BeatView::frame()
{
    if (! isShowing())
        return;
    int now = -1;
    if (const double t = s.patternTick(); t >= 0 && s.pattern() != nullptr)
        now = (int) (std::fmod (t, (double) s.pattern()->length) / stepTicks);
    if (now != playStep)
    {
        for (int st : { playStep, now })
            if (st >= 0)
            {
                rack.repaint (stepX (st) - 1, 0, stepW + 2, rack.getHeight());
                lane.repaint (stepX (st) - 1, 0, stepW + 2, lane.getHeight());
            }
        playStep = now;
    }
    for (size_t i = 0; i < lights.size() && i < 256; ++i)
    {
        const auto h = s.engine.channelHits[i].load();
        const float before = lights[i];
        if (h != hits[i])
        {
            hits[i] = h;
            lights[i] = 1;
        }
        else
            lights[i] = lights[i] > 0.03f ? lights[i] * 0.86f : 0;
        if (before != lights[i])
            rack.repaint (0, (int) i * rowH, 12, rowH);
    }
}

//==============================================================================
struct RowLayout
{
    Rectangle<int> name, mute, solo, vol;
};

// Mute, solo and volume appear on the row under the mouse and on the selected one. Elsewhere only what is active shows.
static RowLayout rowLayout (int y, int h)
{
    auto r = Rectangle<int> (12, y, 292 - 24, h);
    RowLayout l;
    l.vol = r.removeFromRight (64).withSizeKeepingCentre (64, 20);
    r.removeFromRight (10);
    l.solo = r.removeFromRight (24).withSizeKeepingCentre (24, 22);
    r.removeFromRight (4);
    l.mute = r.removeFromRight (24).withSizeKeepingCentre (24, 22);
    r.removeFromRight (8);
    l.name = r;
    return l;
}

static void smallToggle (Graphics& g, Rectangle<int> r, const String& s, bool on, Colour onCol, bool hot)
{
    auto& t = theme::c();
    if (on || hot)
    {
        g.setColour (on ? onCol.withAlpha (0.2f) : t.hover);
        g.fillRoundedRectangle (r.toFloat(), 3);
    }
    theme::text (g, s, r, 12, 600, on ? onCol : hot ? t.dim : t.faint, Justification::centred);
}

void BeatView::Rack::paint (Graphics& g)
{
    auto& t = theme::c();
    auto& p = v.s.project();
    auto* pat = v.s.pattern();
    if (pat == nullptr)
        return;
    const auto clip = g.getClipBounds();
    const int n = v.steps();
    bool anySolo = false;
    for (auto& c : p.channels)
        anySolo |= c.solo;
    for (int i = 0; i < (int) p.channels.size(); ++i)
    {
        auto& c = p.channels[(size_t) i];
        const int y = i * v.rowH;
        if (y > clip.getBottom() || y + v.rowH < clip.getY())
            continue;
        const bool sel = c.id == v.s.channelId, silent = c.mute || (anySolo && ! c.solo);
        const auto col = theme::track (c.colour).withMultipliedAlpha (silent ? 0.35f : 1.0f);
        g.setColour (sel ? t.raised : t.panel);
        g.fillRect (0, y, headW - 8, v.rowH - 1);
        const float light = (size_t) i < v.lights.size() ? v.lights[(size_t) i] : 0;
        g.setColour (col.withMultipliedAlpha (0.65f + 0.35f * light).brighter (light * 0.5f));
        g.fillRect (0, y, 4, v.rowH - 1);
        auto l = rowLayout (y, v.rowH - 1);
        const bool controls = sel || (hover.y >= y && hover.y < y + v.rowH && hover.x >= 0 && hover.x < headW) || (mode == volume && activeRow == i);
        const auto room = controls             ? l.name
                          : c.mute || c.solo   ? l.name
                                               : l.name.withRight (l.vol.getRight());
        theme::text (g, c.name, room, 13.5f, sel ? 600 : 500, silent ? t.faint : t.text);
        if (controls || c.mute)
            smallToggle (g, l.mute, "M", c.mute, t.warn, l.mute.contains (hover));
        if (controls || c.solo)
            smallToggle (g, l.solo, "S", c.solo, t.accent, l.solo.contains (hover));
        auto bar = l.vol.toFloat().withSizeKeepingCentre (64, 4);
        const float vol = jlimit (0.0f, 1.0f, v.s.reading ({ ParamRef::channelGain, c.id }) / 1.25f);
        if (controls)
        {
            g.setColour (t.hover);
            g.fillRoundedRectangle (bar, 2);
            g.setColour (l.vol.contains (hover) || (mode == volume && activeRow == i) ? t.text : t.dim);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * vol), 2);
            g.fillEllipse (bar.getX() + bar.getWidth() * vol - 4, bar.getCentreY() - 4, 8, 8);
        }

        g.saveState();
        g.reduceClipRegion (headW - 2, 0, getWidth(), getHeight());
        const int cellY = y + 5, cellH = v.rowH - 11;
        auto* part = pat->part (c.id);
        const int own = pat->partLength (c.id) / stepTicks;
        if (v.melodic (c))
        {
            // Channels with real melodies show the notes themselves; click opens the piano roll.
            Rectangle<int> area (v.stepX (0), cellY, v.stepX (n - 1) + v.stepW - v.stepX (0), cellH);
            const bool hot = area.contains (hover);
            g.setColour (hot ? t.raised : t.panel);
            g.fillRoundedRectangle (area.toFloat(), 3);
            if (part == nullptr || part->notes.empty())
                theme::text (g, "Click to write notes", area.reduced (12, 0), 12, 400, t.faint);
            else
            {
                int lo = 127, hi = 0;
                for (auto& nt : part->notes)
                {
                    lo = jmin (lo, nt.pitch);
                    hi = jmax (hi, nt.pitch);
                }
                if (hi - lo < 8)
                {
                    const int m = (hi + lo) / 2;
                    lo = m - 4;
                    hi = m + 4;
                }
                const float nh = jlimit (2.0f, 5.0f, (float) (cellH - 6) / (float) (hi - lo + 1));
                const int L = own * stepTicks;
                auto xAt = [&] (int tick)
                {
                    const int st = jmin (n - 1, tick / stepTicks);
                    return (float) v.stepX (st) + (float) (tick - st * stepTicks) / stepTicks * (float) v.stepW;
                };
                for (int rep = 0; rep * L < pat->length; ++rep)
                    for (auto& nt : part->notes)
                    {
                        const int a = rep * L + nt.start;
                        if (nt.start >= L || a >= pat->length)
                            continue;
                        const float x0 = xAt (a), x1 = xAt (jmin (pat->length, a + nt.length));
                        g.setColour (col.withMultipliedAlpha ((0.5f + 0.5f * nt.velocity) * (rep > 0 ? 0.4f : 1.0f)));
                        g.fillRect (x0,
                                    (float) cellY + 3 + ((float) (cellH - 6) - nh) * (float) (hi - nt.pitch) / (float) (hi - lo),
                                    jmax (2.0f, x1 - x0 - 1), nh);
                    }
            }
            if (v.playStep >= 0)
            {
                g.setColour (t.text.withAlpha (0.10f));
                g.fillRect (v.stepX (v.playStep), cellY, v.stepW, cellH);
            }
        }
        else
            for (int st = 0; st < n; ++st)
            {
                const Rectangle<int> cell (v.stepX (st) + 1, cellY, v.stepW - 3, cellH);
                if (cell.getRight() < clip.getX() || cell.getX() > clip.getRight())
                    continue;
                const bool echo = st >= own;
                auto* note = v.noteAt (c.id, echo ? st % own : st);
                const bool now = st == v.playStep;
                auto r = cell.toFloat();
                const bool hot = cell.contains (hover) && mode == none;
                g.setColour (((st / 4) & 1) ? t.panel.brighter (0.035f) : t.raised.brighter (0.01f));
                if (echo)
                    g.setColour (t.panel);
                g.fillRoundedRectangle (r, 3);
                if (now)
                {
                    g.setColour (t.text.withAlpha (0.12f));
                    g.fillRoundedRectangle (r, 3);
                }
                else if (hot && note == nullptr)
                {
                    g.setColour (col.withMultipliedAlpha (0.18f));
                    g.fillRoundedRectangle (r, 3);
                }
                if (note != nullptr)
                {
                    const float a = (0.38f + 0.62f * note->velocity) * (echo ? 0.3f : 1.0f)
                                    * (note->probability < 1 ? 0.45f + 0.5f * note->probability : 1.0f);
                    auto on = col.withMultipliedAlpha (a);
                    if (now)
                        on = on.brighter (0.45f);
                    g.setColour (on);
                    const int reps = jlimit (1, 8, note->repeats);
                    const float w = (r.getWidth() - (float) (reps - 1) * 2) / (float) reps;
                    for (int k = 0; k < reps; ++k)
                        g.fillRoundedRectangle (r.getX() + (float) k * (w + 2), r.getY(), w, r.getHeight(),
                                                reps > 1 ? 1.5f : 3.0f);
                    if (note->probability < 1)
                    {
                        g.setColour (t.window);
                        g.fillEllipse (r.getRight() - 8, r.getY() + 4, 4, 4);
                    }
                }
            }
        g.restoreState();
        if (v.dropRow == i)
        {
            g.setColour (t.accent);
            g.drawRect (0, y, getWidth(), v.rowH - 1, 1);
        }
    }
    const int y = (int) p.channels.size() * v.rowH;
    const bool hot = hover.y >= y && hover.x < headW && hover.x >= 0;
    const bool dropping = v.dropRow == (int) p.channels.size();
    drawIcon (g, Icon::plus, { 13, (float) y + 14, 16, 16 }, hot || dropping ? t.accent : t.dim);
    theme::text (g, dropping ? "Drop to add a channel" : "Add channel", { 38, y, 240, addRowH }, 13, 500,
                 hot || dropping ? t.text : t.dim);
}

String BeatView::Rack::getTooltip()
{
    const int i = v.rowAt (hover.y);
    if (i < 0 || i >= (int) v.s.project().channels.size())
        return {};
    const auto l = rowLayout (i * v.rowH, v.rowH - 1);
    auto& c = v.s.project().channels[(size_t) i];
    if (l.mute.contains (hover))
        return "Mute";
    if (l.solo.contains (hover))
        return "Solo";
    if (l.vol.contains (hover))
        return "Volume " + String (Decibels::gainToDecibels (c.gain), 1) + " dB";
    if (hover.x < headW)
        return "Click to select, double-click to rename, right-click for more";
    return {};
}

void BeatView::Rack::mouseDown (const MouseEvent& e)
{
    auto& p = v.s.project();
    const int i = v.rowAt (e.y);
    mode = none;
    activeRow = i;
    lastStep = -1;
    if (i >= (int) p.channels.size())
    {
        if (e.x > headW)
            return;
        PopupMenu m;
        BeatView& view = v;
        fillInstrumentMenu (m, {}, [&view] (InstrumentType t) { view.s.addInstrument (t); });
        addPluginMenu (m, view.s, true, [&view] (auto& d) { view.s.addPluginChannel (d); });
        showMenuAtMouse (m);
        return;
    }
    const auto c = p.channels[(size_t) i];
    const int st = v.stepAt (e.x);
    gesture = v.s.doc.newGesture();
    if (v.s.channelId != c.id)
        v.s.selectChannel (c.id);
    if (e.x < headW)
    {
        if (e.mods.isPopupMenu())
        {
            v.channelMenu (i);
            return;
        }
        const auto l = rowLayout (i * v.rowH, v.rowH - 1);
        if (l.mute.contains (e.getPosition()))
            v.s.edit ("Mute",
                      [&] (Project& q)
                      {
                          auto* x = q.channel (c.id);
                          x->mute = ! x->mute;
                      });
        else if (l.solo.contains (e.getPosition()))
            v.s.edit ("Solo",
                      [&] (Project& q)
                      {
                          auto* x = q.channel (c.id);
                          x->solo = ! x->solo;
                      });
        else if (l.vol.expanded (4, 6).contains (e.getPosition()))
        {
            mode = volume;
            mouseDrag (e);
        }
        else
        {
            mode = reorder;
            if (! v.s.isPlaying())
                v.s.audition (c.id, c.root, 0.8f, ppq);
        }
        return;
    }
    if (v.melodic (c))
    {
        if (! e.mods.isPopupMenu() && v.openPianoRoll)
            v.openPianoRoll();
        return;
    }
    const int own = v.s.pattern()->partLength (c.id) / stepTicks;
    if (st < 0 || st >= own)
        return;
    mode = e.mods.isPopupMenu() || v.noteAt (c.id, st) != nullptr ? paintOff : paintOn;
    lastStep = st;
    v.setStep (c.id, st, mode == paintOn, gesture);
}

void BeatView::Rack::mouseDrag (const MouseEvent& e)
{
    auto& p = v.s.project();
    if (activeRow < 0 || activeRow >= (int) p.channels.size())
        return;
    const int id = p.channels[(size_t) activeRow].id;
    if (mode == volume)
    {
        const auto l = rowLayout (0, v.rowH);
        const float x = jlimit (0.0f, 1.0f, (float) (e.x - l.vol.getX()) / 64.0f) * 1.25f;
        v.s.turn ({ ParamRef::channelGain, id }, x, "channel volume", gesture);
    }
    else if (mode == paintOn || mode == paintOff)
    {
        const int st = v.stepAt (e.x);
        if (st >= 0 && st != lastStep && st < v.s.pattern()->partLength (id) / stepTicks)
        {
            lastStep = st;
            v.setStep (id, st, mode == paintOn, gesture);
        }
    }
    else if (mode == reorder && std::abs (e.getDistanceFromDragStartY()) > 8)
    {
        const int to = jlimit (0, (int) p.channels.size() - 1, v.rowAt (jmax (0, e.y)));
        if (to == activeRow)
            return;
        const int from = activeRow;
        v.s.edit (
            "Reorder channels",
            [&] (Project& q)
            {
                auto c = q.channels[(size_t) from];
                q.channels.erase (q.channels.begin() + from);
                q.channels.insert (q.channels.begin() + to, c);
            },
            gesture);
        activeRow = to;
    }
}

void BeatView::Rack::mouseUp (const MouseEvent&)
{
    mode = none;
    repaint();
}

void BeatView::Rack::mouseDoubleClick (const MouseEvent& e)
{
    const int i = v.rowAt (e.y);
    if (i < 0 || i >= (int) v.s.project().channels.size())
        return;
    const auto l = rowLayout (i * v.rowH, v.rowH - 1);
    if (! l.name.contains (e.getPosition()))
        return;
    const int id = v.s.project().channels[(size_t) i].id;
    auto& ses = v.s;
    editText (*this, l.name.withSizeKeepingCentre (l.name.getWidth(), 26), ses.project().channel (id)->name,
              [&ses, id] (const String& t)
              {
                  ses.edit ("Rename channel",
                            [&] (Project& p)
                            {
                                if (auto* c = p.channel (id))
                                {
                                    if (auto* tr = p.track (c->trackId); tr != nullptr && tr->name == c->name)
                                        tr->name = t;
                                    c->name = t;
                                }
                            });
              });
}

void BeatView::Rack::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    const int i = v.rowAt (e.y), st = v.stepAt (e.x);
    if (e.mods.isCtrlDown() && i >= 0 && i < (int) v.s.project().channels.size() && st >= 0)
    {
        const int id = v.s.project().channels[(size_t) i].id;
        if (auto* n = v.noteAt (id, st))
        {
            const int nid = n->id;
            v.s.edit ("Step velocity",
                      [&] (Project& p)
                      {
                          for (auto& x : p.pattern (v.s.patternId)->partFor (id).notes)
                              if (x.id == nid)
                                  x.velocity = jlimit (0.05f, 1.0f, x.velocity + (w.deltaY > 0 ? 0.05f : -0.05f));
                      });
        }
        return;
    }
    if (v.hbar.isVisible() && (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY)))
    {
        v.hbar.setCurrentRangeStart (v.scroll - (w.deltaX != 0 ? w.deltaX : w.deltaY) * 240.0);
        return;
    }
    Component::mouseWheelMove (e, w);
}

void BeatView::channelMenu (int row)
{
    const auto c = s.project().channels[(size_t) row];
    const int id = c.id;
    PopupMenu m;
    auto change = [this, id] (const String& n, std::function<void (Project&, Channel&)> f)
    {
        s.edit (n,
                [&] (Project& p)
                {
                    if (auto* x = p.channel (id))
                        f (p, *x);
                });
    };
    m.addItem ("Open in piano roll",
               [this]
               {
                   if (openPianoRoll)
                       openPianoRoll();
               });
    if (c.type == InstrumentType::plugin)
        m.addItem ("Open plugin window", [this, id] { s.openPlugin (id); });
    m.addItem ("Rename...",
               [this, row, id]
               {
                   const auto l = rowLayout (row * rowH, rowH - 1);
                   editText (rack, l.name.withSizeKeepingCentre (l.name.getWidth(), 26), s.project().channel (id)->name,
                             [this, id] (const String& t)
                             {
                                 s.edit ("Rename channel",
                                         [&] (Project& p)
                                         {
                                             if (auto* x = p.channel (id))
                                                 x->name = t;
                                         });
                             });
               });
    PopupMenu col;
    for (int i = 0; i < theme::trackCount(); ++i)
    {
        PopupMenu::Item it ("Colour " + String (i + 1));
        it.colour = theme::track (i);
        it.isTicked = c.colour == i;
        it.action = [change, i]
        {
            change ("Channel colour",
                    [i] (Project& p, Channel& x)
                    {
                        x.colour = i;
                        if (auto* t = p.track (x.trackId))
                            t->colour = i;
                    });
        };
        col.addItem (std::move (it));
    }
    m.addSubMenu ("Colour", col);
    m.addSeparator();
    PopupMenu fill;
    for (int k : { 1, 2, 4, 8 })
        fill.addItem (k == 1 ? String ("Every step") : "Every " + String (k) + " steps",
                      [this, id, k]
                      {
                          s.edit ("Fill steps",
                                  [&] (Project& p)
                                  {
                                      auto* pt = p.pattern (s.patternId);
                                      auto& v = pt->partFor (id).notes;
                                      v.clear();
                                      for (int t = 0; t < pt->partLength (id); t += k * stepTicks)
                                      {
                                          Note n;
                                          n.id = p.newId();
                                          n.start = t;
                                          n.pitch = p.channel (id)->root;
                                          v.push_back (n);
                                      }
                                  });
                      });
    m.addSubMenu ("Fill steps", fill);
    PopupMenu len;
    const int own = s.pattern()->part (id) != nullptr ? s.pattern()->part (id)->length / stepTicks : 0;
    len.addItem ("Same as pattern", true, own == 0, [this, id]
                 { s.edit ("Channel length", [&] (Project& p) { p.pattern (s.patternId)->partFor (id).length = 0; }); });
    for (int k : { 3, 4, 5, 6, 7, 8, 10, 12, 14, 16, 24, 32 })
        len.addItem (
            String (k) + " steps", true, own == k, [this, id, k]
            { s.edit ("Channel length", [&] (Project& p) { p.pattern (s.patternId)->partFor (id).length = k * stepTicks; }); });
    m.addSubMenu ("Loop length", len);
    PopupMenu ck;
    for (int k = 0; k <= 8; ++k)
        ck.addItem (k == 0 ? String ("None") : "Group " + String (k), true, c.choke == k,
                    [change, k] { change ("Choke group", [k] (Project&, Channel& x) { x.choke = k; }); });
    m.addSubMenu ("Choke group", ck);
    PopupMenu hu;
    const float amounts[] = { 0, 0.15f, 0.35f, 0.7f };
    const char* names[] = { "Off", "Subtle", "Natural", "Loose" };
    for (int k = 0; k < 4; ++k)
        hu.addItem (names[k], true, std::abs (c.humanVel - amounts[k]) < 0.01f,
                    [change, a = amounts[k]]
                    {
                        change ("Humanize",
                                [a] (Project&, Channel& x)
                                {
                                    x.humanVel = a;
                                    x.humanTime = a * 0.6f;
                                });
                    });
    m.addSubMenu ("Humanize", hu);
    m.addSeparator();
    addAutomateItem (m, s, { ParamRef::channelGain, id }, "Automate volume");
    addAutomateItem (m, s, { ParamRef::channelPan, id }, "Automate pan");
    m.addSeparator();
    m.addItem ("Show in mixer",
               [this, id]
               {
                   s.selectTrack (s.project().channel (id)->trackId);
                   s.setWorkspace (Workspace::mix);
               });
    m.addItem ("Duplicate channel",
               [this, id]
               {
                   int nid = 0;
                   s.edit ("Duplicate channel",
                           [&] (Project& p)
                           {
                               s.plugins->writeStates (p); // the copy starts with the plugins as they are now
                               auto x = *p.channel (id);
                               const auto src = *p.track (x.trackId);
                               x.id = nid = p.newId();
                               x.name << " 2";
                               x.trackId = p.addMixTrack (x.name, MixTrack::track, x.colour);
                               if (src.kind == MixTrack::track)
                               {
                                   auto* t = p.track (x.trackId);
                                   t->gainDb = src.gainDb;
                                   t->pan = src.pan;
                                   t->sends = src.sends;
                                   t->output = src.output;
                                   t->effects = src.effects;
                                   for (auto& e : t->effects)
                                       e.id = p.newId();
                               }
                               auto it =
                                   std::find_if (p.channels.begin(), p.channels.end(), [&] (auto& q) { return q.id == id; });
                               p.channels.insert (it + 1, x);
                               for (auto& cow : p.patterns)
                                   if (cow->part (id) != nullptr)
                                   {
                                       auto pt = *cow->part (id);
                                       pt.channelId = nid;
                                       for (auto& n : pt.notes)
                                           n.id = p.newId();
                                       cow.write().parts.push_back (pt);
                                   }
                           });
                   s.selectChannel (nid);
               });
    m.addItem ("Clear notes", [this, id]
               { s.edit ("Clear channel", [&] (Project& p) { p.pattern (s.patternId)->partFor (id).notes.clear(); }); });
    m.addItem ("Delete channel",
               [this, id]
               {
                   s.edit ("Delete channel", [&] (Project& p) { p.removeChannel (id); });
                   s.viewChanged();
               });
    showMenuAtMouse (m);
}

//==============================================================================
void BeatView::Lane::paint (Graphics& g)
{
    auto& t = theme::c();
    g.fillAll (t.window);
    g.setColour (t.panel);
    g.fillRect (0, 0, getWidth(), getHeight());
    g.setColour (t.window);
    g.fillRect (0, 0, getWidth(), 1);
    auto* c = v.s.channel();
    if (c == nullptr)
        return;
    theme::text (g, "Step detail", { 14, 10, 200, 18 }, 12, 500, t.dim);
    g.reduceClipRegion (headW - 2, 0, getWidth(), getHeight());
    const int mode = v.laneMode.selected(), n = v.steps(), top = 12, h = getHeight() - 24;
    const auto col = theme::track (c->colour);
    if (v.melodic (*c))
    {
        theme::text (g, "Edit note details for this channel in Compose", { v.stepX (0), top, 500, h }, 12.5f, 400, t.faint);
        return;
    }
    for (int st = 0; st < n; ++st)
    {
        const Rectangle<float> cell ((float) v.stepX (st) + 1, (float) top, (float) v.stepW - 3, (float) h);
        g.setColour (st == v.playStep ? t.hover : t.raised.withAlpha (0.55f));
        g.fillRoundedRectangle (cell, 2);
        auto* nt = st < v.s.pattern()->partLength (c->id) / stepTicks ? v.noteAt (c->id, st) : nullptr;
        if (nt == nullptr)
            continue;
        g.setColour (col);
        auto bar = [&] (float x)
        {
            const float bh = jmax (3.0f, x * cell.getHeight());
            g.fillRoundedRectangle (cell.withTop (cell.getBottom() - bh), 2);
        };
        auto bi = [&] (float x)
        {
            const float mid = cell.getCentreY(), y = mid - x * cell.getHeight() * 0.5f;
            g.fillRect (cell.withTop (jmin (mid, y) - 1).withBottom (jmax (mid, y) + 1));
        };
        String label;
        if (mode == 0)
            bar (nt->velocity);
        else if (mode == 1)
        {
            bar (nt->probability);
            if (nt->probability < 1)
                label = String (roundToInt (nt->probability * 100));
        }
        else if (mode == 2)
        {
            bar ((float) nt->repeats / 8);
            if (nt->repeats > 1)
                label = String (nt->repeats);
        }
        else if (mode == 3)
            bi ((float) nt->nudge / (stepTicks * 0.5f));
        else
            bi (nt->pan);
        if (label.isNotEmpty() && v.stepW >= 22)
            theme::text (g, label, cell.toNearestInt().removeFromTop (18), 11, 600, t.text, Justification::centred);
    }
}

void BeatView::Lane::mouseDown (const MouseEvent& e)
{
    gesture = v.s.doc.newGesture();
    apply (e.getPosition(), e.mods.isPopupMenu());
}

void BeatView::Lane::mouseDrag (const MouseEvent& e)
{
    apply (e.getPosition(), e.mods.isPopupMenu());
}

void BeatView::Lane::apply (Point<int> pt, bool reset)
{
    auto* c = v.s.channel();
    if (c == nullptr || pt.x < headW || v.melodic (*c))
        return;
    const int st = v.stepAt (pt.x);
    auto* n = st >= 0 ? v.noteAt (c->id, st) : nullptr;
    if (n == nullptr)
        return;
    const float x = jlimit (0.0f, 1.0f, 1.0f - (float) (pt.y - 12) / (float) (getHeight() - 24));
    const int id = n->id, ch = c->id, mode = v.laneMode.selected();
    v.s.edit (
        "Edit step",
        [&] (Project& p)
        {
            for (auto& q : p.pattern (v.s.patternId)->partFor (ch).notes)
                if (q.id == id)
                    switch (mode)
                    {
                    case 0:
                        q.velocity = reset ? 0.8f : jmax (0.05f, x);
                        break;
                    case 1:
                        q.probability = reset ? 1.0f : jmax (0.05f, std::round (x * 20) / 20);
                        break;
                    case 2:
                        q.repeats = reset ? 1 : jlimit (1, 8, roundToInt (x * 8));
                        break;
                    case 3:
                        q.nudge = reset || std::abs (x - 0.5f) < 0.05f ? 0 : roundToInt ((x - 0.5f) * stepTicks);
                        break;
                    default:
                        q.pan = reset || std::abs (x - 0.5f) < 0.05f ? 0 : x * 2 - 1;
                        break;
                    }
        },
        gesture);
}

//==============================================================================
void BeatView::setDrop (int y)
{
    const int r =
        y < -500 ? -1
                 : jmin ((int) s.project().channels.size(), rowAt (jmax (0, y - viewport.getY() + viewport.getViewPositionY())));
    if (r != dropRow)
    {
        dropRow = r;
        rack.repaint();
    }
}

void BeatView::drop (const String& type, const String& a, const String& b, int y)
{
    setDrop (y);
    const int row = dropRow;
    dropRow = -1;
    rack.repaint();
    const bool onRow = row >= 0 && row < (int) s.project().channels.size();
    const int id = onRow ? s.project().channels[(size_t) row].id : 0;
    if (type == "sample")
    {
        if (onRow)
        {
            s.setSample (id, a);
            s.selectChannel (id);
        }
        else
            s.addChannel (InstrumentType::sampler, 0, a, s.pool.resolve (a).getFileNameWithoutExtension());
    }
    else if (type == "plugin")
    {
        for (auto& d : s.plugins->plugins (true))
            if (d.createIdentifierString() == a)
            {
                if (onRow)
                {
                    s.setPlugin (id, d);
                    s.selectChannel (id);
                }
                else
                    s.addPluginChannel (d);
                break;
            }
    }
    else
    {
        const auto t = (InstrumentType) a.getIntValue();
        const int pr = b.getIntValue();
        if (onRow)
        {
            s.setInstrument (id, t, pr);
            s.selectChannel (id);
        }
        else
            s.addChannel (t, pr, {}, def (t).presets[(size_t) pr].name);
    }
}

void BeatView::itemDropped (const SourceDetails& d)
{
    auto t = StringArray::fromTokens (d.description.toString(), "|", "");
    drop (t[0], t[1], t[2], d.localPosition.y);
}

void BeatView::filesDropped (const StringArray& f, int, int y)
{
    bool first = true;
    for (auto& x : f)
        if (s.pool.isAudioFile (File (x)))
        {
            drop ("sample", s.pool.refFor (File (x)), {}, first ? y : 100000);
            first = false;
        }
}

bool BeatView::key (const KeyPress& k)
{
    auto& p = s.project();
    int i = 0;
    while (i < (int) p.channels.size() && p.channels[(size_t) i].id != s.channelId)
        ++i;
    if (k == KeyPress::upKey && i > 0)
    {
        s.selectChannel (p.channels[(size_t) i - 1].id);
        return true;
    }
    if (k == KeyPress::downKey && i + 1 < (int) p.channels.size())
    {
        s.selectChannel (p.channels[(size_t) i + 1].id);
        return true;
    }
    if (k == KeyPress::returnKey && openPianoRoll)
    {
        openPianoRoll();
        return true;
    }
    if (k == KeyPress::deleteKey && s.channel() != nullptr)
    {
        const int id = s.channelId;
        s.edit ("Delete channel", [&] (Project& q) { q.removeChannel (id); });
        s.viewChanged();
        return true;
    }
    return false;
}
}
