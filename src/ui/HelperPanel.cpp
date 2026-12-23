#include "HelperPanel.h"
#include "../model/Starters.h"

namespace loom
{
static constexpr int pad = 14;

static TextLayout wrap (const String& s, float size, int weight, Colour c, int width)
{
    AttributedString a;
    a.setLineSpacing (2.5f);
    a.setWordWrap (AttributedString::byWord);
    a.append (s, theme::font (size, weight), c);
    TextLayout l;
    l.createLayout (a, (float) width);
    return l;
}

HelperPanel::Card::Card (HelperPanel& h, coach::Suggestion i) : v (h), idea (std::move (i))
{
    compare.setItems ({ "Before", "With it" });
    compare.onSelect = [this] (int k)
    {
        v.s.auditionOriginal (k == 0);
        update();
    };
    listen.onClick = [this] { v.play (*this); };
    add.onClick = [this] { v.apply (*this); };
    another.onClick = [this] { v.vary (*this); };
    addAndMakeVisible (listen);
    addAndMakeVisible (add);
    addChildComponent (compare);
    if (idea.varies)
        addAndMakeVisible (another);
    update();
}

void HelperPanel::Card::update()
{
    const bool on = v.playing == idea.id && v.s.auditioning();
    listen.setIcon (on ? Icon::stop : Icon::play);
    listen.setButtonText (on ? "Stop" : "Listen");
    compare.setVisible (on && ! (idea.playSong && v.s.project().songEnd() == 0)); // nothing to compare a first song with
    compare.select (v.s.hearingOriginal() ? 0 : 1);
    repaint();
}

int HelperPanel::Card::heightFor (int w) const
{
    const int inner = w - pad * 2;
    return pad + (int) std::ceil (wrap (idea.title, 13.5f, 600, {}, inner).getHeight()) + 5
           + (int) std::ceil (wrap (idea.why, 12, 400, {}, inner).getHeight()) + 12 + 30 + pad + (compare.isVisible() ? 36 : 0);
}

void HelperPanel::Card::resized()
{
    auto r = getLocalBounds().reduced (pad);
    auto row = r.removeFromBottom (30);
    listen.setBounds (row.removeFromLeft (86));
    row.removeFromLeft (6);
    add.setBounds (row.removeFromLeft (60));
    another.setBounds (row.removeFromRight (30));
    if (compare.isVisible())
        compare.setBounds (r.removeFromBottom (36).withTrimmedBottom (8));
}

void HelperPanel::Card::paint (Graphics& g)
{
    auto& t = theme::c();
    g.setColour (t.raised);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 5);
    if (compare.isVisible())
    {
        g.setColour (t.accent.withAlpha (0.7f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.6f), 5, 1.2f);
    }
    auto r = getLocalBounds().reduced (pad);
    const auto a = wrap (idea.title, 13.5f, 600, t.text, r.getWidth());
    a.draw (g, r.toFloat());
    r.removeFromTop ((int) std::ceil (a.getHeight()) + 5);
    wrap (idea.why, 12, 400, t.dim, r.getWidth()).draw (g, r.toFloat());
}

//==============================================================================
HelperPanel::HelperPanel (Session& x) : s (x)
{
    areas.setItems ({ "All", "Drums", "Music", "Song", "Mix" });
    areas.onSelect = [this] (int) { rebuild(); };
    style.prefix = "Style";
    style.flat = true;
    style.setTooltip ("What the suggestions aim for. Auto goes by the tempo and the kick.");
    style.onOpen = [this]
    {
        PopupMenu m;
        m.addItem ("Auto", true, styleChoice < 0,
                   [this]
                   {
                       styleChoice = -1;
                       rebuild();
                   });
        m.addSeparator();
        auto& st = write::styles();
        for (int i = 0; i < (int) st.size(); ++i)
            m.addItem (st[(size_t) i].name, true, styleChoice == i,
                       [this, i]
                       {
                           styleChoice = i;
                           rebuild();
                       });
        showMenu (m, style);
    };
    close.onClick = [this] { onClose(); };
    viewport.setViewedComponent (&list, false);
    viewport.setScrollBarsShown (true, false);
    for (auto* c : std::initializer_list<Component*> { &close, &areas, &style, &viewport })
        addAndMakeVisible (c);
    s.listeners.add (this);
}

HelperPanel::~HelperPanel()
{
    s.listeners.remove (this);
}

void HelperPanel::visibilityChanged()
{
    if (isVisible())
        rebuild();
    else if (playing.isNotEmpty())
    {
        s.endAudition();
        playing = {};
    }
}

void HelperPanel::projectChanged()
{
    if (isVisible())
        startTimer (350); // after the last of a run of edits
}

void HelperPanel::viewChanged()
{
    if (! isVisible())
        return;
    if (lastPattern != s.patternId)
        startTimer (60);
    if (playing.isNotEmpty() && ! s.auditioning())
        playing = {};
    for (auto& c : cards)
        c->update();
    layout();
}

void HelperPanel::timerCallback()
{
    stopTimer();
    if (! s.auditioning())
        rebuild();
}

coach::Suggestion HelperPanel::find (const String& id) const
{
    const auto it = variation.find (id);
    for (auto& q : coach::suggest (s.project(), s.patternId, styleChoice, it != variation.end() ? it->second : 0))
        if (q.id == id)
            return q;
    return {};
}

void HelperPanel::rebuild()
{
    lastPattern = s.patternId;
    if (playing.isNotEmpty())
        s.endAudition();
    playing = {};
    auto& st = write::styles();
    style.setText (styleChoice >= 0 ? String (st[(size_t) styleChoice].name)
                                    : "Auto (" + String (st[(size_t) write::styleFor (s.project(), s.patternId)].name) + ")");
    cards.clear();
    const int area = areas.selected() - 1;
    for (auto& q : coach::suggest (s.project(), s.patternId, styleChoice, 0))
        if (area < 0 || (int) q.area == area)
        {
            auto idea = variation.count (q.id) && variation[q.id] > 0 ? find (q.id) : q;
            cards.push_back (std::make_unique<Card> (*this, idea.apply ? std::move (idea) : std::move (q)));
            list.addAndMakeVisible (*cards.back());
        }
    layout();
    repaint();
}

void HelperPanel::layout()
{
    const int w = viewport.getMaximumVisibleWidth() - 12;
    int y = 0;
    for (auto& c : cards)
    {
        const int h = c->heightFor (w);
        c->setBounds (12, y, w - 4, h);
        c->resized();
        y += h + 8;
    }
    list.setSize (viewport.getMaximumVisibleWidth(), jmax (y, 10));
}

void HelperPanel::resized()
{
    auto r = getLocalBounds();
    auto h = r.removeFromTop (46);
    close.setBounds (h.removeFromRight (42).withSizeKeepingCentre (30, 30));
    areas.setBounds (r.removeFromTop (30).reduced (12, 0));
    r.removeFromTop (6);
    style.setBounds (r.removeFromTop (28).reduced (6, 0).withWidth (220));
    r.removeFromTop (6);
    r.removeFromBottom (48);
    viewport.setBounds (r);
    layout();
}

void HelperPanel::paint (Graphics& g)
{
    auto& t = theme::c();
    g.fillAll (t.panel);
    auto r = getLocalBounds();
    auto h = r.removeFromTop (46).reduced (14, 0);
    drawIcon (g, Icon::bulb, h.removeFromLeft (18).toFloat().withSizeKeepingCentre (18, 18), t.accent);
    h.removeFromLeft (8);
    theme::text (g, "Helper", h, 14.5f, 600, t.text);
    if (cards.empty())
        wrap (areas.selected() == 0 ? "Nothing obvious is missing from this beat. Trust your ears from here."
                                    : "No suggestions here right now. Look under All.",
              13, 400, t.dim, getWidth() - 40)
            .draw (g, viewport.getBounds().reduced (20, 16).toFloat());
    wrap ("Built-in music rules that read your notes and mix. Runs on this PC, no internet.", 11, 400, t.faint, getWidth() - 28)
        .draw (g, r.removeFromBottom (44).reduced (14, 6).toFloat());
}

void HelperPanel::play (Card& c)
{
    if (playing == c.idea.id && s.auditioning())
    {
        s.endAudition();
        return;
    }
    Project p = s.project();
    c.idea.apply (p);
    playing = c.idea.id;
    s.beginAudition (std::move (p), c.idea.playSong, c.idea.from, s.patternId);
}

void HelperPanel::apply (Card& c)
{
    const auto idea = c.idea; // the card goes away with the edit
    const bool wasPlaying = s.isPlaying() && ! s.auditioning();
    ++variation[idea.id];
    s.edit (idea.title, idea.apply);
    playing = {};
    if (idea.playSong && ! wasPlaying)
        s.setWorkspace (Workspace::arrange);
    if (s.notify)
        s.notify ("Added. Ctrl+Z takes it back.");
}

void HelperPanel::vary (Card& c)
{
    const auto id = c.idea.id;
    ++variation[id];
    auto next = find (id);
    if (! next.apply)
        return;
    c.idea = std::move (next);
    if (s.auditioning())
        s.endAudition();
    play (c);
}
}
