#include "ComposeView.h"
#include "../model/Starters.h"

namespace loom
{
static constexpr int toolbarH = 52;
static const std::pair<int, const char*> snaps[] = { { 0, "Off" },        { ppq * 4, "1 bar" },        { ppq * 2, "1/2" },
                                                     { ppq, "1/4" },      { ppq / 2, "1/8" },          { ppq / 3, "1/8 triplet" },
                                                     { ppq / 4, "1/16" }, { ppq / 6, "1/16 triplet" }, { ppq / 8, "1/32" },
                                                     { ppq / 16, "1/64" } };

String snapName (int t)
{
    for (auto& [v, n] : snaps)
        if (v == t)
            return n;
    return "1/16";
}

void fillSnapMenu (PopupMenu& m, Session& s)
{
    for (auto& [v, n] : snaps)
        m.addItem (n, true, s.snap == v,
                   [&s, v = v]
                   {
                       s.snap = v;
                       s.viewChanged();
                   });
}

ComposeView::ComposeView (Session& x) : s (x), patterns (x)
{
    channelBox.setTooltip ("Channel being edited");
    snapBox.prefix = "Snap";
    snapBox.setTooltip ("Grid that notes snap to. Hold Alt to place freely.");
    keyBox.prefix = "Key";
    chordBox.setTooltip ("What a click places");
    channelBox.onOpen = [this]
    {
        PopupMenu m;
        for (auto& c : s.project().channels)
        {
            PopupMenu::Item it (c.name);
            it.colour = theme::track (c.colour);
            it.isTicked = c.id == s.channelId;
            const int id = c.id;
            it.action = [this, id] { s.selectChannel (id); };
            m.addItem (std::move (it));
        }
        showMenu (m, channelBox);
    };
    snapBox.onOpen = [this]
    {
        PopupMenu m;
        fillSnapMenu (m, s);
        showMenu (m, snapBox);
    };
    keyBox.onOpen = [this] { keyMenu(); };
    chordBox.onOpen = [this]
    {
        PopupMenu m;
        for (int i = 0; i < (int) tools::chordTypes().size(); ++i)
        {
            if (i == 1 || i == 4)
                m.addSeparator();
            m.addItem (tools::chordTypes()[(size_t) i].name, true, i == chord,
                       [this, i]
                       {
                           chord = i;
                           chordBox.setText (tools::chordTypes()[(size_t) i].name);
                       });
        }
        showMenu (m, chordBox);
    };
    chordBox.setText ("Single notes");
    tool.setIcons ({ Icon::pencil, Icon::pointer },
                   { "Draw: click to add, right-click to delete", "Select: drag a box around notes" });
    tool.onSelect = [this] (int) { roll.repaint(); };
    ghost.toggles();
    ghost.setToggleState (true, dontSendNotification);
    ghost.onClick = [this]
    {
        ghosts = ghost.getToggleState();
        roll.repaint();
    };
    toolsButton.setTooltip ("Quantize, strum, arpeggiate and more. Works on the selection, or on everything.");
    toolsButton.onClick = [this] { toolsMenu(); };
    laneMode.setItems ({ "Velocity", "Pan", "Chance" });
    laneMode.onSelect = [this] (int) { roll.repaint(); };
    for (auto* b : { &hbar, &vbar })
    {
        b->addListener (&bars);
        b->setAutoHide (false);
    }
    for (auto* c : std::initializer_list<Component*> { &patterns, &channelBox, &tool, &snapBox, &keyBox, &chordBox, &ghost,
                                                       &toolsButton, &roll, &laneMode, &hbar, &vbar })
        addAndMakeVisible (c);
    s.listeners.add (this);
    viewChanged();
}

ComposeView::~ComposeView()
{
    s.listeners.remove (this);
}

const std::vector<Note>* ComposeView::notes() const
{
    auto* p = s.pattern();
    auto* pt = p != nullptr ? p->part (s.channelId) : nullptr;
    return pt != nullptr ? &pt->notes : nullptr;
}

void ComposeView::editNotes (const String& n, const std::function<void (Project&, std::vector<Note>&)>& f, int g)
{
    if (s.channel() == nullptr)
        return;
    s.edit (n, [&] (Project& p) { f (p, p.pattern (s.patternId)->partFor (s.channelId).notes); }, g);
}

int ComposeView::snapped (double t, bool off) const
{
    const int g = s.snap;
    return off || g <= 0 ? (int) std::round (t) : (int) std::floor (t / g + 0.5) * g;
}

void ComposeView::projectChanged()
{
    if (auto* c = s.channel())
        channelBox.setText (c->name, theme::track (c->colour));
    auto& p = s.project();
    keyBox.setText (p.scale == 0 ? String ("Any")
                                 : keyNames()[p.keyRoot] + " " + String (scales()[(size_t) p.scale].name).toLowerCase()
                                       + (lockScale ? " (locked)" : ""));
    if (auto* v = notes())
        std::erase_if (sel, [&] (int id) { return std::none_of (v->begin(), v->end(), [=] (auto& n) { return n.id == id; }); });
    else
        sel.clear();
    clampScroll();
    roll.repaint();
}

void ComposeView::viewChanged()
{
    snapBox.setText (snapName (s.snap));
    projectChanged();
    if (framedChannel != s.channelId || framedPattern != s.patternId)
        placed = false;
    if (! placed && roll.getHeight() > 100)
        centreOnNotes();
}

void ComposeView::centreOnNotes()
{
    int lo = 127, hi = 0;
    if (auto* v = notes())
        for (auto& n : *v)
        {
            lo = jmin (lo, n.pitch);
            hi = jmax (hi, n.pitch);
        }
    if (lo > hi)
        lo = hi = s.channel() != nullptr ? s.channel()->root : 60;
    scrollY = (127 - (lo + hi) / 2.0) * rowH - gridH() / 2.0;
    scrollX = 0;
    const double fit = (roll.getWidth() - keysW - 30.0) / jmax (ppq, length());
    ppt = jlimit (0.03, 0.4, fit);
    placed = autoFit = true;
    framedChannel = s.channelId;
    framedPattern = s.patternId;
    clampScroll();
    roll.repaint();
}

void ComposeView::clampScroll()
{
    scrollY = jlimit (0.0, jmax (0.0, 128 * rowH - gridH()), scrollY);
    scrollX = jlimit (0.0, jmax (0.0, (length() + ppq * 4) * ppt - (roll.getWidth() - keysW)), scrollX);
    updateBars();
}

void ComposeView::updateBars()
{
    vbar.setRangeLimits (0, 128 * rowH, dontSendNotification);
    vbar.setCurrentRange (scrollY, jmax (1, gridH()), dontSendNotification);
    hbar.setRangeLimits (0, jmax ((length() + ppq * 4) * ppt, scrollX + roll.getWidth() - keysW), dontSendNotification);
    hbar.setCurrentRange (scrollX, jmax (1, roll.getWidth() - keysW), dontSendNotification);
}

void ComposeView::zoom (double fx, double fy, Point<int> about)
{
    const double t = tickAt (about.x), k = (about.y - rulerH + scrollY) / rowH;
    autoFit = false;
    ppt = jlimit (0.02, 1.6, ppt * fx);
    rowH = jlimit (9.0, 34.0, rowH * fy);
    scrollX = t * ppt - (about.x - keysW);
    scrollY = k * rowH - (about.y - rulerH);
    clampScroll();
    roll.repaint();
}

void ComposeView::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (toolbarH).reduced (14, 10);
    const bool wide = getWidth() > 1210;
    toolsButton.setBounds (top.removeFromRight (64));
    top.removeFromRight (6);
    ghost.setBounds (top.removeFromRight (32));
    top.removeFromRight (8);
    channelBox.setBounds (top.removeFromLeft (wide ? 170 : 140));
    top.removeFromLeft (8);
    patterns.setVisible (getWidth() > 1330);
    if (patterns.isVisible())
    {
        patterns.setBounds (top.removeFromLeft (patterns.idealWidth()));
        top.removeFromLeft (8);
    }
    tool.setBounds (top.removeFromLeft (72));
    top.removeFromLeft (8);
    snapBox.setBounds (top.removeFromLeft (116));
    top.removeFromLeft (8);
    keyBox.setBounds (top.removeFromLeft (wide ? 190 : 160));
    top.removeFromLeft (8);
    chordBox.setBounds (top.removeFromLeft (jmin (138, top.getWidth())));
    auto b = r.removeFromBottom (12);
    hbar.setBounds (b.withTrimmedLeft (keysW).withTrimmedRight (12));
    vbar.setBounds (r.removeFromRight (12).withTrimmedTop (rulerH).withTrimmedBottom (laneH));
    roll.setBounds (r);
    laneMode.setBounds (roll.getX() + keysW + 10, roll.getBottom() - laneH + 6, 210, 24);
    if ((! placed || autoFit) && gridH() > 100)
        centreOnNotes();
    clampScroll();
}

void ComposeView::paint (Graphics& g)
{
    auto& t = theme::c();
    g.fillAll (t.window);
    g.setColour (t.panel);
    g.fillRect (0, 0, getWidth(), toolbarH);
}

void ComposeView::frame()
{
    if (! isShowing())
        return;
    double x = -1;
    if (const double t = s.patternTick(); t >= 0)
        x = xOf (std::fmod (t, (double) length()));
    if (std::abs (x - headX) > 0.4)
    {
        for (double q : { headX, x })
            if (q >= 0)
                roll.repaint ((int) q - 2, 0, 5, roll.getHeight());
        headX = x;
    }
}

const Note* ComposeView::hit (Point<int> p, bool* edge) const
{
    if (p.x < keysW || p.y < rulerH || p.y >= rulerH + gridH())
        return nullptr;
    auto* v = notes();
    if (v == nullptr)
        return nullptr;
    const int pitch = pitchAt (p.y);
    for (auto it = v->rbegin(); it != v->rend(); ++it)
        if (it->pitch == pitch)
        {
            const double a = xOf (it->start + it->nudge), b = jmax (a + 5, xOf (it->end() + it->nudge));
            if (p.x >= a && p.x < b + 2)
            {
                if (edge)
                    *edge = p.x > b - jmin (8.0, (b - a) * 0.35);
                return &*it;
            }
        }
    return nullptr;
}

//==============================================================================
void ComposeView::Roll::paint (Graphics& g)
{
    auto& t = theme::c();
    auto& p = v.s.project();
    auto* pat = v.s.pattern();
    auto* ch = v.s.channel();
    if (pat == nullptr || ch == nullptr)
        return;
    const int gh = v.gridH(), W = getWidth(), len = v.length();
    const auto clip = g.getClipBounds();
    const auto col = theme::track (ch->colour);
    auto* list = v.notes();
    { // grid
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (keysW, rulerH, W - keysW, gh);
        for (int pt = v.pitchAt (clip.getBottom()); pt <= v.pitchAt (jmax (rulerH, clip.getY())); ++pt)
        {
            const float y = (float) v.yOf (pt);
            const bool in = p.scale == 0 ? ! String ("1 3 6 8 10").containsWholeWord (String (pt % 12))
                                         : inScale (pt, p.keyRoot, p.scale),
                       root = p.scale != 0 && pt % 12 == p.keyRoot;
            g.setColour (root ? t.panel.interpolatedWith (t.accent, 0.09f) : in ? t.panel : t.window);
            g.fillRect ((float) keysW, y, (float) (W - keysW), (float) v.rowH);
            g.setColour (t.grid);
            g.fillRect ((float) keysW, y, (float) (W - keysW), 1.0f);
        }
        const int sn = v.s.snap > 0 ? v.s.snap : stepTicks, bar = p.barTicks(), beat = ppq * 4 / p.sigDen;
        int minor = sn;
        while (minor * v.ppt < 9)
            minor *= 2;
        const double t0 = jmax (0.0, v.tickAt (clip.getX())), t1 = v.tickAt (clip.getRight());
        auto grid = [&] (int step, Colour c)
        {
            g.setColour (c);
            for (double q = std::floor (t0 / step) * step; q <= t1; q += step)
                g.fillRect ((float) v.xOf (q), (float) rulerH, 1.0f, (float) gh);
        };
        if (minor < beat)
            grid (minor, t.grid.withAlpha (0.8f));
        if (beat * v.ppt > 8)
            grid (beat, t.line.brighter (0.05f));
        grid (bar, t.line.brighter (0.22f));

        if (v.ghosts)
            for (auto& part : pat->parts)
                if (part.channelId != ch->id && p.channel (part.channelId) != nullptr)
                {
                    if (part.notes.empty() || p.channel (part.channelId)->type == InstrumentType::sampler)
                        continue;
                    const int L = pat->partLength (part.channelId);
                    g.setColour (theme::track (p.channel (part.channelId)->colour).withAlpha (0.2f));
                    for (auto& n : part.notes)
                        if (n.start < L)
                            g.fillRoundedRectangle ((float) v.xOf (n.start + n.nudge), (float) v.yOf (n.pitch) + 1,
                                                    jmax (3.0f, (float) (n.length * v.ppt) - 1), (float) v.rowH - 2, 2);
                }
        if (list != nullptr)
            for (auto& n : *list)
            {
                const bool on = v.sel.count (n.id) > 0, out = n.start >= len;
                Rectangle<float> r ((float) v.xOf (n.start + n.nudge), (float) v.yOf (n.pitch) + 1,
                                    jmax (4.0f, (float) (n.length * v.ppt) - 1), (float) v.rowH - 1);
                if (! r.expanded (4).toNearestInt().intersects (clip))
                    continue;
                g.setColour (col.interpolatedWith (t.panel, (1 - n.velocity) * 0.62f)
                                 .withMultipliedAlpha (out                 ? 0.3f
                                                       : n.probability < 1 ? 0.6f
                                                                           : 1.0f));
                g.fillRoundedRectangle (r, 2.5f);
                if (n.repeats > 1)
                {
                    g.setColour (t.window.withAlpha (0.6f));
                    for (int k = 1; k < n.repeats; ++k)
                        g.fillRect (r.getX() + r.getWidth() * (float) k / (float) n.repeats, r.getY(), 1.0f, r.getHeight());
                }
                if (n.slide)
                {
                    Path q;
                    q.addTriangle (r.getX() + 3, r.getBottom() - 3, r.getX() + 3 + r.getHeight() * 0.6f, r.getY() + 3,
                                   r.getX() + 3 + r.getHeight() * 0.6f, r.getBottom() - 3);
                    g.setColour (t.window.withAlpha (0.75f));
                    g.fillPath (q);
                }
                if (on)
                {
                    g.setColour (Colours::white);
                    g.drawRoundedRectangle (r.reduced (0.6f), 2.5f, 1.4f);
                }
                if (v.rowH >= 14 && r.getWidth() > 30 && ! n.slide)
                    theme::text (g, pitchName (n.pitch), r.toNearestInt().withTrimmedLeft (6),
                                 jmin (11.5f, (float) v.rowH * 0.66f), 600, t.window.withAlpha (0.85f));
            }
        g.setColour (t.window.withAlpha (0.5f));
        g.fillRect (Rectangle<float> ((float) v.xOf (len), (float) rulerH, (float) W, (float) gh));
        if (mode == marquee)
        {
            g.setColour (t.accent.withAlpha (0.12f));
            g.fillRect (box);
            g.setColour (t.accent.withAlpha (0.8f));
            g.drawRect (box, 1);
        }
        if (v.headX >= keysW)
        {
            g.setColour (t.text.withAlpha (0.8f));
            g.fillRect ((float) v.headX, (float) rulerH, 1.5f, (float) gh);
        }
    }
    { // keyboard
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (0, rulerH, keysW, gh);
        g.setColour (Colour (0xffd9dcde));
        g.fillRect (0, rulerH, keysW - 1, gh);
        for (int pt = v.pitchAt (rulerH + gh); pt <= v.pitchAt (rulerH); ++pt)
        {
            const float y = (float) v.yOf (pt), h = (float) v.rowH;
            const int k = pt % 12;
            const bool black = k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
            if (pt == playing || pt == hoverPitch)
            {
                g.setColour (pt == playing ? col : col.withAlpha (0.45f));
                g.fillRect (0.0f, y, (float) keysW - 1, h);
            }
            if (black)
            {
                g.setColour (pt == playing ? col.darker (0.2f) : pt == hoverPitch ? Colour (0xff4a5157) : Colour (0xff22262a));
                g.fillRect (0.0f, y, (float) keysW * 0.6f, h);
            }
            else if (k == 0 || k == 5)
            {
                g.setColour (Colour (0xffa9aeb2));
                g.fillRect (0.0f, y + h - 0.5f, (float) keysW, 1.0f);
            }
            if (k == 0)
                theme::text (g, pitchName (pt), { keysW - 32, (int) y, 28, (int) h }, 11, 600, Colour (0xff555c62),
                             Justification::centredRight);
        }
    }
    { // ruler
        Graphics::ScopedSaveState ss (g);
        g.setColour (t.panel);
        g.fillRect (0, 0, W, rulerH);
        g.setColour (t.window);
        g.fillRect (0, rulerH - 1, W, 1);
        g.reduceClipRegion (keysW, 0, W, rulerH);
        const int bar = p.barTicks(), beat = ppq * 4 / p.sigDen;
        for (int b = jmax (0, (int) (v.tickAt (keysW) / beat)); v.xOf (b * beat) < W; ++b)
        {
            const float x = (float) v.xOf (b * beat);
            const bool isBar = b * beat % bar == 0;
            if (! isBar && beat * v.ppt < 44)
                continue;
            const int bi = b * beat / bar + 1;
            g.setColour (isBar ? t.faint : t.line.brighter (0.1f));
            g.fillRect (x, (float) rulerH - (isBar ? 9 : 5), 1.0f, isBar ? 8.0f : 4.0f);
            theme::text (g, isBar ? String (bi) : String (bi) + "." + String (b * beat % bar / beat + 1),
                         Rectangle<int> ((int) x + 5, 0, 50, rulerH - 2), 11.5f, isBar ? 600 : 400, isBar ? t.dim : t.faint);
        }
        const float ex = (float) v.xOf (len);
        g.setColour (col);
        g.fillRect (ex - 1.5f, 3.0f, 3.0f, (float) rulerH - 6);
    }
    { // detail lane
        const int y0 = getHeight() - v.laneH;
        g.setColour (t.panel);
        g.fillRect (0, y0, W, v.laneH);
        g.setColour (t.window);
        g.fillRect (0, y0, W, 2);
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (keysW, y0 + 34, W - keysW, v.laneH - 34);
        const int m = v.laneMode.selected();
        const float top = (float) y0 + 36, h = (float) v.laneH - 42, base = top + h;
        g.setColour (t.grid.brighter (0.1f));
        if (m == 1)
            g.fillRect ((float) keysW, top + h / 2, (float) W, 1.0f);
        if (list != nullptr)
            for (auto& n : *list)
            {
                const float x = (float) v.xOf (n.start + n.nudge);
                if (x < -20 || x > (float) W)
                    continue;
                const bool on = v.sel.empty() || v.sel.count (n.id);
                const float val = m == 0 ? n.velocity : m == 1 ? n.pan * 0.5f + 0.5f : n.probability, y = base - val * h;
                g.setColour (col.withMultipliedAlpha (on ? 1.0f : 0.35f));
                const float o = m == 1 ? top + h / 2 : base;
                g.fillRect (x, jmin (o, y), 2.0f, std::abs (o - y));
                g.fillEllipse (x - 2.5f, y - 3.5f, 7, 7);
            }
        g.setColour (t.window.withAlpha (0.5f));
        g.fillRect (Rectangle<float> ((float) v.xOf (len), top, (float) W, h));
    }
}

void ComposeView::Roll::playKey (int pitch, float vel)
{
    if (pitch == playing)
        return;
    if (playing >= 0)
        v.s.engine.noteOff (v.s.channelId, playing);
    playing = pitch;
    if (pitch >= 0)
        v.s.engine.noteOn (v.s.channelId, pitch, vel);
    repaint (0, 0, keysW, getHeight());
}

void ComposeView::Roll::eraseAt (Point<int> p)
{
    if (auto* n = v.hit (p))
    {
        const int id = n->id;
        v.editNotes (
            "Delete note", [=] (Project&, std::vector<Note>& l) { std::erase_if (l, [=] (auto& x) { return x.id == id; }); },
            gesture);
    }
}

void ComposeView::Roll::mouseDown (const MouseEvent& e)
{
    auto pos = e.getPosition();
    downAt = pos;
    gesture = v.s.doc.newGesture();
    mode = none;
    copied = false;
    const int laneY = getHeight() - v.laneH;
    if (v.s.channel() == nullptr)
        return;
    if (e.mods.isMiddleButtonDown())
    {
        mode = pan;
        panFrom = { roundToInt (v.scrollX), roundToInt (v.scrollY) };
        return;
    }
    if (std::abs (pos.y - laneY) < 4)
    {
        mode = laneSize;
        panFrom.y = v.laneH;
        return;
    }
    if (pos.y < rulerH)
    {
        if (pos.x < keysW)
            return;
        if (std::abs (pos.x - v.xOf (v.length())) < 8)
            mode = setEnd;
        else
        {
            mode = seek;
            v.s.setMode (Engine::Mode::pattern);
            v.s.seek (jlimit (0.0, (double) v.length() - 1, (double) v.snapped (v.tickAt (pos.x), e.mods.isAltDown())));
        }
        return;
    }
    if (pos.y > laneY)
    {
        if (pos.x > keysW)
        {
            mode = laneEdit;
            laneApply (e);
        }
        return;
    }
    if (pos.x < keysW)
    {
        mode = keysPlay;
        playKey (v.pitchAt (pos.y), jlimit (0.3f, 1.0f, (float) pos.x / keysW));
        return;
    }
    if (e.mods.isPopupMenu())
    {
        mode = erase;
        eraseAt (pos);
        return;
    }

    bool edge = false;
    auto* n = v.hit (pos, &edge);
    if (n == nullptr && (v.tool.selected() == 1 || e.mods.isCtrlDown()))
    {
        mode = marquee;
        before = e.mods.isShiftDown() ? v.sel : tools::Ids();
        v.sel = before;
        box = {};
        repaint();
        return;
    }
    if (n == nullptr)
    {
        // Place a note or a whole chord, then keep dragging it.
        auto& p = v.s.project();
        int pitch = v.pitchAt (pos.y);
        if (v.lockScale)
            pitch = snapToScale (pitch, p.keyRoot, p.scale);
        const int g = v.s.snap > 0 ? v.s.snap : 1,
                  st = jmax (0, e.mods.isAltDown() ? (int) v.tickAt (pos.x) : (int) std::floor (v.tickAt (pos.x) / g) * g);
        const auto pitches = tools::chordPitches (pitch, v.chord, p.keyRoot, p.scale);
        v.sel.clear();
        v.editNotes (
            "Add note",
            [&] (Project& q, std::vector<Note>& l)
            {
                for (int pt : pitches)
                {
                    Note x;
                    x.id = q.newId();
                    x.start = st;
                    x.length = v.lastLen;
                    x.pitch = pt;
                    x.velocity = v.lastVel;
                    l.push_back (x);
                    if (pitches.size() > 1)
                        v.sel.insert (x.id);
                    grabbed = x.id;
                }
                auto* pat = q.pattern (v.s.patternId);
                auto& part = pat->partFor (v.s.channelId);
                if (part.length == 0 && st >= pat->length)
                    pat->length = (st / q.barTicks() + 1) * q.barTicks();
            },
            gesture);
        if (! v.s.isPlaying())
            for (int pt : pitches)
                v.s.audition (v.s.channelId, pt, v.lastVel, jmin (ppq, v.lastLen));
        mode = move;
        origin = *v.notes();
        return;
    }
    grabbed = n->id;
    v.lastLen = n->length;
    v.lastVel = n->velocity;
    if (e.mods.isShiftDown() && ! edge)
    {
        if (! v.sel.erase (n->id))
            v.sel.insert (n->id);
        if (! v.sel.count (grabbed))
        {
            repaint();
            return;
        }
    }
    else if (! v.sel.count (n->id))
        v.sel.clear();
    if (! v.s.isPlaying())
        v.s.audition (v.s.channelId, n->pitch, n->velocity, jmin (ppq, n->length));
    mode = edge ? resize : move;
    origin = *v.notes();
    repaint();
}

void ComposeView::Roll::mouseDrag (const MouseEvent& e)
{
    const auto pos = e.getPosition();
    const bool freeMove = e.mods.isAltDown();
    auto affected = [&] (int id) { return v.sel.empty() || ! v.sel.count (grabbed) ? id == grabbed : v.sel.count (id) > 0; };
    switch (mode)
    {
    case pan:
        v.scrollX = panFrom.x - e.getDistanceFromDragStartX();
        v.scrollY = panFrom.y - e.getDistanceFromDragStartY();
        v.clampScroll();
        repaint();
        break;
    case laneSize:
        v.laneH = jlimit (70, getHeight() / 2, panFrom.y - e.getDistanceFromDragStartY());
        v.resized();
        repaint();
        break;
    case erase:
        eraseAt (pos);
        break;
    case keysPlay:
        playKey (v.pitchAt (pos.y), 0.8f);
        break;
    case laneEdit:
        laneApply (e);
        break;
    case seek:
        v.s.seek (jlimit (0.0, (double) v.length() - 1, (double) v.snapped (v.tickAt (pos.x), freeMove)));
        break;
    case setEnd:
    {
        const int L =
            jmax (stepTicks, (int) std::round (v.tickAt (pos.x) / (freeMove ? stepTicks : ppq)) * (freeMove ? stepTicks : ppq));
        v.s.edit (
            "Pattern length",
            [&] (Project& p)
            {
                auto* q = p.pattern (v.s.patternId);
                auto& part = q->partFor (v.s.channelId);
                if (part.length > 0)
                    part.length = L;
                else
                    q->length = L;
            },
            gesture);
        break;
    }
    case marquee:
    {
        box = Rectangle<int> (downAt, pos);
        v.sel = before;
        if (auto* l = v.notes())
            for (auto& n : *l)
                if (Rectangle<double> (v.xOf (n.start + n.nudge), v.yOf (n.pitch), n.length * v.ppt, v.rowH)
                        .toNearestInt()
                        .intersects (box))
                    v.sel.insert (n.id);
        repaint();
        break;
    }
    case move:
    {
        if (! e.mouseWasDraggedSinceMouseDown())
            return;
        auto it = std::find_if (origin.begin(), origin.end(), [&] (auto& n) { return n.id == grabbed; });
        if (it == origin.end())
            return;
        if (e.mods.isCtrlDown() && ! copied && ! before.count (-1)) // Ctrl+drag leaves a copy behind
        {
            copied = true;
            tools::Ids fresh;
            int newGrab = 0;
            v.editNotes (
                "Copy notes",
                [&] (Project& p, std::vector<Note>& l)
                {
                    std::vector<Note> add;
                    for (auto& n : l)
                        if (affected (n.id))
                        {
                            auto c = n;
                            c.id = p.newId();
                            if (n.id == grabbed)
                                newGrab = c.id;
                            fresh.insert (c.id);
                            add.push_back (c);
                        }
                    l.insert (l.end(), add.begin(), add.end());
                },
                gesture);
            v.sel = fresh;
            grabbed = newGrab;
            origin = *v.notes();
            it = std::find_if (origin.begin(), origin.end(), [&] (auto& n) { return n.id == grabbed; });
        }
        int dt = v.snapped (it->start + e.getDistanceFromDragStartX() / v.ppt, freeMove) - it->start;
        if (! freeMove && v.s.snap > 0 && it->start % v.s.snap != 0)
            dt = (int) std::round (e.getDistanceFromDragStartX() / v.ppt / v.s.snap) * v.s.snap;
        int dp = v.pitchAt (pos.y) - v.pitchAt (downAt.y);
        int lo = 1 << 30, pl = 127, ph = 0;
        for (auto& n : origin)
            if (affected (n.id))
            {
                lo = jmin (lo, n.start);
                pl = jmin (pl, n.pitch);
                ph = jmax (ph, n.pitch);
            }
        dt = jmax (dt, -lo);
        dp = jlimit (-pl, 127 - ph, dp);
        auto& p = v.s.project();
        const int was = std::find_if (v.notes()->begin(), v.notes()->end(), [&] (auto& n) { return n.id == grabbed; })->pitch;
        int now = was;
        v.editNotes (
            "Move notes",
            [&] (Project&, std::vector<Note>& l)
            {
                for (auto& n : l)
                    if (affected (n.id))
                        for (auto& o : origin)
                            if (o.id == n.id)
                            {
                                n.start = o.start + dt;
                                n.pitch = o.pitch + dp;
                                if (v.lockScale)
                                    n.pitch = snapToScale (n.pitch, p.keyRoot, p.scale);
                                if (n.id == grabbed)
                                    now = n.pitch;
                            }
            },
            gesture);
        if (now != was && ! v.s.isPlaying())
            v.s.audition (v.s.channelId, now, v.lastVel, stepTicks);
        break;
    }
    case resize:
    {
        auto it = std::find_if (origin.begin(), origin.end(), [&] (auto& n) { return n.id == grabbed; });
        if (it == origin.end())
            return;
        const int end = v.snapped (it->end() + e.getDistanceFromDragStartX() / v.ppt, freeMove),
                  d = jmax (freeMove ? 20 : jmin (it->length, v.s.snap > 0 ? v.s.snap : 20), end - it->start) - it->length;
        v.editNotes (
            "Resize notes",
            [&] (Project&, std::vector<Note>& l)
            {
                for (auto& n : l)
                    if (affected (n.id))
                        for (auto& o : origin)
                            if (o.id == n.id)
                                n.length = jmax (20, o.length + d);
            },
            gesture);
        v.lastLen = jmax (20, it->length + d);
        break;
    }
    case none:
        break;
    }
}

void ComposeView::Roll::mouseUp (const MouseEvent& e)
{
    if (mode == keysPlay)
        playKey (-1, 0);
    if (mode == move && ! e.mouseWasDraggedSinceMouseDown() && ! e.mods.isShiftDown() && v.tool.selected() == 1)
        v.sel = { grabbed };
    mode = none;
    repaint();
}

void ComposeView::Roll::mouseMove (const MouseEvent& e)
{
    bool edge = false;
    auto* n = v.hit (e.getPosition(), &edge);
    const int laneY = getHeight() - v.laneH;
    setMouseCursor (std::abs (e.y - laneY) < 4 ? MouseCursor::UpDownResizeCursor
                    : edge || (e.y < rulerH && e.x > keysW && std::abs (e.x - v.xOf (v.length())) < 8)
                        ? MouseCursor::LeftRightResizeCursor
                    : n != nullptr ? MouseCursor::DraggingHandCursor
                                   : MouseCursor::NormalCursor);
    const int hp = e.y >= rulerH && e.y < laneY ? v.pitchAt (e.y) : -1;
    if (hp != hoverPitch)
    {
        hoverPitch = hp;
        repaint (0, 0, keysW, getHeight());
    }
}

void ComposeView::Roll::laneApply (const MouseEvent& e)
{
    auto* l = v.notes();
    if (l == nullptr)
        return;
    const float x = jlimit (0.0f, 1.0f, (float) (getHeight() - 6 - e.y) / (float) (v.laneH - 42));
    const int m = v.laneMode.selected();
    double best = 1.0e9;
    for (auto& n : *l)
        if (v.sel.empty() || v.sel.count (n.id))
            best = jmin (best, std::abs (v.xOf (n.start + n.nudge) - e.x));
    if (best > 14)
        return;
    v.editNotes (
        m == 0   ? "Velocity"
        : m == 1 ? "Note pan"
                 : "Note chance",
        [&] (Project&, std::vector<Note>& q)
        {
            for (auto& n : q)
                if ((v.sel.empty() || v.sel.count (n.id)) && std::abs (std::abs (v.xOf (n.start + n.nudge) - e.x) - best) < 0.5)
                {
                    if (m == 0)
                        v.lastVel = n.velocity = jmax (0.05f, x);
                    else if (m == 1)
                        n.pan = std::abs (x - 0.5f) < 0.04f ? 0 : x * 2 - 1;
                    else
                        n.probability = jmax (0.05f, x);
                }
        },
        gesture);
}

void ComposeView::Roll::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    if (e.mods.isCtrlDown())
    {
        const double f = std::pow (1.7, w.deltaY);
        if (e.mods.isShiftDown() || e.x < keysW)
            v.zoom (1, f, e.getPosition());
        else
            v.zoom (f, 1, e.getPosition());
        return;
    }
    if (e.mods.isShiftDown())
        v.scrollX -= (w.deltaX != 0 ? w.deltaX : w.deltaY) * 300;
    else
    {
        v.scrollY -= w.deltaY * 300;
        v.scrollX -= w.deltaX * 300;
    }
    v.clampScroll();
    repaint();
}

void ComposeView::Roll::mouseMagnify (const MouseEvent& e, float f)
{
    v.zoom (f, 1, e.getPosition());
}

//==============================================================================
void ComposeView::keyMenu()
{
    PopupMenu m, roots;
    auto& p = s.project();
    const auto names = keyNames();
    for (int i = 0; i < 12; ++i)
        roots.addItem (names[i], true, p.keyRoot == i,
                       [this, i]
                       {
                           s.edit ("Key",
                                   [&] (Project& q)
                                   {
                                       q.keyRoot = i;
                                       if (q.scale == 0)
                                           q.scale = 1;
                                   });
                       });
    m.addSubMenu ("Root note: " + names[p.keyRoot], roots);
    m.addSeparator();
    for (int i = 0; i < (int) scales().size(); ++i)
        m.addItem (i == 0 ? String ("Any note (no scale)") : String (scales()[(size_t) i].name), true, p.scale == i,
                   [this, i] { s.edit ("Scale", [&] (Project& q) { q.scale = i; }); });
    m.addSeparator();
    m.addItem ("Only allow notes in the scale", p.scale != 0, lockScale,
               [this]
               {
                   lockScale = ! lockScale;
                   projectChanged();
               });
    showMenu (m, keyBox);
}

void ComposeView::toolsMenu()
{
    PopupMenu m;
    const int grid = s.snap > 0 ? s.snap : stepTicks;
    auto& pr = s.project();
    const int key = pr.keyRoot, sc = pr.scale == 0 ? 1 : pr.scale;
    auto add = [this] (PopupMenu& to, const String& n, std::function<void (Project&, std::vector<Note>&)> f, KeyPress k = {})
    {
        PopupMenu::Item it (n);
        it.shortcutKeyDescription = shortcutText (k);
        it.isEnabled = notes() != nullptr && ! notes()->empty();
        it.action = [this, n, f] { editNotes (n.upToFirstOccurrenceOf ("...", false, false), f); };
        to.addItem (std::move (it));
    };
    if (auto* pat = s.pattern(); pat != nullptr && s.channel() != nullptr && s.channel()->type != InstrumentType::chop)
    {
        // Progressions in the key of the beat; if none is set, in the key the notes suggest.
        const auto guess = write::guessKey (pr);
        const int root = pr.scale == 0 ? guess.root : pr.keyRoot, scale = pr.scale == 0 ? guess.scale : pr.scale;
        const int len = pat->partLength (s.channelId);
        PopupMenu chords;
        auto& all = write::progressions();
        for (int i = 0; i < (int) all.size(); ++i)
            if (all[(size_t) i].minor == write::isMinorScale (scale))
            {
                const auto cs = write::chordsFor (all[(size_t) i], root, scale, len);
                StringArray names;
                for (auto& c : cs)
                    names.add (keyNames()[c.root]);
                chords.addItem (String (all[(size_t) i].mood) + "   " + names.joinIntoString (" "),
                                [this, cs]
                                {
                                    editNotes ("Write chords",
                                               [&] (Project& p, std::vector<Note>& l)
                                               {
                                                   Random r;
                                                   l = write::playChords (cs, write::Style::held, [&p] { return p.newId(); }, r);
                                               });
                                    centreOnNotes();
                                });
            }
        m.addSubMenu ("Write chords in " + keyNames()[root] + " " + String (scales()[(size_t) scale].name).toLowerCase(), chords);
        std::vector<Note> heard; // chords to write against: the channel with the most overlapping notes
        size_t most = 0;
        for (auto& part : pat->parts)
        {
            size_t stacked = 0;
            for (auto& a : part.notes)
                for (auto& b : part.notes)
                    stacked += a.start == b.start && a.pitch < b.pitch;
            if (part.channelId != s.channelId && stacked > most)
            {
                most = stacked;
                heard = part.notes;
            }
        }
        const auto cs = most > 0 ? write::findChords (heard, len) : std::vector<write::Chord>();
        m.addItem ("Write a melody over the chords", ! cs.empty(), false,
                   [this, cs, root, scale, len]
                   {
                       editNotes ("Write melody",
                                  [&] (Project& p, std::vector<Note>& l)
                                  {
                                      Random r;
                                      l = write::melody (cs, root, scale, len, [&p] { return p.newId(); }, r);
                                  });
                       centreOnNotes();
                   });
    }
    m.addSectionHeader (sel.empty() ? "All notes in this channel"
                                    : String (sel.size()) + (sel.size() == 1 ? " selected note" : " selected notes"));
    add (
        m, "Quantize", [=, this] (auto&, auto& l) { tools::quantise (l, sel, grid, 1); },
        KeyPress ('q', ModifierKeys::ctrlModifier, 0));
    add (m, "Quantize halfway", [=, this] (auto&, auto& l) { tools::quantise (l, sel, grid, 0.5f); });
    add (m, "Humanize",
         [this] (auto&, auto& l)
         {
             Random r;
             tools::humanise (l, sel, 0.35f, r);
         });
    m.addSeparator();
    PopupMenu st;
    add (st, "Up, gentle", [this] (auto&, auto& l) { tools::strum (l, sel, 14, false); });
    add (st, "Up, slow", [this] (auto&, auto& l) { tools::strum (l, sel, 40, false); });
    add (st, "Down, gentle", [this] (auto&, auto& l) { tools::strum (l, sel, 14, true); });
    add (st, "Down, slow", [this] (auto&, auto& l) { tools::strum (l, sel, 40, true); });
    m.addSubMenu ("Strum chords", st);
    PopupMenu ar;
    const std::pair<const char*, tools::Arp> modes[] = { { "Up", tools::Arp::up },
                                                         { "Down", tools::Arp::down },
                                                         { "Up and down", tools::Arp::upDown },
                                                         { "Random", tools::Arp::random } };
    for (auto& [n, a] : modes)
        add (ar, n,
             [=, this, a = a] (Project& p, auto& l)
             {
                 Random r;
                 tools::arpeggiate (l, sel, grid, a, [&p] { return p.newId(); }, r);
             });
    m.addSubMenu ("Arpeggiate at " + snapName (grid), ar);
    add (m, "Inversion up", [this] (auto&, auto& l) { tools::invert (l, sel, true); });
    add (m, "Inversion down", [this] (auto&, auto& l) { tools::invert (l, sel, false); });
    m.addSeparator();
    add (
        m, "Extend to next note", [this] (auto&, auto& l) { tools::legato (l, sel, length()); },
        KeyPress ('l', ModifierKeys::ctrlModifier, 0));
    add (m, "Split at the playhead",
         [this] (Project& p, auto& l) { tools::split (l, sel, snapped (s.playhead()), [&p] { return p.newId(); }); });
    add (m, "Merge same pitch", [this] (auto&, auto& l) { tools::merge (l, sel); });
    add (m, "Reverse", [this] (auto&, auto& l) { tools::reverse (l, sel); });
    add (
        m, "Toggle slide",
        [this] (auto&, auto& l)
        {
            for (auto& n : l)
                if (sel.empty() || sel.count (n.id))
                    n.slide = ! n.slide;
        },
        KeyPress ('g', ModifierKeys::ctrlModifier, 0));
    m.addSeparator();
    add (m, "Move into key", [=, this] (auto&, auto& l) { tools::snapToKey (l, sel, key, sc); });
    add (m, "Vary the melody",
         [=, this] (auto&, auto& l)
         {
             Random r;
             tools::vary (l, sel, key, sc, r);
         });
    showMenu (m, toolsButton);
}

void ComposeView::copy()
{
    clipboard.clear();
    if (auto* l = notes())
        for (auto& n : *l)
            if (sel.count (n.id))
                clipboard.push_back (n);
    int lo = 1 << 30;
    for (auto& n : clipboard)
        lo = jmin (lo, n.start);
    const int b = s.project().barTicks();
    for (auto& n : clipboard)
        n.start -= lo / b * b;
}

void ComposeView::paste()
{
    if (clipboard.empty())
        return;
    const int b = s.project().barTicks(), at = (int) (s.playhead() / b) * b;
    tools::Ids fresh;
    editNotes ("Paste notes",
               [&] (Project& p, std::vector<Note>& l)
               {
                   for (auto n : clipboard)
                   {
                       n.id = p.newId();
                       n.start += at;
                       fresh.insert (n.id);
                       l.push_back (n);
                   }
               });
    sel = fresh;
    roll.repaint();
}

bool ComposeView::key (const KeyPress& k)
{
    auto* l = notes();
    const auto mods = k.getModifiers();
    const int c = k.getKeyCode();
    auto each = [&] (const String& n, std::function<void (Note&)> f)
    {
        if (sel.empty())
            return false;
        editNotes (n,
                   [&] (Project&, std::vector<Note>& v)
                   {
                       for (auto& x : v)
                           if (sel.count (x.id))
                               f (x);
                   });
        return true;
    };
    auto remove = [&] (const String& n)
    {
        if (sel.empty())
            return false;
        editNotes (n,
                   [&] (Project&, std::vector<Note>& v) { std::erase_if (v, [&] (auto& x) { return sel.count (x.id) > 0; }); });
        return true;
    };
    if (mods.isCtrlDown())
        switch (c)
        {
        case 'A':
            sel.clear();
            if (l != nullptr)
                for (auto& n : *l)
                    sel.insert (n.id);
            roll.repaint();
            return true;
        case 'C':
            copy();
            return true;
        case 'X':
            copy();
            remove ("Cut notes");
            return true;
        case 'V':
            paste();
            return true;
        case 'Q':
            if (l != nullptr)
                editNotes ("Quantize", [&] (Project&, auto& v) { tools::quantise (v, sel, s.snap > 0 ? s.snap : stepTicks, 1); });
            return true;
        case 'L':
            if (l != nullptr)
                editNotes ("Extend notes", [&] (Project&, auto& v) { tools::legato (v, sel, length()); });
            return true;
        case 'G':
            each ("Slide", [] (Note& n) { n.slide = ! n.slide; });
            return true;
        case 'D':
        {
            if (sel.empty() || l == nullptr)
                return true;
            int a = 1 << 30, b = 0;
            for (auto& n : *l)
                if (sel.count (n.id))
                {
                    a = jmin (a, n.start);
                    b = jmax (b, n.end());
                }
            const int g = s.snap > 0 ? s.snap : 1, span = (b - a + g - 1) / g * g;
            tools::Ids fresh;
            editNotes ("Duplicate notes",
                       [&] (Project& p, std::vector<Note>& v)
                       {
                           std::vector<Note> add;
                           for (auto& n : v)
                               if (sel.count (n.id))
                               {
                                   auto x = n;
                                   x.id = p.newId();
                                   x.start += span;
                                   fresh.insert (x.id);
                                   add.push_back (x);
                               }
                           v.insert (v.end(), add.begin(), add.end());
                           auto* pt = p.pattern (s.patternId);
                           if (pt->partFor (s.channelId).length == 0)
                               while (b + span > pt->length && pt->length < ppq * 256)
                                   pt->length += p.barTicks();
                       });
            sel = fresh;
            roll.repaint();
            return true;
        }
        default:
            break;
        }
    if (c == KeyPress::deleteKey || c == KeyPress::backspaceKey)
        return remove ("Delete notes");
    if (c == KeyPress::escapeKey)
    {
        if (sel.empty())
            return false;
        sel.clear();
        roll.repaint();
        return true;
    }
    const int st = mods.isShiftDown() ? 12 : 1, dt = s.snap > 0 ? s.snap : 30;
    if (! mods.isCtrlDown())
    {
        if (c == KeyPress::upKey || c == KeyPress::downKey)
        {
            if (sel.empty())
                return false;
            editNotes ("Transpose", [&] (Project&, auto& v) { tools::transpose (v, sel, c == KeyPress::upKey ? st : -st); });
            return true;
        }
        if (c == KeyPress::leftKey)
            return each ("Nudge notes", [=] (Note& n) { n.start = jmax (0, n.start - dt); });
        if (c == KeyPress::rightKey)
            return each ("Nudge notes", [=] (Note& n) { n.start += dt; });
        if (! mods.isAnyModifierKeyDown() && c == 'P')
        {
            tool.select (0);
            return true;
        }
        if (! mods.isAnyModifierKeyDown() && c == 'E')
        {
            tool.select (1);
            return true;
        }
    }
    return false;
}
}
