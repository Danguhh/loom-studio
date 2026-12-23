#include "HomeView.h"
#include "../model/Starters.h"

namespace loom
{
static constexpr int headerH = 72, gap = 18, styleH = 74, styleGap = 10, pictureH = 132;

File HomeView::folder (Session& s)
{
    const auto f = s.settings().getValue ("beatsFolder");
    return File::isAbsolutePath (f) ? File (f)
                                    : File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Loom Studio");
}

void drawBeatPicture (Graphics& g, const library::Info& i, Rectangle<float> r)
{
    for (auto& b : i.blocks)
    {
        g.setColour (theme::track (b.colour).withAlpha (0.85f));
        g.fillRoundedRectangle (r.getX() + b.x * r.getWidth(), r.getY() + b.y * r.getHeight() + 1,
                                jmax (1.5f, b.w * r.getWidth() - 1.0f), jmax (1.5f, b.h * r.getHeight() - 2.0f), 1.5f);
    }
}

HomeView::HomeView (Session& x) : s (x)
{
    setOpaque (true);
    sortBy = s.settings().getIntValue ("homeSort", 0);
    search.setTextToShowWhenEmpty ("Search your beats", theme::c().faint);
    search.setFont (theme::font (13));
    search.setIndents (10, 0);
    search.setJustification (Justification::centredLeft);
    search.onTextChange = [this] { filterCards(); };
    search.onEscapeKey = [this]
    {
        search.clear();
        filterCards();
        if (auto* p = getParentComponent())
            p->grabKeyboardFocus();
    };
    search.onReturnKey = [this]
    {
        if (! shown.empty() && search.getText().isNotEmpty() && onOpen)
            onOpen (cards[(size_t) shown[0]].info.file);
    };
    sort.onOpen = [this]
    {
        PopupMenu m;
        const char* names[] = { "Last edited", "Name", "Tempo" };
        for (int i = 0; i < 3; ++i)
            m.addItem (names[i], true, sortBy == i,
                       [this, i]
                       {
                           sortBy = i;
                           s.settings().setValue ("homeSort", i);
                           filterCards();
                       });
        showMenu (m, sort);
    };
    back.onClick = [this] { onBack(); };
    openOther.onClick = [this] { onOpenOther(); };
    settings.onClick = [this] { onSettings(); };
    viewport.setViewedComponent (&canvas, false);
    viewport.setScrollBarsShown (true, false);
    for (auto* c : std::initializer_list<Component*> { this, &viewport, &canvas })
        c->setMouseClickGrabsKeyboardFocus (false); // or every click would land in the search field
    canvas.addAndMakeVisible (search);
    canvas.addAndMakeVisible (sort);
    canvas.addAndMakeVisible (openOther);
    for (auto* c : std::initializer_list<Component*> { &back, &settings, &viewport })
        addAndMakeVisible (c);
    s.listeners.add (this);
}

HomeView::~HomeView()
{
    s.listeners.remove (this);
    reader.removeAllJobs (true, 10000);
}

void HomeView::visibilityChanged()
{
    if (isVisible())
    {
        viewport.setViewPosition (0, 0);
        refresh();
        startTimer (3000);
    }
    else
        stopTimer();
}

// Notices files that were added, changed or removed outside the app.
void HomeView::timerCallback()
{
    if (pending == 0 && isShowing())
        refresh();
}

void HomeView::refresh()
{
    StringArray recent;
    recent.addLines (s.settings().getValue ("recent"));
    const auto files = library::find (folder (s), recent);
    cards.clear();
    const auto& now = s.project();
    if (hasProject && s.doc.file() == File() && s.doc.isDirty())
    {
        Card c;
        c.info = library::describe (now);
        c.info.modified = Time::getCurrentTime();
        c.loaded = c.current = true;
        cards.push_back (c);
    }
    ++generation;
    pending = 0;
    for (auto& f : files)
    {
        Card c;
        c.info.file = f;
        c.info.name = f.getFileNameWithoutExtension();
        c.info.modified = f.getLastModificationTime();
        c.current = hasProject && f == s.doc.file();
        if (auto it = known.find (f.getFullPathName()); it != known.end() && it->second.modified == c.info.modified)
        {
            c.info = it->second;
            c.loaded = true;
        }
        else
        {
            ++pending;
            reader.addJob (
                [f, mine = generation, self = SafePointer<HomeView> (this)]
                {
                    auto i = std::make_shared<library::Info> (library::read (f));
                    MessageManager::callAsync (
                        [i, mine, self]
                        {
                            if (self == nullptr)
                                return;
                            self->known[i->file.getFullPathName()] = *i;
                            if (mine != self->generation)
                                return;
                            --self->pending;
                            for (auto& k : self->cards)
                                if (k.info.file == i->file)
                                {
                                    k.info = *i;
                                    k.loaded = true;
                                }
                            if (self->pending == 0)
                                self->filterCards();
                            else
                                self->canvas.repaint();
                        });
                });
        }
        cards.push_back (std::move (c));
    }
    filterCards();
}

void HomeView::filterCards()
{
    const auto q = search.getText().trim();
    shown.clear();
    for (int i = 0; i < (int) cards.size(); ++i)
        if (auto& k = cards[(size_t) i].info; q.isEmpty() || k.name.containsIgnoreCase (q) || k.key.containsIgnoreCase (q)
                                              || String (roundToInt (k.bpm)) == q)
            shown.push_back (i);
    std::stable_sort (shown.begin(), shown.end(),
                      [this] (int a, int b)
                      {
                          auto &x = cards[(size_t) a].info, &y = cards[(size_t) b].info;
                          if (sortBy == 1)
                              return x.name.compareNatural (y.name) < 0;
                          if (sortBy == 2)
                              return x.bpm < y.bpm;
                          return x.modified > y.modified;
                      });
    sort.setText (sortBy == 1 ? "Name" : sortBy == 2 ? "Tempo" : "Last edited");
    layout();
}

void HomeView::resized()
{
    auto r = getLocalBounds();
    auto h = r.removeFromTop (headerH);
    viewport.setBounds (r);
    layout();
    h = h.withTrimmedLeft (left).withTrimmedRight (left);
    settings.setBounds (h.removeFromRight (34).withSizeKeepingCentre (34, 34));
    h.removeFromRight (10);
    back.setVisible (hasProject);
    back.setButtonText ("Back to " + s.project().name);
    back.setBounds (h.removeFromRight (jmin (320, back.idealWidth())).withSizeKeepingCentre (jmin (320, back.idealWidth()), 34));
}

void HomeView::layout()
{
    const int w = jmax (400, viewport.getMaximumVisibleWidth());
    left = jmax (36, (w - 1760) / 2);
    const int inner = w - left * 2;
    columns = jmax (2, (inner + gap) / (236 + gap));
    cardW = (inner - (columns - 1) * gap) / columns;
    const int tiles = (int) write::styles().size() + 1, per = inner / tiles >= 116 ? tiles : (tiles + 1) / 2;
    const int styleRows = (tiles + per - 1) / per;
    gridTop = 34 + styleRows * (styleH + styleGap) + 34 + 48;
    auto bar = Rectangle<int> (left, gridTop - 48, inner, 34);
    openOther.setBounds (bar.removeFromRight (openOther.idealWidth()));
    bar.removeFromRight (8);
    sort.setBounds (bar.removeFromRight (130));
    bar.removeFromRight (8);
    search.setBounds (bar.removeFromRight (jmin (240, bar.getWidth() - 170)));
    const int rows = ((int) shown.size() + columns - 1) / columns;
    canvas.setSize (w, jmax (viewport.getHeight(), gridTop + jmax (1, rows) * (cardH + gap) + 24));
    canvas.repaint();
}

Rectangle<int> HomeView::styleArea (int i) const
{
    const int inner = canvas.getWidth() - left * 2, tiles = (int) write::styles().size() + 1,
              per = inner / tiles >= 116 ? tiles : (tiles + 1) / 2;
    const double w = (double) (inner - (per - 1) * styleGap) / per;
    const int x = roundToInt ((i % per) * (w + styleGap));
    return { left + x, 34 + i / per * (styleH + styleGap), roundToInt (w), styleH };
}

Rectangle<int> HomeView::cardArea (int i) const
{
    return { left + (i % columns) * (cardW + gap), gridTop + i / columns * (cardH + gap), cardW, cardH };
}

Rectangle<int> HomeView::playArea (Rectangle<int> c)
{
    return c.removeFromTop (pictureH).removeFromBottom (48).removeFromLeft (48).reduced (6);
}

Rectangle<int> HomeView::menuArea (Rectangle<int> c)
{
    return c.withTrimmedTop (pictureH).removeFromTop (36).removeFromRight (36).reduced (3);
}

int HomeView::cardAt (Point<int> p) const
{
    for (int i = 0; i < (int) shown.size(); ++i)
        if (cardArea (i).contains (p))
            return i;
    return -1;
}

int HomeView::styleAt (Point<int> p) const
{
    for (int i = 0; i <= (int) write::styles().size(); ++i)
        if (styleArea (i).contains (p))
            return i;
    return -1;
}

void HomeView::setHover (Point<int> p)
{
    hover = p;
    canvas.setMouseCursor (cardAt (p) >= 0 || styleAt (p) >= 0 ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
    canvas.repaint();
}

void HomeView::paint (Graphics& g)
{
    auto& t = theme::c();
    g.fillAll (t.window);
    theme::text (g, "Loom Studio", Rectangle<int> (left, 0, 300, headerH), 20, 600, t.text);
}

static String howLongAgo (Time t)
{
    const auto now = Time::getCurrentTime();
    const auto d = now - t;
    if (d.inMinutes() < 1)
        return "just now";
    if (d.inHours() < 1)
        return String ((int) d.inMinutes()) + " min ago";
    const int days = (int) ((Time (now.getYear(), now.getMonth(), now.getDayOfMonth(), 0, 0)
                             - Time (t.getYear(), t.getMonth(), t.getDayOfMonth(), 0, 0))
                                .inDays()
                            + 0.5);
    if (days <= 0)
        return "today, " + t.toString (false, true, false);
    if (days == 1)
        return "yesterday";
    if (days < 7)
        return String (days) + " days ago";
    return String (t.getDayOfMonth()) + " " + t.getMonthName (true) + (t.getYear() != now.getYear() ? " " + String (t.getYear()) : "");
}

void HomeView::drawCard (Graphics& g, const Card& k, Rectangle<int> r)
{
    auto& t = theme::c();
    auto& i = k.info;
    const bool hot = r.contains (hover), play = s.auditioning() && playing == i.file && i.file != File();
    auto rf = r.toFloat();
    g.setColour (hot ? t.raised : t.panel);
    g.fillRoundedRectangle (rf, 6);
    auto pic = r.withHeight (pictureH);
    {
        Graphics::ScopedSaveState ss (g);
        Path q;
        q.addRoundedRectangle (rf.getX(), rf.getY(), rf.getWidth(), (float) pictureH, 6, 6, true, true, false, false);
        g.reduceClipRegion (q);
        g.setColour (hot ? t.hover : t.raised);
        g.fillRect (pic);
        const auto inside = pic.reduced (14, 14).toFloat();
        if (i.readable)
        {
            drawBeatPicture (g, i, inside);
            if (i.blocks.empty())
                theme::text (g, "Empty", pic, 12.5f, 400, t.faint, Justification::centred);
        }
        else if (k.loaded)
            theme::text (g, "This file can't be read", pic, 12.5f, 400, t.warn, Justification::centred);
        if (play)
        {
            g.setColour (t.text);
            g.fillRect (inside.getX() + inside.getWidth() * playLine, (float) pic.getY(), 1.5f, (float) pictureH);
        }
        if (i.readable && i.file != File() && (hot || play))
        {
            const auto b = playArea (r).toFloat();
            g.setColour (playArea (r).contains (hover) ? t.accent.brighter (0.1f) : t.accent);
            g.fillEllipse (b);
            drawIcon (g, play ? Icon::stop : Icon::play, b.withSizeKeepingCentre (15, 15).translated (play ? 0.0f : 1.0f, 0),
                      t.onAccent);
        }
    }
    if (k.current || play)
    {
        g.setColour (t.accent.withAlpha (play ? 1.0f : 0.55f));
        g.drawRoundedRectangle (rf.reduced (0.75f), 6, 1.5f);
    }
    auto b = r.withTrimmedTop (pictureH).reduced (14, 10);
    auto line = b.removeFromTop (22);
    theme::text (g, i.name, line.withTrimmedRight (26), 14.5f, 600, t.text);
    if (i.file != File())
        drawIcon (g, Icon::more, menuArea (r).toFloat().withSizeKeepingCentre (16, 16),
                  menuArea (r).contains (hover) ? t.text
                  : hot                         ? t.dim
                                                : t.faint.withAlpha (0.6f));
    b.removeFromTop (4);
    String facts;
    if (i.readable)
    {
        facts << (std::abs (i.bpm - std::round (i.bpm)) < 0.05 ? String (roundToInt (i.bpm)) : String (i.bpm, 1)) << " BPM";
        if (i.key.isNotEmpty())
            facts << "   " << i.key;
        if (i.arranged)
            facts << "   " << (int) i.seconds / 60 << ":" << String ((int) i.seconds % 60).paddedLeft ('0', 2);
    }
    theme::text (g, facts, b.removeFromTop (17), 12, 400, t.dim);
    theme::text (g, k.current ? (i.file == File() ? "Open now, not saved yet" : "Open now") : "Edited " + howLongAgo (i.modified),
                 b.removeFromTop (17), 12, 400, k.current ? t.accent : t.faint);
}

void HomeView::Canvas::paint (Graphics& g)
{
    auto& t = theme::c();
    const auto clip = g.getClipBounds();
    theme::text (g, "Start a new beat", { v.left, 4, 400, 22 }, 14.5f, 600, t.dim);
    auto& st = write::styles();
    for (int i = 0; i <= (int) st.size(); ++i)
    {
        auto r = v.styleArea (i);
        const bool hot = r.contains (v.hover);
        if (i == 0)
        {
            g.setColour (hot ? t.accent.brighter (0.08f) : t.accent);
            g.fillRoundedRectangle (r.toFloat(), 6);
            r.reduce (13, 13);
            drawIcon (g, Icon::plus, r.removeFromTop (20).removeFromLeft (17).toFloat().withSizeKeepingCentre (17, 17), t.onAccent);
            theme::text (g, "Empty beat", r.removeFromBottom (20), 14, 600, t.onAccent);
        }
        else
        {
            auto& q = st[(size_t) i - 1];
            g.setColour (hot ? t.hover : t.raised);
            g.fillRoundedRectangle (r.toFloat(), 6);
            r.reduce (13, 13);
            theme::text (g, q.name, r.removeFromTop (20), 14, 600, t.text);
            theme::text (g, String (q.bpmLow) + " to " + String (q.bpmHigh) + " BPM", r.removeFromBottom (18), 11.5f, 400, t.faint);
        }
    }
    theme::text (g, "Your beats", { v.left, v.gridTop - 48, 300, 34 }, 20, 600, t.text);
    if (v.shown.empty())
    {
        const Rectangle<int> r (v.left, v.gridTop, getWidth() - v.left * 2, 150);
        const bool none = v.cards.empty();
        theme::text (g, none ? "Beats you save show up here." : "No beat matches your search.", r.withHeight (60), 14, 500, t.dim,
                     Justification::centredBottom);
        if (none)
        {
            const auto link = r.withTrimmedTop (64).withHeight (30);
            theme::text (g, "Open the demo beat", link, 13, 500,
                         link.withSizeKeepingCentre (160, 30).contains (v.hover) ? t.text : t.accent, Justification::centred);
        }
    }
    for (int i = 0; i < (int) v.shown.size(); ++i)
        if (const auto r = v.cardArea (i); r.intersects (clip))
            v.drawCard (g, v.cards[(size_t) v.shown[(size_t) i]], r);
}

String HomeView::Canvas::getTooltip()
{
    if (const int i = v.styleAt (v.hover); i > 0)
        return write::styles()[(size_t) i - 1].blurb;
    if (const int i = v.cardAt (v.hover); i >= 0)
    {
        const auto c = v.cardArea (i);
        if (v.cards[(size_t) v.shown[(size_t) i]].info.file != File() && playArea (c).contains (v.hover))
            return "Listen without opening it";
        if (const auto f = v.cards[(size_t) v.shown[(size_t) i]].info.file; f != File() && ! menuArea (c).contains (v.hover))
            return f.getFullPathName();
    }
    return {};
}

void HomeView::Canvas::mouseDown (const MouseEvent& e)
{
    v.downAt = e.getPosition();
    v.setHover (e.getPosition());
    if (! e.mods.isPopupMenu())
        return;
    if (const int i = v.cardAt (v.downAt); i >= 0)
        v.cardMenu (v.cards[(size_t) v.shown[(size_t) i]]);
}

void HomeView::Canvas::mouseUp (const MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.getDistanceFromDragStart() > 8)
        return;
    const auto p = e.getPosition();
    if (const int i = v.styleAt (p); i >= 0)
    {
        if (i == 0)
            v.onNew();
        else
            v.onStyle (i - 1);
        return;
    }
    if (v.cards.empty() && Rectangle<int> (v.left, v.gridTop + 64, getWidth() - v.left * 2, 30).withSizeKeepingCentre (160, 30).contains (p))
    {
        v.onDemo();
        return;
    }
    const int i = v.cardAt (p);
    if (i < 0)
        return;
    const auto area = v.cardArea (i);
    const auto k = v.cards[(size_t) v.shown[(size_t) i]];
    if (k.info.readable && k.info.file != File() && playArea (area).contains (p))
        v.playCard (k.info.file);
    else if (k.info.file != File() && menuArea (area).contains (p))
        v.cardMenu (k);
    else if (k.current)
        v.onBack();
    else if (k.info.readable)
        v.onOpen (k.info.file);
    else if (k.loaded)
        v.onError ("This file can't be read", "It may be damaged, or it was not made by Loom Studio.");
}

void HomeView::playCard (const File& f)
{
    if (s.auditioning() && playing == f)
    {
        s.endAudition();
        return;
    }
    Document d (s.pool);
    if (const auto r = d.load (f); r.failed())
    {
        onError ("Could not play that beat", r.getErrorMessage());
        return;
    }
    const auto& p = d.project();
    // Start where the arrangement is fullest: that is the part people remember a beat by.
    int from = 0, most = 0;
    for (auto& c : p.clips)
    {
        int n = 0;
        for (auto& o : p.clips)
            n += ! o.mute && o.start <= c.start && o.end() > c.start;
        if (n > most || (n == most && c.start < from))
        {
            most = n;
            from = c.start;
        }
    }
    int pattern = 0;
    size_t notes = 0;
    for (auto& q : p.patterns)
    {
        size_t n = 0;
        for (auto& part : q->parts)
            n += part.notes.size();
        if (pattern == 0 || n > notes)
        {
            pattern = q->id;
            notes = n;
        }
    }
    playing = f;
    s.beginAudition (p, p.songEnd() > 0, from, pattern);
    canvas.repaint();
}

void HomeView::frame()
{
    if (! isVisible())
        return;
    const bool now = s.auditioning();
    if (now || wasAuditioning)
    {
        playLine = (float) s.auditionPosition();
        for (int i = 0; i < (int) shown.size(); ++i)
            if (cards[(size_t) shown[(size_t) i]].info.file == playing)
                canvas.repaint (cardArea (i));
    }
    wasAuditioning = now;
}

void HomeView::cardMenu (const Card& k)
{
    PopupMenu m;
    const auto f = k.info.file;
    if (f == File())
        return;
    m.addItem (k.current ? "Go back to it" : "Open", k.info.readable, false,
               [this, f, cur = k.current]
               {
                   if (cur)
                       onBack();
                   else
                       onOpen (f);
               });
    m.addItem ("Rename...", [this, f, n = k.info.name] { onRename (f, n); });
    m.addItem ("Duplicate",
               [this, f]
               {
                   File made;
                   if (const auto r = library::duplicate (f, made); r.failed())
                       onError ("Could not duplicate the beat", r.getErrorMessage());
                   else if (f.getParentDirectory() != folder (s))
                   {
                       StringArray recent;
                       recent.addLines (s.settings().getValue ("recent"));
                       recent.add (made.getFullPathName());
                       s.settings().setValue ("recent", recent.joinIntoString ("\n"));
                   }
                   refresh();
               });
    m.addItem ("Show in folder", [f] { f.revealToUser(); });
    m.addSeparator();
    m.addItem ("Move to Recycle Bin...", ! k.current, false, [this, f] { onDelete (f); });
    showMenuAtMouse (m);
}

bool HomeView::key (const KeyPress& k)
{
    if (k == KeyPress::escapeKey)
    {
        if (s.auditioning())
            s.endAudition();
        else if (hasProject)
            onBack();
        return true;
    }
    if (k == KeyPress::spaceKey)
    {
        if (s.auditioning())
            s.endAudition();
        else if (const int i = cardAt (hover); i >= 0 && cards[(size_t) shown[(size_t) i]].info.readable
                                               && cards[(size_t) shown[(size_t) i]].info.file != File())
            playCard (cards[(size_t) shown[(size_t) i]].info.file);
        return true;
    }
    return false;
}

//==============================================================================
NamePanel::NamePanel (const String& t, const String& n, const String& initial, const String& button,
                      std::function<void (const String&)> done, std::function<void()> close,
                      std::pair<String, std::function<void()>> other)
    : title (t), note (n), ok (button, Btn::primary), extra (other.first, Btn::filled)
{
    name.setFont (theme::font (15));
    name.setIndents (12, 0);
    name.setJustification (Justification::centredLeft);
    name.setText (initial, false);
    name.setInputRestrictions (80);
    name.onReturnKey = [this] { ok.triggerClick(); };
    name.onEscapeKey = [this] { cancel.triggerClick(); };
    ok.onClick = [this, done, close]
    {
        const auto v = name.getText().trim();
        if (v.isEmpty())
            return;
        MessageManager::callAsync (
            [done, close, v]
            {
                close();
                done (v);
            });
    };
    cancel.onClick = [close] { MessageManager::callAsync (close); };
    extra.onClick = [close, f = other.second]
    {
        MessageManager::callAsync (
            [close, f]
            {
                close();
                f();
            });
    };
    addAndMakeVisible (name);
    addAndMakeVisible (ok);
    addAndMakeVisible (cancel);
    if (other.first.isNotEmpty())
        addAndMakeVisible (extra);
    setSize (480, note.isEmpty() ? 168 : 194);
}

void NamePanel::parentHierarchyChanged()
{
    // Again after a moment: a menu that opened this gives the focus back to its owner when it closes.
    for (int ms : { 1, 90 })
        Timer::callAfterDelay (ms,
                               [self = SafePointer<NamePanel> (this)]
                               {
                                   if (self != nullptr && self->isShowing() && ! self->name.hasKeyboardFocus (true))
                                   {
                                       self->name.grabKeyboardFocus();
                                       self->name.selectAll();
                                   }
                               });
}

void NamePanel::paint (Graphics& g)
{
    auto& t = theme::c();
    g.setColour (t.panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6);
    g.setColour (t.line);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 6, 1);
    auto r = getLocalBounds().reduced (24, 20);
    theme::text (g, title, r.removeFromTop (24), 16, 600, t.text);
    if (note.isNotEmpty())
        theme::text (g, note, r.withTrimmedTop (52).removeFromTop (20), 12, 400, t.faint);
}

void NamePanel::resized()
{
    auto r = getLocalBounds().reduced (24, 20);
    r.removeFromTop (34);
    name.setBounds (r.removeFromTop (36));
    r = r.removeFromBottom (32);
    ok.setBounds (r.removeFromRight (jmax (92, ok.idealWidth())));
    r.removeFromRight (8);
    cancel.setBounds (r.removeFromRight (84));
    if (extra.isVisible())
        extra.setBounds (r.removeFromLeft (extra.idealWidth()));
}
}
