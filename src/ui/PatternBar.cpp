#include "PatternBar.h"

namespace loom
{
PatternBar::PatternBar (Session& x) : s (x)
{
    name.onOpen = [this] { menu(); };
    name.setTooltip ("Current pattern");
    add.onClick = [this]
    {
        int id = 0;
        s.edit ("New pattern",
                [&] (Project& p) { id = p.addPattern ("Pattern " + String (p.patterns.size() + 1), p.barTicks()); });
        s.selectPattern (id);
    };
    dup.onClick = [this] { duplicate (s, false); };
    length.label = "Length";
    length.min = 0.25;
    length.max = 64;
    length.step = 1;
    length.pixelsPerStep = 14;
    length.setTooltip ("Pattern length. Drag, or double-click to type.");
    length.get = [this]
    {
        auto* p = s.pattern();
        return p != nullptr ? (double) p->length / s.project().barTicks() : 1.0;
    };
    length.format = [] (double v)
    {
        return (std::abs (v - std::round (v)) < 0.001 ? String (roundToInt (v)) : String (v, 2))
               + (std::abs (v - 1) < 0.001 ? " bar" : " bars");
    };
    length.newGesture = [this] { return s.doc.newGesture(); };
    length.set = [this] (double v, int g)
    {
        if (v > 1)
            v = std::round (v);
        s.edit (
            "Pattern length",
            [&] (Project& p)
            {
                if (auto* q = p.pattern (s.patternId))
                    q->length = jmax (stepTicks, roundToInt (v * p.barTicks() / stepTicks) * stepTicks);
            },
            g);
    };
    for (auto* c : std::initializer_list<Component*> { &name, &add, &dup, &length })
        addAndMakeVisible (c);
    s.listeners.add (this);
    projectChanged();
}

void PatternBar::projectChanged()
{
    if (auto* p = s.pattern())
        name.setText (p->name, theme::track (p->colour));
    length.repaint();
}

void PatternBar::resized()
{
    auto r = getLocalBounds();
    name.setBounds (r.removeFromLeft (196));
    r.removeFromLeft (8);
    add.setBounds (r.removeFromLeft (32));
    dup.setBounds (r.removeFromLeft (32));
    r.removeFromLeft (12);
    length.setBounds (r.removeFromLeft (118));
}

void PatternBar::duplicate (Session& s, bool variation)
{
    int id = 0;
    s.edit (variation ? "Pattern variation" : "Duplicate pattern",
            [&] (Project& p)
            {
                Pattern q = *std::as_const (p).pattern (s.patternId);
                q.id = id = p.newId();
                const auto base = q.name.upToLastOccurrenceOf (" v", false, false);
                int n = 2;
                auto taken = [&] (const String& t)
                {
                    for (auto& x : p.patterns)
                        if (x->name == t)
                            return true;
                    return false;
                };
                while (taken (base + " v" + String (n)))
                    ++n;
                q.name = base + " v" + String (n);
                q.colour = (int) p.patterns.size();
                Random r;
                for (auto& pt : q.parts)
                {
                    for (auto& note : pt.notes)
                    {
                        note.id = p.newId();
                        if (variation)
                            note.velocity = jlimit (0.15f, 1.0f, note.velocity * (0.85f + 0.3f * r.nextFloat()));
                    }
                    if (! variation || pt.notes.size() < 4)
                        continue;
                    // Keep the backbone (downbeats) and vary only weak steps: drop a few, move a few.
                    std::erase_if (pt.notes, [&] (auto& note) { return note.start % ppq != 0 && r.nextFloat() < 0.14f; });
                    std::vector<Note> extra;
                    for (auto& note : pt.notes)
                        if (r.nextFloat() < 0.12f)
                        {
                            auto m = note;
                            m.id = p.newId();
                            m.start += stepTicks * (r.nextBool() ? 1 : 3);
                            m.velocity *= 0.65f;
                            if (m.start < q.length
                                && std::none_of (
                                    pt.notes.begin(), pt.notes.end(),
                                    [&] (auto& o) { return o.pitch == m.pitch && o.start < m.end() && m.start < o.end(); }))
                                extra.push_back (m);
                        }
                    pt.notes.insert (pt.notes.end(), extra.begin(), extra.end());
                }
                p.patterns.emplace_back (std::move (q));
            });
    s.selectPattern (id);
}

void PatternBar::menu()
{
    PopupMenu m;
    auto& ps = s.project().patterns;
    for (auto& p : ps)
    {
        PopupMenu::Item it (p->name);
        it.isTicked = p->id == s.patternId;
        const int id = p->id;
        it.action = [this, id] { s.selectPattern (id); };
        m.addItem (std::move (it));
    }
    m.addSeparator();
    m.addItem ("Rename...",
               [this]
               {
                   editText (name, name.getLocalBounds(), s.pattern()->name, [this] (const String& t)
                             { s.edit ("Rename pattern", [&] (Project& p) { p.pattern (s.patternId)->name = t; }); });
               });
    m.addItem ("Make a variation", [this] { duplicate (s, true); });
    PopupMenu col;
    for (int i = 0; i < theme::trackCount(); ++i)
    {
        PopupMenu::Item it ("Colour " + String (i + 1));
        it.colour = theme::track (i);
        it.action = [this, i] { s.edit ("Pattern colour", [&] (Project& p) { p.pattern (s.patternId)->colour = i; }); };
        col.addItem (std::move (it));
    }
    m.addSubMenu ("Colour", col);
    m.addItem ("Clear all notes",
               [this] { s.edit ("Clear pattern", [&] (Project& p) { p.pattern (s.patternId)->parts.clear(); }); });
    m.addItem ("Delete pattern", ps.size() > 1, false,
               [this]
               {
                   s.edit ("Delete pattern", [&] (Project& p) { p.removePattern (s.patternId); });
                   s.viewChanged();
               });
    showMenu (m, name);
}
}
