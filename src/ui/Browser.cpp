#include "Browser.h"

namespace loom
{
void drawWaveform (Graphics& g, const Sample& smp, Rectangle<float> r, double from, double to, Colour col, bool stereo)
{
    const auto clip = g.getClipBounds().toFloat().getIntersection (r.expanded (1, 0));
    if (clip.isEmpty() || to == from)
        return;
    const int x0 = (int) std::floor (clip.getX()), x1 = (int) std::ceil (clip.getRight());
    const double per = (to - from) / r.getWidth();
    const bool rev = per < 0;
    const int lanes = stereo && smp.audio.getNumChannels() > 1 ? 2 : 1;
    g.setColour (col);
    for (int c = 0; c < lanes; ++c)
    {
        const float h = r.getHeight() / (float) lanes, mid = r.getY() + h * ((float) c + 0.5f), amp = h * 0.48f;
        if (std::abs (per) < 1.5) // zoomed in to single samples: draw the actual curve
        {
            Path p;
            bool first = true;
            for (float x = (float) x0; x <= (float) x1; x += 0.5f)
            {
                const double pos = from + (x - r.getX()) * per;
                if (pos < 0 || pos >= smp.length - 1)
                    continue;
                const int i = (int) pos;
                const float f = (float) (pos - i), y = mid - amp * (smp.chan (c)[i] * (1 - f) + smp.chan (c)[i + 1] * f);
                if (first)
                    p.startNewSubPath (x, y);
                else
                    p.lineTo (x, y);
                first = false;
            }
            g.strokePath (p, PathStrokeType (1.2f));
            continue;
        }
        RectangleList<float> bars;
        for (int x = x0; x < x1; ++x)
        {
            double a = from + (x - r.getX()) * per, b = a + per;
            if (rev)
                std::swap (a, b);
            if (b < 0 || a >= smp.length)
                continue;
            auto pk = smp.range (c, jmax (0.0, a), b);
            if (lanes == 1 && smp.audio.getNumChannels() > 1)
            {
                const auto q = smp.range (1, jmax (0.0, a), b);
                pk.lo = jmin (pk.lo, q.lo);
                pk.hi = jmax (pk.hi, q.hi);
            }
            const float top = mid - jmin (1.0f, pk.hi) * amp, bottom = mid - jmax (-1.0f, pk.lo) * amp;
            bars.addWithoutMerging ({ (float) x, jmin (top, mid - 0.4f), 1.0f, jmax (0.8f, bottom - top) });
        }
        g.fillRectList (bars);
    }
}

const std::vector<InstrumentGroup>& instrumentGroups()
{
    using T = InstrumentType;
    static const std::vector<InstrumentGroup> g { { "Samples", { T::sampler, T::chop } },
                                                  { "Keys", { T::piano, T::epiano, T::organ } },
                                                  { "Played", { T::pluck, T::strings, T::brass } },
                                                  { "Bass", { T::bass808, T::bass } },
                                                  { "Synths", { T::analog, T::wavetable, T::fm } } };
    return g;
}

void fillInstrumentMenu (PopupMenu& m, std::optional<InstrumentType> ticked, std::function<void (InstrumentType)> f)
{
    for (auto& g : instrumentGroups())
    {
        m.addSectionHeader (g.name);
        for (auto t : g.types)
            m.addItem (def (t).name, true, ticked == t, [f, t] { f (t); });
    }
}

// Installed plugins, by maker once there are too many for one list.
void addPluginMenu (PopupMenu& m, Session& s, bool instruments, std::function<void (const juce::PluginDescription&)> f)
{
    const auto all = s.plugins->plugins (instruments);
    PopupMenu sub;
    std::map<String, PopupMenu> makers;
    for (auto& d : all)
        (all.size() > 16 ? makers[d.manufacturerName.isEmpty() ? String ("Other") : d.manufacturerName] : sub).addItem (d.name, [f, d] { f (d); });
    for (auto& [n, x] : makers)
        sub.addSubMenu (n, x);
    if (s.plugins->scanning())
        sub.addItem ("Looking for plugins...", false, false, [] {});
    sub.addSeparator();
    sub.addItem ("Manage plugins...", [&s] { s.showPluginList(); });
    m.addSeparator();
    m.addSubMenu ("VST3 plugins", sub);
}

Browser::Browser (Session& session) : s (session)
{
    tabs.setItems ({ "Sounds", "Instruments", "Patterns" });
    tabs.onSelect = [this] (int i)
    {
        tab = i;
        viewport.setViewPosition (0, 0);
        rebuild();
        resized();
        repaint();
    };
    search.setTextToShowWhenEmpty ("Search", theme::c().faint);
    search.setFont (theme::font (13));
    search.setIndents (10, 0);
    search.setJustification (Justification::centredLeft);
    search.onTextChange = [this] { startTimer (120); };
    search.onEscapeKey = [this]
    {
        search.clear();
        if (auto* t = getTopLevelComponent())
            t->grabKeyboardFocus();
    };
    search.onReturnKey = [this]
    {
        if (auto* t = getTopLevelComponent())
            t->grabKeyboardFocus();
    };
    viewport.setViewedComponent (&list, false);
    viewport.setScrollBarsShown (true, false);
    addFolderButton.setTooltip ("Add a folder of your own samples to the browser");
    addFolderButton.onClick = [this] { addFolder(); };
    for (auto* c : std::initializer_list<Component*> { &tabs, &search, &viewport, &addFolderButton })
        addAndMakeVisible (c);
    for (auto* c : std::initializer_list<Component*> { this, &tabs, &viewport, &list })
        c->setMouseClickGrabsKeyboardFocus (false); // or every click would land in the search field and block the shortcuts
    open = { "Kicks", "i0", "i1" };
    s.listeners.add (this);
    rebuild();
}

Browser::~Browser()
{
    s.listeners.remove (this);
}

void Browser::timerCallback()
{
    stopTimer();
    rebuild();
}

void Browser::viewChanged()
{
    if (tab == 2 && lastPattern != s.patternId)
    {
        lastPattern = s.patternId;
        list.repaint();
    }
}

void Browser::rescan()
{
    rebuild();
}

void Browser::addSampleRows (const File& dir, int depth, const String& filter)
{
    // Folder contents are read on demand: only open folders (or a search) touch the disk.
    auto dirs = dir.findChildFiles (File::findDirectories, false);
    dirs.sort();
    for (auto& d : dirs)
    {
        const bool factory = d.isAChildOf (s.pool.factoryDir());
        const auto key = factory ? d.getFileName() : d.getFullPathName();
        if (filter.isNotEmpty())
        {
            if (rows.size() < 2000)
                addSampleRows (d, depth, filter);
            continue;
        }
        rows.push_back ({ Row::header, d.getFileName(), key, depth, 0, 0, open.count (key) > 0 });
        if (open.count (key))
            addSampleRows (d, depth + 1, filter);
    }
    auto files = dir.findChildFiles (File::findFiles, false);
    files.sort();
    for (auto& f : files)
        if (s.pool.isAudioFile (f) && (filter.isEmpty() || f.getFileNameWithoutExtension().containsIgnoreCase (filter)))
            rows.push_back ({ Row::sample, f.getFileNameWithoutExtension(), s.pool.refFor (f), depth });
}

void Browser::rebuild()
{
    rows.clear();
    std::vector<int> order;
    for (auto& g : instrumentGroups())
        for (auto t : g.types)
            order.push_back ((int) t);
    const auto q = search.getText().trim();
    if (tab == 0)
    {
        addSampleRows (s.pool.factoryDir(), 0, q);
        StringArray folders;
        folders.addLines (s.settings().getValue ("sampleFolders"));
        folders.removeEmptyStrings();
        for (auto& f : folders)
        {
            const File dir (f);
            if (q.isEmpty())
                rows.push_back (
                    { Row::header, dir.getFileName() + (dir.isDirectory() ? "" : " (missing)"), f, 0, 1, 0, open.count (f) > 0 });
            if (dir.isDirectory() && (q.isNotEmpty() || open.count (f)))
                addSampleRows (dir, 1, q);
        }
    }
    else if (tab == 1)
        for (const int i : order)
        {
            auto& d = def ((InstrumentType) i);
            const auto key = "i" + String (i);
            const bool isOpen = open.count (key) > 0 || q.isNotEmpty(), match = String (d.name).containsIgnoreCase (q);
            const auto at = rows.size();
            rows.push_back ({ Row::instrument, d.name, key, 0, i, 0, isOpen });
            size_t n = 0;
            if (isOpen)
                for (int p = 0; p < (int) d.presets.size(); ++p)
                    if (q.isEmpty() || match || String (d.presets[(size_t) p].name).containsIgnoreCase (q))
                    {
                        rows.push_back ({ Row::preset, d.presets[(size_t) p].name, key + "." + String (p), 1, i, p });
                        ++n;
                    }
            if (q.isNotEmpty() && ! match && n == 0)
                rows.resize (at);
        }
    if (tab == 1)
    {
        const auto found = s.plugins->plugins (true);
        const bool isOpen = open.count ("vst3") > 0 || q.isNotEmpty();
        if (q.isEmpty())
            rows.push_back ({ Row::header, "VST3 plugins", "vst3", 0, 2, 0, isOpen });
        for (int k = 0; isOpen && k < found.size(); ++k)
            if (q.isEmpty() || (found[k].name + " " + found[k].manufacturerName).containsIgnoreCase (q))
                rows.push_back ({ Row::plugin, found[k].name, found[k].createIdentifierString(), 1 });
        if (isOpen && q.isEmpty())
            rows.push_back ({ Row::action, "Manage plugins...", "plugins", 1 });
    }
    if (tab == 2)
    {
        for (auto& p : s.project().patterns)
            if (q.isEmpty() || p->name.containsIgnoreCase (q))
                rows.push_back ({ Row::pattern, p->name, "p" + String (p->id), 0, p->id, p->colour });
        if (q.isEmpty())
            rows.push_back ({ Row::action, "New pattern", "new", 0 });
    }
    list.setSize (jmax (10, viewport.getMaximumVisibleWidth()), jmax ((int) rows.size() * rowH + 8, 10));
    list.repaint();
}

void Browser::resized()
{
    auto r = getLocalBounds().reduced (12, 0);
    r.removeFromTop (10);
    tabs.setBounds (r.removeFromTop (30));
    r.removeFromTop (8);
    search.setBounds (r.removeFromTop (30));
    r.removeFromTop (8);
    const int foot = tab != 0 ? 0 : s.lastPreview != nullptr ? 104 : 42;
    auto bottom = getLocalBounds().removeFromBottom (foot);
    addFolderButton.setVisible (tab == 0);
    if (tab == 0)
    {
        addFolderButton.setBounds (bottom.removeFromBottom (36).reduced (8, 3).withWidth (addFolderButton.idealWidth()));
        previewArea = bottom.reduced (12, 6);
    }
    viewport.setBounds (
        getLocalBounds().withTop (r.getY()).withBottom (getHeight() - foot).withTrimmedLeft (6));
    list.setSize (jmax (10, viewport.getMaximumVisibleWidth()), jmax ((int) rows.size() * rowH + 8, 10));
}

void Browser::paint (Graphics& g)
{
    auto& t = theme::c();
    g.fillAll (t.panel);
    if (tab != 0)
        return;
    g.setColour (t.line);
    g.fillRect (0, viewport.getBottom(), getWidth(), 1);
    if (s.lastPreview != nullptr)
        drawWaveform (g, *s.lastPreview, previewArea.toFloat(), 0, s.lastPreview->length, t.accent.withAlpha (0.85f));
}

void Browser::List::paint (Graphics& g)
{
    auto& t = theme::c();
    const auto clip = g.getClipBounds();
    for (int i = jmax (0, clip.getY() / rowH); i < (int) owner.rows.size() && i * rowH < clip.getBottom(); ++i)
    {
        auto& row = owner.rows[(size_t) i];
        Rectangle<int> r (0, i * rowH, getWidth(), rowH);
        const bool sel =
            row.kind == Row::pattern ? row.a == owner.s.patternId : row.ref == owner.selected && row.kind != Row::header;
        if (sel || i == hover)
        {
            g.setColour (sel ? t.hover : t.raised);
            g.fillRoundedRectangle (r.reduced (2, 1).toFloat(), 3);
        }
        r.removeFromLeft (8 + row.depth * 14);
        const bool folder = row.kind == Row::header || row.kind == Row::instrument;
        auto ic = r.removeFromLeft (16).toFloat();
        if (folder)
            drawIcon (g, row.open ? Icon::chevronDown : Icon::chevronRight, ic.withSizeKeepingCentre (13, 13), t.faint);
        else if (row.kind == Row::pattern)
        {
            g.setColour (theme::track (row.b));
            g.fillRoundedRectangle (ic.withSizeKeepingCentre (9, 9), 2);
        }
        else
            drawIcon (g,
                      row.kind == Row::action   ? (row.ref == "plugins" ? Icon::sliders : Icon::plus)
                      : row.kind == Row::sample ? Icon::wave
                                                : Icon::keys,
                      ic.withSizeKeepingCentre (13, 13), sel ? t.accent : t.faint);
        r.removeFromLeft (7);
        theme::text (g, row.text, r.withTrimmedRight (6), 13, folder ? 500 : 400,
                     row.kind == Row::action ? t.dim
                     : folder || sel         ? t.text
                                             : t.text.withAlpha (0.86f));
    }
}

String Browser::List::getTooltip()
{
    if (! isPositiveAndBelow (hover, owner.rows.size()))
        return {};
    auto& r = owner.rows[(size_t) hover];
    return r.kind == Row::instrument ? String (def ((InstrumentType) r.a).blurb) : String();
}

void Browser::List::mouseDown (const MouseEvent& e)
{
    down = e.y / rowH;
    dragged = false;
    if (! isPositiveAndBelow (down, owner.rows.size()))
    {
        down = -1;
        return;
    }
    const auto row = owner.rows[(size_t) down];
    owner.selected = row.ref;
    repaint();
    if (e.mods.isPopupMenu())
    {
        owner.rowMenu (row);
        down = -1;
        return;
    }
    if (row.kind == Row::sample)
    {
        owner.s.previewSample (row.ref);
        owner.resized();
        owner.repaint();
    }
}

void Browser::List::mouseDrag (const MouseEvent& e)
{
    if (down < 0 || dragged || e.getDistanceFromDragStart() < 5)
        return;
    auto& r = owner.rows[(size_t) down];
    String d;
    if (r.kind == Row::sample)
        d = "sample|" + r.ref;
    else if (r.kind == Row::instrument || r.kind == Row::preset)
        d = "inst|" + String (r.a) + "|" + String (r.b);
    else if (r.kind == Row::pattern)
        d = "pattern|" + String (r.a);
    else if (r.kind == Row::plugin)
        d = "plugin|" + r.ref;
    else
        return;
    dragged = true;
    Image img (Image::ARGB, 180, 26, true);
    {
        Graphics g (img);
        g.setColour (theme::c().hover);
        g.fillRoundedRectangle (img.getBounds().toFloat(), 4);
        theme::text (g, r.text, img.getBounds().reduced (10, 0), 12.5f, 500, theme::c().text);
    }
    const Point<int> off (-12, -13);
    if (auto* c = DragAndDropContainer::findParentDragContainerFor (this))
        c->startDragging (d, this, ScaledImage (img), true, &off, &e.source);
}

void Browser::List::mouseUp (const MouseEvent&)
{
    if (down >= 0 && ! dragged && down < (int) owner.rows.size())
    {
        const auto row = owner.rows[(size_t) down];
        if (row.kind == Row::header || row.kind == Row::instrument)
        {
            if (! owner.open.erase (row.ref))
                owner.open.insert (row.ref);
            owner.rebuild();
        }
        else if (row.kind == Row::pattern)
            owner.s.selectPattern (row.a);
        else if (row.kind == Row::action)
            owner.activate (row);
    }
    down = -1;
}

void Browser::List::mouseDoubleClick (const MouseEvent& e)
{
    const int i = e.y / rowH;
    if (! isPositiveAndBelow (i, owner.rows.size()))
        return;
    const auto row = owner.rows[(size_t) i];
    if (row.kind == Row::sample || row.kind == Row::preset || row.kind == Row::plugin)
        owner.activate (row);
}

void Browser::activate (const Row& r)
{
    if (r.kind == Row::sample)
        s.addChannel (InstrumentType::sampler, 0, r.ref, r.text);
    else if (r.kind == Row::preset || r.kind == Row::instrument)
    {
        if (r.kind == Row::instrument || (InstrumentType) r.a == InstrumentType::sampler)
            s.addInstrument ((InstrumentType) r.a);
        else
            s.addChannel ((InstrumentType) r.a, r.b, {}, r.text);
    }
    else if (r.kind == Row::plugin)
    {
        for (auto& d : s.plugins->plugins (true))
            if (d.createIdentifierString() == r.ref)
            {
                s.addPluginChannel (d);
                break;
            }
    }
    else if (r.ref == "plugins")
        s.showPluginList();
    else if (r.kind == Row::action)
    {
        int id = 0;
        s.edit ("New pattern",
                [&] (Project& p) { id = p.addPattern ("Pattern " + String (p.patterns.size() + 1), p.barTicks()); });
        s.selectPattern (id);
    }
}

void Browser::rowMenu (const Row& r)
{
    PopupMenu m;
    auto* c = s.channel();
    if (r.kind == Row::sample || r.kind == Row::preset || r.kind == Row::instrument)
    {
        m.addItem ("Add as new channel", [this, r] { activate (r); });
        if (r.kind == Row::sample)
            m.addItem ("Chop into slices", [this, r] { s.chopSample (r.ref, r.text); });
        if (c != nullptr)
            m.addItem ("Replace on \"" + c->name + "\"",
                       [this, r]
                       {
                           if (r.kind == Row::sample)
                               s.setSample (s.channelId, r.ref);
                           else
                               s.setInstrument (s.channelId, (InstrumentType) r.a, r.b);
                       });
        if (r.kind == Row::sample)
            m.addItem ("Show in folder", [this, r] { s.pool.resolve (r.ref).revealToUser(); });
    }
    else if (r.kind == Row::plugin)
    {
        m.addItem ("Add as new channel", [this, r] { activate (r); });
        if (c != nullptr)
            m.addItem ("Replace on \"" + c->name + "\"",
                       [this, r]
                       {
                           for (auto& d : s.plugins->plugins (true))
                               if (d.createIdentifierString() == r.ref)
                               {
                                   s.setPlugin (s.channelId, d);
                                   break;
                               }
                       });
    }
    else if (r.kind == Row::pattern)
    {
        m.addItem ("Duplicate",
                   [this, r]
                   {
                       int id = 0;
                       s.edit ("Duplicate pattern",
                               [&] (Project& p)
                               {
                                   Pattern q = *std::as_const (p).pattern (r.a);
                                   q.id = id = p.newId();
                                   q.name << " copy";
                                   for (auto& pt : q.parts)
                                       for (auto& n : pt.notes)
                                           n.id = p.newId();
                                   p.patterns.emplace_back (std::move (q));
                               });
                       s.selectPattern (id);
                   });
        m.addItem ("Delete", s.project().patterns.size() > 1, false,
                   [this, r]
                   {
                       s.edit ("Delete pattern", [&] (Project& p) { p.removePattern (r.a); });
                       s.viewChanged();
                   });
    }
    else if (r.kind == Row::header && r.a == 1)
        m.addItem ("Remove folder from browser",
                   [this, r]
                   {
                       StringArray f;
                       f.addLines (s.settings().getValue ("sampleFolders"));
                       f.removeString (r.ref);
                       s.settings().setValue ("sampleFolders", f.joinIntoString ("\n"));
                       rebuild();
                   });
    else
        return;
    showMenuAtMouse (m);
}

void Browser::addFolder()
{
    chooser = std::make_unique<FileChooser> ("Choose a folder of samples", File::getSpecialLocation (File::userMusicDirectory));
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                          [this] (const FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (! f.isDirectory())
                                  return;
                              StringArray v;
                              v.addLines (s.settings().getValue ("sampleFolders"));
                              v.addIfNotAlreadyThere (f.getFullPathName());
                              v.removeEmptyStrings();
                              s.settings().setValue ("sampleFolders", v.joinIntoString ("\n"));
                              open.insert (f.getFullPathName());
                              rebuild();
                          });
}
}
