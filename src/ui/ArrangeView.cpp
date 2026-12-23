#include "ArrangeView.h"
#include "../model/Starters.h"
#include "Browser.h"

namespace loom
{
static constexpr int toolbarH = 52, clipHead = 17;

ArrangeView::ArrangeView (Session& x) : s (x)
{
    tool.setIcons ({ Icon::pencil, Icon::pointer, Icon::scissors },
                   { "Draw: click to place the current pattern, right-click to delete", "Select: drag a box around clips",
                     "Split: click a clip to cut it" });
    tool.onSelect = [this] (int) { canvas.repaint(); };
    snapBox.prefix = "Snap";
    snapBox.setTooltip ("Grid that clips snap to. Hold Alt to place freely.");
    snapBox.onOpen = [this]
    {
        PopupMenu m;
        const std::pair<int, const char*> v[] = { { -1, "Auto" }, { 0, "Off" },       { ppq * 4, "1 bar" }, { ppq * 2, "1/2" },
                                                  { ppq, "1/4" }, { ppq / 2, "1/8" }, { ppq / 4, "1/16" } };
        for (auto& [t, n] : v)
            m.addItem (n, true, gridSnap == t,
                       [this, t = t, n = n]
                       {
                           gridSnap = t;
                           snapBox.setText (n);
                           canvas.repaint();
                       });
        showMenu (m, snapBox);
    };
    snapBox.setText ("1 bar");
    patternBox.setTooltip ("Pattern the draw tool places");
    patternBox.onOpen = [this]
    {
        PopupMenu m;
        for (auto& p : s.project().patterns)
        {
            PopupMenu::Item it (p->name);
            it.colour = theme::track (p->colour);
            it.isTicked = p->id == s.patternId;
            const int id = p->id;
            it.action = [this, id] { s.selectPattern (id); };
            m.addItem (std::move (it));
        }
        showMenu (m, patternBox);
    };
    addTrack.onClick = [this] { s.edit ("Add track", [] (Project& p) { p.addLane(); }); };
    fitButton.setTooltip ("Zoom to show the whole song");
    fitButton.onClick = [this] { fit(); };
    for (auto* b : { &hbar, &vbar })
    {
        b->addListener (&bars);
        b->setAutoHide (false);
    }
    for (auto* c :
         std::initializer_list<Component*> { &tool, &snapBox, &patternBox, &addTrack, &fitButton, &canvas, &hbar, &vbar })
        addAndMakeVisible (c);
    s.listeners.add (this);
    viewChanged();
}

ArrangeView::~ArrangeView()
{
    s.listeners.remove (this);
}

void ArrangeView::projectChanged()
{
    if (auto* p = s.pattern())
        patternBox.setText (p->name, theme::track (p->colour));
    std::erase_if (sel, [&] (int id) { return s.project().clip (id) == nullptr; });
    clampScroll();
    canvas.repaint();
}

void ArrangeView::viewChanged()
{
    projectChanged();
    auto& l = s.project().lanes;
    if (s.revealLane != 0 && s.workspace == Workspace::arrange && canvas.getHeight() > 0)
    {
        for (int i = 0; i < (int) l.size(); ++i)
            if (l[(size_t) i].id == s.revealLane)
            {
                const int y = laneY (i), bottom = y + l[(size_t) i].height;
                scrollY += bottom > canvas.getHeight() ? bottom - canvas.getHeight() : y < topH ? y - topH : 0;
            }
        s.revealLane = 0;
        clampScroll();
        canvas.repaint();
    }
}

int ArrangeView::clipLane (int index) const
{
    auto& l = s.project().lanes;
    if (isPositiveAndBelow (index, l.size()) && ! l[(size_t) index].isAutomation())
        return l[(size_t) index].id;
    for (int i = jmin (index, (int) l.size() - 1); i >= 0 && index < (int) l.size(); --i)
        if (! l[(size_t) i].isAutomation())
            return l[(size_t) i].id;
    return 0;
}

int ArrangeView::pointAt (int lane, Point<int> at) const
{
    auto& l = s.project().lanes[(size_t) lane];
    const auto a = lineArea ({ headW, laneY (lane), 1, l.height - 1 });
    int best = -1;
    float d = 9;
    for (int i = 0; i < (int) l.points.size(); ++i)
    {
        auto& q = l.points[(size_t) i];
        const Point<float> c ((float) xOf (q.tick), a.getBottom() - q.value * a.getHeight());
        if (const float k = c.getDistanceFrom (at.toFloat()); k < d)
        {
            d = k;
            best = i;
        }
    }
    return best;
}

int ArrangeView::laneY (int i) const
{
    int y = topH;
    auto& l = s.project().lanes;
    for (int k = 0; k < i && k < (int) l.size(); ++k)
        y += l[(size_t) k].height;
    return y - (int) scrollY;
}

int ArrangeView::laneAt (int y) const
{
    int top = topH - (int) scrollY;
    auto& l = s.project().lanes;
    for (int i = 0; i < (int) l.size(); ++i)
    {
        top += l[(size_t) i].height;
        if (y < top)
            return i;
    }
    return (int) l.size();
}

int ArrangeView::contentH() const
{
    int h = 0;
    for (auto& l : s.project().lanes)
        h += l.height;
    return h;
}

int ArrangeView::snapTicks() const
{
    if (gridSnap >= 0)
        return gridSnap;
    int g = s.project().barTicks();
    while (g * ppt > 70 && g > stepTicks)
        g /= 2;
    return g;
}

int ArrangeView::snapped (double t, bool off) const
{
    const int g = snapTicks();
    return jmax (0, off || g <= 0 ? (int) std::round (t) : (int) std::floor (t / g + 0.5) * g);
}

void ArrangeView::fit()
{
    const int len = jmax (s.project().songEnd(), s.project().barTicks() * 16);
    ppt = jlimit (0.0015, 0.5, (canvas.getWidth() - headW - 40.0) / len);
    scrollX = 0;
    autoFit = true;
    clampScroll();
    canvas.repaint();
}

void ArrangeView::clampScroll()
{
    const double w = canvas.getWidth() - headW, full = (jmax (s.project().songEnd(), 0) + s.project().barTicks() * 32) * ppt,
                 h = canvas.getHeight() - topH, fh = contentH() + 60;
    scrollX = jlimit (0.0, jmax (0.0, full - w), scrollX);
    scrollY = jlimit (0.0, jmax (0.0, fh - h), scrollY);
    hbar.setRangeLimits (0, jmax (full, w), dontSendNotification);
    hbar.setCurrentRange (scrollX, jmax (1.0, w), dontSendNotification);
    vbar.setRangeLimits (0, jmax (fh, h), dontSendNotification);
    vbar.setCurrentRange (scrollY, jmax (1.0, h), dontSendNotification);
}

void ArrangeView::zoom (double f, int x)
{
    const double t = tickAt (x);
    autoFit = false;
    ppt = jlimit (0.0015, 0.5, ppt * f);
    scrollX = t * ppt - (x - headW);
    clampScroll();
    canvas.repaint();
}

void ArrangeView::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (toolbarH).reduced (14, 10);
    tool.setBounds (top.removeFromLeft (108));
    top.removeFromLeft (8);
    patternBox.setBounds (top.removeFromLeft (196));
    top.removeFromLeft (8);
    snapBox.setBounds (top.removeFromLeft (116));
    addTrack.setBounds (top.removeFromRight (addTrack.idealWidth()));
    top.removeFromRight (6);
    fitButton.setBounds (top.removeFromRight (44));
    hbar.setBounds (r.removeFromBottom (12).withTrimmedLeft (headW).withTrimmedRight (12));
    vbar.setBounds (r.removeFromRight (12).withTrimmedTop (topH));
    canvas.setBounds (r);
    if (autoFit && r.getWidth() > 300)
        fit();
    clampScroll();
}

void ArrangeView::paint (Graphics& g)
{
    auto& t = theme::c();
    g.fillAll (t.window);
    g.setColour (t.panel);
    g.fillRect (0, 0, getWidth(), toolbarH);
}

void ArrangeView::frame()
{
    if (! isShowing())
        return;
    const double head = s.playhead(), x = s.engine.mode() == Engine::Mode::song ? xOf (head) : -1;
    auto& lanes = s.project().lanes;
    if (s.takeRunning())
    {
        if (head < lastHead || lastHead < s.takeStart)
            passStart = head < s.takeStart ? s.project().loopStart : s.takeStart;
        lastHead = head;
    }
    else
        lastHead = 0;
    if (s.recordLane != 0)
    {
        const float level = s.inputLevel();
        const bool moved = input.push (level, level);
        for (int i = 0; i < (int) lanes.size(); ++i)
            if (lanes[(size_t) i].id == s.recordLane)
            {
                if (s.takeRunning())
                    canvas.repaint (0, laneY (i), canvas.getWidth(), lanes[(size_t) i].height);
                else if (moved)
                    canvas.repaint (0, laneY (i), headW, lanes[(size_t) i].height);
            }
    }
    if (std::exchange (shownHead, head) != head) // values in the headers of automation lanes
        for (int i = 0; i < (int) lanes.size(); ++i)
            if (lanes[(size_t) i].isAutomation())
                canvas.repaint (0, laneY (i), headW, lanes[(size_t) i].height);
    if (std::abs (x - headX) > 0.4)
    {
        for (double q : { headX, x })
            if (q >= headW - 6)
                canvas.repaint ((int) q - 7, 0, 15, canvas.getHeight());
        headX = x;
        if (s.isPlaying() && x > canvas.getWidth() - 40 && canvas.mode == Canvas::none)
        {
            scrollX += canvas.getWidth() - headW - 120;
            clampScroll();
            canvas.repaint();
        }
    }
}

Rectangle<float> ArrangeView::clipRect (const Clip& c) const
{
    auto& l = s.project().lanes;
    for (int i = 0; i < (int) l.size(); ++i)
        if (l[(size_t) i].id == c.laneId)
            return { (float) xOf (c.start), (float) laneY (i) + 2, jmax (3.0f, (float) (c.length * ppt) - 1),
                     (float) l[(size_t) i].height - 5 };
    return {};
}

ArrangeView::Hit ArrangeView::hit (Point<int> p) const
{
    if (p.x < headW || p.y < topH)
        return {};
    auto& v = s.project().clips;
    for (auto it = v.rbegin(); it != v.rend(); ++it)
    {
        const auto r = clipRect (*it);
        if (! r.contains (p.toFloat()))
            continue;
        Hit h { &*it, 0 };
        const float e = jmin (7.0f, r.getWidth() / 4);
        if (it->isAudio() && r.getHeight() > 30 && p.y < r.getY() + clipHead + 9 && p.y >= r.getY() + clipHead - 5)
        {
            if (std::abs ((float) p.x - (r.getX() + (float) (it->fadeIn * ppt))) < 7)
            {
                h.zone = 3;
                return h;
            }
            if (std::abs ((float) p.x - (r.getRight() - (float) (it->fadeOut * ppt))) < 7)
            {
                h.zone = 4;
                return h;
            }
        }
        if ((float) p.x < r.getX() + e)
            h.zone = 1;
        else if ((float) p.x > r.getRight() - e)
            h.zone = 2;
        return h;
    }
    return {};
}

//==============================================================================
void ArrangeView::Canvas::drawClip (Graphics& g, const Clip& c, Rectangle<float> r, bool on)
{
    auto& t = theme::c();
    auto& p = v.s.project();
    auto* lane = p.lane (c.laneId);
    auto* pat = p.pattern (c.patternId);
    const bool dimmed = c.mute || (lane != nullptr && lane->mute);
    auto col = theme::track (c.isAudio() ? lane->colour : pat != nullptr ? pat->colour : 0);
    if (dimmed)
        col = col.withMultipliedSaturation (0.2f).withMultipliedBrightness (0.6f);
    Graphics::ScopedSaveState ss (g);
    if (! g.reduceClipRegion (r.toNearestInt()))
        return;
    g.setColour (t.panel.interpolatedWith (col, 0.24f));
    g.fillRoundedRectangle (r, 3);
    auto body = r.withTrimmedTop (r.getHeight() > 34 ? clipHead : 0).reduced (0, 3);
    if (body.getY() > r.getY() + 5)
    {
        g.setColour (col.withAlpha (on ? 1.0f : 0.82f));
        Path q;
        q.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), (float) clipHead, 3, 3, true, true, false, false);
        g.fillPath (q);
        if (r.getWidth() > 26)
            theme::text (g,
                         c.isAudio()      ? c.name
                         : pat != nullptr ? pat->name
                                          : String ("Missing pattern"),
                         r.toNearestInt().removeFromTop (clipHead).reduced (6, 0), 11.5f, 600, t.window);
    }
    if (c.isAudio())
    {
        if (auto smp = v.s.pool.get (c.sample))
        {
            const double perTick = 60.0 / (p.bpm * ppq * c.stretchFor (p.bpm)) * smp->rate;
            const float gain = Decibels::decibelsToGain (c.gainDb);
            auto w = body;
            const float grow = jlimit (0.1f, 1.0f, gain);
            w = w.withSizeKeepingCentre (w.getWidth(), w.getHeight() * grow);
            drawWaveform (g, *smp, w, c.offset * perTick, (c.offset + c.length) * perTick, col.brighter (0.25f),
                          body.getHeight() > 56);
        }
        else
            theme::text (g, "Missing audio file", body.toNearestInt().reduced (8, 0), 11.5f, 400, t.warn);
        const float fi = (float) (c.fadeIn * v.ppt), fo = (float) (c.fadeOut * v.ppt);
        g.setColour (t.window.withAlpha (0.45f));
        Path q;
        q.addTriangle (r.getX(), body.getY(), r.getX() + fi, body.getY(), r.getX(), r.getBottom());
        q.addTriangle (r.getRight(), body.getY(), r.getRight() - fo, body.getY(), r.getRight(), r.getBottom());
        g.fillPath (q);
        if (on || r.contains (hover.toFloat()))
        {
            g.setColour (t.text);
            for (float x : { r.getX() + fi, r.getRight() - fo })
                g.fillEllipse (jlimit (r.getX() + 1, r.getRight() - 8, x - 3.5f), body.getY() - 3, 7, 7);
        }
    }
    else if (pat != nullptr)
    {
        // Miniature of the actual notes, looped exactly as the clip will play.
        std::vector<const Part*> parts;
        for (auto& pt : pat->parts)
            if (! pt.notes.empty())
                parts.push_back (&pt);
        RectangleList<float> rects;
        bool drums = true;
        int lo = 127, hi = 0;
        for (auto* pt : parts)
            if (auto* ch = p.channel (pt->channelId))
                for (auto& n : pt->notes)
                {
                    if (ch->type != InstrumentType::sampler)
                        drums = false;
                    lo = jmin (lo, n.pitch);
                    hi = jmax (hi, n.pitch);
                }
        if (hi - lo < 10)
        {
            const int m = (hi + lo) / 2;
            lo = m - 5;
            hi = m + 5;
        }
        const float rows = drums ? (float) jmax (4, (int) parts.size()) : (float) (hi - lo + 1),
                    nh = jlimit (1.5f, 5.0f, body.getHeight() / rows * 0.8f);
        int row = 0;
        for (auto* pt : parts)
        {
            const int L = pt->length > 0 ? pt->length : pat->length;
            for (int rep = c.offset / L; rep * L < c.offset + c.length; ++rep)
                for (auto& n : pt->notes)
                {
                    const int a = rep * L + n.start - c.offset;
                    if (n.start >= L || a >= c.length || a + n.length <= 0)
                        continue;
                    const float x = r.getX() + (float) (jmax (0, a) * v.ppt),
                                w = jmax (1.5f, (float) ((jmin (c.length, a + n.length) - jmax (0, a)) * v.ppt) - 1),
                                y = drums ? body.getY() + body.getHeight() * ((float) row + 0.5f) / rows - nh / 2
                                          : body.getY() + (body.getHeight() - nh) * (float) (hi - n.pitch) / (float) (hi - lo);
                    if (x + w > 0 && x < (float) getWidth())
                        rects.addWithoutMerging ({ x, y, drums ? jmin (w, 6.0f) : w, nh });
                }
            ++row;
        }
        g.setColour (col.brighter (0.3f));
        g.fillRectList (rects);
        g.setColour (t.window.withAlpha (0.35f));
        for (int k = pat->length - c.offset % pat->length; k < c.length; k += pat->length)
            g.fillRect (r.getX() + (float) (k * v.ppt), r.getY(), 1.0f, r.getHeight());
    }
    if (on)
    {
        g.setColour (Colours::white);
        g.drawRoundedRectangle (r.reduced (0.7f), 3, 1.5f);
    }
}

void ArrangeView::Canvas::drawAutomation (Graphics& g, const Lane& l, Rectangle<int> r)
{
    auto& t = theme::c();
    if (l.points.empty())
        return;
    const auto a = lineArea (r);
    const auto col = l.mute ? t.faint : theme::track (l.colour);
    auto X = [&] (double tick) { return (float) v.xOf (tick); };
    auto Y = [&] (float n) { return a.getBottom() - n * a.getHeight(); };
    const float left = (float) headW - 10, right = (float) getWidth() + 10;
    Path q;
    q.startNewSubPath (jmin (left, X (l.points[0].tick)), Y (l.points[0].value));
    for (size_t i = 0; i < l.points.size(); ++i)
    {
        auto& p = l.points[i];
        q.lineTo (X (p.tick), Y (p.value));
        if (i + 1 < l.points.size() && p.curve != 0)
            for (int k = 1; k < 24; ++k)
            {
                const double tick = p.tick + (l.points[i + 1].tick - p.tick) * k / 24.0;
                q.lineTo (X (tick), Y (automationAt (l.points, tick)));
            }
    }
    q.lineTo (jmax (right, X (l.points.back().tick)), Y (l.points.back().value));
    Path f (q);
    f.lineTo (f.getCurrentPosition().x, a.getBottom());
    f.lineTo (jmin (left, X (l.points[0].tick)), a.getBottom());
    f.closeSubPath();
    g.setColour (col.withAlpha (0.1f));
    g.fillPath (f);
    g.setColour (col);
    g.strokePath (q, PathStrokeType (1.6f));

    const bool over = r.contains (hover) || ((mode == point || mode == bend) && grabbed == l.id);
    const int index = (int) (&l - v.s.project().lanes.data());
    const int hot = (mode == point && grabbed == l.id) ? pointIndex : over && mode == none ? v.pointAt (index, hover) : -1;
    float last = -100;
    for (size_t i = 0; i < l.points.size(); ++i)
    {
        const float x = X (l.points[i].tick), y = Y (l.points[i].value);
        if (x < left || x > right || ((int) i != hot && x - last < 7)) // dense recorded moves stay readable
            continue;
        last = x;
        const float s = (int) i == hot ? 10.0f : over ? 7.0f : 5.0f;
        g.setColour ((int) i == hot ? t.text : col);
        g.fillEllipse (x - s / 2, y - s / 2, s, s);
    }
    if (hot >= 0)
    {
        auto& p = v.s.project();
        const auto& h = l.points[(size_t) hot];
        const auto text = p.paramDef (l.target).format (p.fromNorm (l.target, h.value));
        const int w = GlyphArrangement::getStringWidthInt (theme::font (11.5f, 500), text) + 14;
        const Rectangle<int> b (jmin ((int) X (h.tick) + 9, getWidth() - w - 4), jlimit (r.getY() + 1, jmax (r.getY() + 1, r.getBottom() - 19), (int) Y (h.value) - 22), w, 18);
        g.setColour (t.hover);
        g.fillRoundedRectangle (b.toFloat(), 3);
        theme::text (g, text, b, 11.5f, 500, t.text, Justification::centred);
    }
}

void ArrangeView::Canvas::drawTake (Graphics& g)
{
    if (! v.s.takeRunning())
        return;
    auto& t = theme::c();
    auto& lanes = v.s.project().lanes;
    for (int i = 0; i < (int) lanes.size(); ++i)
        if (lanes[(size_t) i].id == v.s.recordLane)
        {
            const float x = (float) v.xOf (v.passStart), w = (float) v.xOf (v.s.playhead()) - x;
            const Rectangle<float> r (x, (float) v.laneY (i) + 2, jmax (2.0f, w), (float) lanes[(size_t) i].height - 5);
            g.setColour (t.record.withAlpha (0.25f));
            g.fillRoundedRectangle (r, 3);
            if (w > 80)
                theme::text (g, "Recording", r.toNearestInt().withHeight (clipHead).reduced (6, 0), 11.5f, 600, t.record);
        }
}

void ArrangeView::Canvas::lineDown (const MouseEvent& e, int li)
{
    const auto pos = e.getPosition();
    auto& l = v.s.project().lanes[(size_t) li];
    const int id = grabbed = l.id, at = v.pointAt (li, pos);
    const double tick = v.tickAt (pos.x);
    if (e.mods.isPopupMenu())
    {
        mode = erasePoints;
        lineDrag (e);
        return;
    }
    if (e.mods.isAltDown() && at < 0)
    {
        for (int i = 0; i + 1 < (int) l.points.size(); ++i)
            if (tick >= l.points[(size_t) i].tick && tick < l.points[(size_t) i + 1].tick)
            {
                mode = bend;
                pointIndex = i;
                held = l.points[(size_t) i];
            }
        return;
    }
    mode = point;
    pointIndex = at;
    if (at < 0)
    {
        const auto a = lineArea ({ headW, v.laneY (li), 1, l.height - 1 });
        AutoPoint n { v.snapped (tick), jlimit (0.0f, 1.0f, (a.getBottom() - (float) pos.y) / a.getHeight()), 0 };
        v.s.edit (
            "Add point",
            [&] (Project& p)
            {
                auto& q = p.lane (id)->points;
                auto it = std::upper_bound (q.begin(), q.end(), n.tick, [] (int x, auto& y) { return x < y.tick; });
                it = q.insert (it, n);
                pointIndex = (int) (it - q.begin());
            },
            gesture);
    }
    held = v.s.project().lane (id)->points[(size_t) pointIndex];
    repaint();
}

void ArrangeView::Canvas::lineDrag (const MouseEvent& e)
{
    const auto pos = e.getPosition();
    auto& p = v.s.project();
    auto* l = p.lane (grabbed);
    if (l == nullptr)
        return;
    const int li = (int) (l - p.lanes.data());
    if (mode == erasePoints)
    {
        const int at = v.pointAt (li, pos);
        if (at >= 0 && l->points.size() > 1) // the last one is the value itself
            v.s.edit ("Remove point", [&] (Project& q) { auto& x = q.lane (grabbed)->points; x.erase (x.begin() + at); }, gesture);
        return;
    }
    if (! isPositiveAndBelow (pointIndex, l->points.size()))
        return;
    const size_t i = (size_t) pointIndex;
    const float dy = (float) e.getDistanceFromDragStartY() / (float) jmax (10, l->height - 15);
    if (mode == bend)
    {
        const bool rising = l->points[i + 1].value >= l->points[i].value;
        v.s.edit ("Bend line", [&] (Project& q) { q.lane (grabbed)->points[i].curve = jlimit (-1.0f, 1.0f, held.curve + (rising ? dy : -dy) * 1.5f); }, gesture);
        return;
    }
    if (! e.mouseWasDraggedSinceMouseDown())
        return;
    const int lo = i > 0 ? l->points[i - 1].tick : 0, hi = i + 1 < l->points.size() ? l->points[i + 1].tick : 1 << 30;
    const double moved = e.mods.isShiftDown() ? 0 : e.getDistanceFromDragStartX() / v.ppt;
    v.s.edit (
        "Move point",
        [&] (Project& q)
        {
            auto& x = q.lane (grabbed)->points[i];
            x.tick = std::abs (moved * v.ppt) < 3 ? held.tick : jlimit (lo, hi, v.snapped (held.tick + moved, e.mods.isAltDown()));
            x.value = jlimit (0.0f, 1.0f, held.value - dy);
        },
        gesture);
}

void ArrangeView::Canvas::paint (Graphics& g)
{
    auto& t = theme::c();
    auto& p = v.s.project();
    const auto clip = g.getClipBounds();
    const int W = getWidth(), H = getHeight(), bar = p.barTicks(), beat = ppq * 4 / p.sigDen, n = (int) p.lanes.size();
    {
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (0, topH, W, H - topH);
        g.fillAll (t.window);
        for (int i = 0; i < n; ++i)
        {
            const int y = v.laneY (i), h = p.lanes[(size_t) i].height;
            g.setColour (t.panel.interpolatedWith (t.window, 0.45f));
            g.fillRect (headW, y, W, h - 1);
        }
        int step = bar;
        while (step * v.ppt < 14)
            step *= 2;
        const double t0 = jmax (0.0, v.tickAt (jmax (headW, clip.getX()))), t1 = v.tickAt (clip.getRight());
        {
            Graphics::ScopedSaveState gs (g);
            g.reduceClipRegion (headW, topH, W, H);
            if (beat * v.ppt > 12)
            {
                g.setColour (t.grid);
                for (double q = std::floor (t0 / beat) * beat; q < t1; q += beat)
                    g.fillRect ((float) v.xOf (q), (float) topH, 1.0f, (float) H);
            }
            for (double q = std::floor (t0 / step) * step; q < t1; q += step)
            {
                g.setColour (std::fmod (q / step, 4) < 0.5 ? t.line.brighter (0.12f) : t.line);
                g.fillRect ((float) v.xOf (q), (float) topH, 1.0f, (float) H);
            }
            for (auto& c : p.clips)
            {
                auto r = v.clipRect (c);
                if (r.getRight() < (float) clip.getX() || r.getX() > (float) clip.getRight() || r.isEmpty())
                    continue;
                drawClip (g, c, r, v.sel.count (c.id) > 0);
            }
            for (int i = 0; i < n; ++i)
                if (auto& l = p.lanes[(size_t) i]; l.isAutomation())
                    drawAutomation (g, l, { headW, v.laneY (i), W - headW, l.height - 1 });
            drawTake (g);
            if (p.clips.empty() && ! v.s.takeRunning() && std::none_of (p.lanes.begin(), p.lanes.end(), [] (auto& l) { return l.isAutomation(); }))
                theme::text (g, "Click to place the current pattern, or drag sounds here",
                             { headW, topH, W - headW, jmin (H - topH, v.contentH()) }, 14, 400, t.faint, Justification::centred);
            if (v.dropAt)
            {
                const int li = v.laneAt (v.dropAt->y);
                const float y = (float) v.laneY (li);
                g.setColour (t.accent.withAlpha (0.2f));
                g.fillRect ((float) headW, y, (float) W, li < n ? (float) p.lanes[(size_t) li].height - 1 : 60.0f);
                g.setColour (t.accent);
                g.fillRect ((float) v.xOf (v.snapped (v.tickAt (v.dropAt->x))), y, 2.0f,
                            li < n ? (float) p.lanes[(size_t) li].height - 1 : 60.0f);
            }
            if (mode == marquee)
            {
                g.setColour (t.accent.withAlpha (0.12f));
                g.fillRect (box);
                g.setColour (t.accent.withAlpha (0.8f));
                g.drawRect (box, 1);
            }
        }
        for (int i = 0; i < n; ++i)
        {
            auto& l = p.lanes[(size_t) i];
            Rectangle<int> r (0, v.laneY (i), headW - 6, l.height - 1);
            g.setColour (r.contains (hover) ? t.raised : t.panel);
            g.fillRect (r);
            g.setColour (theme::track (l.colour).withMultipliedAlpha (l.mute ? 0.4f : 1.0f));
            g.fillRect (r.removeFromLeft (4));
            r.reduce (12, 0);
            auto row = r.withHeight (jmin (r.getHeight(), 40));
            auto m = row.removeFromRight (24).withSizeKeepingCentre (24, 22);
            if (l.mute || m.contains (hover))
            {
                g.setColour (l.mute ? t.warn.withAlpha (0.2f) : t.hover);
                g.fillRoundedRectangle (m.toFloat(), 3);
            }
            theme::text (g, "M", m, 12, 600, l.mute ? t.warn : t.faint, Justification::centred);
            if (l.isAutomation())
            {
                const bool tall = r.getHeight() >= 50;
                theme::text (g, l.name, tall ? row.withTrimmedTop (4).withHeight (24) : row, 12.5f, 500, l.mute ? t.faint : t.dim);
                if (tall)
                    theme::text (g, p.paramDef (l.target).format (l.points.empty() ? p.value (l.target) : p.fromNorm (l.target, automationAt (l.points, v.s.playhead()))),
                                 row.withY (row.getY() + 26).withHeight (18), 12, 500, l.mute ? t.faint : t.text);
                continue;
            }
            const bool armed = l.id == v.s.recordLane;
            const auto dot = row.removeFromRight (24).withSizeKeepingCentre (24, 22);
            if (dot.contains (hover))
            {
                g.setColour (t.hover);
                g.fillRoundedRectangle (dot.toFloat(), 3);
            }
            const auto c = dot.toFloat().withSizeKeepingCentre (10, 10);
            g.setColour (armed || dot.contains (hover) ? t.record : t.faint.withAlpha (0.55f));
            if (armed)
                g.fillEllipse (c);
            else
                g.drawEllipse (c.reduced (0.7f), 1.4f);
            theme::text (g, l.name, row, 13, 500, l.mute ? t.faint : t.text);
            if (armed)
                drawMeter (g, Rectangle<int> (16, v.laneY (i) + l.height - 9, headW - 36, 4).toFloat(), v.input.level[0], v.input.hold[0], false);
        }
    }
    g.setColour (t.panel);
    g.fillRect (0, 0, W, topH);
    g.setColour (t.window);
    g.fillRect (0, topH - 1, W, 1);
    g.fillRect (headW - 6, 0, 1, topH);
    {
        Graphics::ScopedSaveState gs (g);
        g.reduceClipRegion (headW, 0, W, H);
        if (p.loopEnd > p.loopStart)
        {
            const Rectangle<float> r ((float) v.xOf (p.loopStart), (float) markerH + 2,
                                      (float) ((p.loopEnd - p.loopStart) * v.ppt), (float) rulerH - 4);
            g.setColour (t.accent.withAlpha (v.s.looping ? 0.22f : 0.08f));
            g.fillRect (r);
            g.setColour (v.s.looping ? t.accent : t.faint);
            g.fillRect (r.withWidth (2));
            g.fillRect (r.withLeft (r.getRight() - 2));
        }
        int step = bar;
        while (step * v.ppt < 34)
            step *= 2;
        for (int q = (int) (jmax (0.0, v.tickAt (headW)) / step) * step; v.xOf (q) < W; q += step)
        {
            const float x = (float) v.xOf (q);
            g.setColour (t.faint);
            g.fillRect (x, (float) topH - 8, 1.0f, 7.0f);
            theme::text (g, String (q / bar + 1), { (int) x + 5, markerH, 50, rulerH - 2 }, 11.5f, 500, t.dim);
        }
        for (size_t i = 0; i < p.markers.size(); ++i)
        {
            auto& m = p.markers[i];
            float next = (float) W;
            for (auto& o : p.markers)
                if (o.tick > m.tick)
                    next = jmin (next, (float) v.xOf (o.tick));
            const float x = (float) v.xOf (m.tick);
            g.setColour (t.raised);
            g.fillRoundedRectangle (x + 1, 3, jmax (4.0f, next - x - 3), (float) markerH - 5, 3);
            theme::text (g, m.name, { (int) x + 8, 3, jmax (0, (int) (next - x) - 14), markerH - 5 }, 11.5f, 600, t.dim);
        }
        if (v.headX >= headW - 1)
        {
            const float x = (float) v.headX;
            g.setColour (t.text);
            g.fillRect (x, (float) topH - 4, 1.4f, (float) H);
            Path q;
            q.addTriangle (x - 5, (float) topH - 11, x + 6.4f, (float) topH - 11, x + 0.7f, (float) topH - 3);
            g.fillPath (q);
        }
    }
    if (p.markers.empty())
        theme::text (g, "Sections", { 16, 0, 100, markerH + 2 }, 11.5f, 400, t.faint);
}

String ArrangeView::Canvas::getTooltip()
{
    if (hover.y >= 0 && hover.y < markerH && hover.x > headW)
        return "Double-click to name a section";
    if (hover.y >= markerH && hover.y < topH && hover.x > headW)
        return "Click to move the playhead, drag to set a loop";
    if (hover.x < headW && hover.y >= topH)
    {
        const int li = v.laneAt (hover.y);
        auto& l = v.s.project().lanes;
        if (li < (int) l.size() && hover.y < v.laneY (li) + 40)
        {
            if (Rectangle<int> (headW - 42, 0, 24, 9999).contains (hover))
                return "Mute";
            if (! l[(size_t) li].isAutomation() && Rectangle<int> (headW - 66, 0, 24, 9999).contains (hover))
                return "Record a microphone or instrument on this track";
        }
    }
    return {};
}

void ArrangeView::Canvas::mouseDown (const MouseEvent& e)
{
    const auto pos = downAt = e.getPosition();
    auto& p = v.s.project();
    gesture = v.s.doc.newGesture();
    mode = none;
    copied = false;
    const bool freeMove = e.mods.isAltDown();
    if (e.mods.isMiddleButtonDown())
    {
        mode = pan;
        panFrom = { (int) v.scrollX, (int) v.scrollY };
        return;
    }
    if (pos.y < topH)
    {
        if (pos.x < headW)
            return;
        if (e.mods.isPopupMenu())
        {
            v.rulerMenu (v.snapped (v.tickAt (pos.x), freeMove));
            return;
        }
        v.s.setMode (Engine::Mode::song);
        if (pos.y < markerH)
        {
            for (auto& m : p.markers)
                if (std::abs (v.xOf (m.tick) - pos.x) < 8)
                {
                    mode = marker;
                    grabbed = m.id;
                    return;
                }
            int best = -1;
            for (auto& m : p.markers)
                if (m.tick <= v.tickAt (pos.x))
                    best = jmax (best, m.tick);
            if (best >= 0)
                v.s.seek (best);
            return;
        }
        mode = seek;
        v.s.seek (v.snapped (v.tickAt (pos.x), freeMove));
        return;
    }
    const int li = v.laneAt (pos.y);
    const bool real = li < (int) p.lanes.size();
    if (pos.x < headW)
    {
        if (! real)
            return;
        if (std::abs (pos.y - (v.laneY (li) + p.lanes[(size_t) li].height)) < 5)
        {
            mode = resizeLane;
            grabbed = li;
            panFrom.y = p.lanes[(size_t) li].height;
            return;
        }
        if (e.mods.isPopupMenu())
        {
            v.laneMenu (li);
            return;
        }
        if (Rectangle<int> (headW - 42, v.laneY (li), 24, 40).contains (pos))
        {
            const int id = p.lanes[(size_t) li].id;
            v.s.edit ("Mute track", [&] (Project& q) { q.lane (id)->mute = ! q.lane (id)->mute; });
            return;
        }
        if (! p.lanes[(size_t) li].isAutomation() && Rectangle<int> (headW - 66, v.laneY (li), 24, 40).contains (pos))
        {
            const int id = p.lanes[(size_t) li].id;
            v.s.armLane (id == v.s.recordLane ? 0 : id);
            return;
        }
        mode = reorder;
        grabbed = li;
        return;
    }
    if (real && p.lanes[(size_t) li].isAutomation() && ! e.mods.isCtrlDown())
    {
        v.sel.clear();
        lineDown (e, li);
        return;
    }
    auto h = v.hit (pos);
    if (e.mods.isPopupMenu())
    {
        if (h.clip != nullptr && v.tool.selected() != 0)
        {
            if (! v.sel.count (h.clip->id))
                v.sel = { h.clip->id };
            repaint();
            v.clipMenu (h.clip->id);
            return;
        }
        mode = erase;
        mouseDrag (e);
        return;
    }
    if (h.clip != nullptr)
    {
        if (v.tool.selected() == 2)
        {
            v.split ({ h.clip->id }, v.snapped (v.tickAt (pos.x), freeMove));
            return;
        }
        grabbed = h.clip->id;
        if (e.mods.isShiftDown() && h.zone == 0)
        {
            if (! v.sel.erase (grabbed))
                v.sel.insert (grabbed);
            repaint();
            if (! v.sel.count (grabbed))
                return;
        }
        else if (! v.sel.count (grabbed))
            v.sel = { grabbed };
        if (h.clip->patternId != 0)
            v.s.selectPattern (h.clip->patternId);
        origin = p.clips;
        mode = h.zone == 1 ? trimL : h.zone == 2 ? trimR : h.zone == 3 ? fadeIn : h.zone == 4 ? fadeOut : move;
        repaint();
        return;
    }
    if (v.tool.selected() != 0 || e.mods.isCtrlDown() || ! real)
    {
        mode = marquee;
        before = e.mods.isShiftDown() ? v.sel : std::set<int>();
        v.sel = before;
        box = {};
        repaint();
        return;
    }
    mode = paintClips;
    lastPaint = -1;
    v.sel.clear();
    mouseDrag (e);
}

void ArrangeView::Canvas::mouseDrag (const MouseEvent& e)
{
    const auto pos = e.getPosition();
    const bool freeMove = e.mods.isAltDown();
    auto& p = v.s.project();
    const double dx = e.getDistanceFromDragStartX() / v.ppt;
    auto orig = [&] (int id) -> const Clip*
    {
        for (auto& c : origin)
            if (c.id == id)
                return &c;
        return nullptr;
    };
    switch (mode)
    {
    case point:
    case bend:
    case erasePoints:
        lineDrag (e);
        break;
    case pan:
        v.scrollX = panFrom.x - e.getDistanceFromDragStartX();
        v.scrollY = panFrom.y - e.getDistanceFromDragStartY();
        v.clampScroll();
        repaint();
        break;
    case seek:
        if (std::abs (e.getDistanceFromDragStartX()) < 5)
            break;
        mode = loop;
        [[fallthrough]];
    case loop:
    {
        int a = v.snapped (v.tickAt (downAt.x), freeMove), b = v.snapped (v.tickAt (pos.x), freeMove);
        if (a > b)
            std::swap (a, b);
        v.s.edit (
            "Loop region",
            [&] (Project& q)
            {
                q.loopStart = a;
                q.loopEnd = b;
            },
            gesture);
        break;
    }
    case marker:
    {
        const int t = v.snapped (v.tickAt (pos.x), freeMove);
        v.s.edit (
            "Move section",
            [&] (Project& q)
            {
                for (auto& m : q.markers)
                    if (m.id == grabbed)
                        m.tick = t;
            },
            gesture);
        break;
    }
    case resizeLane:
    {
        const int h = jlimit (36, 240, panFrom.y + e.getDistanceFromDragStartY());
        v.s.edit ("Track height", [&] (Project& q) { q.lanes[(size_t) grabbed].height = h; }, gesture);
        break;
    }
    case reorder:
    {
        const int to = jlimit (0, (int) p.lanes.size() - 1, v.laneAt (pos.y));
        if (std::abs (e.getDistanceFromDragStartY()) < 8 || to == grabbed)
            break;
        v.s.edit (
            "Reorder tracks",
            [&] (Project& q)
            {
                auto l = q.lanes[(size_t) grabbed];
                q.lanes.erase (q.lanes.begin() + grabbed);
                q.lanes.insert (q.lanes.begin() + to, l);
            },
            gesture);
        grabbed = to;
        break;
    }
    case erase:
    {
        if (auto* c = v.hit (pos).clip)
        {
            const int id = c->id;
            v.s.edit (
                "Delete clip", [&] (Project& q) { std::erase_if (q.clips, [=] (auto& x) { return x.id == id; }); }, gesture);
        }
        break;
    }
    case marquee:
    {
        box = Rectangle<int> (downAt, pos);
        v.sel = before;
        for (auto& c : p.clips)
            if (v.clipRect (c).toNearestInt().intersects (box))
                v.sel.insert (c.id);
        repaint();
        break;
    }
    case paintClips:
    {
        auto* pat = v.s.pattern();
        const int li = v.laneAt (downAt.y);
        if (pat == nullptr || li >= (int) p.lanes.size())
            break;
        const int g = v.snapTicks() > 0 && ! freeMove ? v.snapTicks() : 1, len = pat->length, lane = p.lanes[(size_t) li].id;
        int at = (int) std::floor (v.tickAt (pos.x) / g) * g;
        if (lastPaint >= 0)
            at = lastPaint + (int) std::floor ((v.tickAt (pos.x) - lastPaint) / len) * len;
        if (at < 0 || at == lastPaint)
            break;
        for (auto& c : p.clips)
            if (c.laneId == lane && at < c.end() && c.start < at + len)
                return;
        lastPaint = at;
        v.s.edit (
            "Add clip",
            [&] (Project& q)
            {
                Clip c;
                c.id = q.newId();
                c.laneId = lane;
                c.start = at;
                c.length = len;
                c.patternId = pat->id;
                q.clips.push_back (c);
                v.sel = { c.id };
            },
            gesture);
        break;
    }
    case move:
    {
        if (! e.mouseWasDraggedSinceMouseDown())
            break;
        auto* o = orig (grabbed);
        if (o == nullptr)
            break;
        if (e.mods.isCtrlDown() && ! copied)
        {
            copied = true;
            std::set<int> fresh;
            int ng = grabbed;
            v.s.edit (
                "Copy clips",
                [&] (Project& q)
                {
                    std::vector<Clip> add;
                    for (auto& c : q.clips)
                        if (v.sel.count (c.id))
                        {
                            auto x = c;
                            x.id = q.newId();
                            if (c.id == grabbed)
                                ng = x.id;
                            fresh.insert (x.id);
                            add.push_back (x);
                        }
                    q.clips.insert (q.clips.end(), add.begin(), add.end());
                },
                gesture);
            v.sel = fresh;
            grabbed = ng;
            origin = p.clips;
            o = orig (grabbed);
        }
        int dt = v.snapped (o->start + dx, freeMove) - o->start;
        std::vector<int> rows; // only lanes that hold clips
        for (auto& l : p.lanes)
            if (! l.isAutomation())
                rows.push_back (l.id);
        auto index = [&] (int id) { return (int) (std::find (rows.begin(), rows.end(), id) - rows.begin()); };
        auto rowAt = [&] (int y) { return jmin (index (v.clipLane (v.laneAt (y))), (int) rows.size() - 1); };
        int dl = rowAt (pos.y) - rowAt (downAt.y);
        for (auto& c : origin)
            if (v.sel.count (c.id))
            {
                dt = jmax (dt, -c.start);
                dl = jlimit (-index (c.laneId), (int) rows.size() - 1 - index (c.laneId), dl);
            }
        v.s.edit (
            "Move clips",
            [&] (Project& q)
            {
                for (auto& c : q.clips)
                    if (v.sel.count (c.id))
                        if (auto* k = orig (c.id))
                        {
                            c.start = k->start + dt;
                            c.laneId = rows[(size_t) (index (k->laneId) + dl)];
                        }
            },
            gesture);
        break;
    }
    case trimL:
    case trimR:
    {
        auto* o = orig (grabbed);
        if (o == nullptr)
            break;
        const int edge = v.snapped ((mode == trimL ? o->start : o->end()) + dx, freeMove),
                  d = edge - (mode == trimL ? o->start : o->end());
        v.s.edit (
            "Trim clip",
            [&] (Project& q)
            {
                for (auto& c : q.clips)
                    if (v.sel.count (c.id))
                        if (auto* k = orig (c.id))
                        {
                            if (mode == trimR)
                            {
                                int len = jmax (30, k->length + d);
                                if (c.isAudio())
                                    if (auto smp = v.s.pool.get (c.sample))
                                        len = jmin (len,
                                                    jmax (30, (int) std::ceil (smp->seconds() * c.stretchFor (q.bpm) * q.bpm / 60 * ppq) - k->offset));
                                c.length = len;
                            }
                            else
                            {
                                int m = jlimit (-k->start, k->length - 30, d);
                                if (c.isAudio())
                                    m = jmax (m, -k->offset);
                                else if (k->offset + m < 0)
                                {
                                    auto* pt = std::as_const (q).pattern (k->patternId);
                                    const int L = pt != nullptr ? pt->length : ppq * 4;
                                    c.offset = ((k->offset + m) % L + L) % L;
                                    c.start = k->start + m;
                                    c.length = k->length - m;
                                    continue;
                                }
                                c.start = k->start + m;
                                c.offset = k->offset + m;
                                c.length = k->length - m;
                            }
                            c.fadeIn = jmin (c.fadeIn, c.length);
                            c.fadeOut = jmin (c.fadeOut, c.length - c.fadeIn);
                        }
            },
            gesture);
        break;
    }
    case fadeIn:
    case fadeOut:
    {
        auto* o = orig (grabbed);
        if (o == nullptr)
            break;
        v.s.edit (
            "Fade",
            [&] (Project& q)
            {
                if (auto* c = q.clip (grabbed))
                {
                    if (mode == fadeIn)
                        c->fadeIn = jlimit (0, c->length - c->fadeOut, o->fadeIn + (int) dx);
                    else
                        c->fadeOut = jlimit (0, c->length - c->fadeIn, o->fadeOut - (int) dx);
                }
            },
            gesture);
        break;
    }
    case none:
        break;
    }
}

void ArrangeView::Canvas::mouseUp (const MouseEvent& e)
{
    if (mode == loop && v.s.project().loopEnd > v.s.project().loopStart && ! v.s.looping)
        v.s.setLooping (true);
    if (mode == move && ! e.mouseWasDraggedSinceMouseDown() && ! e.mods.isShiftDown())
        v.sel = { grabbed };
    mode = none;
    repaint();
}

void ArrangeView::Canvas::mouseMove (const MouseEvent& e)
{
    hover = e.getPosition();
    const auto h = v.hit (hover);
    auto cur = MouseCursor::NormalCursor;
    auto& l = v.s.project().lanes;
    if (h.clip != nullptr)
        cur = v.tool.selected() == 2       ? MouseCursor::IBeamCursor
              : h.zone == 1 || h.zone == 2 ? MouseCursor::LeftRightResizeCursor
              : h.zone >= 3                ? MouseCursor::PointingHandCursor
                                           : MouseCursor::DraggingHandCursor;
    if (const int li = v.laneAt (hover.y); hover.x >= headW && hover.y > topH && li < (int) l.size() && l[(size_t) li].isAutomation())
        cur = v.pointAt (li, hover) >= 0 ? MouseCursor::DraggingHandCursor
              : e.mods.isAltDown()       ? MouseCursor::UpDownResizeCursor
                                         : MouseCursor::CrosshairCursor;
    if (hover.x < headW && hover.y > topH)
        for (int i = 0; i < (int) l.size(); ++i)
            if (std::abs (hover.y - (v.laneY (i) + l[(size_t) i].height)) < 5)
                cur = MouseCursor::UpDownResizeCursor;
    setMouseCursor (cur);
    repaint();
}

void ArrangeView::Canvas::mouseDoubleClick (const MouseEvent& e)
{
    const auto pos = e.getPosition();
    auto& p = v.s.project();
    auto& ses = v.s;
    if (pos.y < markerH && pos.x > headW)
    {
        int id = 0;
        for (auto& m : p.markers)
            if (m.tick <= v.tickAt (pos.x)
                && (id == 0
                    || m.tick > std::find_if (p.markers.begin(), p.markers.end(), [=] (auto& q) { return q.id == id; })->tick))
                id = m.id;
        if (id != 0
            && v.tickAt (pos.x) - std::find_if (p.markers.begin(), p.markers.end(), [=] (auto& q) { return q.id == id; })->tick
                   > p.barTicks() * 2)
            id = 0;
        const int tick = v.snapped (v.tickAt (pos.x));
        String name = "Section";
        for (auto& m : p.markers)
            if (m.id == id)
                name = m.name;
        editText (
            *this, { pos.x - 10, 1, 150, markerH }, name,
            [&ses, id, tick] (const String& t)
            {
                ses.edit (id ? "Rename section" : "Add section",
                          [&] (Project& q)
                          {
                              if (id == 0)
                                  q.markers.push_back ({ q.newId(), tick, t });
                              for (auto& m : q.markers)
                                  if (m.id == id)
                                      m.name = t;
                          });
            },
            12);
        return;
    }
    if (pos.y >= topH && pos.x < headW)
    {
        const int li = v.laneAt (pos.y);
        if (li >= (int) p.lanes.size() || pos.x > headW - 70)
            return;
        const int id = p.lanes[(size_t) li].id;
        editText (*this, { 12, v.laneY (li) + 7, headW - 60, 26 }, p.lanes[(size_t) li].name,
                  [&ses, id] (const String& t)
                  {
                      ses.edit ("Rename track",
                                [&] (Project& q)
                                {
                                    if (auto* l = q.lane (id))
                                        l->name = t;
                                });
                  });
        return;
    }
    if (const int li = v.laneAt (pos.y); pos.y >= topH && li < (int) p.lanes.size() && p.lanes[(size_t) li].isAutomation())
    {
        const auto& l = p.lanes[(size_t) li];
        const int at = v.pointAt (li, pos), id = l.id;
        if (at < 0)
            return;
        mode = none;
        editText (
            *this, { jmin (pos.x, getWidth() - 90), jmax (topH, pos.y - 12), 84, 24 }, p.paramDef (l.target).format (p.fromNorm (l.target, l.points[(size_t) at].value)),
            [&ses, id, at] (const String& t)
            {
                ses.edit ("Set point",
                          [&] (Project& q)
                          {
                              if (auto* x = q.lane (id); x != nullptr && at < (int) x->points.size())
                                  x->points[(size_t) at].value = q.toNorm (x->target, q.paramDef (x->target).parse (t));
                          });
            },
            12);
        return;
    }
    if (auto h = v.hit (pos); h.clip != nullptr && ! h.clip->isAudio() && v.openPattern)
        v.openPattern();
}

void ArrangeView::Canvas::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    if (e.mods.isCtrlDown())
    {
        v.zoom (std::pow (1.8, w.deltaY), jmax (headW, e.x));
        return;
    }
    if (e.mods.isShiftDown())
        v.scrollX -= (w.deltaX != 0 ? w.deltaX : w.deltaY) * 300;
    else
    {
        v.scrollY -= w.deltaY * 220;
        v.scrollX -= w.deltaX * 300;
    }
    v.clampScroll();
    repaint();
}

void ArrangeView::Canvas::mouseMagnify (const MouseEvent& e, float f)
{
    v.zoom (f, e.x);
}

//==============================================================================
void ArrangeView::split (std::set<int> ids, int t)
{
    s.edit ("Split clip",
            [&] (Project& p)
            {
                std::vector<Clip> add;
                for (auto& c : p.clips)
                    if (ids.count (c.id) && t > c.start && t < c.end())
                    {
                        auto b = c;
                        b.id = p.newId();
                        b.start = t;
                        b.offset = c.offset + t - c.start;
                        if (! c.isAudio())
                            if (auto* pt = std::as_const (p).pattern (c.patternId))
                            {
                                bool poly = false;
                                for (auto& q : pt->parts)
                                    poly |= q.length > 0;
                                if (! poly)
                                    b.offset %= pt->length;
                            }
                        b.length = c.end() - t;
                        b.fadeIn = 0;
                        b.fadeOut = jmin (c.fadeOut, b.length);
                        c.length = t - c.start;
                        c.fadeOut = 0;
                        c.fadeIn = jmin (c.fadeIn, c.length);
                        add.push_back (b);
                    }
                p.clips.insert (p.clips.end(), add.begin(), add.end());
            });
}

// Tempo and pitch of an audio clip, with what the sample itself seems to be.
void ArrangeView::stretchMenu (PopupMenu& m, const Clip& c, const EachClip& each)
{
    auto smp = s.pool.get (c.sample);
    if (smp == nullptr)
        return;
    if (! found.count (c.sample))
        found[c.sample] = { audio::detectTempo (*smp).bpm, audio::detectKey (*smp) };
    const auto [bpm, key] = found[c.sample];
    auto& p = s.project();
    auto num = [] (double b) { return std::abs (b - std::round (b)) < 0.05 ? String (roundToInt (b)) : String (b, 1); };
    auto follow = [each] (double source)
    {
        each (source > 0 ? "Match tempo" : "Original tempo",
              [source] (Project& q, Clip& x)
              {
                  if (! x.isAudio())
                      return;
                  const double before = x.stretchFor (q.bpm);
                  x.sourceBpm = (float) source;
                  const double k = x.stretchFor (q.bpm) / before; // the same piece of audio, at its new length
                  x.length = jmax (30, roundToInt (x.length * k));
                  x.offset = roundToInt (x.offset * k);
                  x.fadeIn = jmin (x.fadeIn, x.length / 2);
                  x.fadeOut = jmin (x.fadeOut, x.length / 2);
              });
    };
    PopupMenu tempo;
    tempo.addItem ("Leave as recorded", true, c.sourceBpm <= 0, [follow] { follow (0); });
    if (bpm > 0)
    {
        tempo.addSectionHeader ("Stretch to " + num (p.bpm) + " BPM. The sample sounds like");
        for (double k : { 1.0, 0.5, 2.0 })
            tempo.addItem (num (bpm * k) + " BPM" + (k == 1.0 ? "  (likely)" : ""), true, std::abs (c.sourceBpm - bpm * k) < 0.02,
                           [follow, b = bpm * k] { follow (b); });
    }
    else
        tempo.addSectionHeader ("No steady beat found. Fit the clip to");
    const int bar = p.barTicks();
    const double natural = smp->seconds() / 60.0 * ppq; // ticks per BPM
    PopupMenu fit;
    for (int bars : { 1, 2, 4, 8, 16 })
        fit.addItem (String (bars) + (bars == 1 ? " bar" : " bars"), [follow, b = bars * bar / natural] { follow (b); });
    if (bpm > 0)
        tempo.addSubMenu ("Make the whole sample last", fit);
    else
        for (int bars : { 1, 2, 4, 8, 16 })
            tempo.addItem (String (bars) + (bars == 1 ? " bar" : " bars"), [follow, b = bars * bar / natural] { follow (b); });
    m.addSubMenu ("Tempo", tempo);

    PopupMenu pitch;
    auto shift = [each] (float st) { each ("Clip pitch", [st] (Project&, Clip& x) { if (x.isAudio()) x.pitch = st; }); };
    if (key.root >= 0)
    {
        pitch.addSectionHeader ("Likely key: " + keyNames()[key.root] + (key.minor ? " minor" : " major"));
        if (p.scale != 0)
        {
            const bool minor = write::isMinorScale (p.scale);
            // A minor sample fits a major beat through its relative key, and the other way round.
            const int target = (p.keyRoot + (minor == key.minor ? 0 : minor ? 3 : 9)) % 12;
            int st = ((target - key.root) % 12 + 12) % 12;
            if (st > 6)
                st -= 12;
            pitch.addItem ("Fit the key of the beat (" + String (st > 0 ? "+" : "") + String (st) + ")", [shift, st] { shift ((float) st); });
            pitch.addSeparator();
        }
    }
    for (int d : { 12, 7, 5, 4, 3, 2, 1, 0, -1, -2, -3, -4, -5, -7, -12 })
        pitch.addItem (d == 0 ? String ("Original") : (d > 0 ? "+" : "") + String (d) + (std::abs (d) == 1 ? " semitone" : " semitones"), true,
                       roundToInt (c.pitch) == d, [shift, d] { shift ((float) d); });
    m.addSubMenu ("Pitch", pitch);
}

void ArrangeView::clipMenu (int id)
{
    PopupMenu m;
    auto* c = s.project().clip (id);
    if (c == nullptr)
        return;
    const auto ids = sel;
    auto each = [this, ids] (const String& n, std::function<void (Project&, Clip&)> f)
    {
        s.edit (n,
                [&] (Project& p)
                {
                    for (auto& x : p.clips)
                        if (ids.count (x.id))
                            f (p, x);
                });
    };
    if (! c->isAudio())
    {
        m.addItem ("Edit pattern",
                   [this]
                   {
                       if (openPattern)
                           openPattern();
                   });
        m.addItem ("Make independent copy",
                   [this, ids]
                   {
                       s.edit ("Make pattern unique",
                               [&] (Project& p)
                               {
                                   std::map<int, int> made;
                                   for (auto& x : p.clips)
                                       if (ids.count (x.id) && ! x.isAudio())
                                       {
                                           if (! made.count (x.patternId))
                                           {
                                               Pattern q = *std::as_const (p).pattern (x.patternId);
                                               q.id = p.newId();
                                               q.name << " copy";
                                               for (auto& pt : q.parts)
                                                   for (auto& n : pt.notes)
                                                       n.id = p.newId();
                                               made[x.patternId] = q.id;
                                               p.patterns.emplace_back (std::move (q));
                                           }
                                           x.patternId = made[x.patternId];
                                       }
                               });
                   });
    }
    else
    {
        PopupMenu g;
        for (int d : { 12, 9, 6, 3, 0, -3, -6, -9, -12, -18, -24 })
            g.addItem ((d > 0 ? "+" : "") + String (d) + " dB", true, roundToInt (c->gainDb) == d,
                       [each, d]
                       {
                           each ("Clip gain",
                                 [d] (Project&, Clip& x)
                                 {
                                     if (x.isAudio())
                                         x.gainDb = (float) d;
                                 });
                       });
        m.addSubMenu ("Volume", g);
        stretchMenu (m, *c, each);
        m.addItem ("Remove fades", [each] { each ("Remove fades", [] (Project&, Clip& x) { x.fadeIn = x.fadeOut = 0; }); });
        m.addItem ("Chop into slices", [this, ref = c->sample, n = c->name] { s.chopSample (ref, n); });
        m.addItem ("Use as a new sampler channel",
                   [this, ref = c->sample, n = c->name] { s.addChannel (InstrumentType::sampler, 0, ref, n); });
    }
    m.addSeparator();
    m.addItem ("Split at the playhead", [this, ids] { split (ids, snapped (s.playhead())); });
    m.addItem (c->mute ? "Unmute" : "Mute",
               [each, on = ! c->mute] { each ("Mute clip", [on] (Project&, Clip& x) { x.mute = on; }); });
    m.addItem ("Loop this clip",
               [this, a = c->start, b = c->end()]
               {
                   s.edit ("Loop region",
                           [&] (Project& p)
                           {
                               p.loopStart = a;
                               p.loopEnd = b;
                           });
                   s.setLooping (true);
               });
    m.addItem ("Delete",
               [this, ids]
               {
                   s.edit ("Delete clips",
                           [&] (Project& p) { std::erase_if (p.clips, [&] (auto& x) { return ids.count (x.id) > 0; }); });
               });
    showMenuAtMouse (m);
}

void ArrangeView::laneMenu (int i)
{
    const auto l = s.project().lanes[(size_t) i];
    const int id = l.id;
    PopupMenu m, col, out;
    auto set = [this, id] (const String& n, std::function<void (Lane&)> f)
    {
        s.edit (n,
                [&] (Project& p)
                {
                    if (auto* x = p.lane (id))
                        f (*x);
                });
    };
    m.addItem ("Rename...",
               [this, i, id]
               {
                   editText (canvas, { 12, laneY (i) + 7, headW - 60, 26 }, s.project().lane (id)->name,
                             [this, id] (const String& t)
                             {
                                 s.edit ("Rename track",
                                         [&] (Project& p)
                                         {
                                             if (auto* x = p.lane (id))
                                                 x->name = t;
                                         });
                             });
               });
    for (int k = 0; k < theme::trackCount(); ++k)
    {
        PopupMenu::Item it ("Colour " + String (k + 1));
        it.colour = theme::track (k);
        it.isTicked = l.colour == k;
        it.action = [set, k] { set ("Track colour", [k] (Lane& x) { x.colour = k; }); };
        col.addItem (std::move (it));
    }
    m.addSubMenu ("Colour", col);
    if (l.isAutomation())
    {
        m.addItem ("Clear the line", l.points.size() > 1, false,
                   [set, at = automationAt (l.points, s.playhead())] { set ("Clear automation", [at] (Lane& x) { x.points = { { 0, at, 0 } }; }); });
        m.addSeparator();
        m.addItem ("Delete automation", [this, id] { s.edit ("Delete automation", [&] (Project& p) { p.removeLane (id); }); });
        showMenuAtMouse (m);
        return;
    }
    if (l.id == s.recordLane)
        m.addItem ("Hear the input", true, s.monitoring(), [this] { s.setMonitoring (! s.monitoring()); });
    for (auto& t : s.project().tracks)
        out.addItem (t.name, true, t.id == l.trackId,
                     [set, tid = t.id] { set ("Audio output", [tid] (Lane& x) { x.trackId = tid; }); });
    m.addSubMenu ("Audio clips play through", out);
    m.addItem ("Insert track above",
               [this, i]
               {
                   s.edit ("Add track",
                           [&] (Project& p)
                           {
                               p.addLane();
                               auto x = p.lanes.back();
                               p.lanes.pop_back();
                               p.lanes.insert (p.lanes.begin() + i, x);
                           });
               });
    m.addSeparator();
    m.addItem ("Delete track", [this, id] { s.edit ("Delete track", [&] (Project& p) { p.removeLane (id); }); });
    showMenuAtMouse (m);
}

void ArrangeView::rulerMenu (int t)
{
    PopupMenu m;
    m.addItem ("Add section here",
               [this, t]
               {
                   editText (
                       canvas, { (int) xOf (t), 1, 150, markerH }, "Section", [this, t] (const String& n)
                       { s.edit ("Add section", [&] (Project& p) { p.markers.push_back ({ p.newId(), t, n }); }); }, 12);
               });
    int near = 0, bt = -1;
    for (auto& k : s.project().markers)
        if (k.tick <= t && k.tick > bt)
        {
            bt = k.tick;
            near = k.id;
        }
    m.addItem (
        "Remove this section name", near != 0, false, [this, near]
        { s.edit ("Remove section", [&] (Project& p) { std::erase_if (p.markers, [=] (auto& k) { return k.id == near; }); }); });
    m.addItem ("Clear loop region", s.project().loopEnd > s.project().loopStart, false,
               [this] { s.edit ("Clear loop", [] (Project& p) { p.loopStart = p.loopEnd = 0; }); });
    showMenuAtMouse (m);
}

void ArrangeView::showDrop (Point<int> p)
{
    dropAt = canvas.getLocalPoint (this, p);
    if (dropAt->x < headW || dropAt->y < topH)
        dropAt.reset();
    canvas.repaint();
}

void ArrangeView::drop (const String& type, const String& val, Point<int> pt)
{
    dropAt.reset();
    auto p = canvas.getLocalPoint (this, pt);
    if (p.x < headW)
        p.x = headW;
    const int t = snapped (tickAt (p.x)), li = laneAt (p.y),
              id = clipLane (li);
    if (type == "sample")
    {
        if (const int c = s.addAudioClip (val, id, t))
            sel = { c };
    }
    else
        s.edit ("Add clip",
                [&] (Project& q)
                {
                    const int lane = id != 0 ? id : q.addLane();
                    auto* pat = std::as_const (q).pattern (val.getIntValue());
                    if (pat == nullptr)
                        return;
                    Clip c;
                    c.id = q.newId();
                    c.laneId = lane;
                    c.start = t;
                    c.length = pat->length;
                    c.patternId = pat->id;
                    q.clips.push_back (c);
                    sel = { c.id };
                });
    canvas.repaint();
}

void ArrangeView::itemDropped (const SourceDetails& d)
{
    auto t = StringArray::fromTokens (d.description.toString(), "|", "");
    drop (t[0], t[1], d.localPosition);
}

void ArrangeView::filesDropped (const StringArray& f, int x, int y)
{
    int k = 0;
    for (auto& q : f)
        if (s.pool.isAudioFile (File (q)))
        {
            const int i = laneAt (canvas.getLocalPoint (this, Point<int> (x, y)).y) + k++;
            drop (
                "sample", s.pool.refFor (File (q)),
                { x, canvas.getY()
                         + (i < (int) s.project().lanes.size() ? laneY (i) + 4 : laneY ((int) s.project().lanes.size()) + 10) });
        }
}

bool ArrangeView::key (const KeyPress& k)
{
    const int c = k.getKeyCode();
    const auto m = k.getModifiers();
    auto remove = [&]
    {
        if (sel.empty())
            return false;
        const auto ids = sel;
        s.edit ("Delete clips", [&] (Project& p) { std::erase_if (p.clips, [&] (auto& x) { return ids.count (x.id) > 0; }); });
        return true;
    };
    auto place = [&] (const std::vector<Clip>& v, int at)
    {
        std::set<int> fresh;
        s.edit ("Paste clips",
                [&] (Project& p)
                {
                    for (auto x : v)
                    {
                        x.id = p.newId();
                        x.start += at;
                        if (auto* l = p.lane (x.laneId); l == nullptr || l->isAutomation())
                        {
                            auto it = std::find_if (p.lanes.begin(), p.lanes.end(), [] (auto& q) { return ! q.isAutomation(); });
                            x.laneId = it == p.lanes.end() ? p.addLane() : it->id;
                        }
                        if (x.patternId != 0 && std::as_const (p).pattern (x.patternId) == nullptr)
                            continue;
                        fresh.insert (x.id);
                        p.clips.push_back (x);
                    }
                });
        sel = fresh;
        canvas.repaint();
    };
    if (m.isCtrlDown())
        switch (c)
        {
        case 'A':
            sel.clear();
            for (auto& x : s.project().clips)
                sel.insert (x.id);
            canvas.repaint();
            return true;
        case 'C':
        case 'X':
        {
            if (sel.empty())
                return true;
            clipboard.clear();
            int lo = 1 << 30;
            for (auto& x : s.project().clips)
                if (sel.count (x.id))
                {
                    clipboard.push_back (x);
                    lo = jmin (lo, x.start);
                }
            for (auto& x : clipboard)
                x.start -= lo;
            if (c == 'X')
                remove();
            return true;
        }
        case 'V':
            if (! clipboard.empty())
                place (clipboard, snapped (s.playhead()));
            return true;
        case 'D':
        {
            std::vector<Clip> v;
            int a = 1 << 30, b = 0;
            for (auto& x : s.project().clips)
                if (sel.count (x.id))
                {
                    v.push_back (x);
                    a = jmin (a, x.start);
                    b = jmax (b, x.end());
                }
            if (v.empty())
                return true;
            const int g = jmax (1, snapTicks());
            place (v, (b - a + g - 1) / g * g);
            return true;
        }
        case 'E':
            split (sel, snapped (s.playhead(), true));
            return true;
        default:
            break;
        }
    if (c == KeyPress::deleteKey || c == KeyPress::backspaceKey)
        return remove();
    if (c == KeyPress::escapeKey && ! sel.empty())
    {
        sel.clear();
        canvas.repaint();
        return true;
    }
    if (! m.isAnyModifierKeyDown())
    {
        if (c == 'P')
        {
            tool.select (0);
            return true;
        }
        if (c == 'E')
        {
            tool.select (1);
            return true;
        }
        if (c == 'C')
        {
            tool.select (2);
            return true;
        }
        if (c == 'F')
        {
            fit();
            return true;
        }
        const int g = jmax (1, snapTicks());
        if ((c == KeyPress::leftKey || c == KeyPress::rightKey) && ! sel.empty())
        {
            s.edit ("Nudge clips",
                    [&] (Project& p)
                    {
                        for (auto& x : p.clips)
                            if (sel.count (x.id))
                                x.start = jmax (0, x.start + (c == KeyPress::leftKey ? -g : g));
                    });
            return true;
        }
    }
    return false;
}
}
